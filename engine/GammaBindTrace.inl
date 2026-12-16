#include "GammaBindTrace.h"
#include <memory>
namespace GammaBindTrace {
thread_local State* active=nullptr;
bool beginBatch(unsigned tick){
    static const bool enabled=strstr(Core.Params,"-gamma_bind_calls")&&
        strstr(Core.Params,"-gamma_threads")&&strstr(Core.Params,"-gamma_smoke");
    if(!enabled||tick<300||active)return false;
    // Keep the large table out of the default TLS image of each worker.
    static thread_local auto state=std::make_unique<State>();
    active=state.get();
    active->tick=tick;
    return true;
}
void enterBinder(){
    if(!active)return;
    if(!active->depth++)++active->binders;
}
void leaveBinder(){
    if(!active)return;
    if(!--active->depth&&active->inside){
        ++active->lost;
        active->inside=false;
    }
}
void endBatch(){
    State& state=*active;
    active=nullptr;
    if(!state.binders)return;
    const bool report=state.binders>=4;
    LARGE_INTEGER hz;
    QueryPerformanceFrequency(&hz);
    auto us=[&](long long value){return value*1000000/hz.QuadPart;};
    if(report)Msg("* Gamma binder batch: frame %u entries %u calls %u lost %u",
        state.tick,state.binders,state.calls,state.lost+state.depth);
    for(auto& c:state.table){
        if(!c.key)continue;
        if(report)Msg("* Gamma binder call: frame %u calls %u total %lld select %lld peak %lld %s",
            state.tick,c.calls,us(c.total),us(c.selection),us(c.peak),c.name);
        c={};
    }
    state.binders=state.calls=state.lost=state.depth=0;
    state.inside=false;
}
}
