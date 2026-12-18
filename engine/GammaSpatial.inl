#include "GammaSpatial.h"
#include "GammaContact.inl"
#include "frustum.h"
#include <atomic>
#include <fstream>
#include <memory>
#include "GammaLand.inl"
#include "GammaLink.inl"
#include "GammaReplace.inl"
#include "GammaAtlas.h"
#include "GammaPass.inl"
#include "GammaCauseway.inl"
#include "GammaShaft.inl"
#include "GammaBiome.inl"
#include "GammaCollisionPages.inl"

namespace GammaSpatial {
static CDB::MODEL* pending=nullptr;
static CDB::MODEL* root=nullptr;
static Part* parts=nullptr;
static int partCount=0;
static std::unique_ptr<Part[]> prepared;
static Room gallery{};
static std::atomic<unsigned> view{0};
static std::atomic<unsigned> supports{0};
void recordSupport(int package,bool cached){
    if(package<0||package>=3)return;
    const unsigned bit=1u<<package;
    supports.fetch_or(bit|(cached?bit<<3:0),std::memory_order_relaxed);
}
unsigned supportMask(){return supports.load(std::memory_order_relaxed);}
void recordView(unsigned v){view.store(v,std::memory_order_relaxed);}
unsigned lastView(){return view.load(std::memory_order_relaxed);}
const Room* room(const CDB::MODEL* owner){
    return owner && owner==root && gallery.outside>=0 ? &gallery : nullptr;
}
static std::atomic<unsigned> drawCount{0};
unsigned draws(int add){return drawCount.fetch_add(add,std::memory_order_relaxed);}
static void publish(CDB::MODEL* owner,Part* meshes,int count){
    parts=meshes;partCount=count;drawCount.store(0);root=owner;
}
const Part* part(const CDB::MODEL* owner,int i){
    return owner && owner==root && i>=0 && i<partCount ? parts+i : nullptr;
}
FaceRef resolve(CDB::MODEL* owner,int face){
    if(!owner||face<0)return {nullptr,-1,-1};
    if(face<owner->get_tris_count())return {owner,-1,face};
    if(owner==root){
        for(int i=partCount-1;i>=0;--i){
            auto& p=parts[i];
            if(face>=p.base && face-p.base<p.model.get_tris_count())return {&p.model,i,face-p.base};
        }
    }
    return {nullptr,-1,-1};
}
static bool owns(const CDB::MODEL& m,const CDB::TRI* tri){
    const auto address=reinterpret_cast<uintptr_t>(tri);
    const auto start=reinterpret_cast<uintptr_t>(m.get_tris());
    return address>=start && (address-start)%sizeof(CDB::TRI)==0 &&
        (address-start)/sizeof(CDB::TRI)<size_t(m.get_tris_count());
}
Fvector* verticesFor(CDB::MODEL* owner,const CDB::TRI* tri){
    if(!owner||!tri)return nullptr;
    if(owns(*owner,tri))return owner->get_verts();
    if(owner==root)for(int i=0;i<partCount;i++){
        auto& m=parts[i].model;
        if(owns(m,tri))return m.get_verts();
    }
    return nullptr;
}
bool independentStorage(CDB::MODEL* owner){
    if(!owner||owner!=root||resolve(owner,-1).model)return false;
    int next=owner->get_tris_count();
    for(int i=0;i<partCount;i++){
        const auto& p=parts[i];
        if(p.base!=next||owner->get_verts()==p.model.get_verts())return false;
        for(int j=0;j<p.model.get_tris_count();++j){
            const auto face=resolve(owner,next++);
            if(face.model!=&p.model||face.package!=i||face.local!=j||owns(*owner,face.triangle())||
               verticesFor(owner,face.triangle())!=face.vertices())return false;
        }
    }
    return !resolve(owner,next).model;
}
void prepare(CDB::MODEL* owner){
    GammaPass::prepare(owner);
    if((strstr(Core.Params,"-gamma_seam")||strstr(Core.Params,"-gamma_land")) && strstr(FS.get_path("$level$")->m_Add,"zaton"))
        pending=owner;
}
void release(CDB::MODEL* owner){
    GammaPass::release(owner);
    if(owner==pending)pending=nullptr;
    if(owner!=root)return;
    GammaPages::close();
    std::vector<GammaBiome::Plant>().swap(GammaBiome::grove);
    GammaAtlas::refresh(owner,nullptr,0);
    root=nullptr;
    gallery=Room{};recordView(0);supports.store(0);
    delete[] parts;
    parts=nullptr;partCount=0;
    GammaLand::rim.clear();
    GammaLand::clear();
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
    // Each sector tag lives only on its owning mesh.
    for(int i=0;i<3;i++){
        auto& p=parts[i];auto* v=p.model.get_verts();
        for(int j=0;j<p.model.get_tris_count();j++){
            auto& tri=p.model.get_tris()[j];
            const auto &a=v[tri.verts[0]],&b=v[tri.verts[1]],&c=v[tri.verts[2]];
            Fvector n,q;n.mknormal(a,b,c);q.add(a,b).add(c).mul(1.f/3).mad(n,.003f);
            tri.sector=gallery.contains(q)?sector:gallery.outside;
        }
    }
}
static void replaceTerrain(CDB::MODEL* owner,Fvector*& v,int& nv,CDB::TRI*& t,int& nt){
    GammaPass::cut(owner,v,nv,t,nt);
    GammaCauseway::openEdge(owner,v,nv,t,nt);
    GammaShaft::open(v,nv,t,nt);
    if(owner!=pending||root||!strstr(Core.Params,"-gamma_land"))return;
    GammaLand::Mesh mesh[3];
    std::unique_ptr<Part[]> ready(new Part[3]);
    GammaLand::clear();
    for(int i=0;i<3;++i){
        if(!GammaLand::load(mesh[i],i,7,115)){
            Msg("! Gamma cut: rejected package %d",i);GammaLand::clear();return;
        }
    }
    if(!GammaLand::aligned(mesh)||(strstr(Core.Params,"-gamma_link")&&
        (!GammaLink::join(mesh,v,t,nt)||!GammaLand::aligned(mesh)))){
        Msg("! Gamma cut: rejected terrain join");GammaLand::clear();return;
    }
    for(int i=0;i<3;i++)mesh[i].build(ready[i]);
    if(!GammaLand::replace(ready.get(),v,nv,t,nt)){
        Msg("! Gamma cut: keeping native surface");GammaLand::clear();return;
    }
    prepared=std::move(ready);
}
void attach(CDB::MODEL* owner){
    if(owner!=pending)return;
    pending=nullptr;
    if(root)return;
    if(strstr(Core.Params,"-gamma_land")){
        if(!prepared)return;
        int next=owner->get_tris_count();
        for(int i=0;i<3;i++){
            prepared[i].base=next;
            next+=prepared[i].model.get_tris_count();
        }
        publish(owner,prepared.release(),3);
        return;
    }
    CDB::COLLIDER ground;
    ground.ray_options(CDB::OPT_ONLYNEAREST|CDB::OPT_CULL);
    ground.ray_query(owner,Fvector{255.703f,27.f,549.f},Fvector{0,-1,0},20);
    if(!ground.r_count()){Msg("! Gamma seam: no terrain");return;}
    const auto& hit=*ground.r_begin();
    std::unique_ptr<Part[]> ready(new Part[3]);
    GammaLand::clear();
    // External query IDs occupy disjoint ranges. Nothing is appended to
    // the terrain's arrays. BVHs, triangles and vertices stay package-local.
    int next=owner->get_tris_count();
    for(int i=0;i<3;++i){
        Part& p=ready[i];
        if(!readPart(p,i,unsigned(hit.material),unsigned(hit.sector))){
            GammaLand::clear();
            Msg("! Gamma seam: rejected package %d",i);return;
        }
        if(p.model.get_tris_count()>INT_MAX-next)return;
        p.base=next;
        next+=p.model.get_tris_count();
    }
    publish(owner,ready.release(),3);
    readRoom(int(hit.sector));
    Msg("* Gamma seam: terrain %d faces, packages %d faces, sector %d",
        owner->get_tris_count(),next-owner->get_tris_count(),int(hit.sector));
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
    for(int i=0;i<partCount;i++){
        const auto& p=parts[i];
        if(!nearest && (mode&CDB::OPT_ONLYFIRST) && out.r_count())break;
        if(!area.intersect(p.bounds))continue;
        CDB::COLLIDER q;
        q.ray_options(nearest?mode&~CDB::OPT_ONLYFIRST:mode);
        if(i==5&&partCount>=6&&nearest&&d.x==0&&d.z==0&&d.y==-1.f){
            CDB::RESULT hit{};
            if(GammaCauseway::vertical(p.model,o,length,hit))q.r_add()=hit;
        }else q.ray_query(&p.model,o,d,length);
        append(out,q,p.base,nearest);
    }
}
void box(CDB::COLLIDER& out,const CDB::MODEL* m,unsigned mode,const Fvector& centre,const Fvector& radius){
    if(root!=m)return;
    Fbox area;area.setb(centre,radius);
    for(int i=0;i<partCount;i++){
        const auto& p=parts[i];
        if((mode&CDB::OPT_ONLYFIRST)&&out.r_count())break;
        if(!area.intersect(p.bounds))continue;
        CDB::COLLIDER q;q.box_options(mode);
        q.box_query(&p.model,centre,radius);append(out,q,p.base,false);
    }
}
void frustum(CDB::COLLIDER& out,const CDB::MODEL* m,unsigned mode,const CFrustum& f){
    if(root!=m)return;
    for(int i=0;i<partCount;i++){
        const auto& p=parts[i];
        if((mode&CDB::OPT_ONLYFIRST)&&out.r_count())break;
        u32 mask=f.getMask();
        if(!f.testAABB(&p.bounds.min.x,mask))continue;
        CDB::COLLIDER q;q.frustum_options(mode);
        q.frustum_query(&p.model,f);append(out,q,p.base,false);
    }
}
}
#include "GammaAtlas.inl"
