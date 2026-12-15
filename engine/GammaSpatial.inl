#include "GammaSpatial.h"
#include "frustum.h"
#include <atomic>
#include <fstream>
#include <memory>

namespace GammaSpatial {
static CDB::MODEL* pending=nullptr;
static CDB::MODEL* root=nullptr;
static Part* parts=nullptr;
static Room gallery{};
static std::atomic<unsigned> view{0};
void recordView(unsigned v){view.store(v,std::memory_order_relaxed);}
unsigned lastView(){return view.load(std::memory_order_relaxed);}
const Room* room(const CDB::MODEL* owner){
    return owner && owner==root && gallery.outside>=0 ? &gallery : nullptr;
}
static std::atomic<unsigned> drawCount{0};
unsigned draws(int add){return drawCount.fetch_add(add,std::memory_order_relaxed);}
const Part* part(const CDB::MODEL* owner,int i){
    return owner && owner==root && i>=0 && i<3 ? parts+i : nullptr;
}
FaceRef resolve(CDB::MODEL* owner,int face){
    if(!owner||face<0||face>=owner->get_tris_count())return {nullptr,-1,-1};
    if(owner==root){
        for(int i=2;i>=0;--i){
            auto& p=parts[i];
            if(face>=p.base)return {&p.model,i,face-p.base};
        }
    }
    return {owner,-1,face};
}
void prepare(CDB::MODEL* owner){
    if(strstr(Core.Params,"-gamma_seam") && strstr(FS.get_path("$level$")->m_Add,"zaton"))
        pending=owner;
}
void release(CDB::MODEL* owner){
    if(owner==pending)pending=nullptr;
    if(owner!=root)return;
    root=nullptr;
    gallery=Room{};recordView(0);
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
static void readRoom(int sector){
    std::ifstream in("gamma-gallery.grv");
    std::string tag;
    Room r{};
    if(!(in>>tag>>r.x>>r.z>>r.dx>>r.dz>>r.width>>r.start>>r.end>>r.floorY>>r.ceiling
            >>r.windowStart>>r.windowEnd>>r.sill>>r.lintel) || tag!="GRV1" || in>>tag ||
        !(r.x>235 && r.x<275 && r.z>520 && r.z<565 && fabsf(r.dx*r.dx+r.dz*r.dz-1)<.00001f &&
          r.width>1 && r.width<10 && r.start>-10 && r.end<20 &&
          r.start<r.windowStart && r.windowStart+.1f<r.windowEnd && r.windowEnd<r.end &&
          r.floorY>15 && r.floorY<r.sill && r.sill+.1f<r.lintel && r.lintel<r.ceiling && r.ceiling<30)){
        Msg("! Gamma room: invalid volume");return;
    }
    // Check each aperture against the actual meshes, including Blender edits.
    CDB::COLLIDER raycast;
    raycast.ray_options(CDB::OPT_ONLYNEAREST);
    for(int i=0;i<4;++i){
        Fvector v[4];r.opening(i,v);
        Fvector target;target.add(v[0],v[2]).mul(.5f);
        Fvector origin=r.centre();origin.y=target.y;
        Fvector dir;dir.sub(target,origin);
        const float distance=dir.magnitude();dir.div(distance);
        raycast.ray_query(root,origin,dir,distance+1.f);
        if(raycast.r_count())continue;
        if(i>=2){
            origin.y=(r.floorY+r.sill)*.5f;
            raycast.ray_query(root,origin,dir,distance+1.f);
            if(!raycast.r_count()||fabsf(raycast.r_begin()->range-distance)>.01f)continue;
        }
        r.probes|=1u<<i;
    }
    if(r.probes!=15){Msg("! Gamma room: aperture mismatch mask=%u",r.probes);return;}
    r.outside=sector;gallery=r;
}
void bindRoom(CDB::MODEL* owner,int sector,int firstPortal){
    if(!room(owner)||sector<0||sector>=65535)return;
    gallery.inside=sector;gallery.firstPortal=firstPortal;
    // Tag surfaces by their inward side. Keep local and legacy face data in sync.
    for(int i=0;i<3;i++){
        auto& p=parts[i];auto* v=p.model.get_verts();
        for(int j=0;j<p.model.get_tris_count();j++){
            auto& tri=p.model.get_tris()[j];
            const auto &a=v[tri.verts[0]],&b=v[tri.verts[1]],&c=v[tri.verts[2]];
            Fvector n,q;n.mknormal(a,b,c);q.add(a,b).add(c).mul(1.f/3).mad(n,.003f);
            tri.sector=gallery.contains(q)?sector:gallery.outside;
            owner->get_tris()[p.base+j].sector=tri.sector;
        }
    }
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
    readRoom(int(t[nt-1].sector));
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
