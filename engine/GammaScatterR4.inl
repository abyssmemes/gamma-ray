#include "GammaScatterR4.h"
namespace GammaScatterR4 {
static bool prepare(const DWORD* input,UINT length,std::string& result){
    std::string wrapper(reinterpret_cast<const char*>(input),length);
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
