#include "../engine/GammaBatch.h"
#include "check-budget.h"
#include "check-census.h"
#include "check-history.h"
#include <cassert>
#include <cstdio>

using GammaTasks::Batch;
using Stop=const std::atomic<bool>&;
static void count(void* data,Stop){++*static_cast<std::atomic<unsigned>*>(data);}
struct Item {unsigned input=0,output=0;};
static void fill(void* data,Stop){
    auto& item=*static_cast<Item*>(data);
    if(item.input%2)std::this_thread::yield();
    item.output=item.input+1;
}
static void combine(void* data,Stop){
    auto* items=static_cast<Item*>(data);
    for(unsigned i=0;i<31;++i)items[31].output+=items[i].output;
}

int main(){
    CheckBudget::check();
    checkCensus();
    checkHistory();
    GammaTasks::Pool pool;
    assert(!pool.open(Batch::limit+1));
    for(unsigned workers:{0u,1u,2u,4u,8u}){
        assert(pool.open(workers)&&pool.size()==workers&&!pool.open(workers));
        for(unsigned round=0;round<30;++round){
            Batch b;
            Item items[32]{};
            Batch::Mask deps=0;
            assert(!b.add(fill,items,1)); // no cycles or forward references
            for(unsigned i=0;i<31;++i){
                items[i].input=(i+round)%31;
                deps|=b.add(fill,&items[i]);
            }
            assert(b.add(combine,items,deps,10)==(Batch::Mask(1)<<31));
            assert(!b.add(combine,items));
            assert(pool.run(b)&&items[31].output==496);
            assert(!pool.run(b)&&!b.add(fill,items));
        }
        pool.close();
        assert(!pool.size());
    }
    Batch ordered;
    unsigned order=0;
    assert(ordered.add([](void* n,Stop){assert(++*static_cast<unsigned*>(n)==2);},&order));
    assert(ordered.add([](void* n,Stop){assert(++*static_cast<unsigned*>(n)==1);},&order,0,3));
    assert(pool.open(0)&&pool.run(ordered)&&order==2);
    pool.close();

    std::atomic<unsigned> calls{0};
    Batch stopped;
    assert(stopped.add(count,&calls));
    stopped.cancel();
    assert(pool.open(4)&&!pool.run(stopped)&&calls==0);

    Batch interrupted;
    auto token=interrupted.add([](void* seen,Stop stop){
        ++*static_cast<std::atomic<unsigned>*>(seen);
        while(!stop.load())std::this_thread::yield();
    },&calls);
    assert(interrupted.add(count,&calls,token));
    std::thread closer([&]{
        while(!calls.load())std::this_thread::yield();
        interrupted.cancel();
    });
    assert(!pool.run(interrupted));
    closer.join();
    assert(calls==1);

    Batch failed;
    auto error=failed.add([](void*,Stop){throw 42;},nullptr);
    assert(failed.add(count,&calls,error));
    assert(!pool.run(failed)&&calls==1);
    pool.close();

    for(unsigned i=0;i<30;++i){
        Batch work,another;
        std::atomic<unsigned> marker{0};
        const auto started=work.add([](void* state,Stop stop){
            auto& flag=*static_cast<std::atomic<unsigned>*>(state);
            flag.store(1);
            while(!stop.load())std::this_thread::yield();
            flag.store(2);
        },&marker);
        assert(work.add(count,&marker,started));
        assert(pool.open(1+i%8)&&pool.submit(work)&&!pool.submit(another));
        while(!marker.load())std::this_thread::yield();
        pool.close();
        assert(marker==2&&!pool.size()&&!pool.wait()&&!pool.submit(another));
        pool.close();
    }
    std::puts("150 batches, 30 interrupted worlds, dependency order, capacity, cancellation and worker failures passed");
}
