#pragma once
#include "GammaSpatial.h"

namespace GammaAtlas {
struct World {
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
};
// Main-thread snapshot. The returned span expires on refresh or unload.
XRCDB_API const Placement* objects(const CDB::MODEL* owner,unsigned& count);
XRCDB_API void refresh(const CDB::MODEL* owner,const Placement* entries,unsigned count);
#ifdef XRCDB_EXPORTS
void load(CDB::MODEL* owner,Fbox& bounds,CDB::build_callback* callback);
#endif
}
