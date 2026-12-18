#include "GammaPass.h"
namespace GammaPass {
static CDB::MODEL* native[2]{};
static unsigned roadSector[2]{};
static Road guide{};
static Edges edges;
static std::vector<Fvector> lip[2];
static void prepare(CDB::MODEL* owner){
    if(!strstr(Core.Params,"-gamma_yanov")||!strstr(Core.Params,"-gamma_atlas")||
       !strstr(FS.get_path("$level$")->m_Add,"zaton"))return;
    std::ifstream in("yanov.route");
    std::string tag;
    Road plan{};
    in>>tag;
    Knot k;
    while(plan.count<128&&in>>k.s>>k.x>>k.y){
        if(!(k.s>=348&&k.s<=1060&&k.x>-130&&k.x<-20&&k.y>0&&k.y<80&&
            (!plan.count||k.s>plan.knots[plan.count-1].s)))break;
        plan.knots[plan.count++]=k;
    }
    R_ASSERT2(tag=="GRY1"&&plan.count>4&&plan.knots[0].s==348&&plan.knots[plan.count-1].s==1060&&in.eof(),
        "Invalid yanov.route");
    for(int i=445;i<888;i++){
        auto a=plan.sample(float(i)),b=plan.sample(float(i-1));
        R_ASSERT2(a.x>-124&&a.x<-72&&_abs(a.y-b.y)<.4f,"Invalid road gradient or margin");
    }
    guide=plan;native[0]=owner;
    edges=Edges{};lip[0].clear();lip[1].clear();
}
const Road* road(const CDB::MODEL* owner){
    return owner&&owner==native[0]&&GammaSpatial::part(owner,1)?&guide:nullptr;
}
static void release(CDB::MODEL* owner){
    if(owner==native[0]){native[0]=nullptr;native[1]=nullptr;}
}
static void cut(CDB::MODEL* model,Fvector*& verts,int& nv,CDB::TRI*& tris,int& nt){
    if(model!=native[0]&&model!=native[1])return;
    int j=model==native[1];
    std::vector<int> removed;
    std::vector<CDB::TRI> extra;
    std::vector<Fvector> points;
    double area=0;
    std::vector<double> bySector;
    for(int i=0;i<nt;i++){
        const auto& t=tris[i];
        const bool wall=t.material==45||t.material==0;
        if(!wall&&(j?t.material!=13:(t.material!=7&&t.material!=57)))continue;
        const auto &a=verts[t.verts[0]],&b=verts[t.verts[1]],&c=verts[t.verts[2]];
        if(!wall)for(auto id:t.verts){
            auto v=verts[id];
            if(j?v.z>-635.65f:v.z<-599.95f)lip[j].push_back(v);
        }
        GammaCut::Slice slice;
        const float opening[]={-122.f,-77.f,-806.f,-480.f};
        if(!slice.split(a,b,c,wall?opening:rect,wall))continue;
        if(!wall){
            const double surface=slice.inside.area();
            area+=surface;
            if(t.sector>=bySector.size())bySector.resize(t.sector+1);
            bySector[t.sector]+=surface;
        }
        removed.push_back(i);
        if(!wall)edges.collect(slice.inside);
        for(auto& poly:slice.outside)poly.triangles([&](Fvector u,Fvector v,Fvector w){
            auto f=t;
            for(unsigned n=0;n<3;n++)f.verts[n]=nv+unsigned(points.size())+n;
            points.insert(points.end(),{u,v,w});extra.push_back(f);
        });
    }
    Msg("* Gamma pass: cut %d faces %u area %.3f lip %u",j,unsigned(removed.size()),area,unsigned(lip[j].size()));
    R_ASSERT2(!removed.empty()&&lip[j].size()>=2,"Unsupported map edge");
    int total=nt-int(removed.size())+int(extra.size());
    auto* newT=CALLOC(CDB::TRI,total);
    auto* newV=CALLOC(Fvector,nv+int(points.size()));
    int src=0,dst=0;
    removed.push_back(nt);
    for(int end:removed){
        memcpy(newT+dst,tris+src,(end-src)*sizeof(*tris));
        dst+=end-src;src=end+1;
    }
    memcpy(newT+dst,extra.data(),extra.size()*sizeof(*tris));
    memcpy(newV,verts,nv*sizeof(*verts));
    memcpy(newV+nv,points.data(),points.size()*sizeof(*verts));
    R_ASSERT2(!bySector.empty(),"No terrain at the road cut");
    roadSector[j]=unsigned(std::max_element(bySector.begin(),bySector.end())-bySector.begin());
    Msg("* Gamma road sector: %d uses %u",j,roadSector[j]);
    CFREE(verts);CFREE(tris);
    verts=newV;tris=newT;nv+=int(points.size());nt=total;
}
static float blend(float f){f=std::clamp(f,0.f,1.f);return f*f*(3-2*f);}
static float edgeY(int side,float coordinate){
    auto& list=edges.side[side];
    auto it=std::lower_bound(list.begin(),list.end(),coordinate,[side](auto p,float c){return GammaCut::along(p,side)<c;});
    if(it==list.begin())return it->y;
    if(it==list.end())return list.back().y;
    auto a=*(it-1),b=*it;
    return a.y+(b.y-a.y)*(coordinate-GammaCut::along(a,side))/(GammaCut::along(b,side)-GammaCut::along(a,side));
}
static void build(GammaSpatial::Part& pass,int base){
    for(int s=0;s<4;s++){
        auto& values=edges.side[s];
        R_ASSERT2(!values.empty(),"Incomplete pass boundary");
        std::sort(values.begin(),values.end(),[s](auto a,auto b){return GammaCut::along(a,s)<GammaCut::along(b,s);});
    }
    std::vector<Fvector> v;
    std::vector<CDB::TRI> faces;
    auto face=[&](unsigned a,unsigned b,unsigned c,unsigned tag){
        CDB::TRI t{};
        t.verts[0]=a;t.verts[1]=b;t.verts[2]=c;t.dummy=0;
        t.material=tag==8?4:7;
        t.sector=roadSector[v[a].z<=-618];
        pass.surfaces.push_back(tag);faces.push_back(t);
    };
    if(strstr(Core.Params,"-gamma_unified"))
        for(auto& pool:GammaBiome::roadPools)pass.water.push_back(guide.sample(-pool.z).y+.18f);
    for(int j=0;j<depth;j++){
        float s=447.f+j,z=-s;
        auto k=guide.sample(s);
        for(int i=0;i<width;i++){
            float x=-129.f+i,offset=x-k.x,d=_abs(offset);
            int side=offset<0?0:1;
            float t=blend((d-3.f)/(_abs(rect[side]-k.x)-3));
            float bank=blend((d-3.f)/7.f);
            float hills=(1.4f+1.6f*sinf(x*.22f+z*.075f)+.85f*cosf(z*.27f-x*.06f)+
                .32f*sinf(x*.59f-z*.51f)+.12f*sinf(x*1.1f+z*1.3f));
            float y=k.y-.038f*std::min(d,4.f)+bank*hills;
            y+=(edgeY(side,z)-y)*t;
            float end=std::min(s-444,888-s);
            if(end<22)y+=(edgeY(s<600?3:2,x)-y)*blend(1-end/22);
            if(d>4.5f)for(unsigned b=0;b<pass.water.size();++b){
                const float w=GammaBiome::roadPools[b].weight(x,z)*std::clamp((d-4.5f)/3.f,0.f,1.f);
                y+=(pass.water[b]-.81f+.13f*hills-y)*w;
            }
            v.push_back(Fvector{x,y,z});
        }
    }
    for(unsigned j=0;j<depth-1;j++)for(unsigned i=0;i<width-1;i++){
        unsigned a=j*width+i;
        float d=_abs(v[a].x+.5f-guide.sample(447.5f+j).x);
        unsigned tag=d<3.3f?8:6;
        face(a,a+1,a+width,tag);face(a+width,a+1,a+width+1,tag);
    }
    std::vector<Fvector> seam;
    R_ASSERT2(edges.stitch(v.data(),seam),"Broken pass perimeter");
    for(size_t i=0;i<seam.size();i+=3){
        unsigned a=unsigned(v.size());
        v.insert(v.end(),seam.begin()+i,seam.begin()+i+3);
        face(a,a+1,a+2,9);
    }
    // Beyond the road join the entire common width of the two maps using
    // each map's own boundary vertices. No vertical curtains across the pass.
    for(auto& row:lip){
        std::sort(row.begin(),row.end(),[](auto a,auto b){return a.x<b.x;});
        row.erase(std::unique(row.begin(),row.end(),[](auto a,auto b){return a.x==b.x;}),row.end());
    }
    for(int side=0;side<2;side++){
        unsigned start=unsigned(v.size());
        std::vector<Fvector> rows[2];
        for(int j=0;j<2;j++){
            auto corner=*std::min_element(edges.side[side].begin(),edges.side[side].end(),[j](auto a,auto b){
                float z=j?-635.56f:-600.f;return _abs(a.z-z)<_abs(b.z-z);
            });
            rows[j].push_back(corner);
            for(auto p:lip[j])if(side?p.x>rect[side]:p.x<rect[side])rows[j].push_back(p);
            if(!side)std::reverse(rows[j].begin(),rows[j].end());
            v.insert(v.end(),rows[j].begin(),rows[j].end());
        }
        unsigned a=start,b=start+unsigned(rows[0].size()),last=b-1;
        while(a<last||b+1<v.size()){
            if(b+1==v.size()||(a<last&&v[a+1].x<v[b+1].x)){face(a,a+1,b,10);++a;}
            else {face(a,b+1,b,10);++b;}
        }
    }
    pass.base=base;pass.bounds.invalidate();
    for(auto& pt:v)pass.bounds.modify(pt);
    pass.model.build(v.data(),int(v.size()),faces.data(),int(faces.size()),nullptr,nullptr,false);
    Msg("* Gamma pass: %u triangles, %u perimeter",unsigned(faces.size()),unsigned(seam.size()/3));
    edges=Edges{};lip[0].clear();lip[1].clear();
}
}
