#pragma once
#include "GammaPlay.h"
namespace GammaR4 {
struct Session;
Session* open(const wchar_t* dll,const char* fs,unsigned* error,
    const char* level=nullptr,const GammaPlay::CollisionFace* faces=nullptr,unsigned count=0) noexcept;
void close(Session*) noexcept;
bool running(Session*) noexcept;
void lighting(Session*,float sunlight,float fog) noexcept;
void tint(Session*,const float* colors) noexcept;
void input(Session*,const GammaPlay::Input&) noexcept;
unsigned submit(Session*,int id,const char* code) noexcept;
bool poll(Session*,GammaPlay::Reply&) noexcept;
bool state(Session*,GammaPlay::State&) noexcept;
void depth(Session*,bool) noexcept;
bool profile(Session*,const unsigned char*,unsigned) noexcept;
void request_window(Session*,int,int,int,bool) noexcept;
bool read_window(Session*,void*,void(*)(void*,GammaPlay::Window,const GammaPlay::CollisionFace*,unsigned)) noexcept;
bool image(Session*,unsigned* dimensions,unsigned char* pixels,unsigned capacity,GammaPlay::Camera*,unsigned char* z) noexcept;
}
