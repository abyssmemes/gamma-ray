// Authoritative, non-articulated dynamic props. The level owns the original
// shell and visual. GRE owns integration and contacts while a token is valid.
#include "../xrPhysics/Geometry.h"
namespace GammaDynamics {
struct Entry {
    CPhysicsShellHolder* holder;
    CPhysicsShell* shell;
    unsigned token;
};
static xr_map<unsigned,Entry> owned;
static unsigned generation=0;
static void restore(Entry& entry){
    if(entry.holder->PPhysicsShell()!=entry.shell||!entry.shell->isActive())return;
    entry.shell->EnableCollision();
    entry.shell->Enable();
}
static void forget(CPhysicsShellHolder* holder){
    const auto it=owned.find(holder->ID());
    if(it!=owned.end()&&it->second.holder==holder){
        restore(it->second);
        owned.erase(it);
    }
}
static bool contains(unsigned id){return owned.find(id)!=owned.end();}
static void pack(float* out,const Fvector& v,float sign=1.f){
    out[0]=v.x*sign;out[1]=v.y*sign;out[2]=-v.z*sign;
}
static void unpack(Fvector& v,const float* in,float sign=1.f){
    v.set(in[0]*sign,in[1]*sign,-in[2]*sign);
}
static bool components(CPhysicsElement* element,const Fmatrix& inverse,GammaPlay::Dynamics& state){
    state.shapeCount=element->numberOfGeoms();
    if(!state.shapeCount||state.shapeCount>32)return false;
    Fvector center=element->mass_Center();
    inverse.transform_tiny(center);
    if(!_valid(center)||center.square_magnitude()>400.f)return false;
    pack(state.massCenter,center);
    for(unsigned i=0;i<state.shapeCount;++i){
        auto* geometry=element->geometry(u16(i));
        auto& dest=state.shapes[i];
        if(dynamic_cast<CBoxGeom*>(geometry))dest.kind=GammaPlay::Cuboid;
        else if(dynamic_cast<CSphereGeom*>(geometry))dest.kind=GammaPlay::Ball;
        else if(dynamic_cast<CCylinderGeom*>(geometry))dest.kind=GammaPlay::Cylinder;
        else return false;
        Fmatrix form,local;
        Fvector size;
        geometry->get_Box(form,size);
        local.mul_43(inverse,form);
        if(!_valid(local)||!_valid(size)||size.x<.001f||size.y<.001f||size.z<.001f||
           size.square_magnitude()>400.f||local.c.square_magnitude()>400.f)return false;
        pack(dest.origin,local.c);
        pack(dest.axis,local.i);pack(dest.axis+3,local.j);pack(dest.axis+6,local.k,-1);
        dest.size[0]=size.x;dest.size[1]=size.y;dest.size[2]=size.z;
    }
    return true;
}
static bool transfer(unsigned id,GammaPlay::Ownership mode,GammaPlay::Dynamics* state){
    if(!g_pGameLevel||!state||id>=65535)return false;
    auto* o=smart_cast<CPhysicsShellHolder*>(Level().Objects.net_Find(u16(id)));
    auto* shell=o?o->PPhysicsShell():nullptr;
    auto it=owned.find(id);
    if(it!=owned.end()&&(it->second.holder!=o||it->second.shell!=shell)){
        owned.erase(it);it=owned.end();
    }
    if(!shell||!shell->isActive())return false;
    if(mode==GammaPlay::Cancel){
        if(it==owned.end()||it->second.token!=state->token)return false;
        restore(it->second);owned.erase(it);return true;
    }
    if(o->getDestroy()||o->H_Parent()||shell->get_ElementsNumber()!=1||shell->get_JointsNumber()!=0||
       shell->PPhysicsShellAnimator()||!shell->isFullActive()||shell->get_ElementByStoreOrder(0)->isFixed())return false;
    if(mode==GammaPlay::Inspect||mode==GammaPlay::Acquire){
        if(it!=owned.end()||o->character_physics_support())return false;
        Fmatrix pose,inv;
        shell->GetGlobalTransformDynamic(&pose);
        Fvector linear,angular,size,center;
        shell->get_LinearVel(linear);shell->get_AngularVel(angular);
        shell->get_Box(size,center);
        if(!_valid(pose)||!_valid(linear)||!_valid(angular)||!_valid(size)||!_valid(center)||
           size.x<.001f||size.y<.001f||size.z<.001f||size.square_magnitude()>400.f)return false;
        inv.invert(pose);inv.transform_tiny(center);
        if(!components(shell->get_ElementByStoreOrder(0),inv,*state))return false;
        state->mass=shell->getMass();
        if(!(state->mass>0&&state->mass<1.e6f)||!_valid(center)||center.square_magnitude()>400.f)return false;
        pack(state->axis,pose.i);pack(state->axis+3,pose.j);pack(state->axis+6,pose.k,-1);
        pack(state->origin,pose.c);pack(state->linear,linear);pack(state->angular,angular,-1);
        pack(state->center,center);
        state->size[0]=size.x;state->size[1]=size.y;state->size[2]=size.z;
        if(mode==GammaPlay::Inspect)return true;
        if(!++generation)++generation;
        state->token=generation;
        owned[id]={o,shell,state->token};
        shell->Disable();
        shell->DisableCollision();
        return true;
    }
    if(it==owned.end()||it->second.token!=state->token)return false;
    // A gameplay operation reactivating the original physical object takes
    // precedence. Do not overwrite it with the previous scene pose.
    if(shell->isEnabled()){
        restore(it->second);owned.erase(it);return false;
    }
    Fmatrix pose;pose.identity();
    unpack(pose.i,state->axis);unpack(pose.j,state->axis+3);unpack(pose.k,state->axis+6,-1);
    unpack(pose.c,state->origin);
    Fvector linear,angular;
    unpack(linear,state->linear);unpack(angular,state->angular,-1);
    if(!_valid(pose)||!_valid(linear)||!_valid(angular)||
        !Level().ObjectSpace.GetBoundingVolume().contains(pose.c))return false;
    shell->SetGlTransformDynamic(pose);
    shell->set_LinearVel(linear);shell->set_AngularVel(angular);
    o->XFORM().set(pose);
    if(mode==GammaPlay::Return){restore(it->second);owned.erase(it);}
    return true;
}
}
void GammaDetachBody(CPhysicsShellHolder* object){GammaDynamics::forget(object);}
