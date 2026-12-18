#include "CharacterPhysicsSupport.h"
#include "PHMovementControl.h"

// Actor input and AI path following still produce intent. The GRE character
// owns displacement, gravity and contacts until the loan is returned.
namespace GammaMotion {
struct Loan {
    CPhysicsShellHolder* object;
    CPHMovementControl* control;
    unsigned token;
    Fvector desired;
    bool jump;
    unsigned last;
};
static xr_map<unsigned,Loan> actors;
static void restore(Loan& loan){
    auto* support=loan.object->character_physics_support();
    if(!support||support->get_movement()!=loan.control||!loan.control->CharacterExist())return;
    loan.control->CollisionEnable(TRUE);
    loan.control->EnableCharacter();
}
static void forget(CPhysicsShellHolder* object){
    auto it=actors.find(object->ID());
    if(it!=actors.end()&&it->second.object==object){
        restore(it->second);
        actors.erase(it);
    }
}
static bool transfer(unsigned id,GammaPlay::Ownership mode,GammaPlay::Controller* state){
    if(!g_pGameLevel||!state||id>=65535)return false;
    auto* o=smart_cast<CPhysicsShellHolder*>(Level().Objects.net_Find(u16(id)));
    auto* support=o?o->character_physics_support():nullptr;
    auto* m=support?support->get_movement():nullptr;
    auto it=actors.find(id);
    if(it!=actors.end()&&(it->second.object!=o||it->second.control!=m)){
        actors.erase(it);return false;
    }
    const bool start=mode==GammaPlay::Inspect||mode==GammaPlay::Acquire;
    if(!start&&(it==actors.end()||it->second.token!=state->token))return false;
    if(mode==GammaPlay::Cancel){restore(it->second);actors.erase(it);return true;}
    auto* living=smart_cast<CEntityAlive*>(o);
    if(!living||!living->g_Alive()||!m||!m->CharacterExist()||o->H_Parent()||o->getDestroy())return false;
    if(start&&it!=actors.end())return false;
    Fvector center,size;
    m->Box().getcenter(center);
    m->Box().getsize(size);
    if(!_valid(center)||!_valid(size)||size.x<.01f||size.y<.01f||size.z<.01f)return false;
    GammaDynamics::pack(state->center,center);
    state->size[0]=size.x;state->size[1]=size.y;state->size[2]=size.z;
    if(start){
        GammaDynamics::pack(state->position,o->Position());
        GammaDynamics::pack(state->velocity,m->GetVelocity());
        state->grounded=m->Environment()==CPHMovementControl::peOnGround;
        if(mode==GammaPlay::Inspect)return true;
        if(!++GammaDynamics::generation)++GammaDynamics::generation;
        state->token=GammaDynamics::generation;
        Loan loan={o,m,state->token,{},false,Device.dwFrame};
        loan.desired.set(0,0,0);
        actors[id]=loan;
    }else{
        Fvector p,v;
        GammaDynamics::unpack(p,state->position);
        GammaDynamics::unpack(v,state->velocity);
        if(!_valid(p)||!_valid(v)||v.square_magnitude()>1.e5f||
           !Level().ObjectSpace.GetBoundingVolume().contains(p)||o->Position().distance_to_sqr(p)>64.f)return false;
        auto& loan=it->second;
        if(Device.dwFrame-loan.last>3)loan.desired.set(0,0,0);
        GammaDynamics::pack(state->desired,loan.desired);
        state->jump=loan.jump;loan.jump=false;
        m->SetPosition(p);m->SetVelocity(v);
        m->SetEnvironment(state->grounded?0:2,int(m->Environment()));
        o->Position().set(p);
        if(mode==GammaPlay::Return){restore(loan);actors.erase(it);return true;}
    }
    m->DisableCharacter();
    m->CollisionEnable(FALSE);
    return true;
}
}
bool GammaMotionRequest(CPHMovementControl* m,const Fvector& desired,float jump){
    for(auto& entry:GammaMotion::actors){
        auto& loan=entry.second;
        if(loan.control!=m)continue;
        if(_valid(desired))loan.desired.set(desired);
        loan.jump|=jump>0;
        loan.last=Device.dwFrame;
        return true;
    }
    return false;
}
void GammaDetachMotion(CPhysicsShellHolder* o){GammaMotion::forget(o);}

