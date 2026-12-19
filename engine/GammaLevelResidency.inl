// The gameplay sector graph outlives changes to the render path.
// Only the compatibility path consumes the static visual hierarchy.
#include <functional>

namespace GammaLevelResidency {
using Builder = std::function<void(IReader*,bool)>;
static Builder build;
struct Material { std::string shader,textures; };
static std::vector<Material> materials;
static bool pending=false;
static bool textureBatch=false,restoringTextures=false;

// Preserve the resource manager's ownership rules. A second load, an unload,
// or a released material must never leave us holding raw texture pointers.
bool deferTextureBatch(){
    if(!pending||restoringTextures)return false;
    textureBatch=true;
    return true;
}

void openProfile(){
    if(GammaPlayActive)GammaPlayActive->horizon=GammaPostR4::GammaHorizonOptionsV1;
}
void closeProfile(){
    if(GammaPlayActive)GammaPlayActive->horizon=nullptr;
}
bool deferred(){return pending;}

static void reset(bool closing=true){
    if(closing)GammaFrame12::reportSkins("end",true);
    build={};
    pending=false;
    textureBatch=false;
    restoringTextures=false;
    materials.clear();
}

static void begin(){
    reset();
    auto* host=GammaPlayActive;
    if(!host || !host->drawLevel12 || !host->surface || !GammaFrame12::controls().distance)return;
    void* queue=nullptr;
    if(!host->surface(host->self,&queue,nullptr,nullptr,0,nullptr)||!queue)return;
    // Multi-map mounts and terrain cuts edit the legacy buffers during loading.
    const auto* base=g_pGameLevel->ObjectSpace.GetStaticModel();
    if(GammaAtlas::current(base)||GammaSpatial::room(base)||GammaPass::road(base)||GammaLand::shading(base,0))return;
    pending=true;
}

static void record(unsigned id,const char* shader,const char* textures){
    if(materials.size()<=id)materials.resize(id+1);
    materials[id]={shader,textures};
}

// Some object visuals independently reference the level's shader table.
void requestMaterial(CRender& r,unsigned id){
    if(id>=materials.size() || id>=r.Shaders.size() || r.Shaders[id])return;
    const auto& m=materials[id];
    if(!m.shader.empty())
        r.Shaders[id]=dxRenderDeviceRender::Instance().Resources->Create(m.shader.c_str(),m.textures.c_str());
}

struct Sector final : CSector {
    u32 visual=0;
    void topology(CRender& r,IReader& file){
        const u32 size=file.find_chunk(fsP_Portals);
        R_ASSERT((size&1)==0);
        m_portals.reserve(size/2);
        for(u32 i=0;i<size/2;++i){
            const u32 id=file.r_u16();
            R_ASSERT(id<r.Portals.size());
            m_portals.push_back(static_cast<CPortal*>(r.Portals[id]));
        }
        const auto bytes=file.find_chunk(fsP_Root);
        R_ASSERT(bytes==4);
        visual=file.r_u32();
        r_marker=~0u;
    }
    void attach(CRender& r){
        R_ASSERT(visual<r.Visuals.size());
        m_root=r.Visuals[visual];
    }
};

static void report(CRender& r,const char* step){
    unsigned shaders=0;
    for(const auto& s:r.Shaders)if(s)++shaders;
    Msg("* GRE R4 residency %s sectors=%u visuals=%u vb=%u ib=%u shaders=%u details=%u",
        step,unsigned(r.Sectors.size()),unsigned(r.Visuals.size()),unsigned(r.nVB.size()+r.xVB.size()),
        unsigned(r.nIB.size()+r.xIB.size()),shaders,unsigned(r.Details!=nullptr));
}

bool ensure(CRender& r){
    if(!pending){
        // A cached pool entry can survive a level change.
        GammaFrame12::restoreSkinMaterials();
        return true;
    }
    if(!build)return false;
    GammaFrame12::reportSkins("native",false);
    // The original level reader belonged to the load step. Reopen only if
    // the user selects compatibility or native rendering cannot draw.
    auto* file=FS.r_open("$level$","level");
    if(!file){Msg("! GRE R4: cannot reopen level for compatibility rendering");return false;}
    if(textureBatch){
        // Flush before constructing the compatibility hierarchy so this batch
        // cannot eagerly upload all of the freshly created level materials.
        restoringTextures=true;
        dxRenderDeviceRender::Instance().Resources->DeferredUpload();
        restoringTextures=false;
        textureBatch=false;
        Msg("* GRE textures: compatibility batch restored");
    }
    for(unsigned id=1;id<materials.size();++id)requestMaterial(r,id);
    build(file,true);
    FS.r_close(file);
    // The builder attaches all roots before adding fog volumes.
    GammaFrame12::restoreSkinMaterials();
    reset(false);
    report(r,"restored");
    return true;
}
}
