// This one translation unit may unwind while parsing malformed input.
// xrCore Release callers receive an error without throwing across the ABI.
#include "GammaAirRuntime.h"
#include "GammaLightsR4.h"
namespace GammaLighting {
bool parseR4(Grid& dst,const char* data,unsigned bytes)noexcept try{
    if(!data||bytes>1024*1024)return false;
    std::istringstream stream(std::string(data,bytes));
    return dst.read(stream);
}catch(const std::exception&){return false;}
}
namespace GammaAirHost {
bool Runtime::configure(const std::string& level,const std::string& bytes)noexcept try{
    Runtime next;
    static_cast<AirLayout&>(next)=AirLayout::parse(bytes);
    unsigned hash=2166136261u;
    for(unsigned char c:level+'\n'+bytes)hash=(hash^c)*16777619u;
    next.revision=hash;
    *this=std::move(next);
    return true;
}catch(const std::exception&){return false;}
}
