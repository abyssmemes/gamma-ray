#pragma once
#include "GammaAirApi.h"
#include <algorithm>
#include <cmath>
#include <cstring>
#include <locale>
#include <sstream>
#include <string>
#include <vector>
#include <stdexcept>

namespace GammaAirHost {
struct Vec {
    float x,y,z;
    float dot(Vec b)const{return x*b.x+y*b.y+z*b.z;}
    Vec operator+(Vec b)const{return {x+b.x,y+b.y,z+b.z};}
    Vec operator*(float k)const{return {x*k,y*k,z*k};}
};
struct View {float camX,alt,camZ;};
inline void check(bool ok,const char* msg){if(!ok)throw std::runtime_error(msg);}
static constexpr unsigned airRoomCapacity=9; // eight authored rooms and open air
#include "GammaLocalAir.inl"
struct Runtime {
    using Cause=LocalAir::Cause;
    struct Surface {std::string name;LocalAir::Kind kind;float gain;};
    std::vector<Surface> materials;
    LocalAir air;
    unsigned revision=0;
    float clock=0,rain=0,wet=0;
    Vec eye{},wind{};
    static std::string key(std::string s){
        for(char& c:s){
            if(c>='A'&&c<='Z')c+=32;
            if(c=='\\')c='/';
        }
        return s;
    }
    bool configure(const std::string& level,const std::string& bytes)noexcept;
    bool nearby(Vec p)const{Vec d=p+eye*(-1);return d.dot(d)<48*48;}
    bool contact(Vec p,const char* material,float strength,bool gust=false){
        if(!material||!(strength>0)||!nearby(p))return false;
        const auto name=key(material);
        LocalAir::Kind kind=LocalAir::Dust;
        float gain=0;
        if(name.find("sand")!=std::string::npos){kind=LocalAir::Sand;gain=1;}
        else if(name.find("dirt")!=std::string::npos||name.find("dust")!=std::string::npos||
                name.find("concrete")!=std::string::npos)gain=.6f;
        for(const auto& m:materials)if(m.name==name){kind=m.kind;gain=m.gain;break;}
        if(!gain)return false;
        p.y+=.1f;
        return air.emit({gust?Cause::Gust:Cause::Contact,p,kind,std::min(strength,.5f)*gain},wet,rain);
    }
    void fire(Vec p,Vec direction){
        if(!nearby(p))return;
        air.emit({Cause::Pressure,p,LocalAir::Dust,4});
        auto pos=p+direction*.35f;
        for(unsigned i=0;i<air.count;i++)if(LocalAir::contains(air.bounds(i),p)){
            if(air.roomAt(pos)!=i)pos=p;
            air.emit({Cause::Emission,pos,LocalAir::Smoke,.23f});
            return;
        }
    }
    void update(Vec camera,Vec airVelocity,float precipitation,float wetness,float dt){
        eye=camera;wind=airVelocity;rain=precipitation;wet=wetness;
        clock+=std::clamp(dt,0.f,.1f);
        air.step(clock,wind,rain);
    }
    void frame(GammaAirApi::Frame& out)const{
        out={};out.rooms=air.count;
        for(unsigned i=0;i<air.count;i++){
            auto r=air.bounds(i);
            out.low[i]={r.lo.x,r.lo.y,r.lo.z,0};
            out.high[i]={r.hi.x,r.hi.y,r.hi.z,0};
        }
        unsigned mask=0;
        for(unsigned i=0;i<air.count;i++)if(air.opaqueWalls[i])mask|=1u<<i;
        out.walls={float(mask),float(air.doorCount),0,0};
        for(unsigned i=0;i<air.doorCount;i++){
            const auto& d=air.doors[i];
            out.doors[i]={d.start.x,d.start.y,d.start.z,float(d.a+16*d.b)};
            out.ends[i]={d.end.x,d.end.y,d.end.z,d.open};
        }
        for(const auto& c:air.clouds)if(c.mass>0&&nearby(c.p)){
            // Trim an outdoor sphere to the nearest authored wall. The
            // interior uses exact ray/box clipping in the combine shader.
            float radius=c.r;
            if(c.room==air.exterior)for(unsigned j=0;j<air.exterior;j++){
                const auto r=air.bounds(j);
                Vec delta{std::clamp(c.p.x,r.lo.x,r.hi.x)-c.p.x,
                    std::clamp(c.p.y,r.lo.y,r.hi.y)-c.p.y,std::clamp(c.p.z,r.lo.z,r.hi.z)-c.p.z};
                radius=std::min(radius,std::sqrt(delta.dot(delta)));
            }
            if(radius<.001f)continue;
            unsigned k=out.count++;
            out.p[k]={c.p.x,c.p.y,c.p.z,radius};
            out.media[k]={c.mass/(.12f+c.r*c.r*c.r),float(c.kind),c.age,float(c.room)};
        }
    }
};
static_assert(6+2*LocalAir::maxPortals+11*LocalAir::capacity==GammaAirApi::maxWords,"air save layout");
}
