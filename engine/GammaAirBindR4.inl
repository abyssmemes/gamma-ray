#include "../../xrEngine/GammaAirApi.h"
#include "GammaVolumeHostR4.inl"
void GammaReleaseVolume(){GammaCloudsR4::release();GammaVolumeR4::host()=GammaVolumeR4::Host{};}
namespace GammaAtlasR4 {bool sheltered();Fvector4 lowMist();}
static void bindGammaAir(){
    if(!strstr(Core.Params,"-gamma_scatter"))return;
    GammaAirApi::Frame f{};
    GammaAirApi::frameV2(f);
    const bool interior=GammaAtlasR4::sheltered();
    const bool lamp=GammaAirApi::hasTorch()||strstr(Core.Params,"-gamma_zone_tour");
    RCache.set_c("gammaLocalCount",float(f.count),GammaVolumeR4::host().valid?1.f:0.f,f.walls.x,interior?(lamp?2.f:1.f):0.f);
    const auto mist=GammaAtlasR4::lowMist();
    RCache.set_c("gammaLowMist",mist.x,mist.y,interior?0.f:mist.z,mist.w);
    if(!f.count&&!f.walls.x)return;
    auto upload=[](const char* key,const GammaAirApi::Row* rows,unsigned count){
        for(unsigned i=0;i<count;i++){
            const auto& r=rows[i];
            RCache.set_ca(key,i,r.x,r.y,r.z,r.w);
        }
    };
    upload("gammaLocalSphere",f.p,f.count);
    upload("gammaLocalMaterial",f.media,f.count);
    upload("gammaLocalMin",f.low,f.rooms);
    upload("gammaLocalMax",f.high,f.rooms);
}
