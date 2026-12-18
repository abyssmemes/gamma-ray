#pragma once
#include <windows.h>
#include <string>
#include <cmath>

// One editor, one offscreen renderer. Never queue old poses or wait for the GPU
// from the editor. Both processes are x64; the mapping lives only for this session.
namespace GammaView {
constexpr unsigned width=1280,height=720,bytes=width*height*4;
struct Pose {
    float x,y,z,yaw,pitch,roll,lens;
    bool valid()const{
        return std::abs(x)<8190&&std::abs(z)<8190&&std::abs(y)<15000&&
            std::abs(yaw)<4&&std::abs(pitch)<1.58f&&std::abs(roll)<4&&lens>.001f&&lens<50;
    }
};
static_assert(sizeof(Pose)==28);
struct Shared {
    volatile LONG busy,ready,stop,heartbeat;
    Pose pose;
    DWORD pixels[width*height];
    bool lock(){return InterlockedCompareExchange(&busy,1,0)==0;}
    void unlock(){InterlockedExchange(&busy,0);}
    bool alive(){
        return !InterlockedCompareExchange(&stop,0,0)&&
            GetTickCount()-DWORD(InterlockedCompareExchange(&heartbeat,0,0))<15000;
    }
};
class Channel {
    HANDLE handle=nullptr;
public:
    Shared* data=nullptr;
    Channel()=default;
    Channel(const Channel&)=delete;
    Channel& operator=(const Channel&)=delete;
    ~Channel(){close();}
    void close(){
        if(data)UnmapViewOfFile(data);
        if(handle)CloseHandle(handle);
        handle=nullptr;data=nullptr;
    }
    bool open(DWORD host,DWORD id,bool editor){
        close();
        const auto name=L"Local\\GammaView2-"+std::to_wstring(host)+L"-"+std::to_wstring(id);
        if(editor){
            handle=CreateFileMappingW(INVALID_HANDLE_VALUE,nullptr,PAGE_READWRITE,0,sizeof(Shared),name.c_str());
            if(handle&&GetLastError()==ERROR_ALREADY_EXISTS){close();return false;}
        }else handle=OpenFileMappingW(FILE_MAP_WRITE,FALSE,name.c_str());
        if(handle)data=static_cast<Shared*>(MapViewOfFile(handle,FILE_MAP_WRITE,0,0,sizeof(Shared)));
        return data!=nullptr;
    }
};
}
