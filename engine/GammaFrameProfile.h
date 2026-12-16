#pragma once
namespace GammaThreadTrace {
ENGINE_API long long beginSection();
ENGINE_API void section(const char* label,long long start);
ENGINE_API void luaSample(int before,int after,int step,int cycle,long long start);
enum class Part { Spawn, Event, Update, Release, Dispose, Count };
ENGINE_API long long beginPart();
ENGINE_API void finishPart(Part which,long long start);
struct PartScope {
    Part which;
    long long start;
    explicit PartScope(Part id):which(id),start(beginPart()){}
    ~PartScope(){if(start)finishPart(which,start);}
};
}
