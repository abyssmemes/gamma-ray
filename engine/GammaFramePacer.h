#pragma once
// Shared interactive frame-start limit. Uses wall time even if the game is
// paused, and never repays a long frame by scheduling a burst of short ones.
#include <windows.h>
class GammaFramePacer {
    HANDLE timer=nullptr;
    LONGLONG frequency=0,previous=0;
    static LONGLONG counter(){
        LARGE_INTEGER t;
        QueryPerformanceCounter(&t);
        return t.QuadPart;
    }
public:
    static constexpr unsigned maximum=144;
    GammaFramePacer(){
        LARGE_INTEGER f;
        QueryPerformanceFrequency(&f);
        frequency=f.QuadPart;
        // CREATE_WAITABLE_TIMER_HIGH_RESOLUTION is missing in older SDKs.
        timer=CreateWaitableTimerExW(nullptr,nullptr,0x2,TIMER_MODIFY_STATE|SYNCHRONIZE);
        if(!timer)timer=CreateWaitableTimerW(nullptr,FALSE,nullptr);
    }
    GammaFramePacer(const GammaFramePacer&)=delete;
    GammaFramePacer& operator=(const GammaFramePacer&)=delete;
    ~GammaFramePacer(){if(timer)CloseHandle(timer);}
    LONGLONG wait(double requested=maximum){
        const double rate=requested>=10&&requested<=maximum?requested:maximum;
        const double ticks=double(frequency)/rate;
        const auto whole=static_cast<LONGLONG>(ticks);
        const auto deadline=previous+whole+(ticks>double(whole));
        auto now=counter();
        while(previous&&now<deadline){
            LARGE_INTEGER due;
            due.QuadPart=-((deadline-now)*10000000+frequency-1)/frequency;
            if(!timer||!SetWaitableTimer(timer,&due,0,nullptr,nullptr,FALSE)||
                WaitForSingleObject(timer,INFINITE)!=WAIT_OBJECT_0)Sleep(1);
            now=counter();
        }
        previous=now;
        return now;
    }
};
