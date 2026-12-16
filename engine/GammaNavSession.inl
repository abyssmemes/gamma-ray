#include <memory>
#include <chrono>
#include "XR_IOConsole.h"
#include "../xrCore/GammaHeap.h"
bool GammaVideoMemory(unsigned long long& used,unsigned long long& budget);

namespace GammaNavSession {
bool optimizeProcessHeap(DWORD& error);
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
        const auto heap=GammaReadHeap();
        HEAP_SUMMARY summary{};
        summary.cb=sizeof summary;
        const bool measured=!!HeapSummary(GetProcessHeap(),0,&summary);
        DWORD handles=0;
        GetProcessHandleCount(GetCurrentProcess(),&handles);
        MEMORY_BASIC_INFORMATION page{};
        size_t address=0;
        unsigned long long privatePages=0,mapped=0;
        while(VirtualQuery(reinterpret_cast<void*>(address),&page,sizeof page)){
            if(page.State==MEM_COMMIT){
                if(page.Type==MEM_PRIVATE)privatePages+=page.RegionSize;
                if(page.Type==MEM_MAPPED)mapped+=page.RegionSize;
            }
            auto next=reinterpret_cast<size_t>(page.BaseAddress)+page.RegionSize;
            if(next<=address)break;
            address=next;
        }
        PROCESS_MEMORY_COUNTERS_EX mem{};
        mem.cb=sizeof mem;
        GetProcessMemoryInfo(GetCurrentProcess(),reinterpret_cast<PROCESS_MEMORY_COUNTERS*>(&mem),sizeof mem);
        unsigned long long video=0,budget=0;
        const bool valid=GammaVideoMemory(video,budget);
        Msg("* Gamma heap: %s %u small %lld medium %lld large %lld blocks %lld alloc %llu free %llu resize %llu fail %llu",
            stage,index,heap.bytes[0],heap.bytes[1],heap.bytes[2],heap.blocks,heap.allocated,heap.freed,heap.resized,heap.failed);
        Msg("* Gamma pages: %s %u private %llu mapped %llu heap %u allocated %llu committed %llu handles %u",
            stage,index,privatePages,mapped,unsigned(measured),measured?summary.cbAllocated:0,measured?summary.cbCommitted:0,unsigned(handles));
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
        if(strstr(Core.Params,"-gamma_trim_heap")){
            sample("before",closed);
            LARGE_INTEGER begin,end,hz;
            QueryPerformanceFrequency(&hz);
            QueryPerformanceCounter(&begin);
            DWORD error=0;
            const bool ok=optimizeProcessHeap(error);
            QueryPerformanceCounter(&end);
            Msg("* Gamma pool: trim %u ok %u error %u us %lld",closed,unsigned(!!ok),unsigned(error),
                (end.QuadPart-begin.QuadPart)*1000000LL/hz.QuadPart);
        }
        sample("menu",closed);
        if(strstr(Core.Params,"-gamma_owners")&&!GammaHeapBoundary(closed,cycles()))
            Msg("! Gamma heap: incomplete owner table at world %u",closed);
        if(closed<cycles())Console->Execute("start server(all/single/alife/new) client(localhost)");
        else Engine.Event.Defer("KERNEL:quit");
    }
};
static World& world(){static World instance;return instance;}
}
