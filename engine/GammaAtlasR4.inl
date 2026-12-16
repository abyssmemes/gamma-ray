#include "../../xrCDB/GammaAtlas.h"
#include "../xrRender/ftreevisual.h"
#include "../xrRender/FLOD.h"
extern "C" __declspec(dllimport) void GammaIdentifyGpu(ID3D11Device*);

namespace GammaAtlasR4 {
// Level-local indices are used throughout AXR's native visual loader. Give
// each load its own tables, including stable SWI addresses for tree models.
struct Resources {
    decltype(CRender::Shaders) shaders;
    decltype(CRender::Visuals) visuals;
    decltype(CRender::nVB) vb,fastVB;
    decltype(CRender::nIB) ib,fastIB;
    decltype(CRender::nDC) dc,fastDC;
    decltype(CRender::SWIs) windows;
    void exchange(CRender& r){
        shaders.swap(r.Shaders);visuals.swap(r.Visuals);windows.swap(r.SWIs);
        vb.swap(r.nVB);fastVB.swap(r.xVB);ib.swap(r.nIB);fastIB.swap(r.xIB);
        dc.swap(r.nDC);fastDC.swap(r.xDC);
    }
    ~Resources(){
        for(auto*& v:visuals){v->Release();xr_delete(v);}
        for(auto& item:windows)xr_free(item.sw);
        for(auto* buffers:{&vb,&fastVB})for(auto*& v:*buffers)_RELEASE(v);
        for(auto* buffers:{&ib,&fastIB})for(auto*& v:*buffers)_RELEASE(v);
    }
};
static Resources* resident=nullptr;
static const GammaAtlas::World* loading=nullptr;
struct Range {unsigned vb,first,count;};
static std::vector<Range> trees;
static unsigned counts[2][12]{};
static unsigned active=0;
static void inspect(IReader* visuals){
    for(unsigned i=0;;i++){
        auto* chunk=visuals->open_chunk(i);
        if(!chunk)break;
        ogf_header h{};
        chunk->r_chunk_safe(OGF_HEADER,&h,sizeof h);
        if((h.type==MT_TREE_ST||h.type==MT_TREE_PM)&&chunk->find_chunk(OGF_GCONTAINER))
            trees.push_back({chunk->r_u32(),chunk->r_u32(),chunk->r_u32()});
        chunk->close();
    }
    visuals->seek(0);
}
static void vertices(bool alt,unsigned id,BYTE* data,unsigned count,unsigned stride,const D3DVERTEXELEMENT9* dcl){
    if(!loading)return;
    // Instanced trees use local positions. Move each transform once instead.
    std::vector<bool> local(count,false);
    if(!alt)for(auto& r:trees)if(r.vb==id){
        R_ASSERT(r.first<=count&&r.count<=count-r.first);
        std::fill(local.begin()+r.first,local.begin()+r.first+r.count,true);
    }
    R_ASSERT(dcl->Usage==D3DDECLUSAGE_POSITION&&dcl->Type==D3DDECLTYPE_FLOAT3&&dcl->Offset==0);
    for(unsigned i=0;i<count;i++)if(!local[i]){
        Fvector v;
        memcpy(&v,data+i*stride,sizeof v);
        v.add(loading->offset);
        memcpy(data+i*stride,&v,sizeof v);
    }
}
template<class Base> struct Tree final : Base {
    void Load(LPCSTR name,IReader* reader,u32 flags) override{
        Base::Load(name,reader,flags);
        this->xform.c.add(loading->offset);
    }
};
static dxRender_Visual* create(CRender& r,unsigned type){
    if(type<12)++counts[loading?1:0][type];
    if(loading&&type==MT_TREE_ST)return xr_new<Tree<FTreeVisual_ST>>();
    if(loading&&type==MT_TREE_PM)return xr_new<Tree<FTreeVisual_PM>>();
    return r.Models->Instance_Create(type);
}
static void relocate(dxRender_Visual* v,unsigned type){
    if(!loading)return;
    auto& vis=v->vis;
    vis.box.min.add(loading->offset);vis.box.max.add(loading->offset);
    vis.sphere.P.add(loading->offset);
    if(type==MT_LOD){
        for(auto& f:static_cast<FLOD*>(v)->facets)
            for(auto& vertex:f.v)vertex.v.add(loading->offset);
    }
}
static void shaders(CRender& r,IReader* file){
    auto* shader=file->open_chunk(fsL_SHADERS);
    unsigned count=shader->r_u32(),mapped=0;
    r.Shaders.resize(count);
    for(unsigned i=0;i<count;i++){
        std::string entry((LPCSTR)shader->pointer());
        shader->skip_stringZ();
        if(entry.empty())continue;
        auto split=entry.find('/');
        R_ASSERT(split!=std::string::npos);
        std::string textures=entry.substr(split+1);
        if(GammaPass::road(g_pGameLevel->ObjectSpace.GetStaticModel())&&textures.find("terrain\\terrain_jupiter,")==0)
            GammaCutR4::shaders.push_back(i);
        for(size_t start=0;start<textures.size();){
            if(textures.compare(start,5,"lmap#")==0){
                textures.insert(start,"jupiter\\");++mapped;
            }
            auto comma=textures.find(',',start);
            if(comma==std::string::npos)break;
            start=comma+1;
        }
        r.Shaders[i]=dxRenderDeviceRender::Instance().Resources->Create(entry.substr(0,split).c_str(),textures.c_str());
    }
    shader->close();
    Msg("* Gamma atlas: Jupiter shaders %u lightmap refs %u",count,mapped);
}
static void release(){
    xr_delete(resident);
    active=0;
    for(auto& row:counts)for(auto& value:row)value=0;
}
static void report(CRender& r,int i){
    const auto* c=counts[i];
    Msg("* Gamma atlas: %s visuals %u meshes %u trees %u lod %u groups %u portals %u sectors %u",
        i?"Jupiter":"Zaton",unsigned(r.Visuals.size()),c[0]+c[2],c[7]+c[11],c[6],c[1],
        unsigned(r.Portals.size()),unsigned(r.Sectors.size()));
}
template<class Loader> void mount(CRender& r,Loader load){
    const auto* w=GammaAtlas::current(g_pGameLevel->ObjectSpace.GetStaticModel());
    if(!w)return;
    R_ASSERT(!resident&&r.Sectors.size()==w->sectorBase);
    if(strstr(Core.Params,"-gamma_cycles "))GammaIdentifyGpu(HW.pDevice);
    IReader* file=FS.r_open("$game_levels$","jupiter\\level");
    auto* geom=FS.rs_open("$game_levels$","jupiter\\level.geom");
    auto* fast=FS.rs_open("$game_levels$","jupiter\\level.geomx");
    R_ASSERT(file&&geom&&fast);
    report(r,0);
    resident=xr_new<Resources>();
    resident->exchange(r);
    decltype(r.Portals) portals;portals.swap(r.Portals);
    decltype(r.Sectors) sectors;sectors.swap(r.Sectors);
    xr_delete(r.rmPortals);
    loading=w;
    shaders(r,file);
    if(GammaPass::road(g_pGameLevel->ObjectSpace.GetStaticModel()))GammaCutR4::scan(file,w->offset.z);
    auto* visuals=file->open_chunk(fsL_VISUALS);
    inspect(visuals);
    load(file,geom,fast,visuals);
    if(GammaPass::road(g_pGameLevel->ObjectSpace.GetStaticModel())){
        GammaCutR4::finish(true);GammaCutR4::fixed.clear();
    }
    visuals->close();FS.r_close(geom);FS.r_close(fast);FS.r_close(file);
    loading=nullptr;
    trees.clear();
    report(r,1);
    R_ASSERT(r.Sectors.size()==w->sectors);
    resident->exchange(r);
    sectors.insert(sectors.end(),r.Sectors.begin(),r.Sectors.end());sectors.swap(r.Sectors);
    portals.insert(portals.end(),r.Portals.begin(),r.Portals.end());portals.swap(r.Portals);
    // CSector, CPortal and the hierarchy now hold stable pointers. Only the
    // portal hit IDs must be reissued in the combined address space.
    CDB::Collector collector;
    for(unsigned i=0;i<r.Portals.size();i++){
        auto& poly=static_cast<CPortal*>(r.Portals[i])->getPoly();
        for(unsigned j=2;j<poly.size();j++)collector.add_face_packed_D(poly[0],poly[j-1],poly[j],i);
    }
    xr_delete(r.rmPortals);
    r.rmPortals=xr_new<CDB::MODEL>();
    r.rmPortals->build(collector.getV(),int(collector.getVS()),collector.getT(),int(collector.getTS()),nullptr,nullptr,false);
    active=w->sectorBase;
    Msg("* Gamma atlas: mounted sectors %u portals %u",unsigned(r.Sectors.size()),unsigned(r.Portals.size()));
}
}
#include "GammaFoliage.inl"
