#pragma once
#include "GammaSpatial.h"
#include "GammaBiome.h"

namespace GammaAtlas {
enum : unsigned {Zaton,Jupiter,Pripyat,Underpass,Lab,capacity};
struct Region {
    const char* name;
    Fbox bounds;
    Fvector offset;
    unsigned sectorBase,sectors;
    int package;
    Fvector global(Fvector local)const{return local.add(offset);}
    Fvector local(Fvector global)const{return global.sub(offset);}
};
struct Shaft {
    float x=0,z=0,top=0,bottom=0;
    unsigned flights=0,upper=0,lower=0;
    static constexpr float half=2.6f,depth=11.2f,landing=2.7f;
    // Keep the classification plane off the flat landing and its contact tolerance.
    float seam()const{return (top+bottom)*.5f+.65f;}
    bool contains(const Fvector& p)const{
        return flights&&_abs(p.x-x)<=half&&p.z>=z&&p.z<=z+depth&&p.y>=bottom-.2f&&p.y<=top+2.9f;
    }
    void planes(float* q)const{
        q[0]=x-half;q[1]=x+half;q[2]=z;q[3]=z+depth;q[4]=bottom-.2f;q[5]=top+2.9f;
    }
};
struct World {
    Region zones[capacity]{};
    unsigned count=0;
    unsigned region(const Fvector& p)const{
        if(shaft.contains(p))return p.y>shaft.seam()?Pripyat:Lab;
        for(unsigned i=Underpass;i<count;++i){
            const auto& box=zones[i].bounds;
            if(p.y<=box.max.y+4&&p.y>=box.min.y-4&&p.x>=box.min.x-4&&p.x<=box.max.x+4&&p.z>=box.min.z-4&&p.z<=box.max.z+4)return i;
        }
        for(unsigned i=1;i<count&&i<=Pripyat;++i)
            if(p.z>=(zones[i-1].bounds.min.z+zones[i].bounds.max.z)*.5f)return i-1;
        return count>Pripyat?Pripyat:Jupiter;
    }
    unsigned find(LPCSTR name)const{
        for(unsigned i=0;i<count;++i)if(!xr_strcmp(name,zones[i].name))return i;
        return capacity;
    }
    // These graph points schedule work only. Occupancy always comes from XYZ.
    struct Threshold {unsigned a,b;Fvector entry,exit;};
    static constexpr unsigned maxLinks=12;
    Threshold links[maxLinks]{};
    unsigned linkCount=0;
    unsigned approach(unsigned current,const Fvector& eye,const Fvector& ahead,float distance)const{
        unsigned mask=0;
        if(shaft.contains(eye)||shaft.contains(ahead))
            mask=((1u<<Lab)|(1u<<Pripyat))&~(1u<<current);
        for(unsigned i=0;i<linkCount;++i){
            const auto& t=links[i];
            if(t.a!=current&&t.b!=current)continue;
            const auto& p=current==t.a?t.entry:t.exit;
            if(eye.distance_to_sqr(p)<=distance*distance||ahead.distance_to_sqr(p)<=distance*distance)
                mask|=1u<<(current==t.a?t.b:t.a);
        }
        return mask;
    }
    Fbox zaton,jupiter;
    Fvector offset;
    unsigned sectorBase,sectors;
    Fvector global(Fvector local)const{return local.add(offset);}
    Fvector local(Fvector global)const{return global.sub(offset);}
    Shaft shaft{};
    Fbox gate{};
    void gatePlanes(float* p)const{
        p[0]=gate.min.x;p[1]=gate.max.x;p[2]=gate.min.z;p[3]=gate.max.z;
        p[4]=gate.min.y;p[5]=gate.max.y;
    }
};
XRCDB_API const World* current(const CDB::MODEL* owner);
XRCDB_API void streamPhysics(const CDB::MODEL* owner,const Fvector& position,float dt,unsigned now);
struct Placement {
    Fvector position;
    unsigned id;
    bool south,online;
    char section[64];
    unsigned zone=0;
};
// Main-thread snapshot. The returned span expires on refresh or unload.
XRCDB_API const Placement* objects(const CDB::MODEL* owner,unsigned& count);
XRCDB_API void refresh(const CDB::MODEL* owner,const Placement* entries,unsigned count);
#ifdef XRCDB_EXPORTS
void load(CDB::MODEL* owner,Fbox& bounds,CDB::build_callback* callback);
#endif
}
