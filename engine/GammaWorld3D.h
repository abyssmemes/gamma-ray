#pragma once
#include "core/config/engine.h"
#include "core/io/resource_loader.h"
#include "core/object/callable_mp.h"
#include "scene/3d/camera_3d.h"
#include "scene/3d/physics/character_body_3d.h"
#include "scene/3d/physics/rigid_body_3d.h"
#include "scene/main/viewport.h"
#include "scene/resources/3d/world_3d.h"
#include "servers/physics_3d/direct_states/physics_direct_space_state_3d.h"
#include "scene/resources/packed_scene.h"
#include "GammaBallistics.h"
#ifdef WINDOWS_ENABLED
#include "GammaLevelResource.h"
#endif

// The registry never owns a second transform, collision body or render proxy.
// Keys survive an unload, instance IDs are valid only for live scene nodes.
class GammaWorld3D : public Node3D {
    GDCLASS(GammaWorld3D, Node3D);
    HashMap<StringName, ObjectID> objects;
    HashMap<ObjectID, StringName> reverse;
    HashSet<ObjectID> regions;
    NodePath observer_path;
    Vector3 last, predicted;
    ObjectID previous;
    uint64_t tick = UINT64_MAX;
    int remaining = 0;
    int budget = 2;
    double ahead = 1.0;
    GammaBallistics ballistics;
#ifdef WINDOWS_ENABLED
    struct Window {
        Ref<GammaXRayLevel> data;
        Vector2i cell;
    };
    HashMap<ObjectID,Window> windows;
#endif

protected:
    static void _bind_methods() {
#ifdef WINDOWS_ENABLED
        ClassDB::bind_method(D_METHOD("set_level_window","body","reader","cell"),&GammaWorld3D::set_level_window);
#endif
        ClassDB::bind_method(D_METHOD("launch_round","origin","velocities","profile","source"),&GammaWorld3D::launch_round,DEFVAL(Variant()));
        ClassDB::bind_method(D_METHOD("projectile_count"),&GammaWorld3D::projectile_count);
        ADD_SIGNAL(MethodInfo("projectile_hit", PropertyInfo(Variant::DICTIONARY,"event")));
        ADD_SIGNAL(MethodInfo("projectile_expired", PropertyInfo(Variant::DICTIONARY,"event")));
        ClassDB::bind_static_method("GammaWorld3D",D_METHOD("find_world","node"),&GammaWorld3D::find_world);
        ClassDB::bind_method(D_METHOD("ray_query","from","to","mask"),&GammaWorld3D::ray_query,DEFVAL(UINT32_MAX));
        ClassDB::bind_method(D_METHOD("is_space_ready","point"),&GammaWorld3D::is_space_ready);
        ClassDB::bind_method(D_METHOD("set_observer_path","path"), &GammaWorld3D::set_observer_path);
        ClassDB::bind_method(D_METHOD("get_observer_path"), &GammaWorld3D::get_observer_path);
        ClassDB::bind_method(D_METHOD("get_observer"), &GammaWorld3D::get_observer);
        ClassDB::bind_method(D_METHOD("set_lookahead","seconds"), &GammaWorld3D::set_lookahead);
        ClassDB::bind_method(D_METHOD("get_lookahead"), &GammaWorld3D::get_lookahead);
        ClassDB::bind_method(D_METHOD("set_activation_budget","count"), &GammaWorld3D::set_activation_budget);
        ClassDB::bind_method(D_METHOD("get_activation_budget"), &GammaWorld3D::get_activation_budget);
        ClassDB::bind_method(D_METHOD("track_entity","key","node"), &GammaWorld3D::track_entity);
        ClassDB::bind_method(D_METHOD("release_entity","key","node"), &GammaWorld3D::release_entity);
        ClassDB::bind_method(D_METHOD("get_entity","key"), &GammaWorld3D::get_entity);
        ClassDB::bind_method(D_METHOD("identify","node"), &GammaWorld3D::identify);
        ADD_PROPERTY(PropertyInfo(Variant::NODE_PATH,"observer_path",PROPERTY_HINT_NODE_PATH_VALID_TYPES,"Node3D"),"set_observer_path","get_observer_path");
        ADD_PROPERTY(PropertyInfo(Variant::FLOAT,"lookahead",PROPERTY_HINT_RANGE,"0,5,0.05,suffix:s"),"set_lookahead","get_lookahead");
        ADD_PROPERTY(PropertyInfo(Variant::INT,"activation_budget",PROPERTY_HINT_RANGE,"1,32"),"set_activation_budget","get_activation_budget");
        ADD_SIGNAL(MethodInfo("entity_entered",PropertyInfo(Variant::STRING_NAME,"key"),PropertyInfo(Variant::OBJECT,"node",PROPERTY_HINT_NODE_TYPE,"Node3D")));
        ADD_SIGNAL(MethodInfo("entity_left",PropertyInfo(Variant::STRING_NAME,"key")));
    }
    void _notification(int what) {
        if (what==NOTIFICATION_INTERNAL_PHYSICS_PROCESS) {
            ballistics.step(*this,get_physics_process_delta_time());
            if (!ballistics.count()) set_physics_process_internal(false);
        }
        if (what==NOTIFICATION_EXIT_TREE) {
            ballistics.clear();
#ifdef WINDOWS_ENABLED
            windows.clear();
#endif
            objects.clear();reverse.clear();previous=ObjectID();tick=UINT64_MAX;
        }
    }

public:
    void add_region(ObjectID id){regions.insert(id);}
    void remove_region(ObjectID id){regions.erase(id);}
    bool is_space_ready(Vector3 point) const;
    static GammaWorld3D *find_world(Node *node){
        for(Node *p=node;p;p=p->get_parent())if(auto *world=Object::cast_to<GammaWorld3D>(p))return world;
        return nullptr;
    }
#ifdef WINDOWS_ENABLED
    void set_level_window(CollisionObject3D *body, const Ref<GammaXRayLevel> &reader, Vector2i cell) {
        if (!body) return;
        if (reader.is_null()) windows.erase(body->get_instance_id());
        else if (find_world(body)==this) windows.insert(body->get_instance_id(), Window{reader,cell});
    }
#endif
    // Merge contacts by actual segment distance. The local mesh remains
    // authoritative inside the 3x3 window and all dynamic bodies use Jolt.
    bool intersect(PhysicsDirectSpaceState3D *space, const PS3DT::RayParameters &query,
            PS3DT::RayResult &result, int64_t &flags, int64_t &source_face) const {
        bool hit = space->intersect_ray(query,result);
#ifdef WINDOWS_ENABLED
        for (const auto &pair : windows) {
            auto *body = Object::cast_to<CollisionObject3D>(ObjectDB::get_instance(pair.key));
            if (!body || !body->is_inside_world() || body->is_queued_for_deletion() ||
                    !(body->get_collision_layer() & query.collision_mask) ||
                    query.exclude.has(body->get_rid()) || body->get_world_3d()!=get_world_3d()) continue;
            const Transform3D pose = body->get_global_transform();
            if (Math::is_zero_approx(pose.basis.determinant())) continue;
            const auto inverse = pose.affine_inverse();
            const auto a = inverse.xform(query.from);
            const auto b = inverse.xform(hit ? result.position : query.to);
            auto inside = [&](const Vector3 &p) {
                const auto &cell = pair.value.cell;
                return p.x >= (cell.x-1)*32.0 && p.x < (cell.x+2)*32.0 &&
                       p.z >= (cell.y-1)*32.0 && p.z < (cell.y+2)*32.0;
            };
            if (inside(a) && inside(b)) continue;
            GammaCore::LevelContact contact;
            if (!pair.value.data->trace(a,b,contact) || (hit && contact.fraction>=.999999f)) continue;
            result.position=pose.xform(a.lerp(b,contact.fraction));
            result.normal=inverse.basis.transposed().xform(Vector3(contact.normal[0],contact.normal[1],contact.normal[2])).normalized();
            result.collider_id=pair.key;
            result.rid=body->get_rid();
            result.shape=0;
            result.face_index=-1;
            flags=contact.flags;
            source_face=contact.face;
            hit=true;
        }
#endif
        return hit;
    }

