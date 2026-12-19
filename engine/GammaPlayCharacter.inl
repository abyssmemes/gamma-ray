#include "CharacterPhysicsSupport.h"
#include "PHMovementControl.h"
#include "../xrPhysics/PHCharacter.h"
#include "../xrPhysics/IPHCapture.h"
extern "C" __declspec(dllimport) bool GammaPhysicsCanDetach();
#include "Hit.h"
#include "detail_path_manager.h"
#include "../xrServerEntities/PHSynchronize.h"
#include "../xrPhysics/PHJointDestroyInfo.h"
#include "../xrPhysics/PHShellSplitter.h"
#include "../xrPhysics/console_vars.h"

// Actor input and AI path following still produce intent. The GRE character
// owns displacement, gravity and contacts until the loan is returned.
namespace GammaMotion {
// xrGame snapshots use object-space feet, not the centre of a physics body.
// Keep a stable sync item for the lifetime of this actor's ownership token.
struct Snapshot final:CPHSynchronize {
    SPHNetState current{};
    Fvector target{0,0,0},velocity{0,0,0},floor{0,1,0};
    bool relocating=false,setVelocity=false;
    void publish(const Fvector& p,const Fvector& v,bool reset){
        current.previous_position=reset?p:current.position;
        current.position=p;current.linear_vel=v;current.enabled=true;
        current.quaternion.identity();current.previous_quaternion.identity();
        current.force.set(0,0,0);current.torque.set(0,0,0);current.angular_vel.set(0,0,0);
    }
    void get_State(SPHNetState& out) override{out=current;}
    void set_State(const SPHNetState& in) override{
        if(!_valid(in.position)||!_valid(in.linear_vel)||in.linear_vel.square_magnitude()>1.e5f||
           !Level().ObjectSpace.GetBoundingVolume().contains(in.position))return;
        target=in.position;velocity=in.linear_vel;
        relocating=true;setVelocity=true;
    }
    void cv2obj_Xfrom(const Fquaternion&,const Fvector&,Fmatrix&) override{}
    void cv2bone_Xfrom(const Fquaternion&,const Fvector&,Fmatrix&) override{}
};
// Borrowed by xrGame input code through PHCapture(). The physics constraint
// belongs to the GRE space, so the old capture factory never owns this object.
struct Grip final:IPHCapture {
    CPhysicsShellHolder* target=nullptr;
    int id=-1;
    bool Failed() override{return !target;}
    void Release() override{target=nullptr;id=-1;}
    void RemoveConnection(IPhysicsShellHolder* o) override{if(o==target)Release();}
    bool take(CPhysicsShellHolder* o){
        if(!o||target||o->getDestroy()||o->H_Parent()||o->character_physics_support())return false;
        auto* shell=o->PPhysicsShell();
        if(!shell||!shell->isActive()||!shell->isFullActive()||shell->PPhysicsShellAnimator()||
           shell->get_ElementsNumber()!=1||shell->get_JointsNumber()!=0||
           shell->get_ElementByStoreOrder(0)->isFixed())return false;
        target=o;id=int(o->ID());return true;
    }
    int poll(){
        if(target&&(Level().Objects.net_Find(u16(id))!=target||target->getDestroy()||target->H_Parent()))Release();
        return id;
    }
};
struct Loan {
    CPhysicsShellHolder* object;
    CPHMovementControl* control;
    unsigned token;
    Fvector desired;
    bool jump;
    unsigned last;
    float minimum,maximum;
    bool blocked;
    Snapshot sync;
    Grip grip;
    bool (*sweep)(void*,unsigned,unsigned,const float*,float*)=nullptr;
    Fvector impulse{0,0,0};
    void* space=nullptr;
    GammaPlay::FitCapsule fit=nullptr;
    int stance=-1;
    int floorMaterial=-1;
    bool returning=false;
};
static xr_map<unsigned,Loan> actors;
static Loan* managed(const CPHMovementControl* m){
    if(!GammaPlayActive||!m)return nullptr;
    for(auto& item:actors)if(item.second.control==m&&!item.second.returning)return &item.second;
    return nullptr;
}
static void restore(Loan& loan){
    auto* support=loan.object->character_physics_support();
    auto* living=smart_cast<CEntityAlive*>(loan.object);
    if(!support||support->get_movement()!=loan.control||!living||!living->g_Alive()||
       loan.object->getDestroy()||!loan.control->PHCharacter())return;
    // The active stance is already reflected in aabb. Recreate only on a
    // live handback. Despawn and ragdoll activation retire the token directly.
    loan.returning=true;
    loan.control->CreateCharacter();
    loan.control->SetApplyGravity(loan.control->GammaUsesGravity());
    loan.control->SetPosition(loan.sync.current.position);
    loan.control->SetVelocity(loan.sync.current.linear_vel);
    loan.control->CollisionEnable(TRUE);
    loan.control->EnableCharacter();
}
static void forget(CPhysicsShellHolder* object){
    auto it=actors.find(object->ID());
    if(it!=actors.end()&&it->second.object==object)actors.erase(it);
}
static bool transfer(unsigned id,GammaPlay::Ownership mode,GammaPlay::Controller* state){
    if(!g_pGameLevel||!state||id>=65535)return false;
    if(mode==GammaPlay::ReadRelocation){
        auto it=actors.find(id);
        if(it==actors.end()||it->second.token!=state->token)return false;
        // The controller polls once before movement. Impulses do not require
        // a position change, and are consumed exactly once for this token.
        GammaDynamics::pack(state->kick,it->second.impulse);
        it->second.impulse.set(0,0,0);
        auto& sync=it->second.sync;
        state->ignoreGravity=!it->second.control->GammaUsesGravity();
        state->overrideVelocity=sync.setVelocity;
        if(sync.setVelocity)GammaDynamics::pack(state->velocity,sync.velocity);
        sync.setVelocity=false;
        if(!sync.relocating)return false;
        GammaDynamics::pack(state->position,sync.target);
        sync.relocating=false;
        return true;
    }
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
    if(start&&(it!=actors.end()||m->PHCapture()||!m->PHCharacter()->get_body()||
               m->PHCharacter()->IsFreezed()||!GammaPhysicsCanDetach()))return false;
    if(mode==GammaPlay::Grip){
        if(id!=0||state->grabTarget< -1||state->grabTarget>=65535||state->grabTarget==0)return false;
        auto& grip=it->second.grip;
        if(state->grabTarget<0)m->PHReleaseObject();
        else{
            auto* target=smart_cast<CPhysicsShellHolder*>(Level().Objects.net_Find(u16(state->grabTarget)));
            if(!target||grip.poll()>=0)return false;
            m->PHCaptureObject(target,u16(0));
        }
        return grip.poll()==state->grabTarget;
    }
    state->grabTarget=start?-1:it->second.grip.poll();
    if(mode==GammaPlay::Gravity){
        m->SetApplyGravity(!state->ignoreGravity);
        return true;
    }
    if(mode==GammaPlay::RequestStance){
        if(id!=0||state->stance < -1||state->stance>2||!it->second.fit)return false;
        it->second.stance=state->stance;
        return true;
    }
    state->stance=int(m->BoxID());
    if(start)state->floorMaterial=-1;
    state->ignoreGravity=!m->GammaUsesGravity();
    if(mode==GammaPlay::Relocate){
        Fvector p;
        GammaDynamics::unpack(p,state->position);
        Fvector speed;GammaDynamics::unpack(speed,state->velocity);
        if(!_valid(p)||!_valid(speed)||speed.square_magnitude()>1.e5f||!Level().ObjectSpace.GetBoundingVolume().contains(p))return false;
        auto& loan=it->second;
        if(auto* monster=smart_cast<CCustomMonster*>(o)){
            monster->get_movement().detail().make_inactual();
            if(monster->animation_movement_controlled())monster->destroy_anim_mov_ctrl();
        }
        loan.sync.relocating=false;
        loan.desired.set(0,0,0);loan.jump=false;loan.last=Device.dwFrame;
        o->Position().set(p);
        loan.sync.publish(p,speed,true);
        loan.sync.floor.set(0,1,0);
        loan.floorMaterial=state->floorMaterial=-1;
        m->GammaPublishPose(p,speed,false,0);
        return true;
    }
    Fvector center,size;
    m->Box().getcenter(center);
    m->Box().getsize(size);
    if(!_valid(center)||!_valid(size)||size.x<.01f||size.y<.01f||size.z<.01f)return false;
    GammaDynamics::pack(state->center,center);
    state->size[0]=size.x;state->size[1]=size.y;state->size[2]=size.z;
    if(start){
        GammaDynamics::pack(state->position,o->Position());
        GammaDynamics::pack(state->velocity,m->GetVelocity());
        state->mass=m->GetMass();
        state->minimum=READ_IF_EXISTS(pSettings,r_float,*o->cNameSect(),"ph_crash_speed_min",10.f);
        state->maximum=READ_IF_EXISTS(pSettings,r_float,*o->cNameSect(),"ph_crash_speed_max",30.f);
        state->damageScale=1.f;
        state->grounded=m->Environment()==CPHMovementControl::peOnGround;
        if(mode==GammaPlay::Inspect)return true;
        if(!++GammaDynamics::generation)++GammaDynamics::generation;
        state->token=GammaDynamics::generation;
        Loan loan={o,m,state->token,{},false,Device.dwFrame,state->minimum,state->maximum,false};
        loan.desired.set(0,0,0);
        loan.space=state->space;loan.fit=state->fit;
        loan.sweep=state->sweep;
        loan.sync.publish(o->Position(),m->GetVelocity(),true);
        // Keep the configuration object, but release its collision space,
        // restrictors, spatial registration and body before the first Jolt step.
        m->PHCharacter()->Destroy();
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
        state->minimum=loan.minimum;
        state->maximum=loan.maximum;
        state->hitPower=0;
        if(mode==GammaPlay::Commit&&!loan.blocked&&_valid(state->impact)&&state->impact>loan.minimum&&
           loan.maximum>loan.minimum&&state->damageScale>0&&state->damageScale<=1.f){
            Fvector normal;
            GammaDynamics::unpack(normal,state->normal);
            if(!_valid(normal)||normal.square_magnitude()<.5f)return false;
            normal.normalize_safe();
            const float severity=(state->impact-loan.minimum)/(loan.maximum-loan.minimum);
            state->hitPower=_min(1.f,severity*state->damageScale);
            NET_Packet packet;
            SHit hit;
            hit.GenHeader(GE_HIT,o->ID());
            hit.whoID=o->ID();hit.weaponID=o->ID();
            hit.dir=normal;hit.power=state->hitPower;hit.boneID=0;
            hit.p_in_bone_space.set(0,0,0);hit.impulse=0;
            hit.hit_type=ALife::eHitTypeStrike;
            hit.Write_Packet(packet);
            o->u_EventSend(packet);
        }
        // Use the material pair already bound to the gameplay entity.
        // Never index the material table with arbitrary scene metadata.
        if(!state->grounded||state->floorMaterial<0||unsigned(state->floorMaterial)>=GMLib.CountMaterial())
            state->floorMaterial=-1;
        loan.floorMaterial=state->floorMaterial;
        if(loan.floorMaterial>=0)m->PHCharacter()->GammaSetFloorMaterial(u16(loan.floorMaterial));
        loan.sync.publish(p,v,false);
        GammaDynamics::unpack(loan.sync.floor,state->floorNormal);
        if(!state->grounded||!_valid(loan.sync.floor)||loan.sync.floor.square_magnitude()<.5f)
            loan.sync.floor.set(0,1,0);
        m->GammaPublishPose(p,v,state->grounded!=0,state->impact);
        o->Position().set(p);
        if(mode==GammaPlay::Return){restore(loan);actors.erase(it);return true;}
    }
    return true;
}
}
IPHCapture* GammaMotionGrip(CPHMovementControl* m){
    auto* loan=GammaMotion::managed(m);
    return loan&&loan->grip.poll()>=0?&loan->grip:nullptr;
}
bool GammaMotionGrab(CPHMovementControl* m,CPhysicsShellHolder* target){
    auto* loan=GammaMotion::managed(m);
    if(!loan)return false;
    if(loan->object->ID()==0)loan->grip.take(target);
    return true;
}
bool GammaMotionHasFloor(const CPHMovementControl* m){
    const auto* loan=GammaMotion::managed(m);
    return loan&&loan->floorMaterial>=0;
}
void GammaMotionRetire(CPHMovementControl* m){
    auto* loan=GammaMotion::managed(m);
    if(loan)GammaMotion::actors.erase(unsigned(loan->object->ID()));
}
bool GammaMotionOwns(const CPHMovementControl* movement){return GammaMotion::managed(movement)!=nullptr;}
CPHSynchronize* GammaMotionSync(CPHMovementControl* m){
    auto* l=GammaMotion::managed(m);
    return l?&l->sync:nullptr;
}
bool GammaMotionFloor(CPHMovementControl* m,Fvector& normal){
    auto* l=GammaMotion::managed(m);if(!l)return false;
    normal=l->sync.floor;return true;
}
bool GammaMotionVelocity(CPHMovementControl* m,const Fvector& velocity){
    auto* l=GammaMotion::managed(m);if(!l)return false;
    if(_valid(velocity)&&velocity.square_magnitude()<=1.e5f){
        l->sync.velocity=velocity;l->sync.setVelocity=true;
    }
    return true;
}
bool GammaMotionPosition(CPHMovementControl* m,const Fvector& p){
    auto* l=GammaMotion::managed(m);if(!l)return false;
    if(_valid(p)&&Level().ObjectSpace.GetBoundingVolume().contains(p)){
        l->sync.target=p;l->sync.relocating=true;
    }
    return true;
}
bool GammaMotionSteer(CPHMovementControl* m,const Fvector& velocity,Fvector& position){
    auto* l=GammaMotion::managed(m);if(!l)return false;
    if(_valid(velocity))l->desired=velocity;
    l->last=Device.dwFrame;
    position=l->sync.current.position;
    return true;
}
bool GammaMotionSweep(CPHMovementControl* m,const Fvector& target,Fvector& result){
    auto* l=GammaMotion::managed(m);if(!l)return false;
    float to[3],out[3];
    GammaDynamics::pack(to,target);
    if(l->sweep&&l->sweep(l->space,l->object->ID(),l->token,to,out))
        GammaDynamics::unpack(result,out);
    else result=l->sync.current.position;
    return true;
}
static int GammaCharacterBackend(lua_State* vm){
    const int id=luaL_checkint(vm,1);
    if(!g_pGameLevel||id<0||id>=65535)return 0;
    auto* o=smart_cast<CPhysicsShellHolder*>(Level().Objects.net_Find(u16(id)));
    auto* support=o?o->character_physics_support():nullptr;
    auto* m=support?support->get_movement():nullptr;
    auto* ch=m?m->PHCharacter():nullptr;
    if(!ch)return 0;
    const bool active=GammaMotionOwns(m);
    const bool body=ch->get_body()!=nullptr;
    if(body!=ch->b_exist||(active&&body))lua_pushliteral(vm,"conflict");
    else if(active)lua_pushliteral(vm,"jolt");
    else if(body)lua_pushliteral(vm,"ode");
    else return 0;
    return 1;
}
static int GammaCharacterGravity(lua_State* vm){
    const auto it=GammaMotion::actors.find(unsigned(luaL_checkint(vm,1)));
    if(it==GammaMotion::actors.end())return 0;
    auto* m=it->second.control;
    if(lua_gettop(vm)>1){
        luaL_checktype(vm,2,LUA_TBOOLEAN);
        m->SetApplyGravity(lua_toboolean(vm,2));
    }
    lua_pushboolean(vm,m->GammaUsesGravity());
    return 1;
}
static int GammaFloorMaterial(lua_State* vm){
    const auto it=GammaMotion::actors.find(unsigned(luaL_checkint(vm,1)));
    if(it==GammaMotion::actors.end()||it->second.floorMaterial<0)return 0;
    const auto* ch=it->second.control->PHCharacter();
    if(!ch||int(ch->LastMaterialIDX())!=it->second.floorMaterial)return 0;
    lua_pushinteger(vm,ch->LastMaterialIDX());
    return 1;
}
static int GammaCharacterState(lua_State* vm){
    const int id=luaL_checkint(vm,1);
    auto it=GammaMotion::actors.find(unsigned(id));
    if(it==GammaMotion::actors.end())return 0;
    auto* m=it->second.control;
    auto* source=m->GetSyncItem();
    if(!source||source!=&it->second.sync)return 0;
    SPHNetState value{};source->get_State(value);
    Fvector normal;m->GroundNormal(normal);
    for(auto v:{value.position,value.linear_vel,value.previous_position,normal}){
        lua_pushnumber(vm,v.x);lua_pushnumber(vm,v.y);lua_pushnumber(vm,-v.z);
    }
    return 12;
}
int GammaActorStance(CPHMovementControl* movement){
    const auto* loan=GammaMotion::managed(movement);
    return loan?loan->stance:-1;
}
// -1 delegates unmanaged movement to xrGame. A rejected shape must never
// fall through to the legacy substep solver or change the animation state.
int GammaMotionResize(CPHMovementControl* movement,unsigned id){
    const auto* loan=GammaMotion::managed(movement);
    if(!loan)return -1;
    if(id>3||!loan->fit)return 0;
    if(movement->BoxID()==id)return 1;
    const Fbox& box=movement->Boxes()[id];
    Fvector center,size;
    box.getcenter(center);box.getsize(size);
    if(!_valid(center)||!_valid(size)||size.x<=0||size.y<=0||size.z<=0)return 0;
    float c[3],dimensions[3]={size.x,size.y,size.z};
    GammaDynamics::pack(c,center);
    return loan->fit(loan->space,loan->object->ID(),loan->token,id,c,dimensions)?1:0;
}
// A managed character only receives the gameplay impulse through Jolt.
// Leave the original ODE branch intact for characters outside the GRE space.
bool GammaMotionImpulse(CPHMovementControl* movement,const Fvector& direction,float magnitude){
    if(!GammaPlayActive)return false;
    for(auto& item:GammaMotion::actors){
        auto& loan=item.second;
        if(loan.control!=movement)continue;
        if(!_valid(direction)||!_valid(magnitude))return true;
        Fvector sum;
        sum.mad(loan.impulse,direction,magnitude);
        if(_valid(sum)&&sum.square_magnitude()<=10000.f*10000.f)loan.impulse=sum;
        return true;
    }
    return false;
}
static int GammaCharacterImpulse(lua_State* vm){
    const int id=luaL_checkint(vm,1);
    Fvector impulse;
    impulse.set(float(luaL_checknumber(vm,2)),float(luaL_checknumber(vm,3)),-float(luaL_checknumber(vm,4)));
    auto it=GammaMotion::actors.find(unsigned(id));
    bool ok=id>=0&&id<65535&&it!=GammaMotion::actors.end()&&_valid(impulse);
    if(ok){
        auto& loan=it->second;
        Fvector sum;
        sum.add(loan.impulse,impulse);
        const float power=impulse.magnitude();
        ok=power>EPS_S&&power<=10000.f&&sum.square_magnitude()<=10000.f*10000.f&&
            loan.control->CharacterExist()&&!loan.object->getDestroy();
        if(ok){
            impulse.mul(1.f/power);
            loan.control->ApplyImpulse(impulse,power);
        }
    }
    lua_pushboolean(vm,ok);
    return 1;
}
// Scripted ForceTransform must not wake the ODE proxy while GRE owns the
// character. Keep the requested orientation, test translation on the next
// Jolt tick, and leave the existing position intact if that test fails.
bool GammaMotionReposition(CPHMovementControl* m,const Fmatrix& transform){
    for(auto& entry:GammaMotion::actors){
        auto& loan=entry.second;
        if(loan.control!=m)continue;
        if(!_valid(transform)||!Level().ObjectSpace.GetBoundingVolume().contains(transform.c))return true;
        auto& pose=loan.object->XFORM();
        pose.i=transform.i;pose.j=transform.j;pose.k=transform.k;
        loan.sync.target=transform.c;loan.sync.relocating=true;loan.sync.setVelocity=false;
        return true;
    }
    return false;
}
bool GammaMotionRequest(CPHMovementControl* m,const Fvector& desired,float jump,float minimum,float maximum,bool blocked){
    for(auto& entry:GammaMotion::actors){
        auto& loan=entry.second;
        if(loan.control!=m)continue;
        if(_valid(desired))loan.desired.set(desired);
        loan.jump|=jump>0;
        loan.minimum=minimum;loan.maximum=maximum;loan.blocked=blocked;
        loan.last=Device.dwFrame;
        return true;
    }
    return false;
}
void GammaDetachMotion(CPhysicsShellHolder* o){GammaMotion::forget(o);}

