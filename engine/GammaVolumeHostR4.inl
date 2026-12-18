// Shared across direct light and combine translation units via an inline
// function-local static. A target reset releases the deferred context too.
#include "GammaVolumeR4.h"
#include "GammaCloudsR4.h"
#include "GammaPostR4.h"
namespace GammaVolumeR4 {
inline GammaCloudsR4::Output sky(){
    if(!g_pGamePersistent||!g_pGameLevel||!GammaPostR4::environment().clouds)return {};
    const auto& env=*g_pGamePersistent->Environment().CurrentEnv;
    Fvector wind;wind.setHP(-env.wind_direction,0).mul(std::clamp(env.wind_velocity,0.f,20.f));
    auto eye=Device.vCameraPosition,sun=env.sun_dir;sun.normalize_safe();
    return GammaCloudsR4::update(HW.pDevice,HW.pContext,
        {eye.x,eye.z,eye.y,Device.fTimeGlobal,-sun.x,-sun.y,-sun.z,
         std::clamp(env.clouds_color.w,0.f,1.f),wind.x,wind.z});
}
struct SkyBinding {
    ID3D11ShaderResourceView* saved[2]{};
    bool bound=false;
    SkyBinding(){
        if(!strstr(Core.Params,"-gamma_scatter"))return;
        auto out=sky();
        HW.pContext->PSGetShaderResources(46,2,saved);
        ID3D11ShaderResourceView* pair[]={out.dome,out.shadow};
        HW.pContext->PSSetShaderResources(46,2,pair);
        bound=true;
    }
    ~SkyBinding(){
        if(!bound)return;
        HW.pContext->PSSetShaderResources(46,2,saved);
        for(auto* view:saved)if(view)view->Release();
    }
};
struct Host {
    Field field;
    bool tried=false,ready=false,valid=false;
    UINT stamp=0;
    void update(const Fmatrix* projection,ID3D11ShaderResourceView* shadow,const Fvector* axis=nullptr){
        const auto settings=GammaPostR4::environment();
        if(!settings.multiple){valid=false;stamp=Device.dwFrame;return;}
        if(!tried){
            tried=true;ready=field.init(HW.pDevice);
            if(!ready){field=Field{};Msg("! Gamma: near scatter unavailable, using the far LUT");}
        }
        valid=false;
        if(!ready||!g_pGamePersistent)return;
        const auto& env=*g_pGamePersistent->Environment().CurrentEnv;
        auto eye=Device.vCameraPosition;
        Params p{};
        p.camera={eye.x,eye.z,eye.y,Device.fTimeGlobal};
        Fvector sun=axis?*axis:env.sun_dir;sun.normalize_safe();
        p.sun={-sun.x,-sun.y,-sun.z,projection&&shadow?1.f:0.f};
        if(projection)memcpy(p.shadow,projection,sizeof p.shadow);
        float density=std::clamp(env.fog_density,0.f,1.f);
        p.air={-std::log(std::max(.001f,1-density))/std::max(10.f,env.fog_distance),
            env.lowland_fog_height,std::clamp(env.lowland_fog_density,0.f,1.f),std::clamp(env.rain_density,0.f,1.f)};
        Fvector wind;wind.setHP(-env.wind_direction,0).mul(env.wind_velocity);
        p.wind={wind.x,wind.z,std::clamp(env.clouds_color.w,0.f,1.f),0};
        GammaAirApi::Frame data{};GammaAirApi::frameV2(data);p.local(data);
        p.walls.z=settings.cloudShade-0.68f;
        p.walls.w=settings.falloff;
        stamp=Device.dwFrame;valid=field.update(HW.pContext,p,shadow,sky().shadow);
    }
};
inline Host& host(){static Host h;return h;}
struct Binding {
    ComPtr<ID3D11ShaderResourceView> saved;
    bool bound=false;
    Binding(){
        if(!strstr(Core.Params,"-gamma_scatter"))return;
        auto& h=host();
        if(!h.valid||h.stamp!=Device.dwFrame)h.update(nullptr,nullptr);
        const auto cloud=sky();
        GammaPostR4::recordSky((cloud.dome?1u:0u)|(cloud.shadow?2u:0u)|(h.valid?4u:0u));
        if(!h.valid)return;
        HW.pContext->PSGetShaderResources(45,1,&saved);
        HW.pContext->PSSetShaderResources(45,1,h.field.read[0].GetAddressOf());
        bound=true;
    }
    ~Binding(){
        if(bound){
            HW.pContext->PSSetShaderResources(45,1,saved.GetAddressOf());
            host().valid=false;
        }
    }
};
}
