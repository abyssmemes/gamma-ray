// Inside LocalAir. World events are consumed on the simulation thread.
// The sender owns surface classification and the lifetime of the world.
enum class Cause:unsigned { Contact, Gust, Emission, Pressure };
struct Event {
    Cause cause;
    Vec position;
    Kind medium;
    float strength;
    bool sheltered=false;
};
bool emit(const Event& event,float wetness=0,float rain=0){
    const Vec p=event.position;
    if(!std::isfinite(event.strength)||event.strength<=0||!std::isfinite(wetness)||
       !std::isfinite(rain)||unsigned(event.medium)>Smoke)return false;
    unsigned id=0;
    while(id<count&&!contains(bounds(id),p))++id;
    if(id==count)return false;
    if(event.cause==Cause::Pressure){
        impulse(p,event.strength);
        return true;
    }
    float amount=event.strength;
    switch(event.cause){
    case Cause::Contact:
    case Cause::Gust:{
        const bool covered=event.sheltered||sheltered[id];
        if(event.medium==Smoke||(event.cause==Cause::Gust&&covered))return false;
        float dry=covered?1.f:std::clamp(1-1.7f*wetness-2.f*rain,0.f,1.f);
        amount*=dry*dry;
        break;
    }
    case Cause::Emission:break;
    default:return false;
    }
    if(amount<.0001f)return false;
    // An incidental gust must not evict a persistent smoke plume.
    if(event.cause==Cause::Gust){
        bool room=false;
        for(const auto& c:clouds){
            auto delta=c.p+p*(-1);
            if(!c.mass||(c.room==id&&c.kind==event.medium&&delta.dot(delta)<.11f)){room=true;break;}
        }
        if(!room)return false;
    }
    spawn(p,event.medium,amount);
    return true;
}
// The automatic terrain path follows the dry shore band of the height
// material. Authored surfaces can instead send their exact kind to emit().
static Kind looseSurface(float height){return height<=2.5f?Sand:Dust;}
int gustTick=-1;
template<class Ground> void gust(float time,Vec eye,Vec wind,float gusts,float wet,float precipitation,
                                 Ground ground){
    if(!(time>=0&&time<1.e8f))return;
    const int tick=int(time*5);
    if(tick==gustTick)return;
    gustTick=tick;
    const float speed=std::sqrt(wind.x*wind.x+wind.z*wind.z);
    if(speed<2||gusts<=0||wet>=.59f||precipitation>=.5f||!exposed(eye))return;
    // At most one terrain lookup per tick. The varying source is attached
    // to a world grid and its strength is independent of frame frequency.
    const int x=int(std::floor(eye.x/4)),z=int(std::floor(eye.z/4));
    unsigned h=unsigned(x)*73856093u^unsigned(z)*19349663u^unsigned(tick)*83492791u;
    h=(h^(h>>16))*2246822519u;h^=h>>13;
    const float px=float((x+int(h%5)-2)*4+2),pz=float((z+int((h>>8)%5)-2)*4+2);
    const float phase=tick*.38f+px*.23f+pz*.19f;
    const float pressure=speed*(1+gusts*(.7f+.7f*std::sin(phase)));
    if(pressure<=5)return;
    float y=0;
    if(!ground(px,pz,y)||!(y>.04f&&y<=2.5f)||std::abs(y-eye.y)>8)return;
    emit({Cause::Gust,{px,y+.12f,pz},Sand,std::min(.08f,.012f*(pressure-5))},wet,precipitation);
}
// Explicit 32-bit layout for a host save chunk, never a raw copy of C++
// structs. The host's world revision must include its room/portal layout.
using Snapshot=std::vector<unsigned>;
static unsigned checksum(const Snapshot& words){
    unsigned hash=2166136261u;
    for(size_t i=1;i<words.size();i++)hash=(hash^words[i])*16777619u;
    return hash;
}
Snapshot save(unsigned revision)const{
    static_assert(sizeof(unsigned)==4&&sizeof(float)==4,"air state words");
    Snapshot words{0,0x31415247u,revision,count,doorCount,capacity};
    auto number=[&](float value){unsigned bits;memcpy(&bits,&value,4);words.push_back(bits);};
    for(unsigned i=0;i<doorCount;i++){number(doors[i].open);number(doors[i].speed);}
    for(const auto& c:clouds){
        words.push_back(c.room);words.push_back(unsigned(c.kind));
        for(float value:{c.p.x,c.p.y,c.p.z,c.v.x,c.v.y,c.v.z,c.r,c.mass,c.age})number(value);
    }
    words[0]=checksum(words);
    return words;
}
bool restore(const Snapshot& words,unsigned revision,float time){
    if(words.size()!=6+2*doorCount+11*capacity||words[1]!=0x31415247u||
       words[2]!=revision||words[3]!=count||words[4]!=doorCount||words[5]!=capacity||
       words[0]!=checksum(words)||!(time>=0&&time<1.e8f))return false;
    LocalAir next=*this;
    size_t cursor=6;
    auto number=[&](){float value;memcpy(&value,&words[cursor++],4);return value;};
    for(unsigned i=0;i<doorCount;i++){
        auto& door=next.doors[i];
        door.open=number();door.speed=number();
        if(!(door.open>=0&&door.open<=1)||!std::isfinite(door.speed))return false;
    }
    for(auto& c:next.clouds){
        const auto room=words[cursor++],kind=words[cursor++];
        if(room>=count||kind>Smoke)return false;
        c.room=room;c.kind=Kind(kind);
        c.p={number(),number(),number()};c.v={number(),number(),number()};
        c.r=number();c.mass=number();c.age=number();
        if(!(c.mass>=0&&c.mass<=3&&c.r>=0&&c.r<=2.2f&&c.age>=0&&std::isfinite(c.age)))return false;
        if(!c.mass){c={};continue;}
        if(c.r<.001f)return false;
        auto box=bounds(room);
        for(unsigned k=0;k<3;k++){
            const auto pos=coord(c.p,k);
            if(!(pos>=coord(box.lo,k)&&pos<=coord(box.hi,k)&&std::abs(coord(c.v,k))<=1000))return false;
        }
    }
    next.last=time;next.gustTick=int(time*5);
    *this=next;
    return true;
}
