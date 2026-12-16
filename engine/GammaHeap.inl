#include "GammaHeap.h"
#include <atomic>
#include <malloc.h>

namespace GammaHeap {
static std::atomic<bool> active{false};
static SRWLOCK guard=SRWLOCK_INIT;
static GammaHeapTotals stats;

static unsigned group(size_t bytes){
    return bytes<4096?0:bytes<1048576?1:2;
}
static void* allocate(size_t bytes){
    void* p=malloc(bytes);
    if(!active.load(std::memory_order_relaxed))return p;
    const size_t n=p?_msize(p):0;
    AcquireSRWLockExclusive(&guard);
    if(p){
        stats.bytes[group(n)]+=static_cast<long long>(n);
        ++stats.blocks;
        ++stats.allocated;
    }else if(bytes)++stats.failed;
    ReleaseSRWLockExclusive(&guard);
    return p;
}
static void drop(void* p){
    if(!p||!active.load(std::memory_order_relaxed)){free(p);return;}
    const auto n=_msize(p);
    free(p);
    AcquireSRWLockExclusive(&guard);
    stats.bytes[group(n)]-=static_cast<long long>(n);
    --stats.blocks;
    ++stats.freed;
    ReleaseSRWLockExclusive(&guard);
}
static void* resize(void* p,size_t bytes){
    if(!active.load(std::memory_order_relaxed))return realloc(p,bytes);
    if(!p)return allocate(bytes);
    if(!bytes){drop(p);return nullptr;}
    const auto old=_msize(p);
    void* result=realloc(p,bytes);
    const auto n=result?_msize(result):0;
    AcquireSRWLockExclusive(&guard);
    if(result){
        stats.bytes[group(old)]-=static_cast<long long>(old);
        stats.bytes[group(n)]+=static_cast<long long>(n);
        ++stats.resized;
    }else ++stats.failed; // Non-zero failure leaves the original allocation intact.
    ReleaseSRWLockExclusive(&guard);
    return result;
}
}
void GammaEnableHeap(){
    GammaHeap::active.store(true,std::memory_order_relaxed);
}
GammaHeapTotals GammaReadHeap(){
    AcquireSRWLockShared(&GammaHeap::guard);
    const auto stats=GammaHeap::stats;
    ReleaseSRWLockShared(&GammaHeap::guard);
    return stats;
}
