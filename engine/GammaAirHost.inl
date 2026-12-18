// Owned by xrEngine. xrGame sends contacts and save chunks. R4 only takes a copy.
#include "GammaAirRuntime.h"
#include "../xrCDB/GammaSpatial.h"
#include "GameMtlLib.h"
#include "Environment.h"
#include <mutex>
#include "GammaLightsR4.inl"
namespace GammaAirApi {
using namespace GammaAirHost;
static std::mutex guard;
static Runtime world;
static LocalAir::Snapshot pending;
static bool active=false;
static std::string customLayout,customLevel,currentLevel;
static std::atomic<bool> playerTorch{false};
void torch(bool enabled){playerTorch.store(enabled,std::memory_order_relaxed);}
bool hasTorch(){return playerTorch.load(std::memory_order_relaxed);}
static int gust=-1;
static Vec point(const Fvector& p){return {p.x,p.y,p.z};}
static const char* material(unsigned id){
    return id<GMLib.CountMaterial()?*GMLib.GetMaterialByIdx(u16(id))->m_Name:nullptr;
}
static void reset(){
    std::lock_guard<std::mutex> lock(guard);
    torch(false);
    GammaLightsR4::clear();
    world=Runtime{};active=false;gust=-1;
    customLayout.clear();customLevel.clear();currentLevel.clear();
}
void loading(const void* data,unsigned bytes){
    std::lock_guard<std::mutex> lock(guard);
    pending.clear();active=false;gust=-1;
    if(data&&bytes<=maxWords*4&&bytes%4==0){
        pending.resize(bytes/4);memcpy(pending.data(),data,bytes);
    }
}
unsigned snapshot(unsigned* dst){
    std::lock_guard<std::mutex> lock(guard);
    auto state=active?world.air.save(world.revision):pending;
    if(!state.empty())memcpy(dst,state.data(),state.size()*4);
    return unsigned(state.size());
}
void frameV2(Frame& out){
    std::lock_guard<std::mutex> lock(guard);
    if(active)world.frame(out);else out={};
}
bool emitAt(unsigned kind,const Fvector& position,float strength){
    std::lock_guard<std::mutex> lock(guard);
    if(!active||kind>3||!std::isfinite(strength)||strength<=0||strength>(kind==3?12.f:1.f))return false;
    const Vec p=point(position);
    if(!world.nearby(p))return false;
    const auto cause=kind==3?LocalAir::Cause::Pressure:LocalAir::Cause::Emission;
    return world.air.emit({cause,p,kind==3?LocalAir::Dust:LocalAir::Kind(kind),strength},world.wet,world.rain);
}
bool changeDoor(unsigned index,float openness,float speed){
    std::lock_guard<std::mutex> lock(guard);
    if(!active||index>=world.air.doorCount||!(openness>=0&&openness<=1)||!(std::abs(speed)<=20))return false;
    auto& door=world.air.doors[index];
    door.open=openness;
    door.speed=speed;
    return true;
}
bool layout(const char* bytes,unsigned size){
    std::lock_guard<std::mutex> lock(guard);
    if(!active||!bytes||size>65536)return false;
    const std::string data(bytes,size);
    if(customLevel==currentLevel&&customLayout==data)return true;
    Runtime next;
    if(!next.configure(currentLevel,data))return false;
    next.eye=world.eye;next.wind=world.wind;next.wet=world.wet;next.rain=world.rain;
    world=std::move(next);
    customLevel=currentLevel;customLayout=data;gust=-1;
    return true;
}
void contact(const Fvector& p,unsigned id,float strength){
    std::lock_guard<std::mutex> lock(guard);
    if(active)world.contact(point(p),material(id),strength);
}
void fire(const Fvector& p,const Fvector& direction){
    std::lock_guard<std::mutex> lock(guard);
    if(active)world.fire(point(p),point(direction));
}
static void tick(IGame_Level& level){
    if(!strstr(Core.Params,"-gamma_scatter")||!g_pGamePersistent||Device.Paused())return;
    std::lock_guard<std::mutex> lock(guard);
    if(!active){
        const auto name=level.name();
        if(!name.size())return;
        std::string profile;
        currentLevel=*name;
        if(customLevel==currentLevel)profile=customLayout;
        else if(auto* file=FS.r_open("$level$","gamma.air")){
            if(file->length()<=65536)profile.assign((const char*)file->pointer(),file->length());
            else Msg("! Gamma: gamma.air too large");
            FS.r_close(file);
        }
        if(!world.configure(*name,profile)){
            Msg("! Gamma: invalid gamma.air, using default air materials");
            if(!world.configure(*name,""))return;
        }
        if(!pending.empty()&&!world.air.restore(pending,world.revision,0))
            Msg("! Gamma: ignored incompatible air state");
        pending.clear();active=true;
        if(strstr(Core.Params,"-gamma_gre"))Msg("* GRE R4 scatter active: %u volumes, %u portals",world.air.count,world.air.doorCount);
        GammaLightsR4::open(level);
    }
    GammaLightsR4::update(Device.vCameraPosition);
    auto& env=g_pGamePersistent->Environment();
    auto& weather=*env.CurrentEnv;
    Fvector wind;wind.setHP(-weather.wind_direction,0).mul(weather.wind_velocity);
    const auto* zones=GammaAtlas::current(level.ObjectSpace.GetStaticModel());
    if(zones&&zones->region(Device.vCameraPosition)>=GammaAtlas::Underpass){
        world.update(point(Device.vCameraPosition),Vec{},0,0,Device.fTimeDelta);
        return;
    }
    world.update(point(Device.vCameraPosition),point(wind),weather.rain_density,env.wetness_accum,Device.fTimeDelta);
    // One static ray at most every 200 ms. Read the surface through the
    // level's streamed triangle resolver. The reference is non-owning.
    int sample=int(world.clock*5);
    if(sample==gust||weather.wind_velocity<5||world.rain>=.5f||world.wet>=.59f)return;
    gust=sample;
    Fvector p=Device.vCameraPosition;
    p.x+=6*std::sin(sample*1.97f);p.z+=6*std::cos(sample*1.31f);p.y+=2;
    collide::rq_result hit{};
    if(level.ObjectSpace.RayPick(p,Fvector{0,-1,0},10,collide::rqtStatic,hit,nullptr)){
        auto ref=GammaSpatial::resolve(level.ObjectSpace.GetStaticModel(),hit.element);
        if(ref.model){
            const auto* t=ref.triangle();
            p.y-=hit.range;
            world.contact(point(p),material(t->material),std::min(.08f,.008f*(weather.wind_velocity-5)),true);
        }
    }
}
}
