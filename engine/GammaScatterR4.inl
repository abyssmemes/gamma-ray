#include "GammaScatterR4.h"
namespace GammaScatterR4 {
static bool prepare(const DWORD* input,UINT length,std::string& result){
    const char marker[]="#include \"combine_1.ps\"";
    std::string wrapper(reinterpret_cast<const char*>(input),length);
    const auto at=wrapper.find(marker);
    if(at==std::string::npos||wrapper.find(marker,at+1)!=std::string::npos)return false;
    includer fs;
    LPCVOID bytes=nullptr;UINT size=0;
    if(FAILED(fs.Open(D3D_INCLUDE_LOCAL,"combine_1.ps",input,&bytes,&size)))return false;
    std::string body(static_cast<const char*>(bytes),size);
    fs.Close(bytes);
    if(!inject(body))return false;
    wrapper.replace(at,sizeof(marker)-1,body);
    result.swap(wrapper);
    return true;
}
}
