#pragma once
#include "GammaBodyOwnership.h"
#include "core/config/engine.h"
#include "GammaCharacterBody3D.h"
#include "scene/resources/3d/capsule_shape_3d.h"
#include "scene/3d/physics/kinematic_collision_3d.h"
#include "scene/3d/physics/joints/pin_joint_3d.h"
#include "scene/3d/physics/joints/hinge_joint_3d.h"
#include "scene/3d/physics/joints/generic_6dof_joint_3d.h"
#include <memory>
#include "modules/modules_enabled.gen.h"
#ifdef MODULE_JOLT_PHYSICS_ENABLED
#include "modules/jolt_physics/jolt_physics_server_3d.h"
#endif

class GammaMotionOwnership {
    using B=GammaBodyOwnership;
    struct Link {
        ObjectID root,node,shape;
        GammaPlay::Controller control{};
        Vector3 input;
        bool commanded=false,relocating=false,placed=false;
        Vector3 destination,impulse;
        int applied_stance=-1;
        GammaCharacterBody3D::ContactState contact;
        Vector2 load;
        GammaCharacterBody3D::StepSupport support;
        float jump_speed=5.f,step_height=.32f;
        std::shared_ptr<GammaPlay::Rig> rig;
        ObjectID parts[32],joints[32];
    };
    HashMap<int,Link> active;
    Ref<CapsuleShape3D> clearance;
    Array events;
    template<class T> static T *lookup(ObjectID id){
        return Object::cast_to<T>(ObjectDB::get_instance(id));
    }
    static bool usable(Node3D* n,Node3D* root){
        return n&&n->is_inside_world()&&!n->is_queued_for_deletion()&&n->get_world_3d()==root->get_world_3d()&&
            B::valid_pose(n->get_global_transform());
    }
    // Called synchronously by xrGame on the GRE game fiber. Do not mutate
    // scene resources or run user callbacks until control returns to GRE.
    static bool fit_capsule(void* space,unsigned id,unsigned token,unsigned stance,const float* center,const float* size){
        if(!space||!Thread::is_main_thread()||!Engine::get_singleton()->is_in_physics_frame())return false;
        auto* owner=static_cast<GammaMotionOwnership*>(space);
        Link* l=owner->active.getptr(int(id));
        if(!l||l->rig||l->control.token!=token)return false;
        auto* body=lookup<CharacterBody3D>(l->node);
        auto* root=lookup<Node3D>(l->root);
        if(!root||!usable(body,root)||body->get_parent()!=root)return false;
        const Vector3 c=B::read(center),s=B::read(size),old=B::read(l->control.size),base=B::read(l->control.center);
        const real_t r=MIN(s.y,MAX(s.x,s.z))*.5f;
        const real_t prior=MIN(old.y,MAX(old.x,old.z))*.5f;
        if(!c.is_finite()||!s.is_finite()||r<.005f||s.y>32||r>8)return false;
        const real_t top=c.y+s.y*.5f,foot=c.y-s.y*.5f;
        const real_t old_top=base.y+old.y*.5f,old_foot=base.y-old.y*.5f;
        // For a vertical extension of equal radius only the sweep of the
        // old upper hemisphere can hit something new. Ignore floor contact.
        const bool column=Math::is_equal_approx(r,prior)&&Math::is_equal_approx(c.x,base.x)&&
            Math::is_equal_approx(c.z,base.z)&&foot>=old_foot-.001f;
        if(!column||top>old_top+.0001f){
            auto* server=PhysicsServer3D::get_singleton();
            auto* state=server->space_get_direct_state(server->body_get_space(body->get_rid()));
            if(!state)return false;
            auto& capsule=owner->clearance;
            if(capsule.is_null())capsule.instantiate();
            const real_t bottom=column?MAX(foot,old_top-2*r):foot;
            const real_t height=MAX(2*r,top-bottom);
            capsule->set_radius(r);capsule->set_height(height);
            PS3DT::ShapeParameters query;
            query.transform=body->get_global_transform();
            query.transform.origin=query.transform.xform(Vector3(c.x,top-height*.5f,c.z));
            query.shape_rid=capsule->get_rid();
            query.collision_mask=body->get_collision_mask();
            query.exclude.insert(body->get_rid());
            List<RID> exceptions;
            server->body_get_collision_exceptions(body->get_rid(),&exceptions);
            for(const RID& rid:exceptions)query.exclude.insert(rid);
            PS3DT::ShapeResult hit;
            if(state->intersect_shape(query,&hit,1)>0)return false;
        }
        B::write(l->control.center,c);
        B::write(l->control.size,s);
        l->control.stance=int(stance);
        return true;
    }
    // A path preview is a non-mutating sweep in the same space. No solver
    // substeps, enabling the dormant body, or changing the actual velocity.
    static bool sweep_capsule(void* space,unsigned id,unsigned token,const float* target,float* result){
        if(!space||!Thread::is_main_thread()||!Engine::get_singleton()->is_in_physics_frame())return false;
        auto* l=static_cast<GammaMotionOwnership*>(space)->active.getptr(int(id));
        if(!l||l->rig||l->control.token!=token)return false;
        auto* root=lookup<Node3D>(l->root);
        auto* body=lookup<CharacterBody3D>(l->node);
        if(!root||!usable(body,root)||body->get_parent()!=root)return false;
        const Transform3D pose=body->get_global_transform();
        const Vector3 delta=root->to_global(B::read(target))-pose.origin;
        if(!delta.is_finite()||delta.length_squared()>64.f)return false;
        Ref<KinematicCollision3D> hit;
        hit.instantiate();
        const bool blocked=body->test_move(pose,delta,hit,body->get_safe_margin());
        const Vector3 endpoint=pose.origin+(blocked?hit->get_travel():delta);
        if(!endpoint.is_finite())return false;
        B::write(result,root->to_local(endpoint));
        return true;
    }
    static bool prepare(CharacterBody3D* body,Link& l){
        auto *collider=lookup<CollisionShape3D>(l.shape);
        if(!collider||collider->get_parent()!=body||collider->is_queued_for_deletion())return false;
        Ref<CapsuleShape3D> capsule=collider->get_shape();
        if(capsule.is_null())return false;
        Vector3 size=B::read(l.control.size);
        const real_t radius=MIN(size.y,MAX(size.x,size.z))*.5f;
        if(!Math::is_equal_approx(capsule->get_height(),size.y)||!Math::is_equal_approx(capsule->get_radius(),radius)){
            capsule->set_radius(radius);
            capsule->set_height(size.y);
        }
        collider->set_position(B::read(l.control.center));
        // Publish only after the real shape has been committed on the host.
        l.applied_stance=l.control.stance;
        return true;
    }
    static bool relocate(GammaR4::Session* session,int id,Link& l,Node3D* root,
            CharacterBody3D* body,const Vector3& destination,const Vector3& velocity){
        auto target=body->get_global_transform();
        target.origin=destination;
        auto next=l.control;
        B::write(next.position,root->to_local(destination));
        if(!destination.is_finite()||body->test_move(target,Vector3(),{},.001f,true))return false;
        B::write(next.velocity,velocity);
        if(!GammaR4::controller(session,id,GammaPlay::Relocate,next))return false;
        B::write(next.desired,Vector3());
        next.grounded=next.jump=0;next.hitPower=next.impact=0;
        l.control=next;
        l.commanded=false;l.support={};l.contact={};l.placed=true;l.impulse=Vector3();
        body->set_velocity(root->get_global_basis().xform(velocity));
        body->set_global_transform(target);
        body->reset_physics_interpolation();
        return true;
    }
    // Use the same support as the moving capsule. A step may rest on the
    // leading rim for a frame before the origin passes over the tread.
    static int support_material(CharacterBody3D* body,const Vector3& feet,const Vector3& up,const GammaCharacterBody3D::StepSupport& tread){
        if(!Engine::get_singleton()->is_in_physics_frame())return -1;
        auto* server=PhysicsServer3D::get_singleton();
        auto* space=server->space_get_direct_state(server->body_get_space(body->get_rid()));
        if(!space)return -1;
        const Vector3 point=tread.active()?tread.point:feet;
        PS3DT::RayParameters ray;
        ray.from=point+up*.12f;
        ray.to=point-up*.20f;
        ray.collision_mask=body->get_collision_mask();
        ray.exclude.insert(body->get_rid());
        List<RID> exceptions;
        server->body_get_collision_exceptions(body->get_rid(),&exceptions);
        for(const RID& rid:exceptions)ray.exclude.insert(rid);
        PS3DT::RayResult hit;
        if(!space->intersect_ray(ray,hit)||hit.normal.dot(up)<.45f||(tread.active()&&hit.rid!=tread.collider))return -1;
        Object* floor=ObjectDB::get_instance(hit.collider_id);
        if(!floor)return -1;
        if(hit.face_index>=0&&floor->has_method("gamma_face_flags")){
            const int64_t flags=floor->call("gamma_face_flags",hit.face_index);
            if(flags>=0)return int(flags&0x3fff);
        }
        if(!floor->has_meta("gamma_step_material"))return -1;
        const Variant material=floor->get_meta("gamma_step_material");
        if(material.get_type()!=Variant::INT)return -1;
        const int64_t index=material;
        return index>=0&&index<0x4000?int(index):-1;
    }
    void report_floor(int id,const Link& l,int previous){
        if(l.rig||previous==l.control.floorMaterial||events.size()>=128)return;
        Dictionary event;
        event["id"]=id;event["floor_material"]=l.control.floorMaterial;
        events.push_back(event);
    }
    static bool move(GammaR4::Session* session,int id,Link& l,Node3D* root,double dt,bool closing){
        auto *body=lookup<CharacterBody3D>(l.node);
        if(!usable(body,root)||body->get_parent()!=root||!prepare(body,l))return false;
        auto& c=l.control;
        const auto inverse=root->get_global_transform().inverse();
        if(!closing){
            const Basis basis=root->get_global_basis();
            const Vector3 up=basis.get_column(1);
            const Vector3 target=l.commanded?l.input:basis.xform(B::read(c.desired));
            const bool grounded=!l.placed&&(body->is_on_floor()||c.grounded);
            l.placed=false;
            const bool jump=l.commanded?l.input.y>0:c.jump!=0;
            l.commanded=false;
            const Vector3 feet=body->get_global_transform().xform(B::read(c.center))-up*(c.size[1]*.5f);
            const Vector3 dv=(l.impulse/MAX(c.mass,.01f)).limit_length(90.f);
            l.impulse=Vector3();
            const Vector3 incoming=GammaCharacterBody3D::move_body(body,feet,target,up,dt,
                    grounded?38.f:9.f,jump?l.jump_speed:0,l.step_height,grounded,l.support,dv,!c.ignoreGravity);
            c.hitPower=0;
            c.impact=GammaCharacterBody3D::resolve_contacts(body,l.contact,incoming,c.mass);
            if(c.impact>0)B::write(c.normal,inverse.basis.xform(l.contact.normal));
            c.grounded=body->is_on_floor()||l.support.active();
            const Vector3 current_feet=body->get_global_transform().xform(B::read(c.center))-up*(c.size[1]*.5f);
            c.floorMaterial=c.grounded?support_material(body,current_feet,up,l.support):-1;
            B::write(c.floorNormal,body->is_on_floor()?inverse.basis.xform(body->get_floor_normal()):Vector3(0,1,0));
        }
        if(!body->get_velocity().is_finite())return false;
        B::write(c.position,inverse.xform(body->get_global_position()));
        B::write(c.velocity,inverse.basis.xform(body->get_velocity()));
        return GammaR4::controller(session,id,closing?GammaPlay::Return:GammaPlay::Commit,c);
    }
    static bool project(GammaR4::Session* session,int id,Link& l,Node3D* root,bool closing){
        auto *holder=lookup<Node3D>(l.node);
        if(!usable(holder,root)||holder->get_parent()!=root)return false;
        auto& r=*l.rig;
        const auto inv=root->get_global_transform().inverse();
        for(unsigned j=0;j<r.joints;++j){
            auto *joint=lookup<Joint3D>(l.joints[j]);
            if(!joint||joint->is_queued_for_deletion()||joint->get_parent()!=holder)return false;
            auto& limit=r.links[j];
            if(!closing&&!r.fracture&&(limit.maxForce>0||limit.maxTorque>0)){
                Vector2 load=joint_load(joint);
                if(load.x<0)return false;
                if((limit.maxForce>0&&load.x>limit.maxForce)||(limit.maxTorque>0&&load.y>limit.maxTorque)){
                    l.load=load;
                    r.fracture=j+1;
                }
            }
        }
        for(unsigned i=0;i<r.count;++i){
            auto *body=lookup<RigidBody3D>(l.parts[i]);
            if(!usable(body,root)||body->get_parent()!=holder||
               !body->get_linear_velocity().is_finite()||!body->get_angular_velocity().is_finite())return false;
            auto& d=r.parts[i];
            Transform3D t=inv*body->get_global_transform();
            B::write(d.origin,t.origin);
            for(int j=0;j<3;++j)B::write(d.axis+3*j,t.basis.get_column(j));
            B::write(d.linear,inv.basis.xform(body->get_linear_velocity()));
            B::write(d.angular,inv.basis.xform(body->get_angular_velocity()));
        }
        // Keep graph overrides until xrGame actually changes the source drive.
        GammaPlay::Articulation previous[32];
        if(!closing)for(unsigned i=0;i<r.joints;++i)previous[i]=r.links[i];
        if(!GammaR4::rig(session,id,closing?GammaPlay::Return:GammaPlay::Commit,r))return false;
        if(!closing&&!r.fracture){
            for(unsigned i=0;i<r.joints;++i){
                auto& link=r.links[i];
                for(unsigned axis=0;axis<(link.type==4?1:link.type);++axis){
                    if(previous[i].speed[axis]==link.speed[axis]&&previous[i].effort[axis]==link.effort[axis])continue;
                    if(!set_drive(lookup<Joint3D>(l.joints[i]),axis,link.speed[axis],link.effort[axis],link.type==4))return false;
                }
            }
        }
        return true;
    }
    static void discard(GammaR4::Session *session,int id,Link& l,bool cancel){
        if(cancel){
            if(l.rig)GammaR4::rig(session,id,GammaPlay::Cancel,*l.rig);
            else GammaR4::controller(session,id,GammaPlay::Cancel,l.control);
        }
        if(l.rig){
            for(unsigned j=0;j<l.rig->joints;++j){
                if(auto *joint=lookup<Joint3D>(l.joints[j]))joint->queue_free();
            }
            for(unsigned i=0;i<l.rig->count;++i){
                if(auto *b=lookup<RigidBody3D>(l.parts[i])){
                    b->set_collision_layer(0);b->set_collision_mask(0);b->set_freeze_enabled(true);
                    b->queue_free();
                }
            }
        }else if(auto *b=lookup<CharacterBody3D>(l.node)){
            b->set_collision_layer(0);b->set_collision_mask(0);
        }
        if(auto *node=lookup<Node3D>(l.node))node->queue_free();
    }
    static Joint3D *make_joint(const GammaPlay::Articulation& a){
        Basis axes;
        Joint3D *node=nullptr;
        if(a.type==0)node=memnew(PinJoint3D);
        else if(a.type==1){
            const Vector3 z=B::read(a.axis).normalized();
            if(z.is_zero_approx())return nullptr;
            const auto x=(Math::abs(z.y)<.9?Vector3(0,1,0):Vector3(1,0,0)).cross(z).normalized();
            axes.set_column(0,x);axes.set_column(1,z.cross(x));axes.set_column(2,z);
            auto* hinge=memnew(HingeJoint3D);
            hinge->set_param(HingeJoint3D::PARAM_LIMIT_LOWER,a.low[0]);
            hinge->set_param(HingeJoint3D::PARAM_LIMIT_UPPER,a.high[0]);
            hinge->set_flag(HingeJoint3D::FLAG_USE_LIMIT,true);
            node=hinge;
        }else if(a.type==4){
            const Vector3 x=B::read(a.axis).normalized();
            if(x.is_zero_approx())return nullptr;
            const Vector3 y=(Math::abs(x.y)<.9?Vector3(0,1,0):Vector3(0,0,1)).cross(x).normalized();
            axes.set_column(0,x);axes.set_column(1,y);axes.set_column(2,x.cross(y));
            auto* guide=memnew(Generic6DOFJoint3D);
            if(!set_guide(guide,a.low[0],a.high[0])){memdelete(guide);return nullptr;}
            node=guide;
        }else if(a.type==3){
            Vector3 x=B::read(a.axis).normalized(),z=B::read(a.axis+6).normalized();
            Vector3 y=z.cross(x).normalized();
            if(y.is_zero_approx())return nullptr;
            axes.set_column(0,x);axes.set_column(1,y);axes.set_column(2,x.cross(y));
            using Joint=Generic6DOFJoint3D;
            auto *joint=memnew(Joint);
            joint->set_flag_x(Joint::FLAG_ENABLE_LINEAR_LIMIT,true);
            joint->set_flag_x(Joint::FLAG_ENABLE_ANGULAR_LIMIT,true);
            joint->set_param_x(Joint::PARAM_ANGULAR_LOWER_LIMIT,a.low[0]);
            joint->set_param_x(Joint::PARAM_ANGULAR_UPPER_LIMIT,a.high[0]);
            joint->set_flag_y(Joint::FLAG_ENABLE_LINEAR_LIMIT,true);
            joint->set_flag_y(Joint::FLAG_ENABLE_ANGULAR_LIMIT,true);
            joint->set_param_y(Joint::PARAM_ANGULAR_LOWER_LIMIT,a.low[1]);
            joint->set_param_y(Joint::PARAM_ANGULAR_UPPER_LIMIT,a.high[1]);
            joint->set_flag_z(Joint::FLAG_ENABLE_LINEAR_LIMIT,true);
            joint->set_flag_z(Joint::FLAG_ENABLE_ANGULAR_LIMIT,true);
            joint->set_param_z(Joint::PARAM_ANGULAR_LOWER_LIMIT,a.low[2]);
            joint->set_param_z(Joint::PARAM_ANGULAR_UPPER_LIMIT,a.high[2]);
            node=joint;
        }else return nullptr;
        node->set_exclude_nodes_from_collision(true);
        node->set_transform(Transform3D(axes,B::read(a.anchor)));
        for(unsigned i=0;i<(a.type==4?1:a.type);++i){
            if(a.effort[i]>0&&!set_drive(node,i,a.speed[i],a.effort[i],a.type==4)){
                memdelete(node);return nullptr;
            }
        }
        return node;
    }
public:
    // A prismatic guide only translates along local X. Use a 6DOF so
    // the same solver provides hard stops, linear drive and reaction loads.
    static bool set_guide(Generic6DOFJoint3D* g,float low,float high){
        if(!Thread::is_main_thread()||!g||g->is_queued_for_deletion()||
           !Math::is_finite(low)||!Math::is_finite(high))return false;
        using J=Generic6DOFJoint3D;
        g->set_meta("gamma_guide",true);
        g->set_param_x(J::PARAM_LINEAR_LOWER_LIMIT,low);
        g->set_param_x(J::PARAM_LINEAR_UPPER_LIMIT,high);
        g->set_flag_x(J::FLAG_ENABLE_LINEAR_LIMIT,low<=high);
        for(auto param:{J::PARAM_LINEAR_LOWER_LIMIT,J::PARAM_LINEAR_UPPER_LIMIT}){
            g->set_param_y(param,0);g->set_param_z(param,0);
        }
        g->set_flag_y(J::FLAG_ENABLE_LINEAR_LIMIT,true);
        g->set_flag_z(J::FLAG_ENABLE_LINEAR_LIMIT,true);
        for(auto param:{J::PARAM_ANGULAR_LOWER_LIMIT,J::PARAM_ANGULAR_UPPER_LIMIT}){
            g->set_param_x(param,0);g->set_param_y(param,0);g->set_param_z(param,0);
        }
        g->set_flag_x(J::FLAG_ENABLE_ANGULAR_LIMIT,true);
        g->set_flag_y(J::FLAG_ENABLE_ANGULAR_LIMIT,true);
        g->set_flag_z(J::FLAG_ENABLE_ANGULAR_LIMIT,true);
        return true;
    }
    static bool set_drive(Joint3D* joint,int axis,float speed,float effort,bool linear){
        if(!Thread::is_main_thread()||!joint||joint->is_queued_for_deletion()||axis<0||axis>2||
           !Math::is_finite(speed)||!Math::is_finite(effort)||effort<0)return false;
        if(auto* hinge=Object::cast_to<HingeJoint3D>(joint)){
            if(linear||axis!=0)return false;
            auto* engine=Engine::get_singleton();
            const double dt=engine->get_effective_time_scale()/engine->get_user_physics_ticks_per_second();
            if(!(dt>0)||!Math::is_finite(float(dt*effort)))return false;
            hinge->set_param(HingeJoint3D::PARAM_MOTOR_TARGET_VELOCITY,speed);
            hinge->set_param(HingeJoint3D::PARAM_MOTOR_MAX_IMPULSE,effort*dt);
            hinge->set_flag(HingeJoint3D::FLAG_ENABLE_MOTOR,effort>0);
            return true;
        }
        using J=Generic6DOFJoint3D;
        auto* g=Object::cast_to<J>(joint);
        if(!g)return false;
        const auto velocity=linear?J::PARAM_LINEAR_MOTOR_TARGET_VELOCITY:J::PARAM_ANGULAR_MOTOR_TARGET_VELOCITY;
        const auto limit=linear?J::PARAM_LINEAR_DRIVE_FORCE_LIMIT:J::PARAM_ANGULAR_DRIVE_TORQUE_LIMIT;
        const auto enabled=linear?J::FLAG_ENABLE_LINEAR_MOTOR:J::FLAG_ENABLE_ANGULAR_MOTOR;
        if(axis==0){g->set_param_x(velocity,speed);g->set_param_x(limit,effort);g->set_flag_x(enabled,effort>0);}
        if(axis==1){g->set_param_y(velocity,speed);g->set_param_y(limit,effort);g->set_flag_y(enabled,effort>0);}
        if(axis==2){g->set_param_z(velocity,speed);g->set_param_z(limit,effort);g->set_flag_z(enabled,effort>0);}
        return true;
    }
    // Only query solver data on the synchronized physics tick.
    static Vector2 joint_load(Joint3D* joint){
#ifdef MODULE_JOLT_PHYSICS_ENABLED
        if(!Thread::is_main_thread()||!Engine::get_singleton()->is_in_physics_frame()||
           !joint||!joint->is_inside_tree()||joint->is_queued_for_deletion())return Vector2(-1,-1);
        auto* s=JoltPhysicsServer3D::get_singleton();
        RID rid=joint->get_rid();
        if(!s||!rid.is_valid()||!s->get_joint(rid))return Vector2(-1,-1);
        switch(s->joint_get_type(rid)){
            case PS3DE::JOINT_TYPE_PIN:return Vector2(s->pin_joint_get_applied_force(rid),0);
            case PS3DE::JOINT_TYPE_HINGE:return Vector2(s->hinge_joint_get_applied_force(rid),s->hinge_joint_get_applied_torque(rid));
            case PS3DE::JOINT_TYPE_6DOF:return Vector2(s->generic_6dof_joint_get_applied_force(rid),s->generic_6dof_joint_get_applied_torque(rid));
            case PS3DE::JOINT_TYPE_CONE_TWIST:return Vector2(s->cone_twist_joint_get_applied_force(rid),s->cone_twist_joint_get_applied_torque(rid));
            case PS3DE::JOINT_TYPE_SLIDER:return Vector2(s->slider_joint_get_applied_force(rid),s->slider_joint_get_applied_torque(rid));
            default:break;
        }
#endif
        return Vector2(-1,-1);
    }
    bool set_step_height(int id,float meters){
        Link* l=active.getptr(id);
        if(!l||l->rig||!(meters>=0&&meters<=.6f))return false;
        l->step_height=meters;
        return true;
    }
    bool set_damage_scale(int id,float value){
        Link* l=active.getptr(id);
        if(!l||l->rig||!(value>=0&&value<=1))return false;
        l->control.damageScale=value;
        return true;
    }
    Array take_events(){
        Array result=events;
        events=Array();
        return result;
    }
    Node3D* get(int id) const{
        const Link* l=active.getptr(id);
        return l?lookup<Node3D>(l->node):nullptr;
    }
    Dictionary inspect(GammaR4::Session *session,int id,bool rig) const{
        Dictionary out;
        if(id<0||id>=65535||!Thread::is_main_thread())return out;
        if(!rig){
            GammaPlay::Controller c{};
            if(!GammaR4::controller(session,id,GammaPlay::Inspect,c))return out;
            out["size"]=B::read(c.size);out["center"]=B::read(c.center);
            out["position"]=B::read(c.position);out["velocity"]=B::read(c.velocity);
            out["grounded"]=bool(c.grounded);
            out["mass"]=c.mass;out["min_crash_speed"]=c.minimum;out["max_crash_speed"]=c.maximum;
        }else{
            auto r=std::make_unique<GammaPlay::Rig>();
            if(!GammaR4::rig(session,id,GammaPlay::Inspect,*r))return out;
            PackedInt32Array bones,types;
            for(unsigned i=0;i<r->count;++i)bones.push_back(r->bones[i]);
            for(unsigned i=0;i<r->joints;++i)types.push_back(r->links[i].type);
            PackedVector2Array limits;
            for(unsigned i=0;i<r->joints;++i)limits.push_back(Vector2(r->links[i].maxForce,r->links[i].maxTorque));
            PackedVector3Array speeds,efforts,low,high;
            for(unsigned i=0;i<r->joints;++i){
                const auto& a=r->links[i];
                speeds.push_back(B::read(a.speed));efforts.push_back(B::read(a.effort));
                low.push_back(B::read(a.low));high.push_back(B::read(a.high));
            }
            out["motor_speeds"]=speeds;out["motor_limits"]=efforts;
            out["joint_lower"]=low;out["joint_upper"]=high;
            out["break_limits"]=limits;
            out["bones"]=bones;out["joints"]=types;out["position"]=B::read(r->parts[0].origin);
        }
        return out;
    }
    Node3D *take(GammaR4::Session* session,int id,Node3D* root,bool rig,uint32_t layer,uint32_t mask){
        if(!Thread::is_main_thread()||id<0||id>=65535||!root||!root->is_inside_world()||
           !usable(root,root)||active.has(id)||active.size()>=64)return nullptr;
        Link l;
        l.root=root->get_instance_id();
        if(rig){
            l.rig=std::make_shared<GammaPlay::Rig>();
            auto& r=*l.rig;
            if(!GammaR4::rig(session,id,GammaPlay::Acquire,r))return nullptr;
            auto* holder=memnew(Node3D);
            l.node=holder->get_instance_id();
            holder->set_name("Rig_"+String::num_int64(id));
            holder->set_meta("alife_id",id);
            for(unsigned i=0;i<r.count;++i){
                auto* body=B::make_part(id,r.parts[i],layer,mask);
                l.parts[i]=body->get_instance_id();
                body->set_name("Bone_"+String::num_int64(r.bones[i]));
                body->set_meta("bone_id",int(r.bones[i]));
                body->set_freeze_enabled(r.fixed[i]!=0);
                holder->add_child(body);
            }
            for(unsigned j=0;j<r.joints;++j){
                auto& a=r.links[j];
                auto* joint=make_joint(a);
                if(!joint){
                    GammaR4::rig(session,id,GammaPlay::Cancel,r);
                    memdelete(holder);return nullptr;
                }
                joint->set_name("Joint_"+String::num_int64(j));
                l.joints[j]=joint->get_instance_id();
                holder->add_child(joint);
                joint->set_node_a(joint->get_path_to(lookup<RigidBody3D>(l.parts[a.a])));
                joint->set_node_b(joint->get_path_to(lookup<RigidBody3D>(l.parts[a.b])));
            }
            root->add_child(holder,false,Node::INTERNAL_MODE_BACK);
            for(unsigned i=0;i<r.count;++i){
                auto *body=lookup<RigidBody3D>(l.parts[i]);
                if(!body){discard(session,id,l,true);return nullptr;}
                body->set_linear_velocity(root->get_global_basis().xform(B::read(r.parts[i].linear)));
                body->set_angular_velocity(root->get_global_basis().xform(B::read(r.parts[i].angular)));
            }
        }else{
            auto& c=l.control;
            c.space=this;c.fit=fit_capsule;c.sweep=sweep_capsule;
            if(!GammaR4::controller(session,id,GammaPlay::Acquire,c))return nullptr;
            auto *body=memnew(CharacterBody3D);
            l.node=body->get_instance_id();
            body->set_name("Character_"+String::num_int64(id));
            body->set_meta("alife_id",id);
            body->set_position(B::read(c.position));
            body->set("up_direction",root->get_global_basis().get_column(1));
            body->set_floor_snap_length(.15f);
            body->set_collision_layer(layer);body->set_collision_mask(mask);
            auto *shape=memnew(CollisionShape3D);
            Ref<CapsuleShape3D> capsule;
            capsule.instantiate();
            shape->set_shape(capsule);
            l.shape=shape->get_instance_id();
            body->add_child(shape);
            prepare(body,l);
            body->set_velocity(root->get_global_basis().xform(B::read(c.velocity)));
            root->add_child(body,false,Node::INTERNAL_MODE_BACK);
        }
        auto *node=lookup<Node3D>(l.node);
        if(!node||node->get_parent()!=root){discard(session,id,l,true);return nullptr;}
        active.insert(id,l);
        return node;
    }
    Dictionary sweep_character(int id,const Vector3& destination){
        Dictionary out;
        if(!Thread::is_main_thread()||!destination.is_finite())return out;
        const auto* l=active.getptr(id);
        if(!l||l->rig)return out;
        auto* root=lookup<Node3D>(l->root);
        if(!root||!root->is_inside_world())return out;
        float goal[3],reached[3];
        B::write(goal,root->to_local(destination));
        if(!sweep_capsule(this,id,l->control.token,goal,reached))return out;
        const Vector3 point=root->to_global(B::read(reached));
        out["position"]=point;
        out["clear"]=point.distance_squared_to(destination)<=.002f*.002f;
        return out;
    }
    int player_grip() const{
        const auto* l=active.getptr(0);
        return l&&!l->rig?l->control.grabTarget:-1;
    }
    bool set_player_grip(GammaR4::Session* session,int target){
        if(!Thread::is_main_thread()||target< -1||target==0||target>=65535)return false;
        auto* l=active.getptr(0);
        if(!l||l->rig)return false;
        auto state=l->control;
        state.grabTarget=target;
        if(!GammaR4::controller(session,0,GammaPlay::Grip,state))return false;
        l->control.grabTarget=target;
        return true;
    }
    int character_gravity(int id) const{
        const auto* l=active.getptr(id);
        return l&&!l->rig?int(!l->control.ignoreGravity):-1;
    }
    bool set_character_gravity(GammaR4::Session* session,int id,bool enabled){
        if(!Thread::is_main_thread())return false;
        auto* l=active.getptr(id);
        if(!l||l->rig)return false;
        auto state=l->control;
        state.ignoreGravity=!enabled;
        if(!GammaR4::controller(session,id,GammaPlay::Gravity,state))return false;
        l->control.ignoreGravity=state.ignoreGravity;
        return true;
    }
    int floor_material(int id) const{
        const auto* l=active.getptr(id);
        return l&&!l->rig?l->control.floorMaterial:-1;
    }
    int player_stance() const{
        const auto* l=active.getptr(0);
        return l&&!l->rig?l->applied_stance:-1;
    }
    bool set_player_stance(GammaR4::Session* session,int stance){
        if(!Thread::is_main_thread()||stance < -1||stance>2)return false;
        const auto* l=active.getptr(0);
        if(!l||l->rig)return false;
        auto request=l->control;
        request.stance=stance;
        return GammaR4::controller(session,0,GammaPlay::RequestStance,request);
    }
    bool apply_impulse(int id,const Vector3& impulse){
        if(!Thread::is_main_thread()||!impulse.is_finite()||impulse.is_zero_approx())return false;
        auto* l=active.getptr(id);
        if(!l||l->rig||l->relocating||!(l->control.mass>0)||
            impulse.length_squared()>1.e8f||(l->impulse+impulse).length_squared()>1.e8f)return false;
        l->impulse+=impulse;
        return true;
    }
    bool request_relocation(int id,const Vector3& destination){
        if(!Thread::is_main_thread()||!destination.is_finite())return false;
        auto* l=active.getptr(id);
        if(!l||l->rig||l->relocating)return false;
        l->destination=destination;l->relocating=true;
        return true;
    }
    bool command(int id,Vector3 velocity,bool jump,float speed){
        auto* l=active.getptr(id);
        if(!l||l->rig||!velocity.is_finite()||velocity.length_squared()>10000||!(speed>0&&speed<=25))return false;
        l->commanded=true;l->input=velocity;l->input.y=jump?1:0;l->jump_speed=speed;return true;
    }
    bool release(GammaR4::Session* session,int id){
        Link* l=active.getptr(id);
        if(!l||!GammaR4::service_ready(session))return false;
        auto* root=lookup<Node3D>(l->root);
        bool ok=root&&root->is_inside_world()&&B::valid_pose(root->get_global_transform())&&
            (l->rig?project(session,id,*l,root,true):move(session,id,*l,root,0,true));
        discard(session,id,*l,!ok);
        active.erase(id);
        return ok;
    }
    void sync(GammaR4::Session *session,double delta,bool closing){
        if(active.is_empty()||(!closing&&!GammaR4::service_ready(session)))return;
        LocalVector<int> ids;
        for(auto& pair:active)ids.push_back(pair.key);
        for(int id:ids){
            auto* l=active.getptr(id);
            if(!l)continue;
            auto* root=lookup<Node3D>(l->root);
            const bool valid=root&&root->is_inside_world()&&B::valid_pose(root->get_global_transform());
            const int previous_floor=l->control.floorMaterial;
            if(!closing&&!l->rig){
                GammaPlay::Controller requested{};
                requested.token=l->control.token;
                const bool scripted=GammaR4::controller(session,id,GammaPlay::ReadRelocation,requested);
                l->control.ignoreGravity=requested.ignoreGravity;
                if(valid)l->impulse+=root->get_global_basis().xform(B::read(requested.kick));
                auto* body=lookup<CharacterBody3D>(l->node);
                const Vector3 velocity=requested.overrideVelocity?B::read(requested.velocity):Vector3();
                if(scripted||l->relocating){
                    // A graph request queued after the previous game tick takes precedence.
                    const Vector3 target=l->relocating?l->destination:
                        (valid?root->to_global(B::read(requested.position)):Vector3());
                    const bool graph=l->relocating;
                    l->relocating=false;
                    const bool accepted=valid&&usable(body,root)&&body->get_parent()==root&&prepare(body,*l)&&
                        relocate(session,id,*l,root,body,target,graph?Vector3():velocity);
                    Dictionary event;
                    event["id"]=id;event["destination"]=target;event["accepted"]=accepted;
                    events.push_back(event);
                    if(accepted){report_floor(id,*l,previous_floor);continue;}
                }else if(requested.overrideVelocity&&valid&&usable(body,root)&&velocity.is_finite()){
                    body->set_velocity(root->get_global_basis().xform(velocity));
                    if(velocity.y>0)l->support={};
                }
            }
            bool ok=valid&&
                (l->rig?project(session,id,*l,root,closing):move(session,id,*l,root,delta,closing));
            if(ok&&!closing)report_floor(id,*l,previous_floor);
            const bool broken=ok&&l->rig&&l->rig->fracture;
            if(ok&&!closing&&events.size()<128&&(broken||(!l->rig&&l->control.impact>=.5f))){
                Dictionary event;
                event["id"]=id;
                if(broken){
                    event["joint"]=int(l->rig->fracture-1);
                    event["force"]=l->load.x;event["torque"]=l->load.y;
                }else{
                    event["speed"]=l->control.impact;event["power"]=l->control.hitPower;
                    event["normal"]=l->contact.normal;event["point"]=l->contact.point;
                }
                events.push_back(event);
            }
            if(!ok||closing||broken){
                discard(session,id,*l,!ok);
                active.erase(id);
            }
        }
    }
};
