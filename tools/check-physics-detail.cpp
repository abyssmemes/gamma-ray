#include <cassert>
#include <cmath>
#include <cstdio>
#include <limits>
#include <algorithm>
#include <ode/ode.h>
#include "../ode/src/objects.h"
#include "../ode/src/joint.h"
#include "GammaPhysicsIsland.inl"
extern "C" __declspec(dllimport) void dGammaReplayStep(unsigned seed);
using namespace GammaPhysicsDetail;

// Four asymmetric contacts make the output sensitive to the iteration count.
struct Result {float velocity[6];};
static Result run(int budget,Tier tier){
    auto world=dWorldCreate();
    dWorldSetQuickStepNumIterations(world,budget);
    dWorldSetGravity(world,0,-9.81f,0);
    auto body=dBodyCreate(world);
    dMass mass;dMassSetBox(&mass,1,1,1,1);dBodySetMass(body,&mass);
    dBodySetPosition(body,0,.498f,0);dBodySetLinearVel(body,.018f,-.035f,.02f);
    for(int i=0;i<4;i++){
        dContact c{};
        c.geom.pos[0]=(i&1)?.5f:-.5f;c.geom.pos[2]=(i&2)?.5f:-.5f;
        c.geom.normal[1]=1;c.geom.depth=.002f+.0002f*i;
        c.surface.mu=.57f;c.surface.mode=dContactApprox1;
        auto joint=dJointCreateContact(world,nullptr,&c);
        dJointAttach(joint,body,nullptr);
    }
    {
        Scope budget(tier);
        dGammaReplayStep(4509);
        dWorldQuickStep(world,.01f);
    }
    assert(dGammaIslandTier(Full)==Full);
    assert(dWorldGetQuickStepNumIterations(world)==budget);
    Result result{};
    for(int i=0;i<3;i++){
        result.velocity[i]=dBodyGetLinearVel(body)[i];
        result.velocity[i+3]=dBodyGetAngularVel(body)[i];
    }
    for(float x:result.velocity)assert(std::isfinite(x));
    dWorldDestroy(world);
    return result;
}
static float difference(Result a,Result b){
    float peak=0;
    for(int i=0;i<6;++i)peak=std::max(peak,std::abs(a.velocity[i]-b.velocity[i]));
    return peak;
}
static Result impact(bool useLOD,float z){
    auto w=dWorldCreate();
    dWorldSetQuickStepNumIterations(w,18);
    dWorldSetGravity(w,0,0,0);
    auto prop=dBodyCreate(w);
    dBodySetPosition(prop,0,0,z);
    auto tier=[&](){return classifyIsland(*w,0,0,0);};
    dContact c{};c.geom.pos[2]=z;c.geom.normal[1]=1;c.geom.depth=.001f;
    c.surface.mode=dContactApprox1;c.surface.mu=.5f;
    auto floor=dJointCreateContact(w,nullptr,&c);dJointAttach(floor,prop,nullptr);
    auto& contact=static_cast<dxJointContact*>(floor)->contact;
    assert(tier()==Far);
    contact.geom.depth=.015f;assert(tier()==Full);contact.geom.depth=.001f;
    contact.surface.mode|=dContactMotion1;assert(tier()==Full);contact.surface.mode=dContactApprox1;
    dBodySetForce(prop,0,.4f,0);assert(tier()==Full);dBodySetForce(prop,0,0,0);
    dBodySetLinearVel(prop,0,0,30);assert(tier()==Full);dBodySetLinearVel(prop,0,0,0);
    dBodyDisable(prop);
    assert(tier()==Full&&!dBodyIsEnabled(prop));
    // xrPhysics dispatches the island again on contact. AXR's dxProcessIslands
    // explicitly wakes every body it visits, unlike upstream ODE.
    auto other=dBodyCreate(w);
    dBodySetPosition(other,-1,0,z);dBodySetLinearVel(other,15,0,0);
    c.geom.normal[0]=1;c.geom.normal[1]=0;c.geom.pos[0]=-.5f;
    auto hit=dJointCreateContact(w,nullptr,&c);dJointAttach(hit,prop,other);
    dBodyEnable(prop);assert(tier()==Full);dBodyDisable(prop);
    {
        Scope budget(useLOD?tier():Full);
        dGammaReplayStep(573);
        dWorldQuickStep(w,.01f);
    }
    assert(dBodyIsEnabled(prop)&&dBodyGetLinearVel(prop)[0]>1);
    assert(dGammaIslandTier(Full)==Full);
    Result result{};
    for(int i=0;i<3;i++){
        result.velocity[i]=dBodyGetLinearVel(prop)[i];
        result.velocity[i+3]=dBodyGetLinearVel(other)[i];
    }
    for(float x:result.velocity)assert(std::isfinite(x));
    dWorldDestroy(w);
    return result;
}
int main(){
    for(float z:{-150.f,150.f})
        assert(difference(impact(true,z),impact(false,z))<1e-7f);
    puts("ODE: front/back impacts, forced and fast bodies, wake and solver reset OK");
    Input input{47*47,0,0,0,0,1,4,false};
    assert(choose(input)==Full);
    input.distance2=48*48;assert(choose(input)==Medium);
    input.distance2=120*120;assert(choose(input)==Far);
    input.protectedObject=true;assert(choose(input)==Full);input.protectedObject=false;
    input.bodies=2;assert(choose(input)==Full);input.bodies=1;
    input.contacts=0;assert(choose(input)==Full);input.contacts=4;
    for(float* field:{&input.linear2,&input.angular2,&input.acceleration2,&input.torque2}){
        *field=4;assert(choose(input)==Full);
        *field=std::numeric_limits<float>::quiet_NaN();assert(choose(input)==Full);*field=0;
    }
    assert(iterations(8,Far)==8);
    auto reference=run(18,Full);
    for(auto tier:{Medium,Far}){
        auto actual=run(18,tier);
        auto expected=run(iterations(18,tier),Full);
        assert(difference(expected,actual)<1e-7f);
        float error=difference(reference,actual);
        assert(error>0&&error<.01f);
        printf("ODE: %d iterations match standalone solve, peak component delta vs 18 = %.8f\n",iterations(18,tier),error);
    }
    assert(difference(run(18,Full),reference)<1e-7f);
}
