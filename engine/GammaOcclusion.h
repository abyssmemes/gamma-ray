#pragma once
// Sound propagation against static geometry, also callable without an output device.
namespace GammaAudio {
enum class Hit { Clear, Geometry, Cached };
XRSOUND_API Hit obstruction(CDB::COLLIDER& query,const CDB::MODEL* model,
    const Fvector& from,const Fvector& unitDirection,float range,Fvector* cached);
}
