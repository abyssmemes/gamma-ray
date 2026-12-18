#pragma once
#include "GammaViewCache.h"
namespace GammaAtlasR4 {
inline float viewDepth(){
    const auto& p=Device.mProject;
    return p._33>1.f&&p._43<0.f?std::clamp(-p._43/(p._33-1.f),1.f,10000.f):10000.f;
}
inline void updateCone(GammaStreaming::ViewCache& cone){
    const auto& d=Device.vCameraDirection;
    cone.set(d.x,d.y,d.z,Device.mProject._11,Device.mProject._22,viewDepth(),Device.fTimeDelta);
}
// Matrix basis and a shared parent sphere. All submeshes pass the same
// visibility test, even when the trunk and the needles use different draws.
struct Stem {
    Fvector4 i,j,k,origin,sphere;
    unsigned batch,offset,leader,cell;
};
static_assert(sizeof(Stem)==96);
struct StandBatch {
    ID3D11Buffer *vb,*ib;
    CTexture* diffuse;
    unsigned start,indices,base,count;
};
extern std::vector<StandBatch> batches;
extern std::vector<Stem> stems;
}
