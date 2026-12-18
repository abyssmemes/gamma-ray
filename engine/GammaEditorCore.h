#pragma once
#include <cstdint>

// C boundary between the MSVC renderer (exceptions enabled) and Godot.
namespace GammaCore {
struct View;
struct Ground;
constexpr int image_bytes = 1280*720*4;
constexpr int grid_size = 97;
View* start(const wchar_t* dir,const wchar_t* models,const wchar_t* heights,const uint8_t* pose) noexcept;
bool alive(View*) noexcept;
bool exchange(View*,const uint8_t* pose,uint8_t* rgba,uint8_t* depth=nullptr,unsigned* dimensions=nullptr) noexcept;
void stop(View*) noexcept;
Ground* open(const wchar_t* path) noexcept;
int update(Ground*,double x,double z,float* output) noexcept;
void close(Ground*) noexcept;
}
