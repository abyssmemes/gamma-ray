// Embedded R4 keeps the lightweight controller on the native path. Build
// the old GPU pipeline only at a consumer that needs its surfaces.
namespace GammaLevelResidency {
static bool hasNativeQueue(){
    auto* host=GammaPlayActive;
    void* queue=nullptr;
    return host&&host->surface&&host->surface(host->self,&queue,nullptr,nullptr,0,nullptr)&&queue;
}

static void reportTargets(CRenderTarget& t,const char* phase){
    auto present=[](ref_rt& r){return r&&r->pSurface?1u:0u;};
    unsigned gb=present(t.rt_Position)+present(t.rt_Normal)+present(t.rt_Color)+
                present(t.rt_Accumulator)+present(t.rt_Accumulator_temp)+present(t.rt_MSAADepth);
    unsigned sm=present(t.rt_smap_depth)+present(t.rt_smap_depth_minmax);
    Msg("* GRE targets: %s gbuffer=%u shadows=%u post=%u ready=%u generic=%u capture=%u",phase,gb,sm,
        t.GammaPostSurfaces(),unsigned(t.GammaReady()),present(t.rt_Generic_0),unsigned(t.t_ss_async!=nullptr));
}

bool ensureTargets(CRenderTarget& t){return t.GammaEnsureTargets();}
}

bool CRenderTarget::GammaEnsureTargets(){
    if(gammaReady)return true;
    if(gammaBuilding)return false;
    gammaBuilding=true;
    GammaBuildTargets(gammaSamples);
    gammaReady=true;
    gammaBuilding=false;
    if(GammaPlayActive){
        if(RImplementation.currentViewPort==SECONDARY_WEAPON_SCOPE)
            SwitchViewPort(SECONDARY_WEAPON_SCOPE);
        GammaLevelResidency::reportTargets(*this,"compatibility");
    }
    return true;
}
