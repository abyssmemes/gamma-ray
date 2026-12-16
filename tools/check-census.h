#pragma once
#include "../engine/GammaCensus.h"
#include <cassert>
#include <cstdio>
#include <random>

static void checkCensus(){
    GammaHeap::Entry rows[64]{};
    GammaHeap::Census<64> table{rows};
    unsigned char values[256]{};
    unsigned expected[256]{};
    std::mt19937 rng(123);
    for(unsigned n=1;n<=20000;++n){
        unsigned index=rng()%256;
        auto* ptr=values+index;
        if(expected[index]){
            auto old=table.remove(ptr);
            assert(old.ptr==ptr&&old.world==expected[index]);
            expected[index]=0;
        }else if(table.count<47){
            table.insert({ptr,values,n,n});
            expected[index]=n;
        }else assert(!table.remove(ptr).ptr);
    }
    for(unsigned i=0;i<256;++i)assert(table.remove(values+i).world==expected[i]);
    assert(!table.count&&!table.lost);
    for(unsigned i=0;i<49;++i)table.insert({values+i,values,4,1});
    assert(table.count==48&&table.lost==1);
    std::puts("20,000 address reuse and collision checks passed");
}
