// A service stair replaces the two disconnected lift cabs in the mod only.
namespace GammaShaft {
using Layout=GammaAtlas::Shaft;
static const Layout* cutting=nullptr;
static void read(Layout& q){
    if(!strstr(Core.Params,"-gamma_stairs"))return;
    std::ifstream in("gamma-stairs.grs");
    std::string magic;unsigned version=0;
    in>>magic>>version>>q.x>>q.z>>q.top>>q.bottom>>q.flights>>q.upper>>q.lower;
    R_ASSERT2(in&&magic=="GRS"&&version==1&&q.flights>=2&&q.flights<=128&&q.flights%2==0&&
        _abs(q.x)<8192&&_abs(q.z)<8192&&_abs(q.top)<8192&&_abs(q.bottom)<8192&&
        q.top-q.bottom>=1.8f*q.flights&&q.top-q.bottom<=2.2f*q.flights,"Bad SDK stair layout");
}
static const GammaAtlas::World* gate=nullptr;
static void subtract(Fvector*& v,int& nv,CDB::TRI*& t,int& nt,const float* q,const char* label){
    std::vector<Fvector> points;
    std::vector<CDB::TRI> extra;
    int count=0;
    for(int i=0;i<nt;++i){
        auto tri=t[i];
        const auto &a=v[tri.verts[0]],&b=v[tri.verts[1]],&c=v[tri.verts[2]];
        if((a.x<=q[0]&&b.x<=q[0]&&c.x<=q[0])||(a.x>=q[1]&&b.x>=q[1]&&c.x>=q[1])){
            t[count++]=tri;continue;
        }
        GammaCut::Slice clip;
        if(!clip.split(a,b,c,q,true,true)){t[count++]=tri;continue;}
        for(auto& piece:clip.outside)piece.triangles([&](Fvector a,Fvector b,Fvector c){
            auto face=tri;unsigned k=0;
            for(auto p:{a,b,c}){face.verts[k++]=nv+unsigned(points.size());points.push_back(p);}
            extra.push_back(face);
        });
    }
    Msg("* Gamma %s: clipped %d faces, retained %u fragments",label,nt-count,unsigned(extra.size()));
    nt=count;
    if(points.empty())return;
    auto* vertices=CALLOC(Fvector,nv+int(points.size()));
    auto* triangles=CALLOC(CDB::TRI,nt+int(extra.size()));
    memcpy(vertices,v,sizeof(Fvector)*nv);memcpy(vertices+nv,points.data(),sizeof(Fvector)*points.size());
    memcpy(triangles,t,sizeof(CDB::TRI)*nt);memcpy(triangles+nt,extra.data(),sizeof(CDB::TRI)*extra.size());
    CFREE(v);CFREE(t);v=vertices;t=triangles;nv+=int(points.size());nt+=int(extra.size());
}
static void open(Fvector*& v,int& nv,CDB::TRI*& t,int& nt){
    float q[6];
    if(gate){gate->gatePlanes(q);subtract(v,nv,t,nt,q,"gate");}
    if(cutting){cutting->planes(q);subtract(v,nv,t,nt,q,"stair");}
}
static void build(GammaSpatial::Part& dst,int base,const Layout& q){
    std::vector<Fvector> v;
    std::vector<CDB::TRI> faces;
    dst.bounds.invalidate();dst.base=base;
    const float l=q.x-q.half,r=q.x+q.half,z=q.z,end=z+q.depth,h=q.top+2.9f;
    const float nearZ=z+q.landing,farZ=end-q.landing;
    auto quad=[&](Fvector a,Fvector b,Fvector c,Fvector d,unsigned surface){
        const unsigned i=unsigned(v.size());
        for(auto p:{a,b,c,d}){v.push_back(p);dst.bounds.modify(p);}
        CDB::TRI f{};f.material=11;f.sector=(a.y+b.y+c.y+d.y)*.25f>q.seam()?q.upper:q.lower;
        f.verts[0]=i;f.verts[1]=i+1;f.verts[2]=i+2;faces.push_back(f);
        f.verts[1]=i+2;f.verts[2]=i+3;faces.push_back(f);
        dst.surfaces.push_back(surface);dst.surfaces.push_back(surface);
    };
    auto slab=[&](float a,float b,float u,float w,float y,float t,unsigned mat){
        quad({a,y,u},{a,t,w},{b,t,w},{b,y,u},mat);
    };
    auto wall=[&](float a,float u,float b,float w,float y,float t){
        quad({a,y,u},{b,y,w},{b,t,w},{a,t,u},11);
    };
    auto height=[&](unsigned i){return i==q.flights?q.bottom:q.top-(q.top-q.bottom)*float(i)/q.flights;};
    for(unsigned i=0;i<=q.flights;++i){
        const float y=height(i);
        const bool back=i%2!=0;
        slab(l,r,back?farZ:z,back?end:nearZ,y,y,10);
        if(i==q.flights)break;
        const float t=height(i+1);
        if(back)slab(q.x,r,nearZ,farZ,t,y,12);
        else slab(l,q.x,nearZ,farZ,y,t,12);
        wall(l,end,l,z,t,y);wall(r,z,r,end,t,y);
        wall(r,end,l,end,t,y);
        wall(q.x,nearZ,q.x,farZ,t,y);wall(q.x,farZ,q.x,nearZ,t,y);
    }
    slab(r,l,z,end,h,h,11);
    wall(l,end,l,z,q.top,h);wall(r,z,r,end,q.top,h);wall(r,end,l,end,q.top,h);
    wall(q.x,nearZ,q.x,farZ,q.top,h);wall(q.x,farZ,q.x,nearZ,q.top,h);
    wall(l,z,q.x-1.28f,z,q.bottom,h);wall(q.x+1.28f,z,r,z,q.bottom,h);
    wall(q.x-1.28f,z,q.x+1.28f,z,q.bottom+2.45f,q.top);
    wall(q.x-1.28f,z,q.x+1.28f,z,q.top+2.45f,h);
    // Guard the unused side of the first and last landing.
    wall(r,nearZ,q.x,nearZ,q.top,h);
    wall(q.x,nearZ,l,nearZ,q.bottom,q.bottom+2.7f);
    dst.model.build(v.data(),int(v.size()),faces.data(),int(faces.size()),nullptr,nullptr,false);
    Msg("* Gamma stair: %u runs %u faces %.3f m",q.flights,unsigned(faces.size()),q.top-q.bottom);
}
}
