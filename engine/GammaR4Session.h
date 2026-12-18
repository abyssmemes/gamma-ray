#pragma once
#include "GammaPlay.h"
namespace GammaR4 {
struct Session;
Session* open(const wchar_t* dll,const char* fs,unsigned* error) noexcept;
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
bool image(Session*,unsigned* dimensions,unsigned char* pixels,unsigned capacity,GammaPlay::Camera*,unsigned char* z) noexcept;
}
