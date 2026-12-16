#include <share.h>
#include "GammaWorkTag.h"
#include "GammaFrameProfile.h"
#include <typeinfo>
#include <psapi.h>
#pragma comment(lib,"psapi.lib")

// Exactly one outstanding frame. syncProcessFrame publishes the dispatch,
// syncFrameDone publishes the worker counters. Only the main thread writes CSV.
namespace GammaThreadTrace {
static thread_local const char* current=nullptr;
static thread_local bool measuring=false;
static thread_local bool inHandler=false;
static thread_local Part currentPart=Part::Count;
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
    struct MainCall {char label[96];long long duration;bool inner;};
    MainCall mainCalls[capacity]{};
    unsigned mainCount=0;
    struct PartCost {long long elapsed,peak;unsigned calls;};
    PartCost parts[unsigned(Part::Count)]{};
    struct Lua {int before,after,step,cycle;long long duration;};
    Lua gc{};
    FILE* handlers=nullptr;
    FILE* heap=nullptr;
    FILE* file=nullptr;
    FILE* jobs=nullptr;
    Trace(){
        LARGE_INTEGER hz;
        if(!QueryPerformanceFrequency(&hz))return;
        frequency=hz.QuadPart;
        file=_fsopen("gamma-threads.csv","wb",_SH_DENYWR);
        jobs=_fsopen("gamma-jobs.csv","wb",_SH_DENYWR);
        handlers=_fsopen("gamma-main.csv","wb",_SH_DENYWR);
        heap=_fsopen("gamma-lua.csv","wb",_SH_DENYWR);
        if(handlers)fputs("tick,kind,name,elapsed_us,calls,peak_us\n",handlers);
        if(heap)fputs("tick,before_kib,after_kib,step,cycle,elapsed_us\n",heap);
        if(jobs)fputs("tick,slot,name,elapsed_us\n",jobs);
        if(file)fputs("tick,main,worker,queued,executed,world_us,wake_us,parallel_us,mt_us,main_us,wait_us,private_bytes,working_set,slow_slot,slow_us,setup_us,move_us,prepare_us\n",file);
    }
    ~Trace(){if(file)fclose(file);if(jobs)fclose(jobs);if(handlers)fclose(handlers);if(heap)fclose(heap);}
    void beginMove(){
        mainCount=0;
        for(auto& p:parts)p={};
        gc=Lua{};
        mainId=GetCurrentThreadId();
        moveStart=stamp();
    }
    void record(const char* label,long long elapsed,bool inner){
        if(mainCount>=capacity){++mainCount;return;}
        auto& call=mainCalls[mainCount++];
        call.duration=elapsed;
        call.inner=inner;
        if(!strncmp(label,"class ",6))label+=6;
        strncpy_s(call.label,label,_TRUNCATE);
        for(char* p=call.label;*p;++p)
            if(*p==','||*p=='"'||*p=='\r'||*p=='\n')*p='_';
    }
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
        if(handlers){
            for(unsigned i=0;i<mainCount&&i<capacity;++i){
                const auto& c=mainCalls[i];
                fprintf(handlers,"%u,%s,%s,%lld,1,%lld\n",tick,c.inner?"section":"frame",c.label,us(c.duration),us(c.duration));
            }
            if(mainCount>capacity)fprintf(handlers,"%u,overflow,missing,0,0,0\n",tick);
            const char* names[]={"spawn","event","update","release","dispose",
                "entity","decode","create","init","callback","ownership","load","reload","restore","binder",
                "collection","sound_params","sound_insert","community"};
            static_assert(_countof(names)==unsigned(Part::Count),"Missing part label");
            for(unsigned i=0;i<_countof(names);++i){
                const auto& p=parts[i];
                if(p.calls)fprintf(handlers,"%u,part,%s,%lld,%u,%lld\n",tick,names[i],us(p.elapsed),p.calls,us(p.peak));
            }
        }
        if(heap&&gc.step)
            fprintf(heap,"%u,%d,%d,%d,%d,%lld\n",tick,gc.before,gc.after,gc.step,gc.cycle,us(gc.duration));
        dispatch=0;
        if(++rows%240==0){fflush(file);if(jobs)fflush(jobs);}
    }
};
static Trace& trace(){static Trace instance;return instance;}
long long beginSection(){return enabled()?stamp():0;}
// Only enter a child of the currently measured operation. Reentrant calls
// outside this tree stay charged to the callback that invoked them.
static Part parentOf(Part which){
    switch(which){
    case Part::Entity: case Part::Decode: case Part::Create: case Part::Init:
    case Part::Callback: case Part::Ownership: return Part::Spawn;
    case Part::Load: return Part::Create;
    case Part::Reload: case Part::Restore: case Part::Binder: return Part::Init;
    case Part::Collection: case Part::SoundParams: case Part::SoundInsert:
    case Part::Community: return Part::Binder;
    default: return Part::Count;
    }
}
long long beginPart(Part which){
    if(!inHandler||currentPart!=parentOf(which))return 0;
    currentPart=which;
    return stamp();
}
void finishPart(Part which,long long start){
    const auto elapsed=stamp()-start;
    auto& p=trace().parts[unsigned(which)];
    p.elapsed+=elapsed;
    ++p.calls;
    if(elapsed>p.peak)p.peak=elapsed;
    currentPart=parentOf(which);
}
void section(const char* label,long long start){
    if(start&&GetCurrentThreadId()==trace().mainId)trace().record(label,stamp()-start,true);
}
void luaSample(int before,int after,int step,int cycle,long long start){
    if(start)trace().gc={before,after,step,cycle,stamp()-start};
}
static void __fastcall frame(void* object){
    // Capture the RTTI label before dispatch: a handler can unregister itself.
    const char* label=typeid(*static_cast<pureFrame*>(object)).name();
    const auto start=stamp();
    inHandler=true;
    rp_Frame(object);
    inHandler=false;
    trace().record(label,stamp()-start,false);
}
static long long beginCall(){
    if(!enabled())return 0;
    current=nullptr;measuring=true;
    return stamp();
}
}
