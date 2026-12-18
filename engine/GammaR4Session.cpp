#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#include <process.h>
#include <atomic>
#include <algorithm>
#include <mutex>
#include <vector>
#include <memory>
#include <string>
#include <cstring>
#include <cmath>
#include "GammaR4Session.h"

namespace GammaR4 {
using Run=int(*)(GammaPlay::Host*,const char*);
// xrGame has process-lifetime singletons. Re-enter via a fresh GRE game run.
static std::atomic_flag claimed=ATOMIC_FLAG_INIT;
struct Session {
    GammaPlay::Host host{};
    HANDLE thread=nullptr;
    Run run=nullptr;
    char fs[240]{};
    std::atomic<bool> quit{false},waiting{false};
    std::atomic<float> sun{1},fog{1};
    std::mutex stateMutex,screenMutex,control;
    GammaPlay::Input keys{};
    static constexpr unsigned slots=32;
    GammaPlay::Command commands[slots]{};
    GammaPlay::Reply replies[slots]{};
    unsigned submitted=0,consumed=0,answered=0,collected=0;
    float colors[9]={1,1,1,1,1,1,1,1,1};
    static void readInput(void* raw,GammaPlay::Input* input){
        auto& s=*static_cast<Session*>(raw);
        std::lock_guard<std::mutex> guard(s.control);
        *input=s.keys;
        s.keys.dx=s.keys.dy=s.keys.wheel=0;
    }
    static bool next(void* raw,GammaPlay::Command* c){
        auto& s=*static_cast<Session*>(raw);
        std::lock_guard<std::mutex> guard(s.control);
        if(s.consumed==s.submitted)return false;
        *c=s.commands[s.consumed++%slots];
        return true;
    }
    static void reply(void* raw,const GammaPlay::Reply* response){
        auto& s=*static_cast<Session*>(raw);
        std::lock_guard<std::mutex> guard(s.control);
        s.replies[s.answered++%slots]=*response;
    }
    std::mutex collisionMutex;
    GammaPlay::Window wanted{};
    bool terrain=false,queued=false,complete=false;
    std::vector<GammaPlay::CollisionFace> authored;
    std::vector<GammaPlay::CollisionFace> faces;
    unsigned count=0;
    static bool requestWindow(void *raw,GammaPlay::Window *window){
        auto &s=*static_cast<Session*>(raw);
        std::lock_guard<std::mutex> lock(s.collisionMutex);
        if(!s.queued||!s.terrain)return false;
        *window=s.wanted;s.queued=false;return true;
    }
    static void publishWindow(void *raw,GammaPlay::Window window,const GammaPlay::CollisionFace* data,unsigned n) noexcept{
        auto &s=*static_cast<Session*>(raw);
        std::lock_guard<std::mutex> lock(s.collisionMutex);
        if(!s.terrain||s.wanted.epoch!=window.epoch)return;
        try{
            s.faces.clear();
            if(n&&data&&n<=GammaPlay::maxFaces)s.faces.assign(data,data+n);
            s.count=n;
        }catch(...){s.count=GammaPlay::maxFaces+1;}
        s.complete=true;
    }
    GammaPlay::State last{};
    std::vector<unsigned char> rgba;
    std::vector<unsigned short> depth;
    std::atomic<bool> wantsZ{false};
    GammaPlay::Camera camera{};
    int weather[96]{};
    bool hasWeather=false;
    static bool needsDepth(void* raw){return static_cast<Session*>(raw)->wantsZ.load();}
    static bool readProfile(void* raw,int* dest,unsigned count){
        auto& s=*static_cast<Session*>(raw);
        std::lock_guard<std::mutex> guard(s.control);
        if(!s.hasWeather||count!=96)return false;
        memcpy(dest,s.weather,sizeof(s.weather));
        return true;
    }
    unsigned width=0,height=0;
    static unsigned __stdcall entry(void* raw){
        auto& s=*static_cast<Session*>(raw);
        return s.run(&s.host,s.fs);
    }
    static bool stop(void* raw){return static_cast<Session*>(raw)->quit.load();}
    static bool requested(void* raw){
        auto& s=*static_cast<Session*>(raw);
        return !s.quit && !s.waiting;
    }
    static void publish(void* raw,const GammaPlay::State* snapshot){
        auto& s=*static_cast<Session*>(raw);
        std::lock_guard<std::mutex> guard(s.stateMutex);
        s.last=*snapshot;
    }
    static void apply(void* raw,float* color,float* density,float* ambient,float* fogColor){
        auto& s=*static_cast<Session*>(raw);
        const float factor=s.sun;
        std::lock_guard<std::mutex> guard(s.control);
        for(int i=0;i<3;i++){
            color[i]*=factor*s.colors[i];
            ambient[i]*=s.colors[i+3];
            fogColor[i]*=s.colors[i+6];
        }
        *density=std::clamp(*density*s.fog.load(),0.f,1.f);
    }
    static void push(void* raw,const void* data,unsigned w,unsigned h,unsigned stride,bool bgra,const GammaPlay::Camera* cam,const void* z,unsigned zPitch) noexcept{
        auto& s=*static_cast<Session*>(raw);
        const unsigned row=w*(cam->rgba16f?8u:4u);
        if(!w||!h||w>4096||h>2160||stride<row||(cam->rgba16f&&bgra))return;
        try{
            std::lock_guard<std::mutex> guard(s.screenMutex);
            s.rgba.resize(row*h);
            s.camera=*cam;
            if(z&&zPitch>=w*8){
                s.depth.resize(w*h);
                for(unsigned y=0;y<h;++y){
                    const auto* src=reinterpret_cast<const unsigned short*>(static_cast<const unsigned char*>(z)+y*zPitch);
                    for(unsigned x=0;x<w;++x)s.depth[y*w+x]=src[x*4+2];
                }
            }else s.depth.clear();
            for(unsigned y=0;y<h;y++){
                auto* dst=s.rgba.data()+y*row;
                auto* src=static_cast<const unsigned char*>(data)+y*stride;
                if(cam->rgba16f){memcpy(dst,src,row);continue;}
                for(unsigned x=0;x<w*4;x+=4){
                    dst[x]=src[x+(bgra?2:0)];dst[x+1]=src[x+1];dst[x+2]=src[x+(bgra?0:2)];dst[x+3]=255;
                }
            }
            s.width=w;s.height=h;s.waiting=true;
        }catch(...){s.quit=true;}
    }
};
Session* open(const wchar_t* dll,const char* fs,unsigned* error,
              const char* level,const GammaPlay::CollisionFace* faces,unsigned count) noexcept{
    if(count && (!faces || count>GammaPlay::maxFaces || !level || !*level || strlen(level)>=64)){
        *error=ERROR_INVALID_DATA;return nullptr;
    }
    if(!fs||!fs[0]||strlen(fs)>220||strchr(fs,' ')||GetFileAttributesA(fs)==INVALID_FILE_ATTRIBUTES){
        *error=ERROR_BAD_PATHNAME;return nullptr;
    }
    if(claimed.test_and_set()){*error=ERROR_ALREADY_INITIALIZED;return nullptr;}
    HMODULE module=LoadLibraryExW(dll,nullptr,LOAD_LIBRARY_SEARCH_DLL_LOAD_DIR|LOAD_LIBRARY_SEARCH_DEFAULT_DIRS);
    if(!module){*error=GetLastError();claimed.clear();return nullptr;}
    // xrGame resolves this legacy dependency by basename on first use.
    // Load our own copy from the private runtime directory before starting it.
    std::wstring gamespy(dll);
    gamespy.resize(gamespy.find_last_of(L"\\/")+1);
    gamespy+=L"xrGameSpy.dll";
    if(!LoadLibraryExW(gamespy.c_str(),nullptr,LOAD_LIBRARY_SEARCH_DLL_LOAD_DIR|LOAD_LIBRARY_SEARCH_DEFAULT_DIRS)){
        *error=GetLastError();FreeLibrary(module);claimed.clear();return nullptr;
    }
    auto run=reinterpret_cast<Run>(GetProcAddress(module,"GammaPlayRun"));
    if(!run){*error=ERROR_PROC_NOT_FOUND;FreeLibrary(module);claimed.clear();return nullptr;}
    auto s=std::unique_ptr<Session>(new(std::nothrow) Session);
    if(!s){*error=ERROR_OUTOFMEMORY;return nullptr;}
    s->host={GammaPlay::version,s.get(),Session::stop,Session::requested,Session::push,Session::needsDepth,Session::readProfile,Session::publish,Session::apply,Session::readInput,Session::next,Session::reply,Session::requestWindow,Session::publishWindow};
    if(count){
        try{s->authored.assign(faces,faces+count);}
        catch(...){*error=ERROR_OUTOFMEMORY;claimed.clear();return nullptr;}
        s->host.authored=s->authored.data();s->host.authoredCount=count;
        strcpy_s(s->host.level,level);
    }
    strcpy_s(s->fs,fs);s->run=run;
    s->thread=reinterpret_cast<HANDLE>(_beginthreadex(nullptr,8*1024*1024,Session::entry,s.get(),0,nullptr));
    if(!s->thread){*error=ERROR_NOT_ENOUGH_MEMORY;return nullptr;}
    return s.release();
}
void close(Session* s) noexcept{
    if(!s)return;
    s->quit=true;
    WaitForSingleObject(s->thread,INFINITE);
    CloseHandle(s->thread);
    delete s;
}
bool running(Session* s) noexcept{return s&&WaitForSingleObject(s->thread,0)==WAIT_TIMEOUT;}
void lighting(Session* s,float sunlight,float fog) noexcept{
    if(!s||!std::isfinite(sunlight)||!std::isfinite(fog))return;
    s->sun=std::clamp(sunlight,0.f,4.f);s->fog=std::clamp(fog,0.f,4.f);
}
void tint(Session* s,const float* colors) noexcept{
    if(!s)return;
    std::lock_guard<std::mutex> guard(s->control);
    for(int i=0;i<9;++i)s->colors[i]=std::isfinite(colors[i])?std::clamp(colors[i],0.f,4.f):1.f;
}
void input(Session* s,const GammaPlay::Input& v) noexcept{
    if(!s)return;
    std::lock_guard<std::mutex> guard(s->control);
    auto prior=s->keys;
    s->keys=v;
    s->keys.dx=std::clamp(prior.dx+v.dx,-8192,8192);
    s->keys.dy=std::clamp(prior.dy+v.dy,-8192,8192);
    s->keys.wheel=std::clamp(prior.wheel+v.wheel,-1200,1200);
}
unsigned submit(Session* s,int id,const char* code) noexcept{
    if(!s||id< -1||id>=65535||!code||strlen(code)>=8192||(id<0&&!*code))return 0;
    std::lock_guard<std::mutex> guard(s->control);
    if(s->submitted-s->collected>=Session::slots||s->submitted==0xffffffffu)return 0;
    auto& cmd=s->commands[s->submitted%Session::slots];
    cmd.token=++s->submitted;cmd.lookup=id;strcpy_s(cmd.code,code);
    return cmd.token;
}
bool poll(Session* s,GammaPlay::Reply& reply) noexcept{
    if(!s)return false;
    std::lock_guard<std::mutex> guard(s->control);
    if(s->answered==s->collected)return false;
    reply=s->replies[s->collected++%Session::slots];
    return true;
}
bool state(Session* s,GammaPlay::State& out) noexcept{
    if(!s)return false;
    std::lock_guard<std::mutex> guard(s->stateMutex);
    if(!s->last.frame)return false;
    out=s->last;return true;
}
void depth(Session* s,bool enabled) noexcept{if(s)s->wantsZ=enabled;}
bool profile(Session* s,const unsigned char* data,unsigned length) noexcept{
    if(!s)return false;
    std::lock_guard<std::mutex> guard(s->control);
    if(!length){s->hasWeather=false;return true;}
    if(length!=sizeof(s->weather)+4||memcmp(data,"GRW3",4))return false;
    memcpy(s->weather,data+4,sizeof(s->weather));
    s->hasWeather=true;
    return true;
}
void request_window(Session* s,int x,int y,int z,bool enabled) noexcept{
    if(!s)return;
    std::lock_guard<std::mutex> lock(s->collisionMutex);
    if(s->terrain==enabled&&(!enabled||(s->wanted.x==x&&s->wanted.y==y&&s->wanted.z==z)))return;
    s->wanted={x,y,z,s->wanted.epoch+1};
    s->terrain=s->queued=enabled;s->complete=false;
    if(!enabled)std::vector<GammaPlay::CollisionFace>().swap(s->faces);
}
bool read_window(Session* s,void* target,void(*receive)(void*,GammaPlay::Window,const GammaPlay::CollisionFace*,unsigned)) noexcept{
    if(!s||!receive)return false;
    std::vector<GammaPlay::CollisionFace> authored;
    std::vector<GammaPlay::CollisionFace> faces;
    GammaPlay::Window window{};unsigned count=0;
    {
        std::lock_guard<std::mutex> lock(s->collisionMutex);
        if(!s->complete)return false;
        s->complete=false;window=s->wanted;count=s->count;
        faces.swap(s->faces);
    }
    receive(target,window,faces.data(),count);return true;
}
bool image(Session* s,unsigned* dimensions,unsigned char* pixels,unsigned capacity,GammaPlay::Camera* cam,unsigned char* z) noexcept{
    if(!s||!s->waiting)return false;
    std::lock_guard<std::mutex> guard(s->screenMutex);
    dimensions[0]=s->width;dimensions[1]=s->height;dimensions[2]=s->depth.empty()?0u:1u;
    if(cam)*cam=s->camera;
    if(pixels){
        if(capacity<s->rgba.size())return false;
        if(z&&!s->depth.empty())memcpy(z,s->depth.data(),s->depth.size()*sizeof(unsigned short));
        memcpy(pixels,s->rgba.data(),s->rgba.size());
        s->waiting=false;
    }
    return true;
}
}
