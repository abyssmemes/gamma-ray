#pragma once
#include <algorithm>
#include <cstdint>

// Device-independent policy. A zero budget means that the driver did not
// report a limit. Change one tier per sample on recovery to avoid thrashing.
struct GammaHeadroom {
    static constexpr unsigned MiB=1u<<20;
    unsigned level=0,recovered=0;
    void sample(uint64_t local,uint64_t used,uint64_t physicalFree,uint64_t commitFree){
        uint64_t spare=local?local-std::min(used,local):UINT64_MAX;
        uint64_t host=std::min(physicalFree,commitFree);
        unsigned pressure=spare<128ull*MiB||host<512ull*MiB?2:
                          spare<384ull*MiB||host<1024ull*MiB?1:0;
        if(pressure>=level){level=pressure;recovered=0;return;}
        if(spare<(level==2?224ull:512ull)*MiB||host<(level==2?768ull:1536ull)*MiB)recovered=0;
        else if(++recovered>=4){--level;recovered=0;}
    }
    unsigned textureBytes(bool cold=false)const{
        return (cold?8u:level==2?32u:level==1?64u:96u)*MiB;
    }
    unsigned uploadBytes()const{return (2*MiB)>>level;}
    unsigned terrainCount()const{return 8u>>level;}
};

// A read or cancelled upload cannot change the previous frame's silhouette.
// Mirrors depend on the complete material, shadow maps only on alpha cutouts.
struct GammaMaterialRevision {
    uint64_t appearance=0;
    uint32_t silhouette=0;
    void changed(uint32_t flags){
        ++appearance;
        if(flags&64u)++silhouette;
    }
};
