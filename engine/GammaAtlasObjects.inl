#include "../xrCDB/GammaAtlas.h"
#include "alife_object_registry.h"
#include "game_graph.h"
#include "GammaRegistry.h"
#include "../xrEngine/GammaResidents.h"
#include "xrServer_Objects_ALife_Monsters.h"

#include "../xrEngine/xrLevel.h"
#include "GammaZoneIndex.inl"
#include "../xrEngine/GammaAirApi.h"
#include "Actor.h"
#include "Torch.h"
#include "inventory.h"

// A server slot can disappear, be reused or turn into a native client
// between snapshots. Recheck only the small active set before posing.
static bool GammaStillOffline(const GammaResidents::Record& row){
    if(!ai().get_alife()||GammaRegistry::identity(row.slot)!=row.id)return false;
    auto* obj=ai().alife().objects().object(row.slot,true);
    if(!obj||obj->ID_Parent!=u16(-1)||obj->m_bOnline)return false;
    auto* human=smart_cast<CSE_ALifeHumanStalker*>(obj);
    if(!human||!human->g_Alive())return false;
    const auto& graph=ai().game_graph();
    if(!graph.valid_vertex_id(obj->m_tGraphID))return false;
    const auto region=graph.vertex(obj->m_tGraphID)->level_id();
    if(!g_pGameLevel)return false;
    auto* w=GammaAtlas::current(g_pGameLevel->ObjectSpace.GetStaticModel());
    if(!w)return false;
    const auto zone=w->find(*graph.header().level(region).name());
    return zone>0&&zone<w->count;
}

// Main thread, after the network update. Never move an offline server object
// into another level's graph or publish pointers into the server registry.
static void GammaAtlasRefresh(CLevel& level){
    if(!strstr(Core.Params,"-gamma_atlas")||!level.bReady||!ai().get_alife())return;
    auto* base=level.ObjectSpace.GetStaticModel();
    const auto* world=GammaAtlas::current(base);
    if(!world)return;
    if(strstr(Core.Params,"-gamma_zone_index"))GammaZoneIndex::survey();
    if(world->count==GammaAtlas::capacity&&strstr(Core.Params,"-gamma_scatter")){
        auto* actor=smart_cast<CActor*>(level.CurrentViewEntity());
        auto* torch=actor?smart_cast<CTorch*>(actor->inventory().ItemFromSlot(TORCH_SLOT)):nullptr;
        GammaAirApi::torch(torch&&torch->torch_active());
    }
    if(strstr(Core.Params,"-gamma_smoke")&&strstr(Core.Params,"-gamma_gate_")){
        GammaRegistry::gateScript();
        GammaRegistry::replayFrame();
    }
    unsigned count=0;
    if(Device.dwFrame%30&&GammaAtlas::objects(base,count))return;
    const auto& graph=ai().game_graph();
    const auto& registry=ai().alife().objects().objects();
    std::vector<GammaAtlas::Placement> entries;
    std::vector<GammaResidents::Record> humans;
    const bool yanov=!!strstr(Core.Params,"-gamma_yanov");
    entries.reserve(registry.size());
    for(const auto& kv:registry){
        auto* obj=kv.second;
        if(!obj||obj->ID_Parent!=u16(-1)||!graph.valid_vertex_id(obj->m_tGraphID))continue;
        const auto id=graph.vertex(obj->m_tGraphID)->level_id();
        const auto& name=graph.header().level(id).name();
        const auto zone=world->find(*name);
        if(zone>=world->count)continue;
        const bool south=zone!=0;
        auto* live=level.Objects.net_Find(obj->ID);
        auto p=live?live->Position():obj->o_Position;
        if(!_valid(p))continue;
        if(south&&!live)p=world->zones[zone].global(p);
        GammaAtlas::Placement entry{p,obj->ID,south,live!=nullptr,{},zone};
        if(obj->s_name.size())strncpy_s(entry.section,*obj->s_name,_TRUNCATE);
        entries.push_back(entry);
        if(yanov&&south&&!live&&!obj->m_bOnline){
            auto* human=smart_cast<CSE_ALifeHumanStalker*>(obj);
            if(!human||!human->g_Alive())continue;
            auto* visual=human->visual();
            const char* model=visual?visual->get_visual():nullptr;
            const u64 identity=GammaRegistry::identity(obj->ID);
            if(!identity||!model||!*model||!_valid(obj->o_Angle.y))continue;
            GammaResidents::Record row{identity,p,obj->o_Angle.y,obj->ID,{}};
            if(strncpy_s(row.model,model,_TRUNCATE)==0)humans.push_back(row);
        }
    }
    GammaAtlas::refresh(base,entries.data(),unsigned(entries.size()));
    if(yanov)GammaResidents::publish(&level,humans.data(),u32(humans.size()),GammaStillOffline);
    if(strstr(Core.Params,"-gamma_smoke")&&strstr(Core.Params,"-gamma_world_")){
        static bool tested=false;
        if(tested)return;
        u16 north=0xffff,south=0xffff,child=0xffff;
        for(const auto& entry:entries){
            if(entry.id==0)continue;
            if(entry.south)south=u16(entry.id);else north=u16(entry.id);
            if(north!=0xffff&&south!=0xffff)break;
        }
        for(const auto& kv:registry)
            if(kv.second&&kv.second->ID_Parent==0){child=kv.first;break;}
        if(north!=0xffff&&south!=0xffff&&child!=0xffff){
            GammaRegistry::testScripts(north,south,child);
            tested=true;
        }
    }
}
