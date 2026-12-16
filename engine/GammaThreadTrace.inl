#include <share.h>
#include "GammaWorkTag.h"
#include <psapi.h>
#pragma comment(lib,"psapi.lib")

// Exactly one outstanding frame. syncProcessFrame publishes the dispatch,
// syncFrameDone publishes the worker counters. Only the main thread writes CSV.
namespace GammaThreadTrace {
static thread_local const char* current=nullptr;
static thread_local bool measuring=false;
void mark(const char* name){
    if(measuring&&!current)current=name;
}
static bool enabled(){
    static const bool on=strstr(Core.Params,"-gamma_threads")!=nullptr;
    return on;
}
static long long stamp(){
    LARGE_INTEGER t;
    QueryPerformanceCounter(&t);
    return t.QuadPart;
}
struct Trace {
    long long frequency=0,worldStart=0,worldEnd=0,dispatch=0,start=0,parallelEnd=0,finish=0,wait=0;
    unsigned mainId=0,workerId=0,queued=0,executed=0,rows=0;
    unsigned longestSlot=0;
    long long longest=0;
    long long frameStart=0,moveStart=0,done=0;
    struct Call {const char* name;long long elapsed;};
    static constexpr unsigned capacity=512;
    Call calls[capacity]{};
    FILE* file=nullptr;
    FILE* jobs=nullptr;
    Trace(){
        LARGE_INTEGER hz;
        if(!QueryPerformanceFrequency(&hz))return;
        frequency=hz.QuadPart;
        file=_fsopen("gamma-threads.csv","wb",_SH_DENYWR);
        jobs=_fsopen("gamma-jobs.csv","wb",_SH_DENYWR);
        if(jobs)fputs("tick,slot,name,elapsed_us\n",jobs);
        if(file)fputs("tick,main,worker,queued,executed,world_us,wake_us,parallel_us,mt_us,main_us,wait_us,private_bytes,working_set,slow_slot,slow_us,setup_us,move_us,prepare_us\n",file);
    }
    ~Trace(){if(file)fclose(file);if(jobs)fclose(jobs);}
    long long us(long long delta)const{return delta*1000000LL/frequency;}
    void send(){
        mainId=GetCurrentThreadId();
        dispatch=stamp();
    }
    void receive(unsigned size){
        start=stamp();
        workerId=GetCurrentThreadId();
        queued=size;
        longestSlot=0;longest=0;
    }
    void job(unsigned index,long long elapsed){
        measuring=false;
        if(index<capacity)calls[index]={current?current:"other",elapsed};
        if(elapsed>longest){longest=elapsed;longestSlot=index+1;}
    }
    void end(unsigned tick){
        if(!file||!dispatch)return;
        PROCESS_MEMORY_COUNTERS_EX memory{};
        memory.cb=sizeof memory;
        if(rows%60==0)GetProcessMemoryInfo(GetCurrentProcess(),
            reinterpret_cast<PROCESS_MEMORY_COUNTERS*>(&memory),sizeof memory);
        fprintf(file,"%u,%u,%u,%u,%u,%lld,%lld,%lld,%lld,%lld,%lld,%llu,%llu,%u,%lld,%lld,%lld,%lld\n",
            tick,mainId,workerId,queued,executed,us(worldEnd-worldStart),us(start-dispatch),
            us(parallelEnd-start),us(finish-parallelEnd),us(wait-dispatch),us(done-wait),
            static_cast<u64>(memory.PrivateUsage),static_cast<u64>(memory.WorkingSetSize),longestSlot,us(longest),
            us(moveStart-frameStart),us(worldStart-moveStart),us(dispatch-worldEnd));
        if(jobs){
            for(unsigned i=0;i<executed&&i<capacity;++i)
                fprintf(jobs,"%u,%u,%s,%lld\n",tick,i+1,calls[i].name,us(calls[i].elapsed));
            if(executed>capacity)Msg("! Gamma trace: job capacity exceeded at %u",tick);
        }
        dispatch=0;
        if(++rows%240==0){fflush(file);if(jobs)fflush(jobs);}
    }
};
static Trace& trace(){static Trace instance;return instance;}
static long long beginCall(){
    if(!enabled())return 0;
    current=nullptr;measuring=true;
    return stamp();
}
}
