#include "GammaAccess.h"
namespace GammaAccess {
static bool ready(const GammaPassWalk::Walk& w){
    return w.sessionReady&&w.session==GammaSave::serial&&!w.done&&!w.rejected&&w.level==g_pGameLevel;
}
bool query(Status& result){
    auto& w=GammaPassWalk::walk();
    if(!ready(w))return false;
    const auto& s=w.courier;
    result=Status{s.closed,s.changes,s.waited,GammaJourney::waiting(w.navigation,s),s.tick,s.travelMm,
        s.delivered(),s.nearby!=0};
    return true;
}
bool setOpen(unsigned link,bool open){
    auto& w=GammaPassWalk::walk();
    if(!ready(w)||(link!=1&&link!=2))return false;
    auto& s=w.courier;
    const unsigned mask=open?(s.closed&~link):(s.closed|link);
    if(s.closed==mask||s.changes==~0u)return false;
    s.closed=mask;
    ++s.changes;
    if(w.patrols)w.population.change(link==1?0:1);
    Msg("* Gamma access: change %u link %u open %d mask %u tick %u waited %u",
        s.changes,link,int(open),s.closed,s.tick,s.waited);
    return true;
}
}
