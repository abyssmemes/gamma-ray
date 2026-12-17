#include "GammaScatterR4.h"
namespace GammaScatterR4 {
static bool includeOne(const DWORD* input,std::string& wrapper,const char* name){
    std::string marker=std::string("#include \"")+name+"\"";
    auto at=wrapper.find(marker);
    if(at==std::string::npos||wrapper.find(marker,at+1)!=std::string::npos)return false;
    includer fs;LPCVOID bytes=nullptr;UINT size=0;
    if(FAILED(fs.Open(D3D_INCLUDE_LOCAL,name,input,&bytes,&size)))return false;
    wrapper.replace(at,marker.size(),(const char*)bytes,size);
    fs.Close(bytes);return true;
}
// Share the shadow and cookie across MSAA subsamples of an additive fog
// slice. Preserve fractional coverage at geometry edges by testing every
// depth sample. The regular opaque and alpha-tested passes are untouched.
static bool prepareVolume(std::string& s){
    const std::string arg=", uint iSample : SV_SAMPLEINDEX";
    const std::string read="_depth = s_position.Load(int3(tc * screen_res.xy, 0), iSample).z;";
    const std::string mask="occ *= _depth < Postc.z ? 0.0f : 1.0f;";
    const auto a=s.find(arg),b=s.find(read),c=s.find(mask);
    if(a==std::string::npos||b==std::string::npos||c==std::string::npos||!(a<b&&b<c)||
       s.find("iSample",b+read.size())!=std::string::npos)return false;
    s.replace(c,mask.size(),"\n#ifndef USE_MSAA\n"+mask+"\n#endif\n");
    s.replace(b,read.size(),R"(
        float gammaCoverage=0;
        int2 gammaPixel=clamp(int2(tc*screen_res.xy),int2(0,0),int2(screen_res.xy)-1);
        [unroll] for(int k=0;k<MSAA_SAMPLES;k++){
            float zSample=s_position.Load(gammaPixel,k).z;
            gammaCoverage+=(zSample<=SKY_EPS || zSample>=Postc.z)?1.0:0.0;
        }
        occ*=gammaCoverage*(1.0/MSAA_SAMPLES);
    )");
    s.erase(a,arg.size());
    return true;
}
static bool prepareDirect(const DWORD* input,std::string& wrapper){
    if(wrapper.find("#include \"accum_volumetric.ps\"")!=std::string::npos&&
       wrapper.find("#undef MSAA_OPTIMIZATION")==std::string::npos)
        return includeOne(input,wrapper,"accum_volumetric.ps")&&prepareVolume(wrapper);
    bool expanded=false;
    for(const char* file:{"accum_sun.ps","accum_sun_near.ps","accum_sun_far.ps",
        "accum_omni_normal.ps","accum_omni_transluent.ps","accum_omni_unshadowed.ps",
        "accum_spot_fullsize.ps","accum_spot_normal.ps","accum_spot_unshadowed.ps"}){
        if(includeOne(input,wrapper,file)){expanded=true;break;}
    }
    if(!expanded)return false;
    if(wrapper.find("#include \"accum_base.ps\"")!=std::string::npos&&!includeOne(input,wrapper,"accum_base.ps"))return false;
    const bool point=wrapper.find("plight_local")!=std::string::npos;
    const auto at=wrapper.find(point?"plight_local":"plight_infinity");
    const auto end=wrapper.find(';',at);
    if(at==std::string::npos||end==std::string::npos||wrapper.find("gbuffer_load_data")==std::string::npos||
       wrapper.find("gammaSurface")!=std::string::npos)return false;
    const char* axis=point?"Ldynamic_pos.xyz-_P.xyz":"-Ldynamic_dir.xyz";
    const char* falloff=point?"SRGBToLinear(saturate(1-dot(Ldynamic_pos.xyz-_P.xyz,Ldynamic_pos.xyz-_P.xyz)*Ldynamic_pos.w))":"1";
    wrapper.insert(end+1,std::string("\n float3 gammaDx=ddx(_N.xyz),gammaDy=ddy(_N.xyz);\n")+
        " light.rgb=gammaSurface(light.rgb,SRGBToLinear(_C.rgb),_C.a,_P.xyz,_N.xyz,"+
        axis+",rain_params.y*saturate(_N.w*2),dot(m_inv_V[1].xyz,_N.xyz),"
        " abs(m-MAT_FLORA)<=MAT_FLORA_ELIPSON?1:0,"+falloff+
        ",min(.055,.12*(dot(gammaDx,gammaDx)+dot(gammaDy,gammaDy))));\n");
    if(!point){
        const auto atLight=wrapper.find("light.rgb=gammaSurface");
        wrapper.insert(wrapper.find(';',atLight)+1,
            "\n light.rgb*=gammaCloudTransmission(eye_position.xyz+mul((float3x3)m_inv_V,_P.xyz),-L_sun_dir_w);\n");
    }
    wrapper.insert(0,
#include "GammaSurfaceR4.inc"
    );
    return true;
}
static bool prepare(const DWORD* input,UINT length,std::string& result){
    std::string wrapper(reinterpret_cast<const char*>(input),length);
    if(wrapper.find("Texture2D\ts_clouds0")!=std::string::npos){
        const auto signature=wrapper.find("main(v2p I )");
        const auto mix=wrapper.find("I.color * (s0 + s1)");
        if(signature==std::string::npos||mix==std::string::npos||wrapper.find("gammaDome")!=std::string::npos)return false;
        const auto end=wrapper.find(';',mix);
        const std::string output="float4(rgb.rgb, rgb.a)";
        const auto alpha=wrapper.find(output,end);
        if(signature>=mix||end==std::string::npos||alpha==std::string::npos)return false;
        // Enhanced tonemap consumes only RGB and clears low.a. Preserve cloud optical coverage.
        wrapper.replace(alpha,output.size(),"float4(rgb.rgb, saturate(mix.a))");
        wrapper.insert(end+1,R"(
        uint gammaW,gammaH;gammaDome.GetDimensions(gammaW,gammaH);
        if(gammaW==512&&gammaH==512){
            float3 v=float3(gammaPixel.xy*pos_decompression_params.zw-pos_decompression_params.xy,1);
            float3 ray=normalize(mul((float3x3)m_inv_V,v));
            float2 uv=.5+.5*ray.xz/(1+max(0,ray.y));
            float3 layer=gammaDome.SampleLevel(smp_base,uv,0).rgb*step(0,ray.y);
            float a=saturate(dot(ray,-L_sun_dir_w));
            float phase=.46+.37*a*a+1.23*pow(a,12);
            float3 light=(layer.x+L_sun_color.rgb*phase*layer.y)/max(.015,layer.z);
            float3 diffuse=max(0.0,mix.rgb);
            float3 shaped=I.color.rgb*light;
            // The native weather profile already includes a sky colour.
            // Retain diffuse skylight under dense clouds at low sun elevation.
            float amount=saturate(layer.z)*smoothstep(.005,.14,ray.y);
            mix=float4(lerp(diffuse,shaped,.46),min(.58,lerp(saturate(mix.a),amount,.74)));
        }
)");
        wrapper.replace(signature,strlen("main(v2p I )"),"main(v2p I,float4 gammaPixel:SV_Position)");
        wrapper.insert(0,"Texture2D<float4> gammaDome:register(t46);\n");
        result.swap(wrapper);return true;
    }
    if(wrapper.find("main ( p_Rain I )")!=std::string::npos){
        const std::string gain="rL *= 3.0f + (1.0 - HemiFactor) * 15.0f;";
        const std::string alpha="N0.w * ssfx_rain_setup.x";
        const auto a=wrapper.find(gain),b=wrapper.find(alpha);
        if(a==std::string::npos||b==std::string::npos||a>=b)return false;
        wrapper.replace(b,alpha.size(),alpha+"*gammaRainVisibility");
        wrapper.replace(a,gain.size(),R"(
        float3 gammaLocal=max(rL,0);
        gammaRainVisibility=max(gammaRainVisibility,saturate(2*max(gammaLocal.r,max(gammaLocal.g,gammaLocal.b))));
        rL*=1.5+1.5*HemiFactor;
)");
        const auto anchor=wrapper.find("float2 PosTc");
        if(anchor==std::string::npos)return false;
        wrapper.insert(anchor,"float gammaRainVisibility=saturate(1.4*HemiFactor+.22*length(L_sun_color.rgb));\n");
        result.swap(wrapper);return true;
    }
    if(wrapper.find("#include \"accum_")!=std::string::npos){
        if(!prepareDirect(input,wrapper))return false;
        result.swap(wrapper);return true;
    }
    const bool water=wrapper.find("#include \"water.ps\"")!=std::string::npos;
    const char* marker=water?"#include \"water.ps\"":"#include \"combine_1.ps\"";
    const auto at=wrapper.find(marker);
    if(at==std::string::npos||wrapper.find(marker,at+1)!=std::string::npos)return false;
    includer fs;
    LPCVOID bytes=nullptr;UINT size=0;
    if(FAILED(fs.Open(D3D_INCLUDE_LOCAL,water?"water.ps":"combine_1.ps",input,&bytes,&size)))return false;
    std::string body(static_cast<const char*>(bytes),size);
    fs.Close(bytes);
    if(water){
        if(!injectWater(body))return false;
    }else if(!inject(body))return false;
    wrapper.replace(at,strlen(marker),body);
    result.swap(wrapper);
    return true;
}
}
