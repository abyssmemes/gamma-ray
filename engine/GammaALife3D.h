#pragma once
#include <algorithm>
#include <vector>

// A scene projection of the live server registry. xrGame remains the owner
// of spawn, identity, saves and the online/offline switch. No duplicate AI.
class GammaALife3D : public Node3D {
    GDCLASS(GammaALife3D,Node3D);
    using Record=GammaPlay::Resident;
    struct Active {unsigned id; ObjectID node; String section;};
    struct Candidate {unsigned id; real_t distance;};
    std::vector<Active> active;
    std::vector<Candidate> pending;
    unsigned cursor=0;
    int budget=4,cap=64,page=128;
    double radius=80,retention=12;
    String prefix;
    Ref<PackedScene> scene;
    bool reload=false,updating=false;
    static Node3D *resolve(ObjectID id){
        return Object::cast_to<Node3D>(ObjectDB::get_instance(id));
    }
    static String section(const Record &r){return String::utf8(r.section);}
    static Vector3 position(const Record &r){return Vector3(r.x,r.y,r.z);}
    bool eligible(const Record &r) const{
        return r.online && r.parent==65535 && position(r).is_finite() &&
            (prefix.is_empty()||section(r).begins_with(prefix));
    }
    void retire(size_t index){
        const Active item=active[index];
        active.erase(active.begin()+index);
        auto* node=resolve(item.node);
        if(node&&node->get_parent()==this){
            remove_child(node);
            if(auto* alive=resolve(item.node))alive->queue_free();
        }
        emit_signal("resident_left",int(item.id));
    }
    void reset(){
        pending.clear();cursor=0;
        if(updating){reload=true;return;}
        updating=true;
        while(!active.empty())retire(active.size()-1);
        updating=false;
    }
    void advance(int64_t,int64_t,int64_t){
        auto* parent=Object::cast_to<Node3D>(get_parent());
        auto* world=GammaWorld3D::find_world(parent);
        if(!parent||!world||updating||!is_inside_world()||!can_process())return;
        Ref<GammaR4Runtime> runtime=parent->get("runtime");
        if(runtime.is_null()||!GammaR4::service_ready(runtime->session))return;
        if(reload){reset();reload=false;}
        Node3D* focus=world->get_observer();
        const Vector3 eye=focus?focus->get_global_position():Vector3(parent->call("eye_position"));
        if(!eye.is_finite())return;
        const Transform3D pose=parent->get_global_transform();
        const String base=String(world->get_path_to(parent))+"/";
        auto key=[&](unsigned id){return StringName(base+"alife/"+String::num_int64(id));};
        auto manual=[&](unsigned id){return world->get_entity(StringName(base+"xr/"+String::num_int64(id)));};
        auto lookup=[&](unsigned id,Record &r){
            return GammaR4::residents(runtime->session,id,&r,1)==1&&r.id==id&&eligible(r);
        };
        updating=true;
        // Refresh active nodes every tick, independently of the discovery page.
        for(size_t i=active.size();i>0&&!reload;){
            const Active &item=active[--i];
            auto* node=resolve(item.node);
            Record r{};
            if(!node||node->is_queued_for_deletion()||node->get_parent()!=this||
               !lookup(item.id,r)||section(r)!=item.section||manual(item.id)||int(i)>=cap||
               eye.distance_squared_to(pose.xform(position(r)))>(radius+retention)*(radius+retention)){
                retire(i);
                continue;
            }
            node->set_global_position(pose.xform(position(r)));
        }
        if(!reload){
            Record rows[256]{};
            unsigned n=GammaR4::residents(runtime->session,cursor,rows,page);
            cursor=n==unsigned(page)&&rows[n-1].id<65534?rows[n-1].id+1:0;
            for(unsigned i=0;i<n;++i){
                const auto &r=rows[i];
                if(!eligible(r))continue;
                real_t distance=eye.distance_squared_to(pose.xform(position(r)));
                if(distance>radius*radius||get_resident(r.id)||manual(r.id))continue;
                if(std::none_of(pending.begin(),pending.end(),[&](const Candidate &c){return c.id==r.id;}))
                    pending.push_back({r.id,distance});
            }
            std::sort(pending.begin(),pending.end(),[](const Candidate &a,const Candidate &b){
                return a.distance==b.distance?a.id<b.id:a.distance<b.distance;
            });
            if(int(pending.size())>cap)pending.resize(cap);
        }
        for(int attempt=0;!reload&&attempt<budget&&!pending.empty();++attempt){
            const unsigned id=pending.front().id;
            pending.erase(pending.begin());
            Record r{};
            if(!lookup(id,r)||manual(id)||world->get_entity(key(id)))continue;
            const Vector3 point=pose.xform(position(r));
            const real_t distance=eye.distance_squared_to(point);
            if(distance>radius*radius||!world->is_space_ready(point))continue;
            if(int(active.size())>=cap){
                // Replace distant nodes only when a nearer object beats the
                // retention margin. Equal distances never churn a full pool.
                size_t far=0;real_t worst=-1;
                for(size_t i=0;i<active.size();++i){
                    auto* n=resolve(active[i].node);
                    real_t d=n?eye.distance_to(n->get_global_position()):INFINITY;
                    if(d>worst){far=i;worst=d;}
                }
                if(Math::sqrt(distance)+retention>=worst)continue;
                retire(far);
                if(reload)break;
            }
            Node* created=scene.is_valid()?scene->instantiate():memnew(Node3D);
            auto *node=Object::cast_to<Node3D>(created);
            if(!node){if(created)memdelete(created);emit_signal("invalid_scene");break;}
            const String name=section(r);
            node->set_name("Resident_"+String::num_int64(id));
            node->set_meta("alife_id",int(id));
            node->set_meta("alife_section",name);
            node->set_position(to_local(point));
            const auto instance=node->get_instance_id();
            add_child(node,false,Node::INTERNAL_MODE_BACK);
            node=resolve(instance);
            if(!node||node->get_parent()!=this)continue;
            if(reload||!world->track_entity(key(id),node)){
                remove_child(node);node->queue_free();continue;
            }
            active.push_back({id,instance,name});
            emit_signal("resident_entered",int(id),name,node);
        }
        updating=false;
        if(reload)reset();
    }
protected:
    void _notification(int what){
        if(Engine::get_singleton()->is_editor_hint())return;
        if(what==NOTIFICATION_ENTER_TREE||what==NOTIFICATION_EXIT_TREE){
            Node *parent=get_parent();
            if(!parent||!parent->has_signal("simulation_advanced")||!parent->has_signal("stopped"))return;
            const auto step=callable_mp(this,&GammaALife3D::advance);
            const auto stop=callable_mp(this,&GammaALife3D::reset);
            if(what==NOTIFICATION_ENTER_TREE){
                parent->connect("simulation_advanced",step);
                parent->connect("stopped",stop);
            }else{
                if(parent->is_connected("simulation_advanced",step))parent->disconnect("simulation_advanced",step);
                if(parent->is_connected("stopped",stop))parent->disconnect("stopped",stop);
                reload=true;
            }
        }
    }
    static void _bind_methods(){
        ClassDB::bind_method(D_METHOD("get_resident","id"),&GammaALife3D::get_resident);
        ClassDB::bind_method(D_METHOD("resident_ids"),&GammaALife3D::resident_ids);
        ClassDB::bind_method(D_METHOD("rescan"),&GammaALife3D::rescan);
        ADD_SIGNAL(MethodInfo("resident_entered",PropertyInfo(Variant::INT,"id"),PropertyInfo(Variant::STRING,"section"),PropertyInfo(Variant::OBJECT,"node",PROPERTY_HINT_NODE_TYPE,"Node3D")));
        ADD_SIGNAL(MethodInfo("resident_left",PropertyInfo(Variant::INT,"id")));
        ADD_SIGNAL(MethodInfo("invalid_scene"));
        ClassDB::bind_method(D_METHOD("set_resident_scene","value"),&GammaALife3D::set_resident_scene);
        ClassDB::bind_method(D_METHOD("get_resident_scene"),&GammaALife3D::get_resident_scene);
        ADD_PROPERTY(PropertyInfo(Variant::OBJECT,"resident_scene",PROPERTY_HINT_RESOURCE_TYPE,"PackedScene"),"set_resident_scene","get_resident_scene");
        ClassDB::bind_method(D_METHOD("set_section_prefix","value"),&GammaALife3D::set_section_prefix);
        ClassDB::bind_method(D_METHOD("get_section_prefix"),&GammaALife3D::get_section_prefix);
        ADD_PROPERTY(PropertyInfo(Variant::STRING,"section_prefix",PROPERTY_HINT_NONE,""),"set_section_prefix","get_section_prefix");
        ClassDB::bind_method(D_METHOD("set_radius","value"),&GammaALife3D::set_radius);
        ClassDB::bind_method(D_METHOD("get_radius"),&GammaALife3D::get_radius);
        ADD_PROPERTY(PropertyInfo(Variant::FLOAT,"radius",PROPERTY_HINT_RANGE,"0,1024,0.5,suffix:m"),"set_radius","get_radius");
        ClassDB::bind_method(D_METHOD("set_retention","value"),&GammaALife3D::set_retention);
        ClassDB::bind_method(D_METHOD("get_retention"),&GammaALife3D::get_retention);
        ADD_PROPERTY(PropertyInfo(Variant::FLOAT,"retention",PROPERTY_HINT_RANGE,"0,128,0.5,suffix:m"),"set_retention","get_retention");
        ClassDB::bind_method(D_METHOD("set_scan_budget","value"),&GammaALife3D::set_scan_budget);
        ClassDB::bind_method(D_METHOD("get_scan_budget"),&GammaALife3D::get_scan_budget);
        ADD_PROPERTY(PropertyInfo(Variant::INT,"scan_budget",PROPERTY_HINT_RANGE,"1,256"),"set_scan_budget","get_scan_budget");
        ClassDB::bind_method(D_METHOD("set_activation_budget","value"),&GammaALife3D::set_activation_budget);
        ClassDB::bind_method(D_METHOD("get_activation_budget"),&GammaALife3D::get_activation_budget);
        ADD_PROPERTY(PropertyInfo(Variant::INT,"activation_budget",PROPERTY_HINT_RANGE,"1,32"),"set_activation_budget","get_activation_budget");
        ClassDB::bind_method(D_METHOD("set_max_active","value"),&GammaALife3D::set_max_active);
        ClassDB::bind_method(D_METHOD("get_max_active"),&GammaALife3D::get_max_active);
        ADD_PROPERTY(PropertyInfo(Variant::INT,"max_active",PROPERTY_HINT_RANGE,"1,256"),"set_max_active","get_max_active");
    }
public:
    void rescan(){pending.clear();cursor=0;}
    void set_resident_scene(const Ref<PackedScene> &value){if(scene!=value){scene=value;reload=true;}}
    Ref<PackedScene> get_resident_scene() const{return scene;}
    void set_section_prefix(const String &v){prefix=v;rescan();}
    String get_section_prefix() const{return prefix;}
    void set_radius(double v){if(std::isfinite(v))radius=CLAMP(v,0.,1024.);}
    double get_radius()const{return radius;}
    void set_retention(double v){if(std::isfinite(v))retention=CLAMP(v,0.,128.);}
    double get_retention()const{return retention;}
    void set_scan_budget(int v){page=CLAMP(v,1,256);}
    int get_scan_budget()const{return page;}
    void set_activation_budget(int v){budget=CLAMP(v,1,32);}
    int get_activation_budget()const{return budget;}
    void set_max_active(int v){cap=CLAMP(v,1,256);}
    int get_max_active()const{return cap;}
    Node3D *get_resident(int id)const{
        for(const auto &item:active)if(id==int(item.id))return resolve(item.node);
        return nullptr;
    }
    PackedInt32Array resident_ids()const{
        PackedInt32Array ids;
        for(const auto &item:active)ids.push_back(int(item.id));
        return ids;
    }
};
