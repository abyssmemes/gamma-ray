#pragma once
namespace GammaReplayClock {
// Only the dedicated checkpoint replay can change engine timing. In particular
// a normal load, the profiling walk and interactive play use AXR timing.
inline bool active(){
    static const bool enabled=strstr(Core.Params,"-gamma_smoke")&&strstr(Core.Params,"-gamma_replay_world")&&
        strstr(Core.Params,"-gamma_gate_resume")&&strstr(Core.Params,"-gamma_stable_timing");
    return enabled;
}
// Derive a separate sequence for each legacy phase. The worker barrier
// guarantees that no phase reseeds while the previous one is still running.
inline unsigned mix(unsigned h){
    h=(h^(h>>16))*0x7feb352du;
    h=(h^(h>>15))*0x846ca68bu;
    return h^(h>>16);
}
inline void phase(unsigned frame,unsigned stream){
    ::Random.seed(static_cast<s32>(mix(45401u^(frame*0x9e3779b9u)^stream)));
}
class Scope {
    CRandom saved;
    bool enabled=false;
public:
    Scope(unsigned frame,unsigned stream,u64 key){
        if(!active()||!key)return;
        saved=::Random;
        enabled=true;
        phase(frame,stream^mix(u32(key))^mix(u32(key>>32)));
    }
    Scope(const Scope&)=delete;
    Scope& operator=(const Scope&)=delete;
    ~Scope(){if(enabled)::Random=saved;}
};
}
