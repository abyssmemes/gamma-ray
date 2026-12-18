#include "../../xrEngine/GammaPlay.h"
#include "GammaPostR4.h"
#include "../xrRender/FBasicVisual.h"
#include "GammaLightR4.h"
#include "GammaFrame12.h"
#include "../../xrEngine/IGame_Level.h"
#include "../../xrEngine/customhud.h"
namespace GammaPostR4 {
#include "../../xrEngine/GammaWeatherProfile.inl"
SkyOptions environment(){
    static unsigned stamp=~0u;
    static SkyOptions settings{};
    if(stamp==Device.dwFrame)return settings;
    stamp=Device.dwFrame;
    settings={.68f,1,.28f,true,true};
    if(GammaPlayActive){
        const auto flags=skyFlags();
        settings.clouds=!(flags&32);
        settings.multiple=!(flags&64);
        using W=WeatherProfile;
        int profile[W::Count]{};
        if(GammaPlayActive->profile(GammaPlayActive->self,profile,W::Count)){
            settings.cloudShade=std::clamp(.01f*profile[W::CloudShade],0.f,1.f);
            settings.ripples=std::clamp(.01f*profile[W::Ripples],0.f,1.6f);
            settings.falloff=1.f/std::clamp(float(profile[W::Falloff]),5.f,300.f);
        }
    }
    return settings;
}
static unsigned localTriangles(void* owner,Vec eye,GammaLightR4::Vertex* out,unsigned limit){
    CDB::COLLIDER region;
    region.box_options(CDB::OPT_FULL_TEST);
    Fvector centre,extent;
    centre.set(eye.x,eye.y,eye.z);extent.set(36,28,36);
    region.box_query(static_cast<CDB::MODEL*>(owner),centre,extent);
    unsigned n=0;
    for(int i=0;i<region.r_count()&&n<limit;i++){
        const auto& face=region.r_begin()[i];
        if(face.suppress_shadows)continue;
        for(const auto& v:face.verts)*out++={v.x,v.y,v.z};
        ++n;
    }
    return n;
}
static unsigned waterFrame=~0u;
static void chooseWaterPlane(GammaLightR4::Params& p){
    p.flags&=~GammaLightR4::Water;
    float best=32.f*32.f;
    for(const auto& node:RImplementation.mapWater){
        if(!node.second.pVisual)continue;
        const auto& b=node.second.pVisual->vis.box;
        float y=(b.min.y+b.max.y)*.5f;
        if(b.max.y-b.min.y>.85f||y>p.eye.y-.05f)continue;
        float x=std::max(0.f,std::max(b.min.x-p.eye.x,p.eye.x-b.max.x));
        float z=std::max(0.f,std::max(b.min.z-p.eye.z,p.eye.z-b.max.z));
        float d=x*x+z*z+(y-p.eye.y)*(y-p.eye.y);
        if(d<best){best=d;p.forward.w=y;p.flags|=GammaLightR4::Water;}
    }
}
struct WaterBinding {
    ID3D11ShaderResourceView* saved=nullptr;
    bool bound=false;
    WaterBinding(){
        if(waterFrame!=Device.dwFrame||RImplementation.currentViewPort!=MAIN_VIEWPORT)return;
        if(auto* view=GammaLightR4::waterView()){
            HW.pContext->PSGetShaderResources(45,1,&saved);
            HW.pContext->PSSetShaderResources(45,1,&view);
            bound=true;
        }
    }
    ~WaterBinding(){
        if(bound)HW.pContext->PSSetShaderResources(45,1,&saved);
        if(saved)saved->Release();
    }
};
static bool hdrThisFrame=false;
static unsigned contactFrame=~0u;
struct LightBinding {
    ID3D11ShaderResourceView* saved=nullptr;
    bool bound=false,withHighlights=false;
    LightBinding(ID3D11ShaderResourceView* position,ID3D11ShaderResourceView* light){
        hdrThisFrame=false;
        contactFrame=~0u;
        if(!GammaPlayActive||!g_pGameLevel||RImplementation.currentViewPort!=MAIN_VIEWPORT||
           RImplementation.o.dx10_msaa||!strstr(Core.Params,"-gamma_scatter"))return;
        auto& env=g_pGamePersistent->Environment();
        const auto& e=*env.CurrentEnv;
        const auto& p=Device.vCameraPosition;
        const auto& f=Device.vCameraDirection;
        const auto& u=Device.vCameraTop;
        const auto& r=Device.vCameraRight;
        auto sun=e.sun_dir;sun.normalize_safe();
        unsigned quality=0;
        const unsigned flags=skyFlags(&quality);
        if(!RCache.get_c("gammaSceneGrade")||!RCache.get_c("gammaSceneLight")){
            GammaLightR4::release();
            return;
        }
        const auto& c=e.sun_color;
        GammaLightR4::Params data={
            {r.x,r.y,r.z,1.f/Device.mProject._11},{u.x,u.y,u.z,1.f/Device.mProject._22},
            {f.x,f.y,f.z,0},{p.x,p.y,p.z,std::clamp(env.wetness_accum,0.f,1.f)},
            {-sun.x,-sun.y,-sun.z,e.fog_density/std::max(10.f,e.fog_distance)},
            {c.x,c.y,c.z,0},{e.hemi_color.x,e.hemi_color.y,e.hemi_color.z,0},
            Device.dwWidth,Device.dwHeight,flags,quality};
        int values[WeatherProfile::Count]{};
        bool profile=GammaPlayActive->profile(GammaPlayActive->self,values,WeatherProfile::Count);
        if(profile)data.light.w=.01f*values[WeatherProfile::Bounce];
        if(flags&GammaLightR4::Water)chooseWaterPlane(data);
        auto* result=GammaLightR4::compute(HW.pDevice,HW.pContext,position,light,data,
            {g_pGameLevel->ObjectSpace.GetStaticModel(),localTriangles});
        if(result&&(data.flags&GammaLightR4::Water))waterFrame=Device.dwFrame;
        HW.pContext->PSGetShaderResources(44,1,&saved);
        HW.pContext->PSSetShaderResources(44,1,&result);
        bound=true;
        hdrThisFrame=(flags&GammaLightR4::Hdr)!=0;
        if(auto* target=highlightTarget(hdrThisFrame&&(flags&2)?HW.pDevice:nullptr,data.w,data.h,Device.dwFrame)){
            const float empty[4]={};
            HW.pContext->ClearRenderTargetView(target,empty);
            RCache.set_RT(target,2);
            withHighlights=true;
        }
        if(result&&(flags&GammaLightR4::Contact))contactFrame=Device.dwFrame;
        Vec grade={1,1,1,0};
        if(hdrThisFrame&&(flags&1)&&profile){
            grade.x=std::exp2(.01f*values[WeatherProfile::Exposure]);
            grade.y=.01f*values[WeatherProfile::Contrast];
            grade.z=.01f*values[WeatherProfile::Saturation];
        }
        RCache.set_c("gammaSceneGrade",grade.x,grade.y,grade.z,hdrThisFrame?1.f:0.f);
        RCache.set_c("gammaSceneLight",result?1.f:0.f,float(data.w),float(data.h),0.f);
    }
    ~LightBinding(){
        if(withHighlights)RCache.set_RT(nullptr,2);
        if(bound){HW.pContext->PSSetShaderResources(44,1,&saved);if(saved)saved->Release();}
    }
};
static void combine(ID3D11ShaderResourceView* position){
    if(!GammaPlayActive||!g_pGameLevel||RImplementation.currentViewPort!=MAIN_VIEWPORT||
        !strstr(Core.Params,"-gamma_scatter")||Device.mProject._11<=0||Device.mProject._22<=0)return;
    const auto& p=Device.vCameraPosition;
    const auto& f=Device.vCameraDirection;
    const auto& u=Device.vCameraTop;
    const auto& r=Device.vCameraRight;
    View v={{r.x,r.y,r.z,1.f/Device.mProject._11},{u.x,u.y,u.z,1.f/Device.mProject._22},
        {f.x,f.y,f.z,0},{p.x,p.y,p.z,0},{1,1,1,0},Device.fTimeDelta,0,0,Device.dwFrame,contactFrame==Device.dwFrame};
    if(g_pGamePersistent&&g_pGamePersistent->m_pGShaderConstants)
        v.aim=std::clamp(g_pGamePersistent->m_pGShaderConstants->hud_params.x,0.f,1.f);
    using W=WeatherProfile;
    int profile[W::Count]{};
    if(GammaPlayActive->profile(GammaPlayActive->self,profile,W::Count)){
        auto read=[&](int i){return .01f*float(std::clamp(profile[i],W::schema[i][0],W::schema[i][1]));};
        v.grade={std::exp2(read(W::Exposure)),read(W::Contrast),read(W::Saturation),read(W::Bloom)};
        v.bounce=read(W::Bounce);
    }
    if(hdrThisFrame)v.grade.x=v.grade.y=v.grade.z=1.f;
    render(HW.pDevice,HW.pContext,HW.pBaseRT,position,v);
}
}

