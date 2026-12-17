#pragma once
#include "GammaScattering.h"
#include <string>
namespace GammaScatterR4 {
inline const std::string& shader(){
    static const auto source=[](){
        GammaAtmosphere::Table lut;
        std::string text="\nstatic const uint gammaFluxPacked[1024]={";
        auto pack=[](float v){return unsigned(std::clamp(v,0.f,1.f)*65535+.5f);};
        for(auto& row:lut.values){
            text+="\n";
            for(auto e:row)text+=std::to_string(pack(e.up)|(pack(e.down)<<16))+"u,";
        }
        text.pop_back();
        text+="};\n";
        text+=
#include "GammaScatterR4.inc"
        ;
        return text;
    }();
    return source;
}
// Only patch a recognised opaque combine. Unknown overrides stay intact.
// The complete expanded source participates in the renderer's CRC.
inline bool inject(std::string& text){
    constexpr char call[]="tonemap(o.low, o.high, color, tm_scale);";
    const auto at=text.find(call);
    if(at==std::string::npos||text.find(call,at+1)!=std::string::npos||
       text.find("SSFX_HEIGHT_FOG")==std::string::npos||
       text.find("ao_debug()")==std::string::npos||text.find("gammaFogLight(")!=std::string::npos)return false;
    text.insert(at,
        "if(!ao_debug() && fog>0 && P.z>0){\n"
        " float3 gammaExtra=gammaFogLight(P.xyz,fog,m_inv_V[1].xyz,-L_sun_dir_w.y,L_sun_color.rgb,fog_color.rgb);\n"
        " [branch]if(gammaLocalCount.y>0)gammaExtra=gammaVolumeLight(gammaExtra,eye_position.xyz,"
        " mul((float3x3)m_inv_V,P.xyz),L_sun_color.rgb,fog_color.rgb,smp_rtlinear);\n"
        " color=LinearTosRGB(SRGBToLinear(color)+gammaExtra);\n"
        "}\n"
        "[branch]if(!ao_debug() && gammaLocalCount.x>0 && P.z>0){\n"
        " float3 worldRay=mul((float3x3)m_inv_V,P.xyz);\n"
        " color=LinearTosRGB(gammaLocalLight(SRGBToLinear(color),eye_position.xyz,worldRay,"
        " SRGBToLinear(max(L_ambient.rgb,fog_color.rgb))+.12*L_sun_color.rgb));\n"
        "}\n");
    text.insert(0,shader());
    return true;
}
}
