#pragma once
#include <cstddef>
#include <cstdint>

// Diagnostic table. Caller owns the lock and zeroed storage. No allocation
// during insert/remove, including a collision or a user allocator failure.
namespace GammaHeap {
constexpr std::size_t pathThreshold=65536;
struct Path {
    static constexpr unsigned depth=12;
    void* frames[depth];
};
// Index 0 means no stack. Keep the paths immutable for the duration of the
// census, including a temporarily removed record during realloc.
template<unsigned N> struct Paths {
    static_assert(N>=4&&!(N&(N-1)),"power of two capacity");
    Path* slots=nullptr;
    unsigned intern(const Path& p){
        if(!slots||!p.frames[0])return 0;
        std::uintptr_t hash=0;
        for(auto* frame:p.frames)hash=hash*16777619u^reinterpret_cast<std::uintptr_t>(frame);
        unsigned i=unsigned(hash^(hash>>16))&(N-1);
        for(unsigned probes=0;probes<N;++probes,i=(i+1)&(N-1)){
            auto& old=slots[i];
            if(!old.frames[0]){old=p;return i+1;}
            unsigned j=0;
            while(j<Path::depth&&old.frames[j]==p.frames[j])++j;
            if(j==Path::depth)return i+1;
        }
        return 0;
    }
};
struct Entry {
    void* ptr;
    void* site;
    std::size_t bytes;
    unsigned world;
    unsigned path;
};
template<std::size_t N> struct Census {
    static_assert(N>=4&&!(N&(N-1)),"power of two capacity");
    Entry* slots=nullptr;
    std::size_t count=0;
    unsigned world=0;
    unsigned lost=0;
    static constexpr auto mask=N-1;
    static std::size_t index(void* ptr){
        auto h=reinterpret_cast<std::uintptr_t>(ptr)>>3;
        h^=h>>16;
        h*=0x9e3779b97f4a7c15ULL;
        return (h^(h>>32))&mask;
    }
    void insert(Entry e){
        if(!slots||!e.ptr)return;
        if(count>=N*3/4){++lost;return;}
        auto i=index(e.ptr);
        while(slots[i].ptr){
            if(slots[i].ptr==e.ptr){++lost;return;}
            i=(i+1)&mask;
        }
        slots[i]=e;
        ++count;
    }
    Entry remove(void* ptr){
        if(!slots||!ptr)return {};
        auto hole=index(ptr);
        while(slots[hole].ptr!=ptr){
            if(!slots[hole].ptr)return {};
            hole=(hole+1)&mask;
        }
        auto old=slots[hole];
        --count;
        // Shift only keys whose probe path crosses the hole, even on wrap.
        for(auto i=(hole+1)&mask;slots[i].ptr;i=(i+1)&mask){
            const auto base=index(slots[i].ptr);
            if(((hole-base)&mask)<((i-base)&mask)){
                slots[hole]=slots[i];
                hole=i;
            }
        }
        slots[hole]={};
        return old;
    }
};
}
