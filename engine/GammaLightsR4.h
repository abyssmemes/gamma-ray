#pragma once
#include "GammaLightGrid.h"

namespace GammaLighting {
// Preserve authored radiant power in the common file. AXR modulates its
// light colour in display space before linearising it in the accumulator.
inline float encodeChannel(float value){
    // Match the active power law in shaders/r3/srgb.h.
    return std::pow(value,1.f/2.2f);
}
struct Selection {
    Mask active{},shadow{};
    static constexpr unsigned maxShadow=4;
    static void mark(Mask& mask,unsigned id){mask.bits[id/32]|=1u<<(id%32);}
    Selection next(const Grid& grid,float x,float y,float z)const{
        Selection out;
        float score[maxShadow]{};
        unsigned ranked[maxShadow]{};
        for(unsigned i=0;i<grid.count;i++){
            const auto& p=grid.points[i];
            if(!p.power||!(p.red+p.green+p.blue>0))continue;
            const float dx=p.x-x,dy=p.y-y,dz=p.z-z;
            float q=dx*dx+dy*dy+dz*dz;
            float range=p.radius+(active.has(i)?168:144);
            if(q>range*range)continue;
            mark(out.active,i);
            if(p.radius<.5f||q>48*48)continue;
            float importance=p.power*(.2126f*p.red+.7152f*p.green+.0722f*p.blue)*
                std::min(1.f,p.radius*p.radius/(1+q))*(shadow.has(i)?1.25f:1.f);
            unsigned candidate=i;
            for(unsigned j=0;j<maxShadow;j++)if(importance>score[j]){
                std::swap(score[j],importance);std::swap(ranked[j],candidate);
            }
        }
        for(unsigned j=0;j<maxShadow;j++)if(score[j]>0)mark(out.shadow,ranked[j]);
        return out;
    }
};
bool parseR4(Grid& dst,const char* data,unsigned bytes)noexcept;
}
