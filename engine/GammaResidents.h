#pragma once
namespace GammaResidents {
// A value snapshot of an offline server human. Never retain a server pointer.
struct Record {
    u64 id;
    Fvector position;
    float yaw;
    u16 slot;
    char model[160];
};
using IsOffline=bool(*)(const Record&);
ENGINE_API void publish(IGame_Level* level,const Record* data,u32 count,IsOffline isOffline);
}
