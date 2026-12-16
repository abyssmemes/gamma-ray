#include <fstream>
namespace GammaJourney {
using GammaNavigation::Route;
// A single logical delivery. Positions are reconstructed from the stitched
// graph. A snapshot does not contain level-local pointers or transient faces.
constexpr unsigned courier=0x59414e01,delivery=0x59414e02,version=3,tickMs=50,stepMm=80;
struct Task {
    unsigned id=delivery,assignee=courier,completedAt=0;
    bool complete(unsigned job,unsigned actor,unsigned tick){
        if(completedAt||job!=id||actor!=assignee||!tick)return false;
        completedAt=tick;
        return true;
    }
};
struct State {
    unsigned id=courier,tick=0,travelMm=0,nearby=1;
    Task task;
    unsigned closed=0,changes=0,waited=0;
    bool delivered()const{return task.completedAt!=0;}
};
static unsigned mix(unsigned hash,unsigned v){return (hash^v)*16777619u;}
static unsigned revision(const Route& r){
    unsigned h=2166136261u;
    for(const auto& n:r.nodes){
        h=mix(mix(h,n.region),n.local);
        for(float v:{n.pos.x,n.pos.y,n.pos.z})h=mix(h,unsigned(int(std::round(v*1000))));
    }
    return h;
}
static unsigned length(const Route& r){return unsigned(std::round(r.length()*1000));}
static Fvector position(const Route& r,const State& state){
    const unsigned size=length(r);
    return r.point(.001f*(state.travelMm<=size?state.travelMm:2*size-state.travelMm));
}
// Half-open intervals assign a point exactly on a gate to its southern
// region, even when the traveller is returning from the station.
static unsigned crossing(const Route& r,const State& s){
    const unsigned size=length(r);
    for(unsigned i=0;i<2;++i){
        const unsigned at=unsigned(std::round(r.distance[r.gates[i]]*1000));
        const unsigned boundary=s.travelMm<size?at:2*size-at+1;
        if(s.travelMm<boundary&&s.travelMm+stepMm>=boundary)return 1u<<i;
    }
    return 0;
}
static unsigned waiting(const Route& r,const State& s){return s.closed&crossing(r,s);}
struct Events {unsigned delivered=0,departures=0,nearby=0,crossed=0;};
static void step(const Route& r,State& state,const Fvector& observer,Events& events){
    const unsigned size=length(r);
    const unsigned gate=crossing(r,state);
    if(gate&state.closed){
        if(state.waited!=~0u)++state.waited;
    }else if(state.travelMm<2*size){
        if(gate)++events.crossed;
        ++state.tick;
        state.travelMm=std::min(2*size,state.travelMm+stepMm);
    }
    if(state.travelMm>=size&&state.task.complete(delivery,state.id,state.tick))++events.delivered;
    const auto d=position(r,state).distance_to_sqr(observer);
    if(state.nearby&&d>80*80){state.nearby=0;++events.departures;}
    else if(!state.nearby&&d<55*55){state.nearby=1;++events.nearby;}
}
static unsigned checksum(const State& s,unsigned rev,unsigned schema=version){
    unsigned h=mix(2166136261u,rev);
    for(unsigned n:{s.id,s.tick,s.travelMm,s.nearby,s.task.id,s.task.assignee,s.task.completedAt})h=mix(h,n);
    if(schema>=3)for(unsigned n:{s.closed,s.changes,s.waited})h=mix(h,n);
    return h;
}
static void encode(std::ostream& out,const Route& r,const State& s){
    unsigned hash=revision(r);
    out<<"GRJ3 "<<version<<' '<<hash<<' '<<s.id<<' '<<s.tick<<' '<<s.travelMm<<' '
       <<s.nearby<<' '<<s.task.id<<' '<<s.task.assignee<<' '<<s.task.completedAt<<' '
       <<s.closed<<' '<<s.changes<<' '<<s.waited<<' '<<checksum(s,hash)<<'\n';
}
static bool save(const Route& r,const State& s,const char* slot="gamma-journey.sav"){
    std::ofstream out("gamma-journey.tmp",std::ios::binary|std::ios::trunc);
    encode(out,r,s);
    out.close();
    return !!out&&MoveFileExA("gamma-journey.tmp",slot,MOVEFILE_REPLACE_EXISTING|MOVEFILE_WRITE_THROUGH);
}
static bool decode(std::istream& input,unsigned hash,unsigned size,State& dst){
    State s{};
    std::string tag,extra;
    unsigned v,rev,check;
    if(!(input>>tag>>v>>rev>>s.id>>s.tick>>s.travelMm>>s.nearby>>s.task.id>>s.task.assignee>>s.task.completedAt))return false;
    if(tag=="GRJ3"&&v==version){
        if(!(input>>s.closed>>s.changes>>s.waited)||s.closed>3)return false;
        const unsigned count=(s.closed&1u)+(s.closed>>1);
        if(s.changes<count||((s.changes-count)&1u)||(!s.changes&&s.waited))return false;
    }else if(tag!="GRJ2"||v!=2)return false;
    if(!(input>>check)||input>>extra||rev!=hash||s.id!=courier||s.nearby>1||
       s.tick>(2*size+stepMm-1)/stepMm||s.travelMm!=std::min(2*size,s.tick*stepMm)||
       s.task.id!=delivery||s.task.assignee!=s.id||checksum(s,rev,v)!=check||
       s.task.completedAt!=(s.travelMm>=size?(size+stepMm-1)/stepMm:0u))return false;
    dst=s;
    return true;
}
static bool load(const Route& r,State& dst,const char* slot="gamma-journey.sav"){
    std::ifstream in(slot,std::ios::binary);
    return decode(in,revision(r),length(r),dst);
}
static bool resume(const Route& r,const Fvector& observer){
    State s;Events events;
    State before;
    Events replay;
    if(!load(r,before,"gamma-pending.sav")||before.closed||before.delivered()||before.travelMm+stepMm<length(r))return false;
    if(before.task.complete(delivery,before.id+1,before.tick)||before.task.complete(delivery+1,before.id,before.tick))return false;
    unsigned pending=before.tick;
    step(r,before,observer,replay);
    if(replay.delivered!=1||before.task.completedAt!=pending+1||
       before.task.complete(delivery,before.id,before.tick))return false;
    if(!load(r,s)||s.closed||!s.delivered()||s.task.completedAt!=before.task.completedAt||s.nearby||s.travelMm>=2*length(r))return false;
    unsigned initial=s.tick;
    while(s.travelMm<2*length(r))step(r,s,observer,events);
    if(events.delivered||events.nearby!=1||!s.nearby||s.id!=courier)return false;
    Msg("* Gamma nav: task %u pending %u completed %u replay %u",s.task.id,pending,s.task.completedAt,replay.delivered);
    Msg("* Gamma nav: resumed revision %u initial %u end %u repeated %u",revision(r),initial,s.tick,events.delivered);
    return true;
}
static bool test(const Route& r,const Fvector& observer){
    auto size=length(r);
    if(size<700000||size>1200000)return false;
    State reference,restored;
    Events base,events;
    unsigned snapshots=0;
    const unsigned checkpoints[]={unsigned(r.distance[r.gates[0]]*1000),unsigned(r.distance[r.gates[1]]*1000),
        size-stepMm,size,2*size-unsigned(r.distance[r.gates[1]]*1000),2*size-unsigned(r.distance[r.gates[0]]*1000)};
    std::ofstream out("gamma-journey.csv");
    out<<"tick,id,travelMm,x,y,z,nearby,delivered,reloads\n";
    Fvector prev=position(r,reference);
    while(reference.travelMm<2*size){
        step(r,reference,observer,base);
        step(r,restored,observer,events);
        if(snapshots<6&&restored.travelMm>=checkpoints[snapshots]){
            if(snapshots==2&&!save(r,restored,"gamma-pending.sav"))return false;
            if(!save(r,restored))return false;
            State copy{};copy.id=0;
            std::ifstream stale("gamma-journey.sav");
            if(decode(stale,revision(r)^1u,size,copy)||copy.id!=0||!load(r,copy))return false;
            restored=copy;++snapshots;
        }
        if(reference.tick!=restored.tick||reference.travelMm!=restored.travelMm||
           reference.id!=restored.id||reference.nearby!=restored.nearby||reference.task.completedAt!=restored.task.completedAt)return false;
        auto p=position(r,restored);
        if(p.distance_to(prev)>.082f)return false;
        prev=p;
        out<<restored.tick<<','<<restored.id<<','<<restored.travelMm<<','<<p.x<<','<<p.y<<','<<p.z<<','
           <<restored.nearby<<','<<restored.delivered()<<','<<snapshots<<'\n';
    }
    out.close();
    Msg("* Gamma nav: task %u assignee %u completed %u",restored.task.id,restored.task.assignee,restored.task.completedAt);
    Msg("* Gamma nav: journey revision %u ticks %u saves %u delivered %u far %u near %u",revision(r),
        restored.tick,snapshots,events.delivered,events.departures,events.nearby);
    return !!out&&snapshots==6&&events.delivered==1&&base.delivered==1&&events.departures==1&&events.nearby==1;
}
}
