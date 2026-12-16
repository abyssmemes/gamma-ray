#include "GammaHeap.h"
#include <atomic>
#include <malloc.h>
#include "GammaCensus.inl"

namespace GammaHeap {
static std::atomic<bool> active{false};
static SRWLOCK guard=SRWLOCK_INIT;
static GammaHeapTotals stats;
static std::atomic<bool> tracing{false};

// Unwind outside the allocator lock. Do not resolve symbols on the game
// thread. Keep the allocation site as frame zero even with inlining.
static Path capture(void* site){
    Path path{{site}};
    if(!tracing.load(std::memory_order_relaxed))return path;
    void* frames[18];
    const unsigned n=CaptureStackBackTrace(0,18,frames,nullptr);
    unsigned i=0;
    while(i<n&&frames[i]!=site)++i;
    for(unsigned j=1;j<Path::depth&&++i<n;++j)path.frames[j]=frames[i];
    return path;
}
static void track(void* ptr,void* site,size_t n,const Path& path){
    if(!census.slots)return;
    unsigned id=0;
    if(captureSize(n)){
        id=paths.intern(path);
        if(!id)++census.lost;
    }
    census.insert({ptr,site,n,census.world,id});
}

static unsigned group(size_t bytes){
    return bytes<4096?0:bytes<1048576?1:2;
}
static void* allocate(size_t bytes,void* site){
    void* p=malloc(bytes);
    if(!active.load(std::memory_order_relaxed))return p;
    const size_t n=p?_msize(p):0;
    const auto path=captureSize(n)?capture(site):Path{};
    AcquireSRWLockExclusive(&guard);
    if(p){
        stats.bytes[group(n)]+=static_cast<long long>(n);
        ++stats.blocks;
        ++stats.allocated;
        track(p,site,n,path);
    }else if(bytes)++stats.failed;
    ReleaseSRWLockExclusive(&guard);
    return p;
}
static void drop(void* p){
    if(!p||!active.load(std::memory_order_relaxed)){free(p);return;}
    const auto n=_msize(p);
    AcquireSRWLockExclusive(&guard);
    census.remove(p);
    stats.bytes[group(n)]-=static_cast<long long>(n);
    --stats.blocks;
    ++stats.freed;
    ReleaseSRWLockExclusive(&guard);
    free(p);
}
static void* resize(void* p,size_t bytes,void* site){
    if(!active.load(std::memory_order_relaxed))return realloc(p,bytes);
    if(!p)return allocate(bytes,site);
    if(!bytes){drop(p);return nullptr;}
    const auto old=_msize(p);
    AcquireSRWLockExclusive(&guard);
    const auto saved=census.remove(p);
    ReleaseSRWLockExclusive(&guard);
    void* result=realloc(p,bytes);
    const auto n=result?_msize(result):0;
    const auto path=captureSize(n)?capture(site):Path{};
    AcquireSRWLockExclusive(&guard);
    if(result){
        stats.bytes[group(old)]-=static_cast<long long>(old);
        stats.bytes[group(n)]+=static_cast<long long>(n);
        ++stats.resized;
        track(result,site,n,path);
    }else{
        ++stats.failed;
        census.insert(saved);
    }
    ReleaseSRWLockExclusive(&guard);
    return result;
}
}
void GammaEnableHeap(){
    const char* key="-gamma_trace_bytes ";
    if(const char* arg=strstr(Core.Params,key)){
        const auto size=strtoul(arg+strlen(key),nullptr,10);
        if(size&&size<GammaHeap::pathThreshold&&strstr(Core.Params,"-gamma_owners"))
            GammaHeap::extraSize.store(unsigned(size),std::memory_order_relaxed);
    }
    GammaHeap::active.store(true,std::memory_order_relaxed);
}
bool GammaHeapBoundary(unsigned closed,unsigned total){
    using namespace GammaHeap;
    if(!active.load()||closed>total||total<2||!closed)return false;
    Entry* storage=nullptr;
    Path* traces=nullptr;
    if(closed==1){
        Msg("* Gamma allocation filter: bytes %u",extraSize.load(std::memory_order_relaxed));
        storage=static_cast<Entry*>(calloc(capacity,sizeof(Entry)));
        if(!storage)return false;
        traces=static_cast<Path*>(calloc(pathCapacity,sizeof(Path)));
        if(!traces){free(storage);return false;}
    }
    AcquireSRWLockExclusive(&guard);
    if(closed==1){
        census.slots=storage;
        paths.slots=traces;
        tracing.store(true,std::memory_order_relaxed);
    }
    const bool valid=census.slots&&census.lost==0;
    const size_t count=census.count;
    if(closed==total){
        storage=census.slots;
        traces=paths.slots;
        tracing.store(false,std::memory_order_relaxed);
        paths.slots=nullptr;
        census.slots=nullptr;
    }else census.world=closed+1;
    ReleaseSRWLockExclusive(&guard);
    if(closed!=total)return valid;
    const bool ok=valid&&report(storage,count,traces);
    free(traces);
    free(storage);
    return ok;
}
GammaHeapTotals GammaReadHeap(){
    AcquireSRWLockShared(&GammaHeap::guard);
    const auto stats=GammaHeap::stats;
    ReleaseSRWLockShared(&GammaHeap::guard);
    return stats;
}
