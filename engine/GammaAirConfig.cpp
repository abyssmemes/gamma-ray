// This one translation unit may unwind while parsing malformed input.
// xrCore Release callers receive an error without throwing across the ABI.
#include "GammaAirRuntime.h"
#include "GammaLightsR4.h"
namespace GammaLighting {
bool parseR4(Grid& dst,const char* data,unsigned bytes)noexcept try{
    if(!data||bytes>1024*1024)return false;
    std::istringstream stream(std::string(data,bytes));
    return dst.read(stream);
}catch(const std::exception&){return false;}
}
namespace GammaAirHost {
bool Runtime::configure(const std::string& level,const std::string& bytes)noexcept try{
    check(bytes.size()<=65536,"gamma.air size");
    Runtime next;
    unsigned hash=2166136261u;
    for(unsigned char c:level+'\n'+bytes)hash=(hash^c)*16777619u;
    next.revision=hash;
    std::istringstream file(bytes);
    bool rooms=false;
    std::string line;
    while(std::getline(file,line)){
        line.resize(std::min(line.size(),line.find('#')));
        std::istringstream input(line);
        input.imbue(std::locale::classic());
        std::string type;
        if(!(input>>type))continue;
        if(type=="surface"){
            std::string name,kind;float gain=0;
            input>>name>>kind>>gain;
            name=key(name);
            check(next.materials.size()<256&&name.size()<=127&&!name.empty()&&
                (kind=="sand"||kind=="dust")&&gain>=0&&gain<=4,"gamma.air surface");
            for(const auto& m:next.materials)check(name!=m.name,"gamma.air duplicate");
            next.materials.push_back({name,kind=="dust"?LocalAir::Dust:LocalAir::Sand,gain});
        }else if(type=="room"){
            Vec a{},b{};unsigned roof=0;
            input>>a.x>>a.y>>a.z>>b.x>>b.y>>b.z>>roof;
            check(roof<=1&&a.x<b.x&&a.y<b.y&&a.z<b.z&&
                std::min({a.x,a.y,a.z})>=-10000&&std::max({b.x,b.y,b.z})<=10000,"gamma.air room");
            unsigned id=0;
            if(!rooms){rooms=true;next.air.lo=a;next.air.hi=b;}
            else id=next.air.addRoom(a,b);
            next.air.sheltered[id]=roof!=0;next.air.opaqueWalls[id]=true;
        }else if(type=="door"){
            unsigned a=0,b=0,axis=0;Vec low{},high{};float open=0,speed=0;
            input>>a>>b>>axis>>low.x>>low.y>>low.z>>high.x>>high.y>>high.z>>open>>speed;
            check(std::abs(speed)<=20,"gamma.air flow");
            next.air.connect(a,b,axis,low,high,open,speed);
        }else check(false,"gamma.air directive");
        check(!input.fail(),"gamma.air missing field");
        input>>std::ws;
        check(input.eof(),"gamma.air trailing field");
    }
    if(rooms){
        check(next.air.count<airRoomCapacity,"gamma.air room count");
        next.air.exterior=next.air.count++;
        next.air.rooms[next.air.exterior]={{-10000,-10000,-10000},{10000,10000,10000}};
    }
    *this=std::move(next);
    return true;
}catch(const std::exception&){return false;}
}
