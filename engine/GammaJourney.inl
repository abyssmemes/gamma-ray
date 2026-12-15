#include <fstream>
namespace GammaJourney {
using GammaNavigation::Route;
// A single logical delivery. Positions are reconstructed from the stitched
// graph. A snapshot does not contain level-local pointers or transient faces.
constexpr unsigned courier=0x59414e01,version=1,tickMs=50,stepMm=80;
struct State {
    unsigned id=courier,tick=0,travelMm=0,delivered=0,nearby=1;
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
struct Events {unsigned delivered=0,departures=0,nearby=0;};
static void step(const Route& r,State& state,const Fvector& observer,Events& events){
    const unsigned size=length(r);
    if(state.travelMm<2*size){
        ++state.tick;
        state.travelMm=std::min(2*size,state.travelMm+stepMm);
    }
    if(state.travelMm>=size&&!state.delivered){
        state.delivered=1;++events.delivered;
    }
    const auto d=position(r,state).distance_to_sqr(observer);
    if(state.nearby&&d>80*80){state.nearby=0;++events.departures;}
    else if(!state.nearby&&d<55*55){state.nearby=1;++events.nearby;}
}
static unsigned checksum(const State& s,unsigned rev){
    unsigned h=mix(2166136261u,rev);
    for(unsigned n:{s.id,s.tick,s.travelMm,s.delivered,s.nearby})h=mix(h,n);
    return h;
}
static bool save(const Route& r,const State& s){
    unsigned hash=revision(r);
    std::ofstream out("gamma-journey.tmp",std::ios::binary|std::ios::trunc);
    out<<"GRJ1 "<<version<<' '<<hash<<' '<<s.id<<' '<<s.tick<<' '<<s.travelMm<<' '
       <<s.delivered<<' '<<s.nearby<<' '<<checksum(s,hash)<<'\n';
    out.close();
    return !!out&&MoveFileExA("gamma-journey.tmp","gamma-journey.sav",MOVEFILE_REPLACE_EXISTING|MOVEFILE_WRITE_THROUGH);
}
static bool decode(std::istream& input,unsigned hash,unsigned size,State& dst){
    State s{};
    std::string tag,extra;
    unsigned v,rev,check;
    if(!(input>>tag>>v>>rev>>s.id>>s.tick>>s.travelMm>>s.delivered>>s.nearby>>check)||input>>extra||
       tag!="GRJ1"||v!=version||rev!=hash||s.id!=courier||s.nearby>1||
       s.tick>(2*size+stepMm-1)/stepMm||s.travelMm!=std::min(2*size,s.tick*stepMm)||
       s.delivered!=unsigned(s.travelMm>=size)||checksum(s,rev)!=check)return false;
    dst=s;
    return true;
}
static bool load(const Route& r,State& dst){
    std::ifstream in("gamma-journey.sav",std::ios::binary);
    return decode(in,revision(r),length(r),dst);
}
static bool resume(const Route& r,const Fvector& observer){
    State s;Events events;
    if(!load(r,s)||!s.delivered||s.nearby||s.travelMm>=2*length(r))return false;
    unsigned initial=s.tick;
    while(s.travelMm<2*length(r))step(r,s,observer,events);
    if(events.delivered||events.nearby!=1||!s.nearby||s.id!=courier)return false;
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
            if(!save(r,restored))return false;
            State copy{};copy.id=0;
            std::ifstream stale("gamma-journey.sav");
            if(decode(stale,revision(r)^1u,size,copy)||copy.id!=0||!load(r,copy))return false;
            restored=copy;++snapshots;
        }
        if(reference.tick!=restored.tick||reference.travelMm!=restored.travelMm||
           reference.id!=restored.id||reference.nearby!=restored.nearby||reference.delivered!=restored.delivered)return false;
        auto p=position(r,restored);
        if(p.distance_to(prev)>.082f)return false;
        prev=p;
        out<<restored.tick<<','<<restored.id<<','<<restored.travelMm<<','<<p.x<<','<<p.y<<','<<p.z<<','
           <<restored.nearby<<','<<restored.delivered<<','<<snapshots<<'\n';
    }
    out.close();
    Msg("* Gamma nav: journey revision %u ticks %u saves %u delivered %u far %u near %u",revision(r),
        restored.tick,snapshots,events.delivered,events.departures,events.nearby);
    return !!out&&snapshots==6&&events.delivered==1&&base.delivered==1&&events.departures==1&&events.nearby==1;
}
}
