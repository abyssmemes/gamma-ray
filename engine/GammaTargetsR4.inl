// Only the compatibility world pass uses these textures. Generic menu and
// presentation targets keep their original lifetime, including device resets.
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
    Msg("* GRE targets: %s gbuffer=%u shadows=%u post=%u",phase,gb,sm,t.GammaPostSurfaces());
}

bool ensureTargets(CRenderTarget& t){
    if(t.rt_Position)return true;
    if(!t.rt_Generic_0||t.rt_Generic_0->creationParams.empty())return false;

    // Use the stored primary and secondary descriptors. Device dimensions can
    // already refer to the weapon scope when the first fallback is requested.
    auto views=t.rt_Generic_0->creationParams;
    const auto& options=RImplementation.o;
    const u32 samples=options.dx10_msaa?options.dx10_msaa_samples:1;
    createGBuffer(t,views,samples);
    t.GammaCreatePost(samples);
    if(options.HW_smap){
        const u32 side=options.smapsize;
        t.rt_smap_depth.create(r2_RT_smap_depth,RtCreationParams(side,side,MAIN_VIEWPORT),
                               D3DFORMAT(options.HW_smap_FORMAT));
        if(options.dx10_minmax_sm)
            t.rt_smap_depth_minmax.create(r2_RT_smap_depth_minmax,
                RtCreationParams(side/4,side/4,MAIN_VIEWPORT),D3DFMT_R32F);
    }
    reportTargets(t,"compatibility");
    return t.rt_Position&&t.rt_Color&&t.rt_Accumulator&&(!options.HW_smap||t.rt_smap_depth);
}
}