namespace GammaDynamics {
static bool rig(unsigned id,GammaPlay::Ownership mode,GammaPlay::Rig* state){
    if(!g_pGameLevel||!state||id>=65535)return false;
    auto* o=smart_cast<CPhysicsShellHolder*>(Level().Objects.net_Find(u16(id)));
    auto* shell=o?o->PPhysicsShell():nullptr;
    auto it=owned.find(id);
    if(it!=owned.end()&&(it->second.holder!=o||it->second.shell!=shell)){
        owned.erase(it);return false;
    }
    if(!shell||!shell->isActive())return false;
    const bool start=mode==GammaPlay::Inspect||mode==GammaPlay::Acquire;
    if(!start&&(it==owned.end()||it->second.token!=state->token))return false;
    if(mode==GammaPlay::Cancel){restore(it->second);owned.erase(it);return true;}
    if(o->getDestroy()||o->H_Parent()||!shell->isFullActive()||shell->PPhysicsShellAnimator())return false;
    auto* living=smart_cast<CEntityAlive*>(o);
    if(living&&living->g_Alive())return false;
    const unsigned n=shell->get_ElementsNumber(),k=shell->get_JointsNumber();
    if(n<2||n>32||!k||k>32)return false;
    if(start){
        if(it!=owned.end())return false;
        state->count=n;state->joints=k;
        for(unsigned i=0;i<n;++i){
            auto* el=shell->get_ElementByStoreOrder(u16(i));
            if(!el||!el->isActive())return false;
            auto& piece=state->parts[i];
            state->bones[i]=el->m_SelfID;
            state->fixed[i]=el->isFixed();
            Fmatrix pose,inv;
            el->GetGlobalTransformDynamic(&pose);
            if(!_valid(pose))return false;
            inv.invert(pose);
            if(!components(el,inv,piece))return false;
            piece.mass=el->getMass();
            if(!(piece.mass>0&&piece.mass<1.e6f))return false;
            pack(piece.axis,pose.i);pack(piece.axis+3,pose.j);pack(piece.axis+6,pose.k,-1);
            pack(piece.origin,pose.c);
            Fvector v;
            el->get_LinearVel(v);pack(piece.linear,v);
            el->get_AngularVel(v);pack(piece.angular,v,-1);
        }
        auto index=[&](CPhysicsElement* element){
            for(unsigned i=0;i<n;++i)if(shell->get_ElementByStoreOrder(u16(i))==element)return i;
            return n;
        };
        for(unsigned i=0;i<k;++i){
            auto* joint=shell->get_JointByStoreOrder(u16(i));
            if(!joint||!joint->bActive||joint->isBreakable())return false;
            auto& link=state->links[i];
            link.a=index(joint->PFirst_element());
            link.b=index(joint->PSecond_element());
            if(link.a>=n||link.b>=n||link.a==link.b)return false;
            switch(joint->eType){
                case CPhysicsJoint::ball:link.type=0;break;
                case CPhysicsJoint::hinge:link.type=1;break;
                case CPhysicsJoint::full_control:link.type=3;break;
                default:return false;
            }
            Fvector v;
            joint->GetAnchorDynamic(v);
            if(!_valid(v))return false;
            pack(link.anchor,v);
            for(unsigned j=0;j<link.type;++j){
                joint->GetAxisDirDynamic(j,v);
                if(!_valid(v))return false;
                pack(link.axis+3*j,v,-1);
                float lo,hi;
                joint->GetLimits(lo,hi,j);
                const float angle=joint->GetAxisAngle(j);
                if(!_valid(angle))return false;
                link.low[j]=_max(-PI,_min(0.f,angle-hi));
                link.high[j]=_min(PI,_max(0.f,angle-lo));
            }
        }
        if(mode==GammaPlay::Inspect)return true;
        if(!++generation)++generation;
        state->token=generation;
        owned[id]={o,shell,state->token};
        shell->Disable();shell->DisableCollision();
        return true;
    }
    if(n!=state->count||k!=state->joints||shell->isEnabled())return false;
    Fmatrix poses[32];
    Fvector velocities[32],spins[32];
    for(unsigned i=0;i<n;++i){
        auto* el=shell->get_ElementByStoreOrder(u16(i));
        if(el->m_SelfID!=state->bones[i]||!!el->isFixed()!=!!state->fixed[i])return false;
        auto& d=state->parts[i];
        auto& pose=poses[i];
        pose.identity();
        unpack(pose.i,d.axis);unpack(pose.j,d.axis+3);unpack(pose.k,d.axis+6,-1);unpack(pose.c,d.origin);
        unpack(velocities[i],d.linear);unpack(spins[i],d.angular,-1);
        if(!_valid(pose)||!_valid(velocities[i])||!_valid(spins[i])||
           !Level().ObjectSpace.GetBoundingVolume().contains(pose.c))return false;
    }
    for(unsigned i=0;i<n;++i){
        if(state->fixed[i])continue;
        auto* el=shell->get_ElementByStoreOrder(u16(i));
        el->SetTransform(poses[i],mh_clear);
        el->set_LinearVel(velocities[i]);el->set_AngularVel(spins[i]);
    }
    Fmatrix result;
    shell->GetGlobalTransformDynamic(&result);
    o->XFORM().set(result);
    if(mode==GammaPlay::Return){restore(it->second);owned.erase(it);}
    return true;
}
}
