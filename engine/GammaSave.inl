// The native actor position, inventory and A-Life objects stay in their
// standard chunks. The route cannot be validated until level.ai is available.
namespace GammaSave {
constexpr u32 chunk=0x47525731; // GRW1
static bool fromSave=false;
static std::string pending;
bool loading(){return fromSave;}
void newGame(){
    fromSave=false;
    pending.clear();
    ++serial;
}
void read(IReader& stream){
    newGame();
    fromSave=true;
    u32 bytes=stream.find_chunk(chunk);
    if(!bytes||bytes>256||stream.tell()>stream.length()||bytes>stream.length()-stream.tell()){
        Msg("! Gamma save: missing or invalid world chunk");
        return;
    }
    pending.assign(reinterpret_cast<const char*>(stream.pointer()),bytes);
    Msg("* Gamma save: read %u bytes",bytes);
}
static bool restore(const GammaNavigation::Route& route,GammaJourney::State& state){
    std::istringstream input(pending);
    auto expected=GammaJourney::revision(route);
    if(strstr(Core.Params,"-gamma_smoke")&&strstr(Core.Params,"-gamma_stale_save"))expected^=1u;
    if(!GammaJourney::decode(input,expected,GammaJourney::length(route),state)){
        Msg("! Gamma save: invalid state or route revision");
        return false;
    }
    pending.clear();
    Msg("* Gamma save: restored id %u tick %u completed %u",state.id,state.tick,state.task.completedAt);
    return true;
}
bool write(IWriter& stream){
    auto& w=GammaPassWalk::walk();
    if(!w.sessionReady||w.session!=serial||!w.actor||w.level!=g_pGameLevel){
        Msg("! Gamma save: no validated world, save skipped");
        return false;
    }
    std::ostringstream output;
    GammaJourney::encode(output,w.navigation,w.courier);
    const auto data=output.str();
    stream.open_chunk(chunk);
    stream.w(data.data(),u32(data.size()));
    stream.close_chunk();
    auto p=w.actor->Position();
    Msg("* Gamma save: wrote id %u tick %u completed %u actor %.3f %.3f %.3f",
        w.courier.id,w.courier.tick,w.courier.task.completedAt,p.x,p.y,p.z);
    ++w.writes;
    return true;
}
}
