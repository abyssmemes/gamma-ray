#include "xrLevel.h"
#include "GammaBatch.h"
#include "GammaBudget.h"
#include "GammaNavSession.inl"
namespace GammaNavigation {
// Native indices are local to level.ai. The connecting chain is sampled in
// world space, independently of either level's grid origin or cell size.
enum Region : unsigned { Zaton, Pass, Jupiter };
struct Node { Region region;unsigned local;Fvector pos; };
struct Graph {
    IReader* reader=nullptr;
    hdrNODES h{};
    unsigned stride=0;
    const NodeCompressed* nodes=nullptr;
    Fvector shift{};
    Region region;
    explicit Graph(Region id):region(id){}
    Graph(const Graph&)=delete;
    Graph& operator=(const Graph&)=delete;
    ~Graph(){if(reader)FS.r_close(reader);}
    bool open(const GammaAtlas::World& w){
        reader=FS.r_open("$game_levels$",region==Zaton?"zaton\\level.ai":"jupiter\\level.ai");
        if(!reader||reader->length()<sizeof h)return false;
        reader->r(&h,sizeof h);
        if(h.version!=XRAI_CURRENT_VERSION||!h.count||!(h.size>0&&h.size_y>0)||
            sizeof h+sizeof(NodeCompressed)*size_t(h.count)>reader->length())return false;
        nodes=static_cast<const NodeCompressed*>(reader->pointer());
        stride=iFloor((h.aabb.max.z-h.aabb.min.z)/h.size+EPS_L+1.5f);
        if(region==Jupiter)shift=w.offset;
        Msg("* Gamma nav: region %u vertices %u cell %.4f",unsigned(region),h.count,h.size);
        return stride!=0;
    }
    Fvector position(unsigned id)const{
        const auto& p=nodes[id].p;
        Fvector v{h.aabb.min.x+h.size*p.x(stride),h.aabb.min.y+h.size_y*(float(p.y())/65535.f),
                  h.aabb.min.z+h.size*p.z(stride)};
        return v.add(shift);
    }
    bool linked(unsigned from,unsigned to)const{
        for(u8 i=0;i<4;i++)if(nodes[from].link(i)==to)return true;
        return false;
    }
    unsigned nearest(const Fvector& goal,float distance)const{
        unsigned best=h.count;
        float d2=distance*distance;
        for(unsigned i=0;i<h.count;i++){
            float d=goal.distance_to_sqr(position(i));
            if(d<d2){d2=d;best=i;}
        }
        return best;
    }
};
// Only read the mapped level.ai arrays. FS, collision, logging and route
// publication stay on the caller. Reduce by ascending ID to break ties.
struct Terminal {
    static constexpr unsigned chunks=8;
    struct Slice {
        const Graph* graph;
        Fvector goal;
        unsigned begin,end,id;
        float best;
    } slices[chunks]{};
    unsigned id=0;
    static void scan(void* arg,const std::atomic<bool>& cancelled){
        auto& s=*static_cast<Slice*>(arg);
        for(unsigned i=s.begin;i<s.end;++i){
            if(!(i&1023)&&cancelled.load())return;
            const float d=s.goal.distance_to_sqr(s.graph->position(i));
            if(d<s.best){s.best=d;s.id=i;}
        }
    }
    static void reduce(void* arg,const std::atomic<bool>&){
        auto& t=*static_cast<Terminal*>(arg);
        float best=144.f;
        for(const auto& s:t.slices)if(s.best<best){best=s.best;t.id=s.id;}
    }
    bool submit(GammaTasks::Batch& batch,const Graph& graph,const Fvector& goal){
        id=graph.h.count;
        GammaTasks::Batch::Mask needs=0;
        for(unsigned i=0;i<chunks;++i){
            const auto bound=[&](unsigned n){return unsigned(size_t(n)*id/chunks);};
            slices[i]={&graph,goal,bound(i),bound(i+1),id,144.f};
            const auto token=batch.add(scan,&slices[i]);
            if(!token)return false;
            needs|=token;
        }
        return batch.add(reduce,this,needs,1)!=0;
    }
};
static unsigned navWorkers(){
    const char* key="-gamma_workers ";
    const char* arg=strstr(Core.Params,key);
    if(!arg)return 0;
    arg+=strlen(key);
    if(!strncmp(arg,"auto",4))return GammaTasks::Batch::automatic();
    const auto n=strtol(arg,nullptr,10);
    return n>0&&n<=GammaTasks::Batch::limit?unsigned(n):0;
}
static bool solid(u16 mat){return !GMLib.GetMaterialByIdx(mat)->Flags.test(SGameMtl::flPassable);}
static bool support(CDB::MODEL* base,Fvector& p){
    CDB::COLLIDER ray;ray.ray_options(CDB::OPT_CULL);
    Fvector eye=p;eye.y+=2;
    ray.ray_query(base,eye,Fvector{0,-1,0},5);
    float gap=3;
    bool found=false;
    for(auto* it=ray.r_begin();it!=ray.r_end();++it){
        float d=_abs(it->range-2);
        if(d>=gap||!solid(u16(it->material)))continue;
        p.y=eye.y-it->range;gap=d;found=true;
    }
    return found;
}
static bool clear(CDB::MODEL* base,const Fvector& a,const Fvector& b){
    Fvector delta;delta.sub(b,a);
    float length=delta.magnitude();
    if(length<.001f)return true;
    if(length>2.f||_abs(delta.y)>.48f)return false;
    delta.div(length);
    CDB::COLLIDER ray;ray.ray_options(0);
    for(float y:{.42f,1.f,1.65f})for(float side:{-.22f,0.f,.22f}){
        Fvector eye{a.x+delta.z*side,a.y+y,a.z-delta.x*side};
        ray.ray_query(base,eye,delta,length);
        for(auto* it=ray.r_begin();it!=ray.r_end();++it)if(solid(u16(it->material)))return false;
    }
    return true;
}
struct Route {
    std::vector<Node> nodes;
    std::vector<float> distance;
    unsigned gates[2]{};
    float length()const{return distance.empty()?0.f:distance.back();}
    Fvector point(float s)const{
        if(s<=0)return nodes.front().pos;
        if(s>=length())return nodes.back().pos;
        auto b=std::upper_bound(distance.begin(),distance.end(),s)-distance.begin();
        Fvector p;
        return p.lerp(nodes[b-1].pos,nodes[b].pos,(s-distance[b-1])/(distance[b]-distance[b-1]));
    }
};
// Search outwards from the destination within the untouched part of its map.
// A gate must be reachable both ways. No adjacency is inferred from close
// coordinates alone, even if there are multiple floors in the same cell.
struct SearchHeap {
    static void* get(size_t bytes){return xr_malloc(bytes);}
    static void drop(void* ptr){xr_free(ptr);}
};
struct Approach {
    const Graph& graph;
    unsigned root;
    const std::vector<Fvector>& road;
    GammaMemory::Owner owner;
    template<class T> using Storage=GammaMemory::Allocator<T,SearchHeap>;
    std::vector<unsigned,Storage<unsigned>> prev,queue;
    struct Candidate {unsigned id;int sample;float gap;};
    std::vector<Candidate,Storage<Candidate>> candidates;
    Approach(const Graph& g,unsigned start,const std::vector<Fvector>& points,GammaMemory::Ledger& budget):
        graph(g),root(start),road(points),owner(budget,unsigned(g.region)),
        prev(Storage<unsigned>(owner)),queue(Storage<unsigned>(owner)),candidates(Storage<Candidate>(owner)){}
    bool reserve(){return owner.ensure({sizeof(unsigned)*size_t(graph.h.count),0});}

