#include "../../xrEngine/GammaPlay.h"
#include "GammaPostR4.h"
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
static void combine(ID3D11ShaderResourceView* position){
    if(!GammaPlayActive||!g_pGameLevel||RImplementation.currentViewPort!=MAIN_VIEWPORT||
        !strstr(Core.Params,"-gamma_scatter")||Device.mProject._11<=0||Device.mProject._22<=0)return;
    const auto& p=Device.vCameraPosition;
    const auto& f=Device.vCameraDirection;
    const auto& u=Device.vCameraTop;
    const auto& r=Device.vCameraRight;
    View v={{r.x,r.y,r.z,1.f/Device.mProject._11},{u.x,u.y,u.z,1.f/Device.mProject._22},
        {f.x,f.y,f.z,0},{p.x,p.y,p.z,0},{1,1,1,0},Device.fTimeDelta,0,0,Device.dwFrame};
    if(g_pGamePersistent&&g_pGamePersistent->m_pGShaderConstants)
        v.aim=std::clamp(g_pGamePersistent->m_pGShaderConstants->hud_params.x,0.f,1.f);
    using W=WeatherProfile;
    int profile[W::Count]{};
    if(GammaPlayActive->profile(GammaPlayActive->self,profile,W::Count)){
        auto read=[&](int i){return .01f*float(std::clamp(profile[i],W::schema[i][0],W::schema[i][1]));};
        v.grade={std::exp2(read(W::Exposure)),read(W::Contrast),read(W::Saturation),read(W::Bloom)};
        v.bounce=read(W::Bounce);
    }
    render(HW.pDevice,HW.pContext,HW.pBaseRT,position,v);
}
}
