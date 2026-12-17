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
static bool prepareDirect(const DWORD* input,std::string& wrapper){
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
    wrapper.insert(0,
#include "GammaSurfaceR4.inc"
    );
    return true;
}
static bool prepare(const DWORD* input,UINT length,std::string& result){
    std::string wrapper(reinterpret_cast<const char*>(input),length);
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
