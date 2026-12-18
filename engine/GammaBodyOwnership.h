#pragma once
#include "scene/3d/physics/rigid_body_3d.h"
#include "scene/3d/physics/collision_shape_3d.h"
#include "scene/resources/3d/box_shape_3d.h"
#include "scene/resources/3d/sphere_shape_3d.h"
#include "scene/resources/3d/cylinder_shape_3d.h"
#include "GammaR4Session.h"

// The native GRE physics space owns adopted bodies. No external pointers
// survive a step. The X-Ray side checks a generation for every state write.
class GammaBodyOwnership {
    friend class GammaMotionOwnership;
    friend class GammaR4Runtime;
    static RigidBody3D *make_part(int id,const GammaPlay::Dynamics& d,uint32_t layer,uint32_t mask){
        auto *node=memnew(RigidBody3D);
        node->set_name("Dynamics_"+String::num_int64(id));
        node->set_meta("alife_id",id);
        node->set_transform(pose(d));
        node->set_mass(d.mass);
        node->set_collision_layer(layer);
        node->set_collision_mask(mask);
        node->set_center_of_mass_mode(RigidBody3D::CENTER_OF_MASS_MODE_CUSTOM);
        node->set_center_of_mass(read(d.massCenter));
        for(unsigned i=0;i<d.shapeCount;++i){
            const auto &part=d.shapes[i];
            auto *collider=memnew(CollisionShape3D);
            if(part.kind==GammaPlay::Ball){
                Ref<SphereShape3D> ball;
                ball.instantiate();ball->set_radius(part.size[0]*.5f);
                collider->set_shape(ball);
            }else if(part.kind==GammaPlay::Cylinder){
                Ref<CylinderShape3D> cylinder;
                cylinder.instantiate();cylinder->set_height(part.size[1]);cylinder->set_radius(part.size[0]*.5f);
                collider->set_shape(cylinder);
            }else{
                Ref<BoxShape3D> box;
                box.instantiate();box->set_size(read(part.size));
                collider->set_shape(box);
            }
            collider->set_transform(pose(part));
            node->add_child(collider);
        }
        return node;
    }
    struct Binding {
        ObjectID rigid,level;
        unsigned token;
    };
    HashMap<int,Binding> dynamic;
    static Vector3 read(const float* p){return Vector3(p[0],p[1],p[2]);}
    static void write(float* p,const Vector3& v){p[0]=v.x;p[1]=v.y;p[2]=v.z;}
    template<typename Pose> static Transform3D pose(const Pose& d){
        Basis axes;
        for(int i=0;i<3;i++)axes.set_column(i,read(d.axis+i*3));
        return Transform3D(axes.orthonormalized(),read(d.origin));
    }
    static bool valid_pose(const Transform3D& value){
        return value.is_finite()&&value.basis.is_orthonormal()&&value.basis.determinant()>0;
    }
    static bool send(GammaR4::Session *session,int id,const Binding& link,GammaPlay::Ownership action){
        auto *node=Object::cast_to<RigidBody3D>(ObjectDB::get_instance(link.rigid));
        auto *root=Object::cast_to<Node3D>(ObjectDB::get_instance(link.level));
        GammaPlay::Dynamics d{};
        d.token=link.token;
        if(root&&node&&root->is_inside_world()&&node->is_inside_world()&&node->get_world_3d()==root->get_world_3d()&&
            valid_pose(root->get_global_transform())&&valid_pose(node->get_global_transform())&&
            node->get_linear_velocity().is_finite()&&node->get_angular_velocity().is_finite()){
            const Transform3D inverse=root->get_global_transform().inverse();
            const Transform3D local=inverse*node->get_global_transform();
            write(d.origin,local.origin);
            for(int i=0;i<3;++i)write(d.axis+3*i,local.basis.get_column(i));
            write(d.linear,inverse.basis.xform(node->get_linear_velocity()));
            write(d.angular,inverse.basis.xform(node->get_angular_velocity()));
            if(GammaR4::transfer(session,id,action,d))return true;
        }
        GammaR4::transfer(session,id,GammaPlay::Cancel,d);
        return false;
    }
    void remove(int id){
        auto *node=get(id);
        dynamic.erase(id);
        if(node){
            node->set_collision_layer(0);
            node->set_collision_mask(0);
            node->set_freeze_enabled(true);
            node->queue_free();
        }
    }
public:
    Dictionary inspect(GammaR4::Session *session,int id)const{
        Dictionary result;
        GammaPlay::Dynamics d{};
        if(id<0||id>=65535||!GammaR4::transfer(session,id,GammaPlay::Inspect,d))return result;
        result["transform"]=pose(d);result["mass"]=d.mass;result["size"]=read(d.size);result["center"]=read(d.center);
        result["center_of_mass"]=read(d.massCenter);
        Array shapes;
        for(unsigned i=0;i<d.shapeCount;++i){
            const auto &part=d.shapes[i];
            Dictionary component;
            component["shape"]=part.kind==GammaPlay::Ball?"sphere":part.kind==GammaPlay::Cylinder?"cylinder":"box";
            component["transform"]=pose(part);
            component["size"]=read(part.size);
            shapes.push_back(component);
        }
        result["shapes"]=shapes;
        result["linear_velocity"]=read(d.linear);result["angular_velocity"]=read(d.angular);
        return result;
    }
    RigidBody3D *get(int id)const{
        const Binding *link=dynamic.getptr(id);
        return link?Object::cast_to<RigidBody3D>(ObjectDB::get_instance(link->rigid)):nullptr;
    }
    RigidBody3D *take(GammaR4::Session *session,int id,Node3D *root,uint32_t layer,uint32_t mask){
        if(!Thread::is_main_thread()||id<0||id>=65535||!root||!root->is_inside_world()||
            !valid_pose(root->get_global_transform())||root->is_queued_for_deletion()||
            dynamic.has(id)||dynamic.size()>=256)return nullptr;
        GammaPlay::Dynamics d{};
        if(!GammaR4::transfer(session,id,GammaPlay::Acquire,d))return nullptr;
        auto *node=make_part(id,d,layer,mask);
        const auto instance=node->get_instance_id();
        root->add_child(node,false,Node::INTERNAL_MODE_BACK);
        node=Object::cast_to<RigidBody3D>(ObjectDB::get_instance(instance));
        if(!node||node->get_parent()!=root){
            GammaR4::transfer(session,id,GammaPlay::Cancel,d);
            if(node)node->queue_free();
            return nullptr;
        }
        node->set_linear_velocity(root->get_global_basis().xform(read(d.linear)));
        node->set_angular_velocity(root->get_global_basis().xform(read(d.angular)));
        dynamic.insert(id,{instance,root->get_instance_id(),d.token});
        return node;
    }
    bool give_back(GammaR4::Session *session,int id){
        const auto *link=dynamic.getptr(id);
        if(!link)return false;
        bool ok=send(session,id,*link,GammaPlay::Return);
        remove(id);
        return ok;
    }
    void sync(GammaR4::Session *session,bool closing){
        if(dynamic.is_empty()||(!closing&&!GammaR4::service_ready(session)))return;
        LocalVector<int> retired;
        for(const auto& pair:dynamic){
            auto* node=get(pair.key);
            bool release=closing||!node||node->is_queued_for_deletion();
            if(!send(session,pair.key,pair.value,release?GammaPlay::Return:GammaPlay::Commit)||release)
                retired.push_back(pair.key);
        }
        for(int id:retired)remove(id);
    }
};
