#include "../../xrCDB/GammaAtlas.h"
#include "../xrRender/ftreevisual.h"
#include "../xrRender/FLOD.h"
#include "../xrRender/FVisual.h"
#include "../../xrEngine/Environment.h"
extern "C" __declspec(dllimport) void GammaIdentifyGpu(ID3D11Device*);

#include <map>
#include <tuple>
#include "GammaStand.h"
#include <set>
#include <dxgi1_4.h>
#include <wrl/client.h>
#include "../../xrEngine/GammaBatch.h"
#include "../../xrEngine/GammaRegionPlan.h"
#include "../../xrEngine/GammaHeadroom.h"
namespace GammaAtlasR4 {
using Microsoft::WRL::ComPtr;
#include "../../xrEngine/GammaMemoryMonitor.inl"
#include "GammaMapStream.inl"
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
static Resources* resident[GammaAtlas::capacity]{};
static const GammaAtlas::Region* loading=nullptr;
static const GammaAtlas::World* atlas=nullptr;
static unsigned mounting=0;
#include "GammaShadowStream.inl"
struct Range {unsigned vb,first,count;};
static std::vector<Range> trees;
static unsigned counts[GammaAtlas::capacity][12]{};
static unsigned active=0;
static bool editingVolumes(){
    return atlas&&atlas->count==GammaAtlas::capacity&&(mounting==GammaAtlas::Pripyat||(atlas->shaft.flights&&mounting==GammaAtlas::Lab));
}
static void inspect(IReader* visuals){
    for(unsigned i=0;;i++){
        auto* chunk=visuals->open_chunk(i);
        if(!chunk)break;
        ogf_header h{};
        chunk->r_chunk_safe(OGF_HEADER,&h,sizeof h);
        if(editingVolumes()&&(h.type==MT_NORMAL||h.type==MT_PROGRESSIVE)){
            Fbox box;box.set(h.bb.min,h.bb.max);
            box.min.add(loading->offset);box.max.add(loading->offset);
            const auto* shaft=GammaSpatial::part(g_pGameLevel->ObjectSpace.GetStaticModel(),6);
            if((atlas->shaft.flights&&shaft&&box.intersect(shaft->bounds))||
               (mounting==GammaAtlas::Pripyat&&box.intersect(atlas->gate))){
                GammaCutR4::collect(chunk,0);
                if(h.type==MT_PROGRESSIVE)GammaCutR4::fixed.push_back(i);
                if(auto* fast=chunk->open_chunk(OGF_FASTPATH)){
                    GammaCutR4::collect(fast,1);fast->close();
                }
            }
        }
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
    if(mounting>=GammaAtlas::Pripyat){
        if(!alt&&meshes)meshes->regions[mounting].blocks.back().local=std::move(local);
        if(alt&&shadows)shadows->vertexHash(data,count*stride);
        if(!alt&&meshes)meshes->vertexHash(data,count*stride);
    }
}
static void cutVolumes(bool alt,unsigned id,u16* data,unsigned count){
    if(!editingVolumes())return;
    float q[6],gate[6];atlas->shaft.planes(q);atlas->gatePlanes(gate);
    unsigned gates=0;
    std::vector<unsigned> cuts;
    for(const auto& r:GammaCutR4::ranges[alt])if(r.ib==id){
        R_ASSERT(r.start<=count&&r.length<=count-r.start&&r.count==r.positions.size());
        for(unsigned i=r.start;i+2<r.start+r.length;i+=3){
            auto* f=data+i;
            if(f[0]>=r.count||f[1]>=r.count||f[2]>=r.count||f[0]==f[1])continue;
            GammaCut::Slice clip;
            const auto &a=r.positions[f[0]],&b=r.positions[f[1]],&c=r.positions[f[2]];
            const bool city=mounting==GammaAtlas::Pripyat&&clip.split(a,b,c,gate,true,true);
            if(city)++gates;
            else{
                if(!atlas->shaft.flights)continue;
                clip=GammaCut::Slice{};
                if(!clip.split(a,b,c,q,true,true))continue;
            }
            f[1]=f[2]=f[0];cuts.push_back(i);
            if(!alt)for(auto& piece:clip.outside)piece.triangles([city](Fvector a,Fvector b,Fvector c){
                auto& rim=city?GammaCutR4::gateRim:GammaCutR4::stairRim;
                rim.insert(rim.end(),{a,b,c});
            });
        }
    }
    if(cuts.empty())return;
    if(gates)Msg("* Gamma gate: %s IB%u trimmed %u",alt?"shadow":"main",id,gates);
    if(cuts.size()>gates)Msg("* Gamma stair: %s %s IB%u trimmed %u",loading->name,alt?"shadow":"main",id,unsigned(cuts.size())-gates);
    auto remember=[&](auto* stream){
        if(!stream)return;
        auto& block=stream->regions[mounting].blocks.back();
        R_ASSERT(!block.vertex&&block.size==count*sizeof(u16));
        if(block.check)block.crc=crc32(data,block.size);
        block.cuts=std::move(cuts);
    };
    if(alt)remember(shadows);else remember(meshes);
}
template<class Base> struct Tree final : Paged<Base> {
    unsigned firstIndex=0,indexCount=0;
    Fmatrix pose()const{return this->xform;}
    bool inGate=false;
    void Render(float lod)override{
        if(!inGate)Paged<Base>::Render(lod);
    }
    void Load(LPCSTR name,IReader* reader,u32 flags) override{
        Base::Load(name,reader,flags);
        this->xform.c.add(loading->offset);
        if(this->Type==MT_TREE_PM&&reader->find_chunk(OGF_SWICONTAINER)){
            const auto* windows=RImplementation.getSWI(reader->r_u32());
            if(windows&&windows->count){
                firstIndex=windows->sw[0].offset;indexCount=windows->sw[0].num_tris*3;
            }
        }
        if(atlas->count==GammaAtlas::capacity&&mounting==GammaAtlas::Pripyat){
            auto b=this->vis.box;b.min.add(loading->offset);b.max.add(loading->offset);
            if(b.intersect(atlas->gate)){
                Fvector centre;b.getcenter(centre);
                const auto& g=atlas->gate;
                const float x=(g.min.x+g.max.x)*.5f;
                // The opening is also cut in CFORM. Exclude only tree
                // batches rooted inside the corresponding service lane.
                inGate=_abs(this->xform.c.x-x)<2.5f||_abs(centre.x-x)<2.5f;
                if(!inGate&&this->xform.c.x>=b.min.x&&this->xform.c.x<=b.max.x){
                    const float root=this->xform.c.x;
                    float scale=1.f;
                    if(root<g.min.x&&b.max.x>g.min.x)scale=(g.min.x-root)/(b.max.x-root);
                    if(root>g.max.x&&b.min.x<g.max.x)scale=(root-g.max.x)/(root-b.min.x);
                    // Preserve the pivot and narrow only the visual branch spread.
                    // The original bounds stay conservative for visibility tests.
                    this->xform.i.x*=scale;this->xform.j.x*=scale;this->xform.k.x*=scale;
                }
                if(strstr(Core.Params,"-gamma_grove_survey"))
                    Msg("* Gamma gate plant: %.1f %.1f centre %.1f %.1f hidden %u",this->xform.c.x,this->xform.c.z,centre.x,centre.z,unsigned(inGate));
            }
        }
    }
};
static dxRender_Visual* create(CRender& r,unsigned type){
    if(type<12)++counts[mounting][type];
    if(loading&&type==MT_TREE_ST)return xr_new<Tree<FTreeVisual_ST>>();
    if(loading&&type==MT_TREE_PM)return xr_new<Tree<FTreeVisual_PM>>();
    if(loading&&meshes&&mounting>=GammaAtlas::Pripyat){
        if(type==MT_NORMAL)return xr_new<Paged<Fvisual>>();
        if(type==MT_PROGRESSIVE)return xr_new<Paged<FProgressive>>();
    }
    return r.Models->Instance_Create(type);
}
static void relocate(dxRender_Visual* v,unsigned type){
    if(!loading)return;
    auto& vis=v->vis;
    vis.box.min.add(loading->offset);vis.box.max.add(loading->offset);
    vis.sphere.P.add(loading->offset);
    if(type==MT_LOD){
        // Delay the stock screen-area blend on outdoor atlas neighbours.
        // R4 keeps both native meshes and authored cards in its blend band.
        if(mounting<=GammaAtlas::Pripyat)static_cast<FLOD*>(v)->lod_factor*=2.25f;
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
        if(mounting==1&&GammaPass::road(g_pGameLevel->ObjectSpace.GetStaticModel())&&textures.find("terrain\\terrain_jupiter,")==0)
            GammaCutR4::shaders.push_back(i);
        for(size_t start=0;start<textures.size();){
            const bool unique=textures.compare(start,5,"lmap#")==0;
            const bool localLod=textures.compare(start,10,"level_lods")==0;
            if(unique||localLod){
                textures.insert(start,std::string(loading->name)+"\\");++mapped;
            }
            auto comma=textures.find(',',start);
            if(stream){
                auto id=textures.substr(start,comma-start);
                if(unique||id==std::string("terrain\\terrain_")+loading->name)stream->remember(id,mounting);
            }
            if(comma==std::string::npos)break;
            start=comma+1;
        }
        r.Shaders[i]=dxRenderDeviceRender::Instance().Resources->Create(entry.substr(0,split).c_str(),textures.c_str());
    }
    shader->close();
    Msg("* Gamma atlas: %s shaders %u lightmap refs %u",loading->name,count,mapped);
}
struct GroveStats {
    unsigned stamp=~0u,live=0,peak=0,built=0,retired=0,demand=0,placed=0;
};
static GroveStats foliageStats;
struct Grove {
    struct Entry {dxRender_Visual *source,*plant;Fvector root,shift;bool shrub;float range;};
    unsigned live=0,last=0;
    Fbox bounds;
    std::vector<Entry> items;
};
static std::vector<Grove> groves;
std::vector<Stem> stems;
std::vector<StandBatch> batches;
bool indirect=false;
float nearRange=85.f;
static void release(){
    if(foliageStats.placed)Msg("* Gamma near trees: %u placements %u peak %u created %u retired %u on demand %u live",
        foliageStats.placed,foliageStats.peak,foliageStats.built,foliageStats.retired,foliageStats.demand,foliageStats.live);
    for(auto& cell:groves)for(auto& item:cell.items)if(item.plant){
        item.plant->Release();xr_delete(item.plant);
    }
    foliageStats=GroveStats{};
    groves.clear();std::vector<Stem>().swap(stems);std::vector<StandBatch>().swap(batches);indirect=false;
    xr_delete(meshes);
    xr_delete(shadows);
    xr_delete(stream);
    for(auto*& item:resident)xr_delete(item);
    atlas=nullptr;mounting=0;
    active=0;
    for(auto& row:counts)for(auto& value:row)value=0;
}
static void report(CRender& r,int i){
    const auto* c=counts[i];
    Msg("* Gamma atlas: %s visuals %u meshes %u trees %u lod %u groups %u portals %u sectors %u",
        i>1?atlas->zones[i].name:i?"Jupiter":"Zaton",unsigned(r.Visuals.size()),c[0]+c[2],c[7]+c[11],c[6],c[1],
        unsigned(r.Portals.size()),unsigned(r.Sectors.size()));
}
template<class Loader> void mount(CRender& r,Loader load){
    const auto* w=GammaAtlas::current(g_pGameLevel->ObjectSpace.GetStaticModel());
    if(!w)return;
    R_ASSERT(!atlas&&r.Sectors.size()==w->sectorBase);
    atlas=w;
    if(w->count==GammaAtlas::capacity){
        stream=xr_new<MapStream>();
        if(!(HW.pDevice->GetCreationFlags()&D3D11_CREATE_DEVICE_SINGLETHREADED)){
            stream->worker.open(1);
            meshes=xr_new<MainStream>();
            if(!meshes->worker.open(1))xr_delete(meshes);
            shadows=xr_new<ShadowStream>();
            if(!shadows->worker.open(1))xr_delete(shadows);
        }
    }
    if(strstr(Core.Params,"-gamma_cycles ")||strstr(Core.Params,"-gamma_zone_timing"))GammaIdentifyGpu(HW.pDevice);
    report(r,0);
    for(mounting=1;mounting<w->count;++mounting){
    loading=&w->zones[mounting];
    R_ASSERT(r.Sectors.size()==loading->sectorBase);
    string_path path;
    auto level=[&](const char* suffix){sprintf_s(path,"%s\\level%s",loading->name,suffix);return path;};
    IReader* file=FS.r_open("$game_levels$",level(""));
    auto* geom=FS.rs_open("$game_levels$",level(".geom"));
    auto* fast=FS.rs_open("$game_levels$",level(".geomx"));
    R_ASSERT(file&&geom&&fast);
    auto*& store=resident[mounting];
    store=xr_new<Resources>();
    store->exchange(r);
    decltype(r.Portals) portals;portals.swap(r.Portals);
    decltype(r.Sectors) sectors;sectors.swap(r.Sectors);
    xr_delete(r.rmPortals);
    shaders(r,file);
    if(mounting==1&&GammaPass::road(g_pGameLevel->ObjectSpace.GetStaticModel()))GammaCutR4::scan(file,w->offset.z);
    auto* visuals=file->open_chunk(fsL_VISUALS);
    inspect(visuals);
    load(file,geom,fast,visuals);
    if(editingVolumes()){
        for(auto& batch:GammaCutR4::ranges)batch.clear();
        GammaCutR4::fixed.clear();
    }
    if(mounting==1&&GammaPass::road(g_pGameLevel->ObjectSpace.GetStaticModel())){
        GammaCutR4::finish(true);GammaCutR4::fixed.clear();
    }
    visuals->close();FS.r_close(geom);FS.r_close(fast);FS.r_close(file);
    loading=nullptr;
    trees.clear();
    report(r,mounting);
    R_ASSERT(r.Sectors.size()==w->zones[mounting].sectors);
    store->exchange(r);
    if(shadows&&mounting>=GammaAtlas::Pripyat)shadows->regions[mounting].index(*store);
    if(meshes&&mounting>=GammaAtlas::Pripyat){
        auto& region=meshes->regions[mounting];region.index(*store);
        Msg("* Gamma geometry: indexed %s %u meshes %u bytes eligible %d",
            atlas->zones[mounting].name,region.attached,region.bytes,int(region.eligible));
    }
    sectors.insert(sectors.end(),r.Sectors.begin(),r.Sectors.end());sectors.swap(r.Sectors);
    portals.insert(portals.end(),r.Portals.begin(),r.Portals.end());portals.swap(r.Portals);
    }
    mounting=0;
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
