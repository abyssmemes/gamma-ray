#include "../xrCDB/GammaAtlas.h"
#include "alife_object_registry.h"
#include "game_graph.h"
#include "GammaRegistry.h"

// Main thread, after the network update. Never move an offline server object
// into another level's graph or publish pointers into the server registry.
static void GammaAtlasRefresh(CLevel& level){
    if(!strstr(Core.Params,"-gamma_atlas")||!level.bReady||!ai().get_alife())return;
    auto* base=level.ObjectSpace.GetStaticModel();
    const auto* world=GammaAtlas::current(base);
    if(!world)return;
    unsigned count=0;
    if(Device.dwFrame%30&&GammaAtlas::objects(base,count))return;
    const auto& graph=ai().game_graph();
    const auto& registry=ai().alife().objects().objects();
    std::vector<GammaAtlas::Placement> entries;
    entries.reserve(registry.size());
    for(const auto& kv:registry){
        auto* obj=kv.second;
        if(!obj||obj->ID_Parent!=u16(-1)||!graph.valid_vertex_id(obj->m_tGraphID))continue;
        const auto id=graph.vertex(obj->m_tGraphID)->level_id();
        const auto& name=graph.header().level(id).name();
        const bool south=0==xr_strcmp(*name,"jupiter");
        if(!south&&xr_strcmp(*name,"zaton"))continue;
        auto* live=level.Objects.net_Find(obj->ID);
        auto p=live?live->Position():obj->o_Position;
        if(!_valid(p))continue;
        if(south&&!live)p=world->global(p);
        GammaAtlas::Placement entry{p,obj->ID,south,live!=nullptr,{}};
        if(obj->s_name.size())strncpy_s(entry.section,*obj->s_name,_TRUNCATE);
        entries.push_back(entry);
    }
    GammaAtlas::refresh(base,entries.data(),unsigned(entries.size()));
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
