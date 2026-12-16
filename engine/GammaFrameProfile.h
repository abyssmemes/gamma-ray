#pragma once
namespace GammaThreadTrace {
ENGINE_API long long beginSection();
ENGINE_API void section(const char* label,long long start);
ENGINE_API void luaSample(int before,int after,int step,int cycle,long long start);
enum class Part { Spawn, Event, Update, Release, Dispose,
    Entity, Decode, Create, Init, Callback, Ownership, Load, Reload, Restore, Binder,
    Collection, SoundParams, SoundInsert, Community, Count };
ENGINE_API long long beginPart(Part which);
ENGINE_API void finishPart(Part which,long long start);
struct PartScope {
    Part which;
    long long start;
    explicit PartScope(Part id):which(id),start(beginPart(id)){}
    PartScope(const PartScope&)=delete;
    PartScope& operator=(const PartScope&)=delete;
    ~PartScope(){if(start)finishPart(which,start);}
};
}
