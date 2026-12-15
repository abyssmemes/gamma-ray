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
    const Fvector* vertices()const{return model->get_verts();}
};
XRCDB_API FaceRef resolve(CDB::MODEL* owner,int face);
struct Part {
    CDB::MODEL model;
    int base;
    Fbox bounds;
    std::vector<unsigned> surfaces;
};
XRCDB_API const Part* part(const CDB::MODEL* owner, int index);
XRCDB_API unsigned draws(int add=0);
#ifdef XRCDB_EXPORTS
void prepare(CDB::MODEL*);
void attach(CDB::MODEL*,Fvector*&,int&,CDB::TRI*&,int&);
void release(CDB::MODEL*);
void ray(CDB::COLLIDER&,const CDB::MODEL*,unsigned,const Fvector&,const Fvector&,float);
void box(CDB::COLLIDER&,const CDB::MODEL*,unsigned,const Fvector&,const Fvector&);
void frustum(CDB::COLLIDER&,const CDB::MODEL*,unsigned,const CFrustum&);
#endif
}
