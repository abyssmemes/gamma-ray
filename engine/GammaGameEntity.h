#pragma once
#include "core/object/ref_counted.h"
#include "GammaPlay.h"

// Immutable value for scripts and graph pins. Never retains an xrGame pointer.
class GammaGameEntity : public RefCounted {
    GDCLASS(GammaGameEntity,RefCounted);
    friend class GammaR4Runtime;
    GammaPlay::Entity row{};
protected:
    static void _bind_methods(){
        ClassDB::bind_method(D_METHOD("network_id"),&GammaGameEntity::network_id);
        ClassDB::bind_method(D_METHOD("frame"),&GammaGameEntity::frame);
        ClassDB::bind_method(D_METHOD("parent_id"),&GammaGameEntity::parent_id);
        ClassDB::bind_method(D_METHOD("section"),&GammaGameEntity::section);
        ClassDB::bind_method(D_METHOD("position"),&GammaGameEntity::position);
        ClassDB::bind_method(D_METHOD("is_living"),&GammaGameEntity::is_living);
        ClassDB::bind_method(D_METHOD("is_actor"),&GammaGameEntity::is_actor);
        ClassDB::bind_method(D_METHOD("is_stalker"),&GammaGameEntity::is_stalker);
        ClassDB::bind_method(D_METHOD("is_monster"),&GammaGameEntity::is_monster);
        ClassDB::bind_method(D_METHOD("has_inventory"),&GammaGameEntity::has_inventory);
        ClassDB::bind_method(D_METHOD("is_item"),&GammaGameEntity::is_item);
        ClassDB::bind_method(D_METHOD("is_weapon"),&GammaGameEntity::is_weapon);
        ClassDB::bind_method(D_METHOD("is_ammo"),&GammaGameEntity::is_ammo);
        ClassDB::bind_method(D_METHOD("is_outfit"),&GammaGameEntity::is_outfit);
        ClassDB::bind_method(D_METHOD("is_artefact"),&GammaGameEntity::is_artefact);
        ClassDB::bind_method(D_METHOD("is_container"),&GammaGameEntity::is_container);
        ClassDB::bind_method(D_METHOD("has_shell"),&GammaGameEntity::has_shell);
        ClassDB::bind_method(D_METHOD("health"),&GammaGameEntity::health);
        ClassDB::bind_method(D_METHOD("alive"),&GammaGameEntity::alive);
        ClassDB::bind_method(D_METHOD("team"),&GammaGameEntity::team);
        ClassDB::bind_method(D_METHOD("money"),&GammaGameEntity::money);
        ClassDB::bind_method(D_METHOD("active_item"),&GammaGameEntity::active_item);
        ClassDB::bind_method(D_METHOD("total"),&GammaGameEntity::total);
        ClassDB::bind_method(D_METHOD("first"),&GammaGameEntity::first);
        ClassDB::bind_method(D_METHOD("price"),&GammaGameEntity::price);
        ClassDB::bind_method(D_METHOD("weight"),&GammaGameEntity::weight);
        ClassDB::bind_method(D_METHOD("condition"),&GammaGameEntity::condition);
        ClassDB::bind_method(D_METHOD("quest_item"),&GammaGameEntity::quest_item);
        ClassDB::bind_method(D_METHOD("rounds"),&GammaGameEntity::rounds);
        ClassDB::bind_method(D_METHOD("capacity"),&GammaGameEntity::capacity);
        ClassDB::bind_method(D_METHOD("ammo_type"),&GammaGameEntity::ammo_type);
        ClassDB::bind_method(D_METHOD("inventory_ids"),&GammaGameEntity::inventory_ids);
    }
public:
    int network_id() const{return row.id;}
    int frame() const{return row.frame;}
    int parent_id() const{return row.parent==65535?-1:int(row.parent);}
    String section() const{return String::utf8(row.section);}
    Vector3 position() const{return Vector3(row.x,row.y,row.z);}
    bool is_living() const{return (row.features&GammaPlay::Living)!=0;}
    bool is_actor() const{return (row.features&GammaPlay::Actor)!=0;}
    bool is_stalker() const{return (row.features&GammaPlay::Stalker)!=0;}
    bool is_monster() const{return (row.features&GammaPlay::Monster)!=0;}
    bool has_inventory() const{return (row.features&GammaPlay::Owner)!=0;}
    bool is_item() const{return (row.features&GammaPlay::Item)!=0;}
    bool is_weapon() const{return (row.features&GammaPlay::Weapon)!=0;}
    bool is_ammo() const{return (row.features&GammaPlay::Ammo)!=0;}
    bool is_outfit() const{return (row.features&GammaPlay::Outfit)!=0;}
    bool is_artefact() const{return (row.features&GammaPlay::Artifact)!=0;}
    bool is_container() const{return (row.features&GammaPlay::Container)!=0;}
    bool has_shell() const{return (row.features&GammaPlay::Physics)!=0;}
    float health() const{return row.health;}
    bool alive() const{return row.alive!=0;}
    int team() const{return row.team;}
    int64_t money() const{return row.money;}
    int active_item() const{return row.active;}
    int total() const{return row.total;}
    int first() const{return row.first;}
    int64_t price() const{return row.cost;}
    float weight() const{return row.weight;}
    float condition() const{return row.condition;}
    bool quest_item() const{return row.quest!=0;}
    int rounds() const{return row.loaded;}
    int capacity() const{return row.capacity;}
    int ammo_type() const{return row.ammoType;}
    PackedInt32Array inventory_ids() const{
        PackedInt32Array ids;
        ids.resize(row.count);
        for(unsigned i=0;i<row.count;++i)ids.write[i]=row.contents[i];
        return ids;
    }
};
