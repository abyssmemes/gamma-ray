// Included after PHWorld.cpp's physics and render-device declarations.
#include "GammaPhysicsIsland.inl"
namespace GammaPhysicsDetail {
inline bool enabled(){
    static const bool requested=strstr(Core.Params,"-gamma_physics_lod")!=nullptr;
    return requested&&!GammaReplayClock::active();
}
inline Tier classify(CPHObject& obj,const Fvector& eye){
    auto& island=obj.Island();
    if(!island.IsActive()||obj.CastType()==CPHObject::tpCharacter||obj.IsRayMotion()||
       obj.IsFreezed()||obj.NetInterpolation()||obj.get_elements_number()!=1)return Full;
    return classifyIsland(island,eye.x,eye.y,eye.z);
}
}
