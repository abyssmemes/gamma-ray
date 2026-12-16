#include "GammaRegistry.h"
#include "xrServer_Objects_ALife_Monsters.h"
#include "alife_simulator.h"
#include "../xrEngine/GammaAccess.h"
#include "../xrEngine/GammaReplayClock.h"
#include <map>
#include <set>
#include <vector>

namespace GammaRegistry {
constexpr u32 chunk=0x47524931; // GRI1
constexpr u64 first=1ull<<32; // disjoint from the authored 32-bit IDs
constexpr u16 none=0xffff;
struct Index {
    u64 next=first;
    std::map<u16,u64> bySlot;
    std::map<u64,u16> byId;
    u16 resolve(u64 id)const{
        const auto it=byId.find(id);
        return it==byId.end()?none:it->second;
    }
    void release(u16 slot){
        byId.erase(find(slot));
        bySlot.erase(slot);
    }
    u64 find(u16 slot)const{
        const auto it=bySlot.find(slot);
        return it==bySlot.end()?0:it->second;
    }
    u64 issue(u16 slot){
        if(slot==none||next==u64(-1))return 0;
        const auto result=bySlot.emplace(slot,next);
        if(result.second){byId.emplace(next,slot);++next;}
        return result.first->second;
    }
};
struct Row {
    u16 slot;
    u64 id,owner;
    u32 section;
};
static Index live;
static std::vector<Row> rows;
static bool capturing=false;
void newGame(){
    live=Index{};
    rows.clear();
    capturing=false;
}
void bind(u16 slot){live.issue(slot);}
void release(u16 slot){live.release(slot);}
u64 identity(u16 slot){return live.find(slot);}
u16 resolve(u64 id){return live.resolve(id);}

static u32 mix(u32 hash,u64 value){
    hash=(hash^u32(value))*16777619u;
    return (hash^u32(value>>32))*16777619u;
}
static u32 type(const char* section){
    u32 h=2166136261u;
    if(section)while(*section)h=(h^u8(*section++))*16777619u;
    return h;
}
#include "GammaReplay.inl"
static void begin(){
    rows.clear();
    rows.reserve(live.bySlot.size());
    capturing=true;
}
// Invoked only for objects actually serialized by the native recursive writer.
// An owner's row precedes its children. Omitted transient objects stay omitted.
void capture(u16 slot,u16 parent,const char* section){
    if(!capturing)return;
    const auto owner=identity(parent);
    rows.push_back({slot,identity(slot),parent!=none&&!owner?u64(-1):owner,type(section)});
}
struct Audit {
    u32 hash=2166136261u,links=0,inventory=0;
    u64 actor=0;
    std::set<u64> seen;
    Audit(u64 next,u64 clock){hash=mix(mix(hash,next),clock);}
    bool add(const Row& row,u64 next){
        if(row.slot==none||row.id<first||row.id>=next||
           (row.owner&&!seen.count(row.owner))||!seen.insert(row.id).second)return false;
        if(row.slot==0)actor=row.id;
        if(row.owner){
            ++links;
            if(row.owner==actor)++inventory;
        }
        hash=mix(mix(mix(mix(hash,row.slot),row.id),row.owner),row.section);
        return true;
    }
    void report(const char* action,u64 clock)const{
        Msg("* Gamma registry: %s objects %u links %u actor %llu inventory %u time %llu hash %u",
            action,unsigned(seen.size()),links,actor,inventory,clock,hash);
    }
};
static bool write(IWriter& stream,u64 clock){
    capturing=false;
    Audit audit(live.next,clock);
    for(const auto& row:rows){
        if(!audit.add(row,live.next)){
            Msg("! Gamma registry: invalid binding at slot %u",unsigned(row.slot));
            return false;
        }
    }
    if(!audit.actor)return false;
    stream.open_chunk(chunk);
    stream.w_u64(live.next);
    stream.w_u64(clock);
    stream.w_u32(u32(rows.size()));
    for(const auto& row:rows){
        stream.w_u16(row.slot);stream.w_u64(row.id);
        stream.w_u64(row.owner);stream.w_u32(row.section);
    }
    stream.w_u32(audit.hash);
    stream.close_chunk();
    audit.report("saved",clock);
    return true;
}
// Run immediately after native object deserialization, before script callbacks.
// Validate the owner graph, time and types before replacing the active index.
static bool read(IReader& stream,const CALifeObjectRegistry::OBJECT_REGISTRY& objects,u64 clock){
    const u32 bytes=stream.find_chunk(chunk);
    if(bytes<24||stream.tell()>stream.length()||bytes>u32(stream.length()-stream.tell()))return false;
    Index restored;
    restored.next=stream.r_u64();
    const u64 time=stream.r_u64();
    const u32 count=stream.r_u32();
    if(time!=clock||count!=objects.size()||count>none||bytes!=24+22*count||
       restored.next<first||restored.next==u64(-1))return false;
    Audit audit(restored.next,clock);
    for(u32 i=0;i<count;++i){
        Row row{stream.r_u16(),stream.r_u64(),stream.r_u64(),stream.r_u32()};
        const auto entry=objects.find(row.slot);
        if(entry==objects.end()||!entry->second)return false;
        const auto& obj=*entry->second;
        if(obj.ID!=row.slot||type(*obj.s_name)!=row.section)return false;
        const u64 parent=restored.find(obj.ID_Parent);
        if((obj.ID_Parent!=none&&!parent)||parent!=row.owner||!audit.add(row,restored.next)||
           !restored.bySlot.emplace(row.slot,row.id).second||
           !restored.byId.emplace(row.id,row.slot).second)return false;
    }
    if(!audit.actor||stream.r_u32()!=audit.hash)return false;
    if(strstr(Core.Params,"-gamma_smoke")){
        Index probe;
        for(unsigned i=0;i<70000;++i){
            if(probe.issue(7)!=first+i||probe.find(7)!=first+i)return false;
            if(probe.resolve(first+i)!=7)return false;
            probe.release(7);
            if(probe.resolve(first+i)!=none)return false;
        }
        Msg("* Gamma registry: slot reuse 70000");
    }
    live=std::move(restored);
    if(Replay::enabled()&&!Replay::trace().write(objects,nullptr))Msg("! Gamma replay: invalid restore");
    audit.report("loaded",clock);
    return true;
}
}
