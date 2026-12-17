#pragma once
#include "GammaSpatial.h"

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
struct World {
    Region zones[capacity]{};
    unsigned count=0;
    unsigned region(const Fvector& p)const{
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
    Fbox zaton,jupiter;
    Fvector offset;
    unsigned sectorBase,sectors;
    Fvector global(Fvector local)const{return local.add(offset);}
    Fvector local(Fvector global)const{return global.sub(offset);}
};
XRCDB_API const World* current(const CDB::MODEL* owner);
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
