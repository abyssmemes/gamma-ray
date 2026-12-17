#include "../../xrEngine/GammaAirApi.h"
static void bindGammaAir(){
    if(!strstr(Core.Params,"-gamma_scatter"))return;
    GammaAirApi::Frame f{};
    GammaAirApi::frame(f);
    RCache.set_c("gammaLocalCount",float(f.count),0,0,0);
    if(!f.count)return;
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
