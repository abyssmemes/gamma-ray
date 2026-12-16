#include "../engine/GammaBatch.h"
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
    for(unsigned workers:{0u,1u,2u,4u,8u}){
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
            assert(b.run(workers)&&items[31].output==496);
            assert(!b.run(workers)&&!b.add(fill,items));
        }
    }
    Batch ordered;
    unsigned order=0;
    assert(ordered.add([](void* n,Stop){assert(++*static_cast<unsigned*>(n)==2);},&order));
    assert(ordered.add([](void* n,Stop){assert(++*static_cast<unsigned*>(n)==1);},&order,0,3));
    assert(ordered.run(0)&&order==2);

    std::atomic<unsigned> calls{0};
    Batch stopped;
    assert(stopped.add(count,&calls));
    stopped.cancel();
    assert(!stopped.run(4)&&calls==0);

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
    assert(!interrupted.run(4));
    closer.join();
    assert(calls==1);

    Batch failed;
    auto error=failed.add([](void*,Stop){throw 42;},nullptr);
    assert(failed.add(count,&calls,error));
    assert(!failed.run(2)&&calls==1);
    std::puts("150 batches, dependency order, capacity, cancellation and worker failures passed");
}
