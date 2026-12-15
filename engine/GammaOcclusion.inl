#include "GammaOcclusion.h"

namespace GammaAudio {
Hit obstruction(CDB::COLLIDER& query,const CDB::MODEL* model,
    const Fvector& from,const Fvector& unitDirection,float range,Fvector* cached){
    if(!model||range<=EPS)return Hit::Clear;
    float u,v,distance;
    if(cached && CDB::TestRayTri(from,unitDirection,cached,u,v,distance,false)
        && distance>0 && distance<range)return Hit::Cached;

    query.ray_options(CDB::OPT_ONLYNEAREST);
    query.ray_query(model,from,unitDirection,range);
    if(!query.r_count()||query.r_begin()->range>=range)return Hit::Clear;
    // RESULT already contains model-local vertices in world coordinates.
    // No dependency on global vertex indices or the owning package's lifetime.
    if(cached)for(int i=0;i<3;i++)cached[i]=query.r_begin()->verts[i];
    return Hit::Geometry;
}
}