    static void describe_static(Dictionary &result,int64_t flags,int64_t source_face) {
        result["source_face"]=source_face;
        if (flags>=0) {
            result["material"]=flags&0x3fff;
            result["sector"]=(flags>>16)&0xffff;
        }
    }
    int projectile_count() const { return ballistics.count(); }
    int64_t launch_round(Vector3 origin, const PackedVector3Array &velocities, const Dictionary &profile, CollisionObject3D *source) {
        if (!is_inside_world() || Engine::get_singleton()->is_editor_hint() || !is_space_ready(origin) ||
                (source && (!source->is_inside_world() || source->get_world_3d()!=get_world_3d()))) return 0;
        int64_t id=ballistics.launch(origin,velocities,profile,source,identify(source));
        if (id) set_physics_process_internal(true);
        return id;
    }
    Dictionary ray_query(Vector3 from,Vector3 to,uint32_t mask) const {
        Dictionary result;
        if (!is_inside_world()||!from.is_finite()||!to.is_finite()||from==to||!Engine::get_singleton()->is_in_physics_frame())return result;
        auto *space=get_world_3d()->get_direct_space_state();
        PS3DT::RayParameters query;
        query.from=from;query.to=to;query.collision_mask=mask;
        PS3DT::RayResult hit;
        int64_t flags=-1,source_face=-1;
        if(!space||!intersect(space,query,hit,flags,source_face))return result;
        Node *collider=Object::cast_to<Node>(ObjectDB::get_instance(hit.collider_id));
        result["position"]=hit.position;result["normal"]=hit.normal;
        result["face"]=hit.face_index;
        describe_contact(result,collider,hit.face_index);
        describe_static(result,flags,source_face);
        return result;
    }
    void describe_contact(Dictionary &result, Node *collider, int face) const {
        result["key"]=identify(collider);
        result["collider"]=collider;
        result["material"]=-1;result["sector"]=-1;
        if(collider && face>=0 && collider->has_method("gamma_face_flags")){
            int64_t flags=collider->call("gamma_face_flags",face);
            if(flags>=0){
                result["material"]=flags&0x3fff;
                result["sector"]=(flags>>16)&0xffff;
            }
        }
    }
    NodePath get_observer_path() const { return observer_path; }
    void set_observer_path(const NodePath &path) { observer_path=path;previous=ObjectID(); }
    Node3D *get_observer() const {
        if (!is_inside_tree()) return nullptr;
        Node3D *n=observer_path.is_empty()? get_viewport()->get_camera_3d(): Object::cast_to<Node3D>(get_node_or_null(observer_path));
        return n && n->is_inside_world() && n->get_world_3d()==get_world_3d() ? n : nullptr;
    }
    void set_lookahead(double seconds) { if (std::isfinite(seconds)) ahead=CLAMP(seconds,0.0,5.0); }
    double get_lookahead() const {return ahead;}
    void set_activation_budget(int count) {budget=CLAMP(count,1,32);}
    int get_activation_budget() const {return budget;}
    void sample(Node3D *focus,Vector3 &now,Vector3 &future) {
        const uint64_t frame=Engine::get_singleton()->get_physics_frames();
        now=focus->get_global_position();
        if (tick!=frame) {
            const double dt=get_physics_process_delta_time();
            predicted=now;
            if (tick+1==frame && previous==focus->get_instance_id() && dt>0 && now.distance_squared_to(last)<64)
                predicted+=((now-last)*(ahead/dt)).limit_length(64);
            previous=focus->get_instance_id();last=now;tick=frame;remaining=budget;
        }
        future=predicted;
    }
    bool reserve_activation(){if (remaining<=0) return false;--remaining;return true;}
    Node3D *get_entity(const StringName &key) const {
        const ObjectID *id=objects.getptr(key);
        Node3D *n=id?Object::cast_to<Node3D>(ObjectDB::get_instance(*id)):nullptr;
        return n && n->is_inside_world() && !n->is_queued_for_deletion() && is_ancestor_of(n) && n->get_world_3d()==get_world_3d()?n:nullptr;
    }
    StringName identify(Node *n) const {
        for (;n && n!=this;n=n->get_parent()) {
            const StringName *key=reverse.getptr(n->get_instance_id());
            if (key && get_entity(*key)==n) return *key;
        }
        return {};
    }
    bool release_entity(const StringName &key,Node3D *n) {
        const ObjectID *id=objects.getptr(key);
        if (!id || !n || *id!=n->get_instance_id())return false;
        Callable exit=callable_mp(this,&GammaWorld3D::entity_exit).bind(key,*id);
        if (n->is_connected("tree_exiting",exit))n->disconnect("tree_exiting",exit);
        entity_exit(key,*id);
        return true;
    }
    void entity_exit(StringName key,ObjectID id) {
        const ObjectID *found=objects.getptr(key);
        if (!found || *found!=id)return;
        objects.erase(key);reverse.erase(id);
        emit_signal("entity_left",key);
    }
    bool track_entity(const StringName &key,Node3D *n) {
        if (key==StringName() || !n || !is_inside_world() || !n->is_inside_world() ||
            !is_ancestor_of(n) || n->get_world_3d()!=get_world_3d() || n->is_queued_for_deletion())return false;
        const ObjectID id=n->get_instance_id();
        if (objects.has(key))return objects[key]==id;
        if (reverse.has(id))return false;
        if (n->connect("tree_exiting",callable_mp(this,&GammaWorld3D::entity_exit).bind(key,id),CONNECT_ONE_SHOT)!=OK)return false;
        objects.insert(key,id);reverse.insert(id,key);
        emit_signal("entity_entered",key,n);
        return true;
    }
};

