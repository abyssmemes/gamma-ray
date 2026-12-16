#pragma once
#include <algorithm>
#include <cmath>

namespace GammaDetail {
// Bits 0..12 are the draw count. 13..14 select complementary coverage,
// 15 is skinning. In a blend the high word contains the 6-bit threshold
// and the 9-bit pose index, with bit 9 reserved for motion rejection.
constexpr unsigned outgoing=0x2000, incoming=0x4000;
constexpr unsigned spare(unsigned items){return std::min(items,2048u);}
inline unsigned coverage(float range,float start,float end){
    if(range<=start)return 0;
    if(range>=end)return 64;
    float t=(range-start)/(end-start);
    return std::clamp(unsigned(64*t*t*(3-2*t)+.5f),1u,63u);
}
struct Band {
    unsigned nearLevel,weight;
};
inline Band modelBand(float projectedSquared){
    if(projectedSquared>324&&projectedSquared<441)
        return {0,coverage(std::sqrt(projectedSquared),18,21)};
    if(projectedSquared>1681&&projectedSquared<2116)
        return {1,coverage(std::sqrt(projectedSquared),41,46)};
    return {};
}
inline unsigned parameters(unsigned runs,unsigned flags,unsigned pose,unsigned side,unsigned weight){
    if(!side)return runs|flags|(pose<<16);
    const unsigned history=pose==65535?512:pose;
    return runs|flags|side|(history<<16)|(weight<<26);
}
}
