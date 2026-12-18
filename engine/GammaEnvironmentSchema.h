#pragma once
#include "GammaVideo.h"
#include <locale>
#include <sstream>
#include <string>

namespace GammaCore {
inline std::string describe(){
    std::ostringstream json;
    json.imbue(std::locale::classic());
    json<<"{\"version\":1,\"weather\":[";
    bool comma=false;
#define FIELD(name,lo,hi,a,b,c,d,e) \
    json<<(comma?",":"")<<"[\"" #name "\","<<lo<<","<<hi<<","<<a<<","<<b<<","<<c<<","<<d<<","<<e<<"]";comma=true;
#include "GammaWeather.inc"
#undef FIELD
    json<<"],\"video\":[";
    using namespace GammaVideo;
    Settings base;
    for(int i=0;i<Count;++i){
        json<<(i?",":"")<<"[\"";
        for(auto p=keys[i];*p;++p)json<<char(*p);
        json<<"\","<<maxima[i]<<","<<base.v[i];
        for(int tier=Settings::Low;tier<=Settings::Ultra;++tier){
            Settings s;
            s.preset(tier);
            json<<","<<s.v[i];
        }
        json<<"]";
    }
    json<<"],\"caps\":[";
    comma=false;
    for(auto v:caps){json<<(comma?",":"")<<v;comma=true;}
    json<<"],\"rows\":[";
    comma=false;
    for(auto v:heights){json<<(comma?",":"")<<v;comma=true;}
    json<<"]}";
    return json.str();
}
}
