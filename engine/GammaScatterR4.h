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
inline bool injectWater(std::string& text){
    const std::string rain="basenormal += float3(Ripples, 0) * is_raining;";
    const std::string spec="acc += spec * water_shadows;";
    auto a=text.find(rain),b=text.find(spec);
    if(a==std::string::npos||b==std::string::npos||a>=b||text.find("gammaRainSlopes")!=std::string::npos||
       text.find("SSFX_get_depth")==std::string::npos||text.find("rain_cover")==std::string::npos)return false;
    // Only the material knows the actual rippled normal. Reject a different
    // plane and leave refraction, Fresnel and fog in the stock water path.
    const auto boundary=text.find("// Fresnel");
    text.replace(b,spec.size(),R"(
    float3 gammaGlint=gammaWaterLight(vreflect,-L_sun_dir_w,L_sun_color.rgb,
        gammaWaterUV(gammaSurface,timers.x),gammaFootprint,water_shadows*gammaCloudTransmission(w_s+eye_position.xyz,-L_sun_dir_w),rain_params.x);
    float gammaSunFade=smoothstep(.01,.06,-L_sun_dir_w.y)*(1-smoothstep(.16,.34,-L_sun_dir_w.y));
    // Filter the narrow stock lobe by the normal variation over a pixel.
    float3 gx=ddx(Nf),gy=ddy(Nf);
    float variance=min(.018,.11*(dot(gx,gx)+dot(gy,gy)));
    float power=rcp(1./512+variance);
    float ndh=saturate(abs(dot(normalize(v2point+L_sun_dir_w),Nf)));
    float3 filtered=L_sun_color.rgb*pow(ndh,power)*(power/512.)*G_SSR_WATER_SPECULAR;
    float3 glints=filtered*water_shadows*(1-.62*gammaSunFade)+gammaGlint*max(0,G_SSR_WATER_SPECULAR/6.0);
    // Keep hue as the water pass approaches the display ceiling.
    float peak=max(glints.r,max(glints.g,glints.b));
    float room=max(.05,1-max(acc.r,max(acc.g,acc.b)));
    acc+=glints*(room/(room+peak));
)");
    if(boundary>a&&boundary<b)text.insert(boundary,R"(
#ifndef USE_MSAA
    if(Pv.z>.18&&Pv.z<32){
        float2 gammaUv=PosTc+clamp(N_Scr,-.025,.025)*.33;
        float4 gammaHit=gammaWaterRays.SampleLevel(smp_linear,gammaUv,0);
        float gammaWeight=(1-smoothstep(.025,.095,abs(gammaHit.w/Pv.z-1)))*(1-smoothstep(20,32,Pv.z));
        float3 gammaReflection=pow(saturate(gammaHit.rgb/(1+gammaHit.rgb)),1./2.2);
        reflection=lerp(reflection,gammaReflection,.74*gammaWeight);
    }
#endif
    )");
    text.replace(a,rain.size(),R"(
    float2 gammaSurface=w_s.xz+eye_position.xz;
    float gammaFootprint=max(length(ddx(gammaSurface)),length(ddy(gammaSurface)));
    float gammaRain=saturate(rain_params.x)*rain_cover;
    float2 gammaRings=gammaRainSlopes(gammaSurface,timers.x,gammaRain,length(Pv),gammaFootprint);
    basenormal.xy+=(1+gammaWeatherOptics.y)*(Ripples*is_raining*rain_cover+.081*gammaRings*max(0,G_SSR_WATER_RAIN/1.25));
    basenormal.xy*=1-.72*smoothstep(.08,.65,gammaFootprint);
)");
    text.insert(0,
#include "GammaWaterR4.inc"
    );
    return true;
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
        // Interior cells have their own vertical datum. Reconstruct local
        // air from linear surface light instead of evaluating outdoor fog
        // at a world-space altitude more than 100 m below the marsh.
        "if(!ao_debug() && gammaLocalCount.w>0 && P.z>0){\n"
        " float3 fill=float3(.022,.030,.039)*SRGBToLinear(saturate(D.rgb))*saturate(occ.rgb);\n"
        " float3 localRGB=max(0,SRGBToLinear(color))+fill;\n"
        // Finite cone, evaluated up to the first visible surface. This is
        // a diffuse fill and air term for the player's existing torch.
        " if(gammaLocalCount.w>1.5){\n"
        "  float d=max(.05,length(P.xyz));float3 ray=P.xyz/d;\n"
        "  float cone=smoothstep(.78,.98,ray.z)*(.48+.52*smoothstep(.965,.999,ray.z));\n"
        "  float falloff=1-smoothstep(1,19,d);float wrap=saturate(.12-.88*dot(ray,N.xyz));\n"
        "  float3 beam=cone*float3(.86,.93,1);\n"
        "  localRGB+=beam*(SRGBToLinear(saturate(D.rgb))*wrap*falloff*falloff*2.8+.016*(1-exp(-.27*d)));\n"
        " }\n"
        " float mist=1-exp(-.014*min(length(P.xyz),90.0));\n"
        " color=LinearTosRGB(lerp(localRGB,float3(.010,.014,.018),mist));skyblend=0;\n"
        "}else if(!ao_debug() && fog>0 && P.z>0){\n"
        " float3 gammaExtra=gammaFogLight(P.xyz,fog,m_inv_V[1].xyz,-L_sun_dir_w.y,L_sun_color.rgb,fog_color.rgb);\n"
        " [branch]if(gammaLocalCount.y>0)gammaExtra=gammaVolumeLight(gammaExtra,eye_position.xyz,"
        " mul((float3x3)m_inv_V,P.xyz),L_sun_color.rgb,fog_color.rgb,smp_rtlinear);\n"
        " color=LinearTosRGB(SRGBToLinear(color)+gammaExtra);\n"
        "}\n"
        "[branch]if(!ao_debug() && gammaLowMist.z>0 && P.z>0){\n"
        " float3 path=mul((float3x3)m_inv_V,P.xyz);\n"
        " float veil=gammaFloodplain(eye_position.xyz,path);\n"
        " float3 haze=max(fog_color.rgb*float3(.91,1.03,1.02),L_ambient.rgb*1.8);\n"
        " color=lerp(color,haze,veil);\n"
        "}\n"
        "[branch]if(!ao_debug() && gammaLocalCount.x>0 && P.z>0){\n"
        " float3 worldRay=mul((float3x3)m_inv_V,P.xyz);\n"
        " color=LinearTosRGB(gammaLocalLight(SRGBToLinear(color),eye_position.xyz,worldRay,"
        " SRGBToLinear(max(L_ambient.rgb,fog_color.rgb))+.12*L_sun_color.rgb));\n"
        "}\n");
    // Insert the light correction while the opaque surface is still linear.
    const std::string encode="color = LinearTosRGB(color);";
    const auto linear=text.find(encode);
    if(linear!=std::string::npos&&text.find("I.pos2d")!=std::string::npos){
        text.insert(linear,R"(
#ifndef USE_MSAA
        [branch]if(gammaSceneLight.x>0&&P.z>.45&&P.z<40&&!ao_debug()){
            int2 gp=int2(I.pos2d.xy);
            int2 gs=gp>>1;
            float4 gd=0;
            float gw=0;
            [unroll] for(int gi=0;gi<4;gi++){
                int2 gq=gs+int2(gi&1,gi>>1);
                float4 tap=gammaSceneRadiance.Load(int3(gq,0));
                float2 kernel=1-.5*abs(float2(gp-2*gq));
                float z=s_position.Load(int3(gq*2,0)).z;
                float weight=(1-smoothstep(.008,.052,abs(z/P.z-1)))*kernel.x*kernel.y*step(.001,tap.a);
                gd+=tap*weight;gw+=weight;
            }
            if(gw>.001){
                gd/=gw;
                color=max(0,color-hdiffuse.rgb*(1-gd.a)+gd.rgb);
            }
        }
#endif
        )");
    }
    // Preserve exposed scene-linear intensity separately from R4's encoded
    // high buffer, which is reused as a distortion target after bloom.
    const auto semantic=text.find("SV_Target1");
    if(semantic==std::string::npos)return false;
    const auto member=text.find(';',semantic);
    if(member==std::string::npos)return false;
    text.insert(member+1,"\n#ifndef USE_MSAA\nfloat4 gammaHighlights : SV_Target2;\n#endif\n");
    const auto tone=text.find(call);
    text.insert(tone+sizeof(call)-1,R"(
#ifndef USE_MSAA
    o.gammaHighlights=0;
    [branch]if(gammaSceneGrade.w>0&&!ao_debug()){
        float3 sceneLinear=max(0,SRGBToLinear(color))*max(0,tm_scale)*gammaSceneGrade.x;
        o.gammaHighlights=float4(min(sceneLinear,256),1);
        o.low.rgb=LinearTosRGB(gammaSceneFilm(sceneLinear));
        o.high.rgb=LinearTosRGB(sceneLinear)/def_hdr;
    }
#endif
    )");
    text.insert(0,shader());
    return true;
}
}
