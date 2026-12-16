#pragma once
#include <vector>
#include <cmath>

namespace GammaCompute12 {
// Conservative tile summaries. A single protected sample retains the full
// shading rate. Unknown geometry is protected until the producer fills it.
struct Tile {
    float nearest=0,farthest=0;
    bool water=false,foliage=false,hud=false,moving=false;
    bool allowCoarse()const{
        return std::isfinite(farthest)&&nearest>=32&&farthest>=nearest&&farthest<=1.04f*nearest&&
            !water&&!foliage&&!hud&&!moving;
    }
};
inline std::vector<unsigned char> rateMap(const std::vector<Tile>& tiles,unsigned w,unsigned h){
    std::vector<unsigned char> result(size_t(w)*h,0);
    if(!w||!h||tiles.size()!=result.size())return result;
    // 0 and 5 encode 1x1 and 2x2 in the D3D12 R8_UINT rate texture.
    for(unsigned y=1;y+1<h;y++)for(unsigned x=1;x+1<w;x++){
        bool coarse=true;
        const float depth=tiles[size_t(y)*w+x].nearest;
        for(unsigned j=y-1;j<=y+1;j++)
            for(unsigned i=x-1;i<=x+1;i++){
                const auto& sample=tiles[size_t(j)*w+i];
                coarse&=sample.allowCoarse()&&sample.nearest>=depth*.95f&&sample.farthest<=depth*1.05f;
            }
        if(coarse)result[size_t(y)*w+x]=5;
    }
    return result;
}
}