extern ENGINE_API float psHUD_FOV;
namespace GammaFrame12 {
bool loadLevel();
GammaDetail12::Field* groundCover();
void loadSky();
static bool send(const Params& p,bool hdr,const void* data,unsigned pitch,const void* depth,unsigned zPitch){
    auto* host=GammaPlayActive;
    if(!host||!host->wantsFrame(host->self))return false;
    GammaPlay::Camera camera={p.eye.x,p.eye.y,-p.eye.z,p.forward.x,p.forward.y,-p.forward.z,
        p.up.x,p.up.y,-p.up.z,1/p.up.w,unsigned(hdr)};
    host->frame(host->self,data,p.w,p.h,pitch,false,&camera,depth,zPitch);
    return true;
}
static bool submitWorld(bool directOnly){
    if(!GammaPlayActive||RImplementation.currentViewPort!=MAIN_VIEWPORT||!g_pGameLevel||!g_pGamePersistent)return false;
    const auto mode=controls();
    if(!mode.distance){
        if(report().frames||report().error)render(nullptr,View{},{});
        return false;
    }
    auto& env=g_pGamePersistent->Environment();
    const auto& e=*env.CurrentEnv;
    const auto& p=Device.vCameraPosition;
    const auto& f=Device.vCameraDirection;
    const auto& u=Device.vCameraTop;
    const auto& r=Device.vCameraRight;
    auto sun=e.sun_dir;sun.normalize_safe();
    unsigned quality=0;
    const unsigned flags=GammaPostR4::skyFlags(&quality);
    auto& c=e.sun_color;
    Params data={{r.x,r.y,r.z,1.f/Device.mProject._11},{u.x,u.y,u.z,1.f/Device.mProject._22},
        {f.x,f.y,f.z,Device.fTimeGlobal},{p.x,p.y,p.z,std::clamp(env.wetness_accum,0.f,1.f)},
        {-sun.x,-sun.y,-sun.z,e.fog_density/std::max(10.f,e.fog_distance)},
        {c.x,c.y,c.z,e.sky_rotation},{e.hemi_color.x,e.hemi_color.y,e.hemi_color.z,0},
        Device.dwWidth,Device.dwHeight,flags,quality};
    using W=GammaPostR4::WeatherProfile;
    int values[W::Count]{};
    Vec curve={1,1,1,.25f};
    if(GammaPlayActive->profile(GammaPlayActive->self,values,W::Count)){
        if(flags&1)curve={std::exp2(.01f*values[W::Exposure]),.01f*values[W::Contrast],.01f*values[W::Saturation],0};
        curve.w=values[W::Bloom]*.01f;
    }
    View view={data,{e.fog_color.x,e.fog_color.y,e.fog_color.z,e.weight},curve,mode,Device.dwFrame,
        GammaPlayActive->needsDepth(GammaPlayActive->self),loadLevel,send};
    if(GammaPlayActive->surface && GammaPlayActive->surface(GammaPlayActive->self,&view.hostQueue,nullptr,nullptr,0,nullptr)){
        view.authored=GammaPlayActive->scene;
        view.present=[](const Params& p,bool hdr,void* color,void* depth){
            auto* host=GammaPlayActive;
            GammaPlay::Camera camera={p.eye.x,p.eye.y,-p.eye.z,p.forward.x,p.forward.y,-p.forward.z,
                p.up.x,p.up.y,-p.up.z,1/p.up.w,unsigned(hdr)};
            camera.sceneRevision=host->scene?host->scene->revision:0;
            return host->surface(host->self,nullptr,color,depth,(uint64_t(p.w)<<32)|p.h,&camera);
        };
    }
    view.weather={e.rain_density,e.wind_direction,e.wind_velocity,GammaPostR4::environment().ripples};
    for(int i=0;i<2;i++)if(env.Current[i])view.sky[i]=env.Current[i]->sky_texture_name.c_str();
    view.reloadSky=loadSky;
    view.cover=groundCover();view.coverDistance=GammaPlayActive->coverDistance;
    view.gather=gatherSkins;view.readSkin=readSkin;
    if(g_pGamePersistent->m_pGShaderConstants&&mode.hands){
        float aim=std::clamp(g_pGamePersistent->m_pGShaderConstants->hud_params.x,0.f,1.f);
        view.camera.quality|=unsigned(aim*1000.f+.5f)<<8;
    }
    Fmatrix hud;
    hud.build_projection(psHUD_FOV,Device.fASPECT,HUD_VIEWPORT_NEAR,e.far_plane);
    view.hudScale=hud._22/Device.mProject._22;
    view.ready=[](){return GammaPlayActive&&GammaPlayActive->wantsFrame(GammaPlayActive->self);};
    if(directOnly&&!view.present)return false;
    if(!render(view.present?nullptr:HW.m_pAdapter,view,
        {g_pGameLevel->ObjectSpace.GetStaticModel(),GammaPostR4::localTriangles}))return false;
    const auto coverReport=report();
    GammaPlayActive->coverDraws=coverReport.coverDraws;
    GammaPlayActive->coverInstances=coverReport.coverInstances;
    acknowledge(view,flags&31);
    return true;
}
bool renderWorld(){return submitWorld(false);}
bool drawLevel12(){
    if(!GammaPlayActive||!GammaPlayActive->surface||!g_pGameLevel||!g_pGamePersistent||!g_hud||
       !controls().distance||g_pGamePersistent->SceneRenderingBlocked()||g_pGamePersistent->OnRenderPPUI_query())return false;
    void* queue=nullptr;
    if(!GammaPlayActive->surface(GammaPlayActive->self,&queue,nullptr,nullptr,0,nullptr)||!queue)return false;
    // Sector notifications and the spatial light list are gameplay-visible.
    RImplementation.Calculate();
    return submitWorld(true);
}
}
