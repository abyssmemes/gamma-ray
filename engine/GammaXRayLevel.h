#pragma once
#include <cstdint>

namespace GammaCore {
struct Level;
struct FaceWindow {
    const float* xyz = nullptr;
    const uint32_t* tags = nullptr;
    uint32_t count = 0;
};
Level* open_level(const wchar_t* path) noexcept;
// Input remains owned by the caller until close_level.
Level* open_memory(const uint8_t* data, uint64_t length) noexcept;
void close_level(Level*) noexcept;
struct LevelContact {
    float fraction = 1.f;
    float normal[3]{};
    uint32_t face = UINT32_MAX, flags = 0;
};
// Read only the immutable spatial index. Safe during a window rebuild.
bool trace_level(const Level*,const float from[3],const float to[3],LevelContact&) noexcept;
uint32_t level_faces(const Level*) noexcept;
bool query_level(Level*, int cell_x, int cell_z, FaceWindow&) noexcept;
}
