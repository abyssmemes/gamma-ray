// Shared by xrPhysics and the isolated solver check. Requires ODE internals.
#include "GammaPhysicsDetail.h"
extern "C" __declspec(dllimport) int dGammaIslandTier(int tier);
namespace GammaPhysicsDetail {
inline float length2(const dReal* v){return v[0]*v[0]+v[1]*v[1]+v[2]*v[2];}
inline Tier classifyIsland(const dxWorld& island,float ex,float ey,float ez){
    if(island.nb!=1||island.nj<1||island.nj>8)return Full;
    auto* body=island.firstbody;
    if(!body||body->flags&dxBodyDisabled)return Full;
    const float x=body->pos[0]-ex,y=body->pos[1]-ey,z=body->pos[2]-ez;
    const float distance2=x*x+y*y+z*z;
    if(distance2<48*48)return Full;
    auto tier=choose({distance2,length2(body->lvel),length2(body->avel),
        length2(body->facc)*body->invMass*body->invMass,length2(body->tacc),island.nb,island.nj,false});
    if(tier==Full)return Full;
    int count=0;
    for(auto* joint=island.firstjoint;joint;joint=static_cast<dxJoint*>(joint->next)){
        if(++count>island.nj||joint->feedback||joint->vtable->typenum!=dJointTypeContact||
            (joint->node[0].body&&joint->node[1].body))return Full;
        const auto& c=static_cast<const dxJointContact*>(joint)->contact;
        // A nearly stationary body can still receive a large solver impulse.
        if(!(c.geom.depth>=0&&c.geom.depth<=.01f)||
           (c.surface.mode&(dContactMotion1|dContactMotion2)))return Full;
    }
    return count==island.nj?tier:Full;
}
struct Scope {
    int previous;
    explicit Scope(Tier tier):previous(dGammaIslandTier(int(tier))){}
    ~Scope(){dGammaIslandTier(previous);}
    Scope(const Scope&)=delete;
    Scope& operator=(const Scope&)=delete;
};
}
