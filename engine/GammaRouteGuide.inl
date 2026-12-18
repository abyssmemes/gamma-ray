// Use the same native grid for the player's compass and the movement probe,
// keeping CPU search independent of CDB, the level object and the renderer.
namespace GammaNavigation {
struct TransitPath {
    std::unique_ptr<Graph> grid;
    Fvector start{},finish{};
    std::vector<Fvector> path;
    unsigned visited=0;
    static void run(void* context,const std::atomic<bool>& stop){
        auto& t=*static_cast<TransitPath*>(context);
        const auto& g=*t.grid;
        const unsigned count=g.h.count;
        const auto root=g.nearest(t.start,3),goal=g.nearest(t.finish,3);
        if(root==count||goal==count||root==goal)return;
        struct Open {
            unsigned id;float total,cost;
            bool operator<(const Open& other)const{
                if(total!=other.total)return total>other.total;
                if(cost!=other.cost)return cost<other.cost;
                return id>other.id;
            }
        };
        std::vector<Open> heap;
        std::vector<float> cost(count,FLT_MAX);
        std::vector<unsigned> parent(count,count);
        const auto end=g.position(goal);
        heap.push_back({root,0,0});cost[root]=0;
        while(!heap.empty()){
            if(stop.load())return;
            std::pop_heap(heap.begin(),heap.end());
            auto top=heap.back();heap.pop_back();
            auto id=top.id;
            if(top.cost!=cost[id])continue;
            ++t.visited;
            if(id==goal)break;
            const auto p=g.position(id);
            for(u8 k=0;k<4;++k){
                auto next=g.nodes[id].link(k);
                if(next>=count||cost[next]<=top.cost||!g.linked(next,id))continue;
                const auto q=g.position(next);
                if(_abs(q.y-p.y)>.46f)continue;
                unsigned walls=0;
                for(u8 j=0;j<4;++j){
                    unsigned nearId=g.nodes[next].link(j);
                    if(nearId>=count||!g.linked(nearId,next))++walls;
                }
                // Prefer open cells over clipping corners around sheds and fences.
                float step=p.distance_to(q)+walls*3.f+_abs(q.y-p.y)*1.4f;
                float d=top.cost+step;
                if(d>=cost[next])continue;
                parent[next]=id;cost[next]=d;
                float h=_abs(q.x-end.x)+_abs(q.z-end.z);
                heap.push_back({next,d+h,d});std::push_heap(heap.begin(),heap.end());
            }
        }
        if(parent[goal]==count)return;
        for(unsigned cur=goal;;cur=parent[cur]){
            t.path.push_back(g.position(cur));
            if(cur==root)break;
        }
        std::reverse(t.path.begin(),t.path.end());
        if(t.path.back().distance_to(t.finish)>.15f)t.path.push_back(t.finish);
    }
};
struct Plan {
    TransitPath search;
    GammaTasks::Batch batch;
    GammaTasks::Pool pool;
    int status=0;
    ~Plan(){pool.close();}
    bool begin(CDB::MODEL* base){
        const auto* atlas=GammaAtlas::current(base);
        const auto* road=GammaPass::road(base);
        const auto* strip=GammaSpatial::part(base,5);
        if(!atlas||!road||!strip)return false;
        auto start=road->sample(1060);
        search.start.set(start.x,start.y,-1060);
        if(!GammaNavigation::support(base,search.start))return false;
        search.finish=strip->model.get_verts()[GammaBiome::mid];
        search.grid=std::make_unique<GammaNavigation::Graph>(GammaNavigation::Jupiter);
        if(!search.grid->open(*atlas)||!pool.open(1)||!batch.add(GammaNavigation::TransitPath::run,&search)||!pool.submit(batch))return false;
        return true;
    }
    int poll(){
        if(status)return status;
        if(!pool.completed())return 0;
        const bool ok=pool.wait();
        pool.close();search.grid.reset();
        Msg("* Gamma transit: visited %u path %u",search.visited,unsigned(search.path.size()));
        status=ok&&search.path.size()>1?1:-1;
        return status;
    }
};
struct Guide {
    std::unique_ptr<Plan> plan;
    std::vector<float> remaining;
    bool attempted=false;
    void reset(){
        plan.reset();remaining.clear();attempted=false;
    }
    // No movement commands. Draw the next reachable bend, including a
    // return to the trail if the player explored away from the path.
    bool target(CDB::MODEL* base,Fvector p,Fvector& goal,const char*& label,const char*& destination,float& metres){
        auto* atlas=GammaAtlas::current(base);
        if(!atlas||atlas->count<GammaAtlas::capacity)return false;
        const auto id=atlas->region(p);
        if(id>=GammaAtlas::Underpass){
            label=id==GammaAtlas::Lab?"LAB X8":"UNDERPASS";
            metres=0;
            return true;
        }
        const auto* strip=GammaSpatial::part(base,5);
        if(!strip)return false;
        const auto* v=strip->model.get_verts();
        const unsigned rows=unsigned(strip->model.get_verts_count())/GammaBiome::columns;
        if(rows<2)return false;
        const auto start=v[GammaBiome::mid],end=v[(rows-1)*GammaBiome::columns+GammaBiome::mid];
        if(p.z<=start.z+2.f){
            const auto u=std::clamp((start.z-p.z)/(start.z-end.z),0.f,1.f);
            const unsigned row=unsigned(u*(rows-1));
            const auto center=v[row*GammaBiome::columns+GammaBiome::mid];
            goal=v[std::min(rows-1,row+6)*GammaBiome::columns+GammaBiome::mid];
            label=id==GammaAtlas::Pripyat?"PRIPYAT":"JUPITER";
            destination="PRIPYAT";
            metres=p.distance_to(center)+start.distance_to(end)*(1-u);
            if(p.z<=end.z)metres=0;
            return true;
        }
        if(!attempted&&p.z<-825.f){
            attempted=true;
            plan=std::make_unique<Plan>();
            if(!plan->begin(base))plan.reset();
        }
        if(!plan||plan->poll()!=1||p.z>-1057.f)return false;
        const auto& path=plan->search.path;
        if(remaining.empty()){
            remaining.resize(path.size());
            for(size_t j=path.size()-1;j>0;--j)
                remaining[j-1]=remaining[j]+path[j].distance_to(path[j-1]);
        }
        float best=FLT_MAX;size_t here=0;
        for(size_t j=0;j<path.size();++j){
            const float d=p.distance_to_sqr(path[j]);
            if(d<best){best=d;here=j;}
        }
        size_t next=here;
        if(best<9.f)while(next+1<path.size()&&remaining[here]-remaining[next]<3.2f)++next;
        goal=path[next];metres=sqrtf(best)+remaining[here]+start.distance_to(end);
        label="JUPITER";destination="PRIPYAT";
        return true;
    }
};
static Guide& guide(){static Guide g;return g;}
}
