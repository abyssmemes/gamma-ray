#pragma once
#include <array>
#include <cstdint>
#include <algorithm>

// Authored field-test walkers. No server slots, render handles or level-local
// face IDs in the persistent state. Distances in mm, clock in integer ms.
namespace GammaDistrict {
struct Population {
    static constexpr unsigned lanes=3,people=24,first=0x47500000,version=1;
    struct Zone {uint32_t visits=0,changes=0;uint64_t lastEntry=0;};
    std::array<Zone,lanes> zones{};
    uint32_t revision=0,span=0,firstGate=0,lastGate=0,here=lanes;
    uint64_t elapsed=0;
    std::array<uint64_t,people> phase{}; // micrometres along the round trip
    bool begin(uint32_t rev,uint32_t length,uint32_t a,uint32_t b){
        if(!length||length>50000000||!a||a>=b||b>=length)return false;
        *this=Population{};revision=rev;span=length;firstGate=a;lastGate=b;
        for(unsigned i=0;i<people;++i)phase[i]=(2*i+1)*uint64_t(span)*1000/people;
        return true;
    }
    struct Position {uint32_t at,region;bool reverse;};
    Position position(unsigned id)const{
        const uint64_t cycle=uint64_t(span)*2;
        const uint64_t step=phase[id]/1000;
        const auto at=uint32_t(step>=span?cycle-step:step);
        return {at,at<firstGate?0u:at<lastGate?1u:2u,step>=span};
    }
    using Rates=std::array<unsigned,people>;
    void advance(unsigned ms,unsigned observer,unsigned closed=0,const Rates* rates=nullptr){
        // Limit by the first closed crossing in either direction, even
        // when a long absence spans several entire trips. Never replay ticks.
        const uint64_t cycle=uint64_t(span)*2000;
        for(unsigned id=0;id<people;++id){
            auto& at=phase[id];
            const unsigned normal=950+((id*137)%500);
            const unsigned speed=rates?(normal*(*rates)[id]+50)/100:normal;
            uint64_t step=uint64_t(ms)*speed;
            for(unsigned n=0;n<2;++n)if(closed&(1u<<n)){
                const uint64_t gate=uint64_t(n?lastGate:firstGate)*1000;
                for(auto stop:{gate,cycle-gate})
                    step=std::min(step,stop>=at?stop-at:cycle-at+stop);
            }
            at=(at+step)%cycle;
        }
        elapsed+=ms;
        if(observer>=lanes||observer==here)return;
        here=observer;
        auto& zone=zones[observer];
        ++zone.visits;zone.lastEntry=elapsed;
    }
    void change(unsigned region){if(region<lanes)++zones[region].changes;}
    // Commit to the destination only after all limits, identity and checksum
    // checks. The save revision includes gate locations and path topology.
    using Words=std::array<uint32_t,22+2*people>;
    static uint32_t checksum(const Words& data){
        uint32_t h=2166136261u;
        for(unsigned i=0;i<data.size()-1;++i)h=(h^data[i])*16777619u;
        return h;
    }
    Words encode()const{
        Words out{version,revision,span,firstGate,lastGate,here,uint32_t(elapsed),uint32_t(elapsed>>32),people};
        unsigned k=9;
        for(const auto& z:zones){
            out[k++]=z.visits;out[k++]=z.changes;
            out[k++]=uint32_t(z.lastEntry);out[k++]=uint32_t(z.lastEntry>>32);
        }
        for(auto p:phase){out[k++]=uint32_t(p);out[k++]=uint32_t(p>>32);}
        out.back()=checksum(out);return out;
    }
    bool restore(const Words& in){
        if(!span||in[0]!=version||in[1]!=revision||in[2]!=span||in[3]!=firstGate||
           in[4]!=lastGate||in[5]>lanes||in[8]!=people||in.back()!=checksum(in))return false;
        Population next=*this;
        next.here=in[5];next.elapsed=in[6]|(uint64_t(in[7])<<32);
        unsigned k=9;
        for(auto& z:next.zones){
            z.visits=in[k++];z.changes=in[k++];
            z.lastEntry=in[k]|(uint64_t(in[k+1])<<32);k+=2;
            if(z.lastEntry>next.elapsed||(!z.visits&&z.lastEntry))return false;
        }
        for(auto& p:next.phase){
            p=in[k]|(uint64_t(in[k+1])<<32);k+=2;
            if(p>=uint64_t(span)*2000)return false;
        }
        *this=next;return true;
    }
};
}
