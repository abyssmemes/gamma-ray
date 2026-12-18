#pragma once
#include "xrCDB.h"
#include "GammaRoom.h"

// Owned by the level's ObjectSpace. Published once before load completes, retired
// at destruction. No background loading or retirement in this resident prototype.
namespace GammaSpatial {
// Non-owning reference, valid while the level is resident. Package -1 is
// the original terrain. Local face IDs are meaningful only within model.
struct FaceRef {
    CDB::MODEL* model;
    int package,local;
    CDB::TRI* triangle()const{return model->get_tris()+local;}
    Fvector* vertices()const{return model->get_verts();}
    bool sharesMesh(const FaceRef& other)const{return model==other.model;}
};
XRCDB_API FaceRef resolve(CDB::MODEL* owner,int face);
// Older contact callbacks receive only a triangle pointer. Recover its own
// vertex buffer, never a vertex buffer belonging to a different package.
XRCDB_API Fvector* verticesFor(CDB::MODEL* owner,const CDB::TRI* triangle);
XRCDB_API bool independentStorage(CDB::MODEL* owner);
XRCDB_API void recordSupport(int package,bool cached);
XRCDB_API unsigned supportMask();
struct Part {
    CDB::MODEL model;
    int base;
    Fbox bounds;
    std::vector<unsigned> surfaces;
    std::vector<float> water;
};
XRCDB_API const Part* part(const CDB::MODEL* owner, int index);
XRCDB_API unsigned draws(int add=0);
#ifdef XRCDB_EXPORTS
void prepare(CDB::MODEL*);
void attach(CDB::MODEL*);
void release(CDB::MODEL*);
void ray(CDB::COLLIDER&,const CDB::MODEL*,unsigned,const Fvector&,const Fvector&,float);
void box(CDB::COLLIDER&,const CDB::MODEL*,unsigned,const Fvector&,const Fvector&);
void frustum(CDB::COLLIDER&,const CDB::MODEL*,unsigned,const CFrustum&);
#endif
}
