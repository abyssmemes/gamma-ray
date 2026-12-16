#include "GammaHeap.h"
#include <atomic>
#include <malloc.h>
#include "GammaCensus.inl"

namespace GammaHeap {
static std::atomic<bool> active{false};
static SRWLOCK guard=SRWLOCK_INIT;
static GammaHeapTotals stats;

static unsigned group(size_t bytes){
    return bytes<4096?0:bytes<1048576?1:2;
}
static void* allocate(size_t bytes,void* site){
    void* p=malloc(bytes);
    if(!active.load(std::memory_order_relaxed))return p;
    const size_t n=p?_msize(p):0;
    AcquireSRWLockExclusive(&guard);
    if(p){
        stats.bytes[group(n)]+=static_cast<long long>(n);
        ++stats.blocks;
        ++stats.allocated;
        census.insert({p,site,n,census.world});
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
    AcquireSRWLockExclusive(&guard);
    if(result){
        stats.bytes[group(old)]-=static_cast<long long>(old);
        stats.bytes[group(n)]+=static_cast<long long>(n);
        ++stats.resized;
        census.insert({result,site,n,census.world});
    }else{
        ++stats.failed;
        census.insert(saved);
    }
    ReleaseSRWLockExclusive(&guard);
    return result;
}
}
void GammaEnableHeap(){
    GammaHeap::active.store(true,std::memory_order_relaxed);
}
bool GammaHeapBoundary(unsigned closed,unsigned total){
    using namespace GammaHeap;
    if(!active.load()||closed>total||total<2||!closed)return false;
    Entry* storage=nullptr;
    if(closed==1){
        storage=static_cast<Entry*>(calloc(capacity,sizeof(Entry)));
        if(!storage)return false;
    }
    AcquireSRWLockExclusive(&guard);
    if(closed==1)census.slots=storage;
    const bool valid=census.slots&&census.lost==0;
    const size_t count=census.count;
    if(closed==total){
        storage=census.slots;
        census.slots=nullptr;
    }else census.world=closed+1;
    ReleaseSRWLockExclusive(&guard);
    if(closed!=total)return valid;
    const bool ok=valid&&report(storage,count);
    free(storage);
    return ok;
}
GammaHeapTotals GammaReadHeap(){
    AcquireSRWLockShared(&GammaHeap::guard);
    const auto stats=GammaHeap::stats;
    ReleaseSRWLockShared(&GammaHeap::guard);
    return stats;
}
