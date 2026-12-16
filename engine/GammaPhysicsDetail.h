#pragma once
// Reduce only the convergence budget for single resting props on static
// contacts. Collision discovery, time step, sleeping and waking stay in ODE.
namespace GammaPhysicsDetail {
struct Input {
    float distance2,linear2,angular2,acceleration2,torque2;
    int bodies,contacts;
    bool protectedObject;
};
enum Tier { Full,Medium,Far };
inline Tier choose(const Input& x){
    // Positive predicates also reject NaNs. Unbounded distances are invalid.
    if(x.protectedObject||x.bodies!=1||x.contacts<1||x.contacts>8||
       !(x.distance2>=48*48&&x.distance2<=40000.f*40000.f)||
       !(x.linear2>=0&&x.linear2<.25f&&x.angular2>=0&&x.angular2<1.f)||
       !(x.acceleration2>=0&&x.acceleration2<.04f&&x.torque2>=0&&x.torque2<.01f))return Full;
    return x.distance2>=120*120?Far:Medium;
}
inline int iterations(int original,Tier tier){
    const int cap=tier==Far?10:tier==Medium?14:original;
    return cap<original?cap:original;
}
}
