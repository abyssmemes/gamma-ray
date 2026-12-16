// Included by GammaRegistry after the stable-ID index has been defined.
namespace Replay {
static bool enabled(){
    static const bool on=strstr(Core.Params,"-gamma_smoke")&&strstr(Core.Params,"-gamma_replay_world")&&
        strstr(Core.Params,"-gamma_gate_resume");
    return on;
}
struct Digest {
    u64 value=14695981039346656037ull;
    void add(u64 x){
        value=(value^u32(x))*1099511628211ull;
        value=(value^u32(x>>32))*1099511628211ull;
    }
    bool position(const Fvector& p){
        for(float v:{p.x,p.y,p.z}){
            if(!std::isfinite(v)||v>2000000.f||v< -2000000.f)return false;
            add(u32(int(std::round(v*1000.f))));
        }
        return true;
    }
};
struct Record {
    u64 id,owner;
    u32 section,node,region,goal;
    Fvector point;
    bool online,human;
};
struct Trace {
    FILE* out=nullptr;
    unsigned frames=0;
    std::vector<Record> records;
    ~Trace(){if(out)fclose(out);}
    bool write(const CALifeObjectRegistry::OBJECT_REGISTRY& objects,const GammaAccess::Status* route){
        if(!route){
            if(out)fclose(out);
            out=fopen("gamma-replay-world.csv","wb");
            if(!out)return false;
            frames=0;
            fputs("frame,tick,waited,closed,changes,objects,links,humans,online,identities,ownership,positions,graph,goals,presence\n",out);
        }
        if(!out||objects.empty()){Msg("! Gamma replay: registry unavailable");return false;}
        records.clear();
        records.reserve(objects.size());
        for(const auto& kv:objects){
            auto* obj=kv.second;
            if(!obj||obj->ID!=kv.first){Msg("! Gamma replay: invalid slot %u",unsigned(kv.first));return false;}
            const u64 id=live.find(obj->ID),owner=live.find(obj->ID_Parent);
            if(!id||(obj->ID_Parent!=none&&!owner)){
                Msg("! Gamma replay: unbound slot %u parent %u",unsigned(obj->ID),unsigned(obj->ID_Parent));
                return false;
            }
            auto* human=smart_cast<CSE_ALifeHumanStalker*>(obj);
            records.push_back({id,owner,type(*obj->s_name),obj->m_tNodeID,obj->m_tGraphID,
                human?u32(human->m_tNextGraphID):0,obj->o_Position,!!obj->m_bOnline,human!=nullptr});
        }
        std::sort(records.begin(),records.end(),[](const Record& a,const Record& b){return a.id<b.id;});
        Digest ids,ownership,positions,graph,goals,presence;
        unsigned links=0,humans=0,online=0;
        u64 prior=0;
        for(const auto& r:records){
            if(r.id<=prior){Msg("! Gamma replay: duplicate %llu",r.id);return false;}
            prior=r.id;
            ids.add(r.id);ids.add(r.section);
            ownership.add(r.id);ownership.add(r.owner);
            if(r.owner)++links;
            positions.add(r.id);
            // Items inside another object have no independent world pose.
            // Their attachment is captured in the ownership digest.
            if(r.owner)positions.add(r.owner);
            else{
                if(!positions.position(r.point)){
                    Msg("! Gamma replay: invalid coordinates at %llu (%g %g %g)",r.id,r.point.x,r.point.y,r.point.z);
                    return false;
                }
                graph.add(r.id);graph.add(r.region);graph.add(r.node);
            }
            if(r.human){++humans;goals.add(r.id);goals.add(r.goal);}
            presence.add(r.id);presence.add(r.online);
            if(r.online)++online;
        }
        if(fprintf(out,"%u,%u,%u,%u,%u,%u,%u,%u,%u,%016llx,%016llx,%016llx,%016llx,%016llx,%016llx\n",
            frames,route?route->tick:0,route?route->waited:0,route?route->closed:0,route?route->changes:0,
            unsigned(records.size()),links,humans,online,ids.value,ownership.value,positions.value,
            graph.value,goals.value,presence.value)<0)return false;
        ++frames;
        return fflush(out)==0;
    }
};
static Trace& trace(){static Trace result;return result;}
}
void replayFrame(){
    if(!Replay::enabled())return;
    GammaAccess::Status route;
    if(!GammaAccess::query(route))return;
    if(!Replay::trace().write(ai().alife().objects().objects(),&route))
        Msg("! Gamma replay: invalid world frame %u",Replay::trace().frames);
}
