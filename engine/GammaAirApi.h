#pragma once
#define GAMMA_AIR_API_DEFINED 1
// Copy-only DLL interface. No host allocations cross the module boundary.
namespace GammaAirApi {
constexpr unsigned saveChunk=0x47524132u,maxWords=162;
struct Row {float x,y,z,w;};
struct Frame {
    Row p[12],media[12],low[9],high[9];
    Row doors[12],ends[12],walls;
    unsigned count,rooms;
};
#ifdef ENGINE_API
ENGINE_API void frameV2(Frame& output);
ENGINE_API bool emitAt(unsigned kind,const Fvector& position,float strength);
ENGINE_API bool changeDoor(unsigned index,float openness,float speed);
ENGINE_API bool layout(const char* bytes,unsigned size);
ENGINE_API void torch(bool enabled);
ENGINE_API bool hasTorch();
ENGINE_API void contact(const Fvector& position,unsigned material,float strength);
ENGINE_API void fire(const Fvector& position,const Fvector& direction);
ENGINE_API unsigned snapshot(unsigned* words);
ENGINE_API void loading(const void* source,unsigned bytes);
#endif
}
