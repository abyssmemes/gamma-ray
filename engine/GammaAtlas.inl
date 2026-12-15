#include "GammaAtlas.h"
#include "../xrEngine/xrLevel.h"
namespace GammaAtlas {
static World world{};
static std::vector<Placement> catalog;
const Placement* objects(const CDB::MODEL* owner,unsigned& count){
    count=current(owner)?unsigned(catalog.size()):0;
    return count?catalog.data():nullptr;
}
void refresh(const CDB::MODEL* owner,const Placement* entries,unsigned count){
    if(!current(owner))return;
    if(!count){std::vector<Placement>().swap(catalog);return;}
    if(catalog.empty()){
        unsigned south=0;
        for(unsigned i=0;i<count;i++)if(entries[i].south)++south;
        Msg("* Gamma atlas: registry Zaton %u Jupiter %u",count-south,south);
    }
    catalog.assign(entries,entries+count);
}
const World* current(const CDB::MODEL* owner){
    return owner&&owner==GammaSpatial::root&&GammaSpatial::partCount<=2&&world.sectors?&world:nullptr;
}
static unsigned sectorCount(LPCSTR name){
    auto* file=FS.r_open("$game_levels$",name);
    if(!file)return 0;
    auto* sectors=file->open_chunk(fsL_SECTORS);
    unsigned n=0;
    if(sectors){
        while(sectors->find_chunk(n))++n;
        sectors->close();
    }
    FS.r_close(file);
    return n;
}
static void translate(Fvector* v,int nv,CDB::TRI* t,int nt,void* context){
    const auto& w=*static_cast<const World*>(context);
    for(int i=0;i<nv;i++)v[i].add(w.offset);
    for(int i=0;i<nt;i++)t[i].sector+=w.sectorBase;
}
void load(CDB::MODEL* owner,Fbox& bounds,CDB::build_callback* callback){
    if(!strstr(Core.Params,"-gamma_atlas")||GammaSpatial::root||!callback||
       !strstr(FS.get_path("$level$")->m_Add,"zaton"))return;
    World w{};
    w.zaton=bounds;
    w.sectorBase=sectorCount("zaton\\level");
    w.sectors=sectorCount("jupiter\\level");
    if(!w.sectorBase||!w.sectors||w.sectorBase+w.sectors>=65535){
        Msg("! Gamma atlas: invalid sectors");return;
    }
    for(auto* path:{"jupiter\\level.geom","jupiter\\level.geomx","jupiter\\level.cform"})
        if(!FS.exist("$game_levels$",path)){Msg("! Gamma atlas: missing %s",path);return;}
    auto* file=FS.r_open("$game_levels$","jupiter\\level.cform");
    if(!file)return;
    hdrCFORM h{};
    if(file->length()>=sizeof h)file->r(&h,sizeof h);
    if(h.version!=CFORM_CURRENT_VERSION||h.vertcount<4||h.facecount<2||
       h.facecount>unsigned(INT_MAX-owner->get_tris_count())||
       sizeof h+sizeof(Fvector)*size_t(h.vertcount)+sizeof(CDB::TRI_DEPRECATED)*size_t(h.facecount)!=file->length()){
        Msg("! Gamma atlas: invalid CFORM");FS.r_close(file);return;
    }
    auto* v=(Fvector*)file->pointer();
    auto* f=(CDB::TRI_DEPRECATED*)(v+h.vertcount);
    for(unsigned i=0;i<h.facecount;i++){
        const auto& a=f[i];
        if(a.verts[0]>=h.vertcount||a.verts[1]>=h.vertcount||a.verts[2]>=h.vertcount||a.sector>=w.sectors){
            Msg("! Gamma atlas: bad face %u sector %u of %u",i,unsigned(a.sector),w.sectors);
            FS.r_close(file);return;
        }
    }
    // Zaton is the datum. Leave a strip between the full collision envelopes
    // for an authored connector, preserving all original triangles.
    w.offset.set(0,0,floorf((bounds.min.z-h.aabb.max.z-32.f)/16.f)*16.f);
    w.jupiter.set(w.global(h.aabb.min),w.global(h.aabb.max));
    bool pass=owner==GammaPass::native[0];
    std::unique_ptr<GammaSpatial::Part[]> data(new GammaSpatial::Part[pass?2:1]);
    auto& p=data[0];p.base=owner->get_tris_count();p.bounds=w.jupiter;
    if(pass)GammaPass::native[1]=&p.model;
    struct Build {World* world;CDB::build_callback* materials;} args{&w,callback};
    p.model.build(v,h.vertcount,(CDB::TRI*)f,h.facecount,[](Fvector* v,int nv,CDB::TRI* t,int nt,void* ctx){
        auto& b=*static_cast<Build*>(ctx);
        b.materials(v,nv,t,nt,nullptr);
        translate(v,nv,t,nt,b.world);
    },&args);
    FS.r_close(file);
    bounds.modify(w.jupiter.min);bounds.modify(w.jupiter.max);
    world=w;
    if(pass)GammaPass::build(data[1],p.base+p.model.get_tris_count());
    GammaSpatial::publish(owner,data.release(),pass?2:1);
    Msg("* Gamma atlas: faces %d %u sectors %u %u shift %.3f",p.base,h.facecount,w.sectorBase,w.sectors,w.offset.z);
    for(auto& b:{w.zaton,w.jupiter})
        Msg("* Gamma atlas: box %.3f %.3f %.3f %.3f %.3f %.3f",b.min.x,b.min.y,b.min.z,b.max.x,b.max.y,b.max.z);
}
}