namespace GammaDynamics {
static bool readDrive(CPhysicsJoint* joint,GammaPlay::Articulation& link,bool fixedFirst){
    const unsigned count=link.type==4?1:link.type;
    for(unsigned j=0;j<count;++j){
        float force,speed;
        joint->GetMaxForceAndVelocity(force,speed,j);
        if(!_valid(force)||!_valid(speed))return false;
        link.effort[j]=_max(0.f,force);
        link.speed[j]=fixedFirst&&link.type!=4?-speed:speed;
    }
    return true;
}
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
    if(n<2||n>32||!k||k>32||shell->isFractured())return false;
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
            if(!joint||!joint->bActive)return false;
            auto& link=state->links[i];
            if(auto* limits=joint->JointDestroyInfo()){
                auto* split=shell->SplitterHolder();
                if(!split||!split->GammaJoint(u16(i),false)||limits->Breaked())return false;
                const float factor=ph_console::phBreakCommonFactor;
                if(!(factor>0))return false;
                link.maxForce=_sqrt(limits->GammaForce2()/factor);
                link.maxTorque=_sqrt(limits->GammaTorque2()/factor);
                if(!(link.maxForce>0||link.maxTorque>0))return false;
            }
            link.a=index(joint->PFirst_element());
            link.b=index(joint->PSecond_element());
            if(link.a>=n||link.b>=n||link.a==link.b)return false;
            switch(joint->eType){
                case CPhysicsJoint::ball:link.type=0;break;
                case CPhysicsJoint::hinge:link.type=1;break;
                case CPhysicsJoint::full_control:link.type=3;break;
                case CPhysicsJoint::slider:link.type=4;break;
                default:return false;
            }
            const bool fixedFirst=state->fixed[link.a]!=0;
            if(!readDrive(joint,link,fixedFirst))return false;
            Fvector v;
            if(link.type==4){
                // ODE has no slider anchor. The two GRE frames coincide in
                // the current pose. ODE measures A-B unless A is fixed.
                joint->GetAxisDirDynamic(0,v);
                if(!_valid(v)||v.square_magnitude()<.5f)return false;
                pack(link.axis,v,fixedFirst?1.f:-1.f);
                for(unsigned d=0;d<3;++d)link.anchor[d]=state->parts[link.b].origin[d];
                const float travel=joint->GetAxisAngle(0);
                float low,high;
                joint->GetLimits(low,high,0);
                if(fixedFirst){const float prev=low;low=-high;high=-prev;}
                if(!_valid(travel)||low!=low||high!=high)return false;
                // Reversed bounds mean free travel. Clamp ODE's infinity
                // before handing finite distances to the scene solver.
                link.low[0]=low>high?1.f:_max(-1.e6f,_min(0.f,low-travel));
                link.high[0]=low>high?0.f:_min(1.e6f,_max(0.f,high-travel));
                continue;
            }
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
                if(!_valid(angle)||lo!=lo||hi!=hi)return false;
                link.low[j]=lo>hi?-PI:_max(-PI,_min(0.f,lo-angle));
                link.high[j]=lo>hi?PI:_min(PI,_max(0.f,hi-angle));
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
    for(unsigned i=0;i<k;++i){
        auto& link=state->links[i];
        auto* joint=shell->get_JointByStoreOrder(u16(i));
        if(!joint||!joint->bActive||!readDrive(joint,link,state->fixed[link.a]!=0))return false;
    }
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
    if(state->fracture){
        const unsigned index=state->fracture-1;
        if(index>=k||!shell->get_JointByStoreOrder(u16(index))->isBreakable())return false;
        auto* split=shell->SplitterHolder();
        if(!split||!split->GammaJoint(u16(index),true))return false;
        restore(it->second);owned.erase(it);
        return true;
    }
    if(mode==GammaPlay::Return){restore(it->second);owned.erase(it);}
    return true;
}
}