    static void visit(void* data,const std::atomic<bool>& cancelled){
        static_cast<Approach*>(data)->search(cancelled);
    }
    void search(const std::atomic<bool>& cancelled){
        const auto& g=graph;
        const bool south=g.region==Jupiter;
        if(root==g.h.count)return;
        prev.assign(g.h.count,g.h.count);
        prev[root]=root;
        queue.push_back(root);
        for(size_t k=0;k<queue.size();++k){
            if(!(k&255)&&cancelled.load())return;
            unsigned id=queue[k];
            const auto p=g.position(id);
            int j=int(floorf((-p.z-348)*2+.5f));
            if(j<0||j>=int(road.size()))continue;
            if(_abs(p.x-road[j].x)>18)continue;
            if(south?p.z>-890:p.z<-442)continue;
            const float d=p.distance_to_sqr(road[j]);
            if(d<1.44f)candidates.push_back({id,j,d});
            for(u8 dir=0;dir<4;dir++){
                unsigned next=g.nodes[id].link(dir);
                if(next>=g.h.count||prev[next]!=g.h.count||!g.linked(next,id))continue;
                prev[next]=id;queue.push_back(next);
            }
        }
    }
    bool commit(CDB::MODEL* base,std::vector<Node>& local,int& attach)const;
};
// Collision queries require the main thread. Replay candidates in BFS order.
bool Approach::commit(CDB::MODEL* base,std::vector<Node>& local,int& attach)const{
    const auto& g=graph;
    bool south=g.region==Jupiter;
    if(root==g.h.count){Msg("! Gamma nav: no terminal near %.2f",(south?road.back():road.front()).z);return false;}
    int best=-1;
    unsigned gate=root;
    float gap=FLT_MAX;
    for(const auto& c:candidates){
        int j=c.sample;
        int score=south?int(road.size()-1)-j:j;
        if((score>best||(score==best&&c.gap<gap))&&clear(base,g.position(c.id),road[j])){
            attach=j;gate=c.id;best=score;gap=c.gap;
        }
    }
    Msg("* Gamma nav: region %u visited %u terminal %u gate %u sample %d",unsigned(g.region),unsigned(queue.size()),root,gate,attach);
    if(best<4)return false;
    for(unsigned id=gate;;id=prev[id]){
        local.push_back({g.region,id,g.position(id)});
        if(id==root)break;
    }
    if(!south)std::reverse(local.begin(),local.end());
    return true;
}
static bool build(CDB::MODEL* base,const GammaPass::Road& guide,Route& result){
    auto* world=GammaAtlas::current(base);
    Graph north(Zaton),south(Jupiter);
    if(!world||!north.open(*world)||!south.open(*world))return false;
    std::vector<Fvector> road;
    for(int i=0;i<=1424;i++){
        auto k=guide.sample(348+i*.5f);
        Fvector p{k.x,k.y,-k.s};
        if(!support(base,p)){Msg("! Gamma nav: missing floor at %.2f",k.s);return false;}
        road.push_back(p);
    }
    int a=-1,b=-1;
    Route path;
    std::vector<Node> exit;
    Terminal northEnd,southEnd;
    GammaTasks::Batch jobs;
    const auto workers=navWorkers();
    LARGE_INTEGER hz,start,end;
    QueryPerformanceFrequency(&hz);
    QueryPerformanceCounter(&start);
    auto& pool=GammaNavSession::world().pool;
    if(!pool.open(workers)||!northEnd.submit(jobs,north,road.front())||!southEnd.submit(jobs,south,road.back())||!pool.run(jobs))return false;
    QueryPerformanceCounter(&end);
    const bool verify=strstr(Core.Params,"-gamma_nav")&&strstr(Core.Params,"-gamma_smoke");
    if(verify&&(northEnd.id!=north.nearest(road.front(),12.f)||southEnd.id!=south.nearest(road.back(),12.f))){
        Msg("! Gamma nav: worker result disagrees with reference");
        return false;
    }
    Msg("* Gamma nav: workers %u terminals %u %u search_us %lld verified %u",workers,northEnd.id,southEnd.id,
        (end.QuadPart-start.QuadPart)*1000000LL/hz.QuadPart,unsigned(verify));
    const bool low=verify&&strstr(Core.Params,"-gamma_low_scratch");
    const auto limit=low?8ull*1024*1024:(std::numeric_limits<GammaMemory::Bytes>::max)();
    GammaMemory::Ledger ledger({limit,0});
    unsigned left=0,right=0;
    long long elapsed=0;
    auto run=[&](Approach& x,Approach* y){
        GammaTasks::Batch walks;
        if(!walks.add(Approach::visit,&x)||(y&&!walks.add(Approach::visit,y)))return false;
        QueryPerformanceCounter(&start);
        const bool success=pool.run(walks);
        QueryPerformanceCounter(&end);
        elapsed+=end.QuadPart-start.QuadPart;
        return success;
    };
    bool paired=false;
    {
        Approach arrival(north,northEnd.id,road,ledger),departure(south,southEnd.id,road,ledger);
        if(!arrival.reserve())return false;
        paired=departure.reserve();
        if(!run(arrival,paired?&departure:nullptr)||!arrival.commit(base,path.nodes,a))return false;
        left=unsigned(arrival.candidates.size());
        if(paired){
            if(!departure.commit(base,exit,b))return false;
            right=unsigned(departure.candidates.size());
        }
    }
    if(!paired){
        Approach departure(south,southEnd.id,road,ledger);
        if(!departure.reserve()||!run(departure,nullptr)||!departure.commit(base,exit,b))return false;
        right=unsigned(departure.candidates.size());
    }
    const auto stats=ledger.snapshot();
    const auto& mem=stats.total;
    Msg("* Gamma nav: scratch paired %u peak %llu allocations %llu frees %llu denied %llu live %llu held %llu",
        unsigned(paired),mem.peak.ram,mem.allocations,mem.frees,stats.denied,mem.live.ram,mem.held.ram);
    if(!mem.empty()||mem.frees!=mem.allocations||a>=b)return false;
    Msg("* Gamma nav: approach_us %lld candidates %u %u",elapsed*1000000LL/hz.QuadPart,left,right);
    path.gates[0]=unsigned(path.nodes.size());
    for(int i=a;i<=b;i++)path.nodes.push_back({Pass,unsigned(i),road[i]});
    path.gates[1]=unsigned(path.nodes.size());
    path.nodes.insert(path.nodes.end(),exit.begin(),exit.end());
    path.distance.push_back(0);
    for(size_t i=1;i<path.nodes.size();i++){
        const auto& first=path.nodes[i-1].pos;
        const auto& second=path.nodes[i].pos;
        if(!clear(base,first,second)){
            Msg("! Gamma nav: blocked at %u %.2f %.2f %.2f to %.2f %.2f %.2f",unsigned(i),
                first.x,first.y,first.z,second.x,second.y,second.z);
            return false;
        }
        path.distance.push_back(path.distance.back()+first.distance_to(second));
    }
    Msg("* Gamma nav: path %u gates %u %u length %.3f",unsigned(path.nodes.size()),path.gates[0],path.gates[1],path.length());
    result=std::move(path);
    return true;
}
}
