#pragma once
#include <cstdint>
#include <mutex>
#include <new>
#include <limits>
#include <cassert>
#include <cstddef>
#include <exception>

namespace GammaMemory {
using Bytes=std::uint64_t;
struct Amount {
    Bytes ram=0,video=0;
    bool contains(Amount x)const{return ram>=x.ram&&video>=x.video;}
    void add(Amount x){ram+=x.ram;video+=x.video;}
    void subtract(Amount x){ram-=x.ram;video-=x.video;}
};
struct Usage {
    Amount live{},held{},peak{};
    Bytes allocations=0,frees=0;
    bool empty()const{return !live.ram&&!live.video&&!held.ram&&!held.video;}
};
struct Stats {
    Usage total{};
    Amount limit{};
    Bytes denied=0;
};

// One ledger per world generation. Reservations for CPU and GPU succeed or
// fail together. An owner must outlive all its allocations and readers.
class Ledger {
    friend class Owner;
    mutable std::mutex guard;
    Stats stats;
public:
    explicit Ledger(Amount limit){stats.limit=limit;}
    Stats snapshot()const{
        std::lock_guard<std::mutex> lock(guard);
        return stats;
    }
    void resize(Amount value){
        std::lock_guard<std::mutex> lock(guard);
        stats.limit=value;
    }
};
class Owner {
    Ledger& ledger;
    Usage usage{};
    static bool fits(Bytes limit,Bytes used,Bytes held,Bytes extra){
        return !extra||(used<=limit&&held<=limit-used&&extra<=limit-used-held);
    }
    static void allocated(Usage& u,Amount value){
        u.held.subtract(value);
        u.live.add(value);
        if(u.live.ram>u.peak.ram)u.peak.ram=u.live.ram;
        if(u.live.video>u.peak.video)u.peak.video=u.live.video;
        ++u.allocations;
    }
    static void freed(Usage& u,Amount value){
        u.live.subtract(value);
        ++u.frees;
    }
public:
    const unsigned id;
    Owner(Ledger& account,unsigned key):ledger(account),id(key){}
    Owner(const Owner&)=delete;
    Owner& operator=(const Owner&)=delete;
    ~Owner(){cancel();assert(usage.empty());}
    Usage snapshot()const{
        std::lock_guard<std::mutex> lock(ledger.guard);
        return usage;
    }
    // A single producer owns the outstanding reservation. Different owners
    // compete for the same ledger, including current and replacement data.
    bool ensure(Amount value){
        std::lock_guard<std::mutex> lock(ledger.guard);
        auto& s=ledger.stats;
        const Amount extra{value.ram>usage.held.ram?value.ram-usage.held.ram:0,
                           value.video>usage.held.video?value.video-usage.held.video:0};
        if(!fits(s.limit.ram,s.total.live.ram,s.total.held.ram,extra.ram)||
           !fits(s.limit.video,s.total.live.video,s.total.held.video,extra.video)){
            ++s.denied;
            return false;
        }
        s.total.held.add(extra);
        usage.held.add(extra);
        return true;
    }
    void cancel(){
        std::lock_guard<std::mutex> lock(ledger.guard);
        ledger.stats.total.held.subtract(usage.held);
        usage.held={};
    }
    bool commit(Amount value){
        std::lock_guard<std::mutex> lock(ledger.guard);
        if(!(value.ram||value.video)||!usage.held.contains(value))return false;
        allocated(usage,value);
        allocated(ledger.stats.total,value);
        return true;
    }
    bool release(Amount value){
        std::lock_guard<std::mutex> lock(ledger.guard);
        if(!(value.ram||value.video)||!usage.live.contains(value))return false;
        freed(usage,value);
        freed(ledger.stats.total,value);
        return true;
    }
};

// Vector growth charges both the old and the new storage until the old
// allocation is actually freed. Heap implements get(bytes) and drop(ptr).
template<class T,class Heap> struct Allocator {
    using value_type=T;
    Owner* owner;
    explicit Allocator(Owner& source):owner(&source){}
    template<class U> Allocator(const Allocator<U,Heap>& x):owner(x.owner){}
    template<class U> bool operator==(const Allocator<U,Heap>& x)const{return owner==x.owner;}
    template<class U> bool operator!=(const Allocator<U,Heap>& x)const{return owner!=x.owner;}
    T* allocate(std::size_t n){
        static_assert(alignof(T)<=alignof(std::max_align_t),"overaligned storage");
        if(!n)return nullptr;
        if(n>(std::numeric_limits<std::size_t>::max)()/sizeof(T))throw std::bad_alloc();
        const Amount size{n*sizeof(T),0};
        if(!owner->ensure(size))throw std::bad_alloc();
        auto* data=static_cast<T*>(Heap::get(size.ram));
        if(!data){owner->cancel();throw std::bad_alloc();}
        if(!owner->commit(size)){Heap::drop(data);throw std::bad_alloc();}
        return data;
    }
    void deallocate(T* ptr,std::size_t n)noexcept{
        if(!ptr)return;
        Heap::drop(ptr);
        if(!owner->release({n*sizeof(T),0}))std::terminate();
    }
};
}