class GammaRegion3D : public Node3D {
    GDCLASS(GammaRegion3D,Node3D);
    StringName key;
    String path,loading;
    AABB bounds=AABB(Vector3(-32,-16,-32),Vector3(64,32,64));
    double radius=64,retention=16;
    bool failed=false;
    ObjectID live;
    Dictionary state;
    Ref<PackedScene> ready;

    GammaWorld3D *owner_world() const {
        return GammaWorld3D::find_world(get_parent());
    }
    void save_nodes(Node *node,Node *root) {
        if (node->is_in_group("gamma_persistent")) {
            if(auto *n=Object::cast_to<Node3D>(node)){
                Dictionary entry;
                entry["transform"]=n->get_transform();
                if(auto *b=Object::cast_to<RigidBody3D>(n)){
                    entry["linear"]=b->get_linear_velocity();entry["angular"]=b->get_angular_velocity();
                }
                state[root->get_path_to(n)]=entry;
            }
        }
        for(int i=0;i<node->get_child_count(false);++i)save_nodes(node->get_child(i,false),root);
    }
    void apply_state(Node *root) {
        const Array paths=state.keys();
        for(int i=0;i<paths.size();++i){
            const NodePath k=paths[i];
            auto *n=Object::cast_to<Node3D>(root->get_node_or_null(k));
            if(!n||!n->is_in_group("gamma_persistent"))continue;
            Dictionary entry=state[k];
            n->set_transform(entry["transform"]);
            if(auto *b=Object::cast_to<RigidBody3D>(n)){
                if(entry.has("linear"))b->set_linear_velocity(entry["linear"]);
                if(entry.has("angular"))b->set_angular_velocity(entry["angular"]);
            }
        }
    }
    void advance(){
        GammaWorld3D *world=owner_world();
        if(!world||path.is_empty()||key==StringName()||failed)return;
        Node3D *focus=world->get_observer();
        if(!focus)return;
        Node3D *root=get_content();
        Vector3 now,future;world->sample(focus,now,future);
        const AABB area=get_global_transform().xform(bounds);
        const AABB warm=area.grow(radius+(root?retention:0.0));
        const bool wanted=warm.has_point(now)||warm.has_point(future);
        if(root){
            if(!world->get_entity(key))world->track_entity(key,root);
            if(!wanted){
                state.clear();save_nodes(root,root);
                live=ObjectID();
                remove_child(root);root->queue_free();
                emit_signal("unloaded");
            }
            return;
        }
        if(!loading.is_empty()){
            auto status=ResourceLoader::load_threaded_get_status(loading);
            if(status==ResourceLoader::THREAD_LOAD_IN_PROGRESS)return;
            if(status!=ResourceLoader::THREAD_LOAD_INVALID_RESOURCE)ready=ResourceLoader::load_threaded_get(loading);
            loading.clear();
            if(ready.is_null()){fail();return;}
        }
        if(!wanted){ready.unref();return;}
        if(ready.is_null()){
            if(ResourceLoader::load_threaded_request(path,"PackedScene")!=OK){fail();return;}
            loading=path;return;
        }
        if(world->get_entity(key)){fail();return;}
        if(!world->reserve_activation())return;
        Node *created=ready->instantiate();
        ready.unref();
        root=Object::cast_to<Node3D>(created);
        if(!root){if(created)memdelete(created);fail();return;}
        apply_state(root);
        live=root->get_instance_id();
        add_child(root,false,Node::INTERNAL_MODE_BACK);
        if(!world->track_entity(key,root)){
            live=ObjectID();remove_child(root);root->queue_free();fail();return;
        }
        emit_signal("loaded",root);
    }
    void fail(){failed=true;ready.unref();emit_signal("load_failed",path);}
protected:
    void _notification(int what){
        if(what==NOTIFICATION_ENTER_TREE){
            if(auto *world=owner_world())world->add_region(get_instance_id());
            set_physics_process_internal(!Engine::get_singleton()->is_editor_hint());
        }
        if(what==NOTIFICATION_INTERNAL_PHYSICS_PROCESS)advance();
        if(what==NOTIFICATION_EXIT_TREE){
            if(auto *world=owner_world())world->remove_region(get_instance_id());
            if(!loading.is_empty()){ResourceLoader::load_threaded_get(loading);loading.clear();}
            ready.unref();
        }
    }
    static void _bind_methods(){
        ClassDB::bind_method(D_METHOD("set_region_id","id"),&GammaRegion3D::set_region_id);
        ClassDB::bind_method(D_METHOD("get_region_id"),&GammaRegion3D::get_region_id);
        ClassDB::bind_method(D_METHOD("set_scene_path","path"),&GammaRegion3D::set_scene_path);
        ClassDB::bind_method(D_METHOD("get_scene_path"),&GammaRegion3D::get_scene_path);
        ClassDB::bind_method(D_METHOD("set_bounds","bounds"),&GammaRegion3D::set_bounds);
        ClassDB::bind_method(D_METHOD("get_bounds"),&GammaRegion3D::get_bounds);
        ClassDB::bind_method(D_METHOD("set_radius","metres"),&GammaRegion3D::set_radius);
        ClassDB::bind_method(D_METHOD("get_radius"),&GammaRegion3D::get_radius);
        ClassDB::bind_method(D_METHOD("set_retention","metres"),&GammaRegion3D::set_retention);
        ClassDB::bind_method(D_METHOD("get_retention"),&GammaRegion3D::get_retention);
        ClassDB::bind_method(D_METHOD("get_content"),&GammaRegion3D::get_content);
        ClassDB::bind_method(D_METHOD("retry"),&GammaRegion3D::retry);
        ClassDB::bind_method(D_METHOD("snapshot_region"),&GammaRegion3D::snapshot_region);
        ClassDB::bind_method(D_METHOD("restore_region","snapshot"),&GammaRegion3D::restore_region);
        ADD_PROPERTY(PropertyInfo(Variant::STRING_NAME,"region_id"),"set_region_id","get_region_id");
        ADD_PROPERTY(PropertyInfo(Variant::STRING,"scene_path",PROPERTY_HINT_FILE,"*.tscn,*.scn"),"set_scene_path","get_scene_path");
        ADD_PROPERTY(PropertyInfo(Variant::AABB,"bounds"),"set_bounds","get_bounds");
        ADD_PROPERTY(PropertyInfo(Variant::FLOAT,"radius",PROPERTY_HINT_RANGE,"0,4096,1,suffix:m"),"set_radius","get_radius");
        ADD_PROPERTY(PropertyInfo(Variant::FLOAT,"retention",PROPERTY_HINT_RANGE,"0,512,1,suffix:m"),"set_retention","get_retention");
        ADD_SIGNAL(MethodInfo("loaded",PropertyInfo(Variant::OBJECT,"node",PROPERTY_HINT_NODE_TYPE,"Node3D")));
        ADD_SIGNAL(MethodInfo("unloaded"));
        ADD_SIGNAL(MethodInfo("load_failed",PropertyInfo(Variant::STRING,"path")));
    }
public:
    StringName get_region_id() const{return key;}
    void set_region_id(const StringName &id){if(!get_content()){key=id;failed=false;}}
    String get_scene_path() const{return path;}
    void set_scene_path(const String &value){
        if(get_content()||!loading.is_empty()||path==value)return;
        path=value;state.clear();ready.unref();failed=false;
    }
    void retry(){failed=false;}
    Dictionary snapshot_region(){
        if(auto *root=get_content()){state.clear();save_nodes(root,root);}
        Dictionary value;
        value["region"]=key;value["path"]=path;value["objects"]=state.duplicate(true);
        return value;
    }
    bool restore_region(Dictionary value){
        if(value.get("region",Variant())!=Variant(key)||value.get("path",Variant())!=Variant(path)||
            value.get("objects",Variant()).get_type()!=Variant::DICTIONARY)return false;
        Dictionary next=value["objects"];
        const Array paths=next.keys();
        for(int i=0;i<paths.size();i++){
            if(paths[i].get_type()!=Variant::NODE_PATH)return false;
            const NodePath p=paths[i];
            if(p.is_absolute()||p.is_empty()||p.get_subname_count())return false;
            for(int j=0;j<p.get_name_count();j++)if(p.get_name(j)==StringName(".."))return false;
            if(next[p].get_type()!=Variant::DICTIONARY)return false;
            Dictionary entry=next[p];
            if(entry.get("transform",Variant()).get_type()!=Variant::TRANSFORM3D || !Transform3D(entry["transform"]).is_finite())return false;
            for(const char *name:{"linear","angular"}){
                if(entry.has(name)&&(entry[name].get_type()!=Variant::VECTOR3||!Vector3(entry[name]).is_finite()))return false;
            }
        }
        state=next.duplicate(true);
        if(auto *root=get_content())apply_state(root);
        return true;
    }
    AABB get_bounds() const{return bounds;}
    void set_bounds(AABB box){if(box.is_finite()&&box.size.x>=0&&box.size.y>=0&&box.size.z>=0)bounds=box;}
    double get_radius() const{return radius;}
    void set_radius(double v){if(std::isfinite(v))radius=CLAMP(v,0.0,4096.0);}
    double get_retention() const{return retention;}
    void set_retention(double v){if(std::isfinite(v))retention=CLAMP(v,0.0,512.0);}
    Node3D *get_content() const{return Object::cast_to<Node3D>(ObjectDB::get_instance(live));}
};

inline bool GammaWorld3D::is_space_ready(Vector3 point) const {
    if(!point.is_finite())return false;
    for(const ObjectID &id:regions){
        auto *region=Object::cast_to<GammaRegion3D>(ObjectDB::get_instance(id));
        if(!region||region->get_scene_path().is_empty()||!region->get_bounds().has_point(region->to_local(point)))continue;
        Node3D *contents=region->get_content();
        if(!contents||contents->is_queued_for_deletion())return false;
        if(contents->has_method("gamma_collision_ready")&&!bool(contents->call("gamma_collision_ready",point)))return false;
    }
    return true;
}
