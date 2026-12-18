#pragma once
#include "GammaPlay.h"
#include "GammaPlayAction.h"
namespace GammaR4 {
struct Session;
unsigned submit_action(Session*,const GammaPlay::Intent&) noexcept;
Session* open(const wchar_t* dll,const char* fs,unsigned* error,
    const char* level=nullptr,const GammaPlay::CollisionFace* faces=nullptr,unsigned count=0) noexcept;
void close(Session*) noexcept;
struct Tick {
    unsigned frame,time,thread;
    bool ready;
    unsigned loadCycle,loadStage,loadTotal,loadDraws;
    bool loading;
    unsigned directPasses,legacyPasses,directPrecache,legacyPrecache;
    bool renderReady;
    unsigned coverDraws,coverInstances;
};
bool cover_distance(Session*,unsigned metres) noexcept;
bool horizon(Session*,const int*,unsigned,char (&)[1024]) noexcept;
bool step(Session*,double,Tick&,const GammaFrame12::Scene* scene=nullptr) noexcept;
bool service_ready(Session*) noexcept;
unsigned residents(Session*,unsigned,GammaPlay::Resident*,unsigned) noexcept;
bool body(Session*,unsigned,GammaPlay::Body&,float,float,float) noexcept;
bool controller(Session*,unsigned,GammaPlay::Ownership,GammaPlay::Controller&) noexcept;
bool rig(Session*,unsigned,GammaPlay::Ownership,GammaPlay::Rig&) noexcept;
bool entity(Session*,unsigned,unsigned,GammaPlay::Entity&) noexcept;
bool transfer(Session*,unsigned,GammaPlay::Ownership,GammaPlay::Dynamics&) noexcept;
bool direct(Session*,const char*,GammaPlay::Reply&) noexcept;
bool pop_event(Session*,char (&)[96],char (&)[1024]) noexcept;
bool running(Session*) noexcept;
void lighting(Session*,float sunlight,float fog) noexcept;
void tint(Session*,const float* colors) noexcept;
void input(Session*,const GammaPlay::Input&) noexcept;
unsigned submit(Session*,int id,const char* code) noexcept;
bool poll(Session*,GammaPlay::Reply&) noexcept;
bool state(Session*,GammaPlay::State&) noexcept;
void depth(Session*,bool) noexcept;
void graphics_queue(Session*,void*) noexcept;
bool take_surface(Session*,unsigned*,GammaPlay::Camera*,void**,void**) noexcept;
bool profile(Session*,const unsigned char*,unsigned) noexcept;
void request_window(Session*,int,int,int,bool) noexcept;
bool read_window(Session*,void*,void(*)(void*,GammaPlay::Window,const GammaPlay::CollisionFace*,unsigned)) noexcept;
bool image(Session*,unsigned* dimensions,unsigned char* pixels,unsigned capacity,GammaPlay::Camera*,unsigned char* z) noexcept;
}
