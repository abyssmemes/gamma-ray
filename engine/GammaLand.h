#pragma once
#include "GammaSpatial.h"
namespace GammaLand {
struct Surface { Fvector normal;float blend; };
XRCDB_API const Surface* shading(const CDB::MODEL* owner,int package);
}
