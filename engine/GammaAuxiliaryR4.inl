// Included by r4.cpp. Native frame synchronization belongs to the GRE queue.
#include "../../xrEngine/GammaPlay.h"

namespace GammaLevelResidency {
static void reportAux(CRender& renderer,const char* phase){
    if(!GammaPlayActive)return;
    unsigned events=0;
    for(auto* query:renderer.q_sync_point)events+=query!=nullptr;
    unsigned colors=0,depths=0;
    for(const auto& vp:HW.viewPortsRTZB){
        colors+=vp.second.baseRT!=nullptr;
        depths+=vp.second.baseZB!=nullptr;
    }
    Msg("* GRE auxiliary: %s events=%u fluid=%u colorViews=%u depthViews=%u",phase,events,
        unsigned(FluidManager.GammaReady()),colors,depths);
}

void ensureEvents(CRender& renderer){
    if(renderer.q_sync_point[0])return;
    D3D_QUERY_DESC desc={};
    desc.Query=D3D_QUERY_EVENT;
    renderer.q_sync_count=0;
    for(u32 i=0;i<HW.Caps.iGPUNum;++i)
        R_CHK(HW.pDevice->CreateQuery(&desc,&renderer.q_sync_point[i]));
    HW.pContext->End(renderer.q_sync_point[0]);
    reportAux(renderer,"sync");
}

void ensureFluid(){
    if(FluidManager.GammaReady()||!RImplementation.o.volumetricfog)return;
    FluidManager.Initialize(70,70,70);
    FluidManager.SetScreenSize(Device.dwWidth,Device.dwHeight);
    reportAux(RImplementation,"volume");
}
}
