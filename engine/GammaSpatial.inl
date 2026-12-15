#include "GammaSpatial.h"
#include "frustum.h"
#include <atomic>
#include <fstream>
#include <memory>

namespace GammaSpatial {
static CDB::MODEL* pending=nullptr;
static CDB::MODEL* root=nullptr;
static Part* parts=nullptr;
static std::atomic<unsigned> drawCount{0};
unsigned draws(int add){return drawCount.fetch_add(add,std::memory_order_relaxed);}
const Part* part(const CDB::MODEL* owner,int i){
    return owner && owner==root && i>=0 && i<3 ? parts+i : nullptr;
}
void prepare(CDB::MODEL* owner){
    if(strstr(Core.Params,"-gamma_seam") && strstr(FS.get_path("$level$")->m_Add,"zaton"))
        pending=owner;
}
void release(CDB::MODEL* owner){
    if(owner==pending)pending=nullptr;
    if(owner!=root)return;
    root=nullptr;
    delete[] parts;
    parts=nullptr;
}
static bool readPart(Part& p,int index,unsigned material,unsigned sector){
    struct Face { unsigned a,b,c,m; };
    char file[40];
    sprintf_s(file,strstr(Core.Params,"-gamma_custom")?"gamma-custom-%d.grp":"gamma-seam-%d.grp",index);
    std::ifstream in(file,std::ios::binary);
    unsigned h[4]{};
    if(!in.read((char*)h,sizeof h)||memcmp(h,"GRP2",4)||h[1]!=unsigned(index)||
       h[2]<4||h[2]>32768||h[3]<2||h[3]>65536)return false;
    std::vector<Fvector> v(h[2]);
    std::vector<CDB::TRI> t(h[3]);
    if(!in.read((char*)v.data(),v.size()*sizeof(Fvector)))return false;
    p.bounds.invalidate();
    for(const auto& pt:v){
        if(!(pt.x>235 && pt.x<275 && pt.y>15 && pt.y<30 && pt.z>520 && pt.z<565))return false;
        p.bounds.modify(pt);
    }
    for(auto& tri:t){
        Face f;
        if(!in.read((char*)&f,sizeof f)||f.a>=v.size()||f.b>=v.size()||f.c>=v.size()||f.m>=6)return false;
        Fvector ab,ac,n;
        ab.sub(v[f.b],v[f.a]);ac.sub(v[f.c],v[f.a]);n.crossproduct(ab,ac);
        if(n.square_magnitude()<1e-10f)return false;
        tri.verts[0]=f.a;tri.verts[1]=f.b;tri.verts[2]=f.c;
        tri.dummy=0;tri.material=material;tri.sector=sector;
        p.surfaces.push_back(f.m);
    }
    if(in.peek()!=EOF)return false;
    p.model.build(v.data(),int(v.size()),t.data(),int(t.size()),nullptr,nullptr,false);
    return true;
}
void attach(CDB::MODEL* owner,Fvector*& verts,int& nv,CDB::TRI*& tris,int& nt){
    if(owner!=pending)return;
    pending=nullptr;
    if(root)return;
    CDB::COLLIDER ground;
    ground.ray_options(CDB::OPT_ONLYNEAREST|CDB::OPT_CULL);
    ground.ray_query(owner,Fvector{255.703f,27.f,549.f},Fvector{0,-1,0},20);
    if(!ground.r_count()){Msg("! Gamma seam: no terrain");return;}
    const auto& hit=tris[ground.r_begin()->id];
    std::unique_ptr<Part[]> ready(new Part[3]);
    int vCount=nv,tCount=nt;
    for(int i=0;i<3;++i){
        Part& p=ready[i];
        if(!readPart(p,i,unsigned(hit.material),unsigned(hit.sector))){
            Msg("! Gamma seam: rejected package %d",i);return;
        }
        p.base=tCount;
        vCount+=p.model.get_verts_count();
        tCount+=p.model.get_tris_count();
    }
    // Legacy xrPhysics keeps integer face IDs and indexes raw arrays. Provide a
    // read-only compatibility tail AFTER building the base tree. Each new BVH
    // uses its own vertices and local face indices. Never serialize this tail.
    auto* v=CALLOC(Fvector,vCount);
    auto* t=CALLOC(CDB::TRI,tCount);
    memcpy(v,verts,sizeof(Fvector)*nv);
    memcpy(t,tris,sizeof(CDB::TRI)*nt);
    for(int i=0;i<3;++i){
        const auto& m=ready[i].model;
        memcpy(v+nv,m.get_verts(),sizeof(Fvector)*m.get_verts_count());
        for(int j=0;j<m.get_tris_count();++j){
            auto& face=t[nt++];face=m.get_tris()[j];
            for(auto& vi:face.verts)vi+=nv;
        }
        nv+=m.get_verts_count();
    }
    CFREE(verts);CFREE(tris);verts=v;tris=t;
    parts=ready.release();drawCount.store(0);root=owner;
    Msg("* Gamma seam: 3 resident models, %d faces, terrain sector %d",nt-parts[0].base,int(t[nt-1].sector));
}

static void append(CDB::COLLIDER& out,CDB::COLLIDER& q,int base,bool nearest){
    for(auto* r=q.r_begin();r!=q.r_end();++r){
        if(nearest && out.r_count()){
            if(out.r_begin()->range<=r->range)continue;
            out.r_clear();
        }
        auto& added=out.r_add();added=*r;added.id+=base;
    }
}
void ray(CDB::COLLIDER& out,const CDB::MODEL* m,unsigned mode,const Fvector& o,const Fvector& d,float length){
    if(root!=m)return;
    Fvector end;end.mad(o,d,length);
    Fbox area;area.set(o,o);area.modify(end);area.grow(.001f);
    const bool nearest=(mode&CDB::OPT_ONLYNEAREST)!=0;
    for(int i=0;i<3;i++){
        const auto& p=parts[i];
        if(!nearest && (mode&CDB::OPT_ONLYFIRST) && out.r_count())break;
        if(!area.intersect(p.bounds))continue;
        CDB::COLLIDER q;
        q.ray_options(nearest?mode&~CDB::OPT_ONLYFIRST:mode);
        q.ray_query(&p.model,o,d,length);append(out,q,p.base,nearest);
    }
}
void box(CDB::COLLIDER& out,const CDB::MODEL* m,unsigned mode,const Fvector& centre,const Fvector& radius){
    if(root!=m)return;
    Fbox area;area.setb(centre,radius);
    for(int i=0;i<3;i++){
        const auto& p=parts[i];
        if((mode&CDB::OPT_ONLYFIRST)&&out.r_count())break;
        if(!area.intersect(p.bounds))continue;
        CDB::COLLIDER q;q.box_options(mode);
        q.box_query(&p.model,centre,radius);append(out,q,p.base,false);
    }
}
void frustum(CDB::COLLIDER& out,const CDB::MODEL* m,unsigned mode,const CFrustum& f){
    if(root!=m)return;
    for(int i=0;i<3;i++){
        const auto& p=parts[i];
        if((mode&CDB::OPT_ONLYFIRST)&&out.r_count())break;
        u32 mask=f.getMask();
        if(!f.testAABB(&p.bounds.min.x,mask))continue;
        CDB::COLLIDER q;q.frustum_options(mode);
        q.frustum_query(&p.model,f);append(out,q,p.base,false);
    }
}
}
