#pragma once
#include "../engine/GammaBudget.h"
#include <cstdlib>
#include <vector>

namespace CheckBudget {
using namespace GammaMemory;
struct Heap {
    static void* get(std::size_t size){return std::malloc(size);}
    static void drop(void* ptr){std::free(ptr);}
};
struct Fail:Heap {static void* get(std::size_t){return nullptr;}};
static void check(){
    Ledger ledger({256,128});
    {
        Owner a(ledger,1),b(ledger,2);
        assert(a.ensure({256,64})&&!b.ensure({1,64}));
        assert(ledger.snapshot().total.held.video==64&&!b.commit({1,0}));
        assert(!a.ensure({(std::numeric_limits<Bytes>::max)(),129}));
        assert(a.commit({120,32}));
        a.cancel();
        assert(!a.release({121,0})&&!a.release({0,33}));
        ledger.resize({100,128});
        assert(!b.ensure({1,0})&&b.ensure({0,32}));
        assert(a.release({120,32})&&!a.release({120,32}));
    }
    assert(ledger.snapshot().total.empty());
    {
        Owner a(ledger,3);
        Allocator<int,Fail> fail(a);
        try{fail.allocate(2);assert(false);}catch(const std::bad_alloc&){}
        assert(ledger.snapshot().total.empty());
        std::vector<int,Allocator<int,Heap>> v{Allocator<int,Heap>(a)};
        v.reserve(8);
        v.push_back(7);
        v.reserve(16);
        assert(a.snapshot().peak.ram==96);
        try{v.reserve(32);assert(false);}catch(const std::bad_alloc&){}
        assert(v[0]==7&&a.snapshot().live.ram==64);
    }
    assert(ledger.snapshot().total.empty());

    // All contenders must hold their grants until every request is decided.
    ledger.resize({3*16,2*16});
    std::atomic<unsigned> ready{0},winners{0};
    std::thread threads[8];
    for(unsigned i=0;i<8;++i)threads[i]=std::thread([&,i]{
        Owner o(ledger,i);
        const bool granted=o.ensure({16,16});
        if(granted)++winners;
        ++ready;
        while(ready.load()<8)std::this_thread::yield();
        if(granted){
            assert(o.commit({16,16}));
            assert(o.release({16,16}));
        }
    });
    for(auto& t:threads)t.join();
    const auto result=ledger.snapshot();
    assert(winners==2&&result.total.empty()&&result.total.frees==result.total.allocations);
    std::puts("Atomic RAM/VRAM grants, allocation failure, vector growth and concurrent ownership passed");
}
}
