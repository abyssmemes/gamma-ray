#include <memory>
#include <chrono>
#include "XR_IOConsole.h"
bool GammaVideoMemory(unsigned long long& used,unsigned long long& budget);

namespace GammaNavSession {
// The diagnostic holds a worker at a cancellation point until the real level
// destructor runs. A dependent callback must never publish after shutdown.
struct Probe {
    GammaTasks::Batch batch;
    std::atomic<unsigned> entered{0},exited{0},published{0};
    static void hold(void* data,const std::atomic<bool>& stop){
        auto& p=*static_cast<Probe*>(data);
        ++p.entered;
        while(!stop.load())std::this_thread::sleep_for(std::chrono::milliseconds(1));
        ++p.exited;
    }
    static void publish(void* data,const std::atomic<bool>&){
        ++static_cast<Probe*>(data)->published;
    }
};
struct World {
    std::unique_ptr<Probe> probe;
    GammaTasks::Pool pool;
    unsigned closed=0,menu=0;
    bool restart=false;
    static unsigned cycles(){
        static const unsigned count=[](){
            const char* key="-gamma_cycles ";
            const auto* arg=strstr(Core.Params,key);
            if(!arg||!strstr(Core.Params,"-gamma_smoke")||!strstr(Core.Params,"-gamma_nav"))return 0u;
            const auto n=strtol(arg+strlen(key),nullptr,10);
            return n>=1&&n<=30?unsigned(n):0u;
        }();
        return count;
    }
    bool arm(){
        if(probe||!pool.size())return false;
        sample("loaded",closed+1);
        probe=std::make_unique<Probe>();
        auto& batch=probe->batch;
        auto first=batch.add(Probe::hold,probe.get());
        return first&&batch.add(Probe::publish,probe.get(),first)&&pool.submit(batch);
    }
    bool entered()const{return probe&&probe->entered.load()==1;}
    static void sample(const char* stage,unsigned index){
        PROCESS_MEMORY_COUNTERS_EX mem{};
        mem.cb=sizeof mem;
        GetProcessMemoryInfo(GetCurrentProcess(),reinterpret_cast<PROCESS_MEMORY_COUNTERS*>(&mem),sizeof mem);
        unsigned long long video=0,budget=0;
        const bool valid=GammaVideoMemory(video,budget);
        Msg("* Gamma pool: %s %u private %llu resident %llu dxgi %u local %llu budget %llu",
            stage,index,static_cast<unsigned long long>(mem.PrivateUsage),
            static_cast<unsigned long long>(mem.WorkingSetSize),unsigned(valid),video,budget);
    }
    void close(){
        pool.close();
        if(!probe)return;
        ++closed;
        Msg("* Gamma pool: closed %u entered %u exited %u published %u workers %u",
            closed,probe->entered.load(),probe->exited.load(),probe->published.load(),pool.size());
        probe.reset();
    }
    bool again(){
        restart=entered();
        menu=0;
        return restart;
    }
    void onMenu(){
        if(!restart||g_pGameLevel||++menu<5)return;
        restart=false;
        sample("menu",closed);
        if(closed<cycles())Console->Execute("start server(all/single/alife/new) client(localhost)");
        else Engine.Event.Defer("KERNEL:quit");
    }
};
static World& world(){static World instance;return instance;}
}
