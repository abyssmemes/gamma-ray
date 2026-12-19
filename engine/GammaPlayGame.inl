#include "../xrEngine/GammaPlay.h"
#include "alife_object_registry.h"
#include "../xrScripts/luajit/lauxlib.h"
#include "GammaPlayLights.inl"
#include "../xrEngine/GammaAirApi.h"

// Versioned copy-only boundary. No renderer resources cross into the Lua VM.
static int GammaPlayHorizon(lua_State* vm){
    using Exchange=int (__cdecl *)(const int*,unsigned,char*,unsigned);
    const HMODULE module=GetModuleHandleW(L"xrRender_R4.dll");
    const auto exchange=module?reinterpret_cast<Exchange>(GetProcAddress(module,"GammaHorizonOptionsV1")):nullptr;
    if(!exchange)return luaL_error(vm,"R4 Horizon renderer unavailable");
    const int count=lua_gettop(vm);
    if(count!=0&&count!=4)return luaL_error(vm,"Expected mode mask, quality, focus cm and radius");
    int opts[4]={};
    for(int i=0;i<count;i++)opts[i]=luaL_checkint(vm,i+1);
    char answer[256]={};
    if(!exchange(opts,unsigned(count),answer,sizeof(answer)))return luaL_error(vm,"Invalid Horizon options");
    lua_pushstring(vm,answer);
    return 1;
}

static int GammaPlayAir(lua_State* vm){
    const int kind=luaL_checkint(vm,1);
    bool ok=false;
    if(kind>=0&&kind<=3){
        Fvector p;
        p.set(float(luaL_checknumber(vm,2)),float(luaL_checknumber(vm,3)),float(luaL_checknumber(vm,4)));
        ok=_valid(p)&&GammaAirApi::emitAt(unsigned(kind),p,float(luaL_checknumber(vm,5)));
    }else if(kind==4){
        ok=GammaAirApi::changeDoor(unsigned(luaL_checkint(vm,2)),float(luaL_checknumber(vm,3)),float(luaL_checknumber(vm,4)));
    }else if(kind==5){
        size_t size=0;
        const char* bytes=luaL_checklstring(vm,2,&size);
        ok=size<=65536&&GammaAirApi::layout(bytes,unsigned(size));
    }else if(kind==6)ok=true;
    if(!ok)return luaL_error(vm,"Invalid or unavailable air effect");
    GammaAirApi::Frame frame{};
    GammaAirApi::frameV2(frame);
    unsigned counts[3]={},mask=0;
    for(unsigned i=0;i<frame.count;i++){
        const auto medium=unsigned(frame.media[i].y);
        if(medium<3)++counts[medium];
        if(frame.media[i].w>=0&&frame.media[i].w<9)mask|=1u<<unsigned(frame.media[i].w);
    }
    char result[96];
    sprintf_s(result,"%u|%u|%u|%u|%u|%u",counts[0],counts[1],counts[2],frame.rooms,unsigned(frame.walls.y),mask);
    lua_pushstring(vm,result);
    return 1;
}
#include "Actor.h"
#include "xr_level_controller.h"

#include "inventory.h"
#include "Weapon.h"

// Fire is consumed asynchronously by CWeaponMagazined. Release on the first
// expenditure, weapon switch or timeout even when the graph has been removed.
static struct GammaPlayTrigger {
    bool pressed=false;
    int rounds=0;
    u32 tick=0;
    u16 weapon=0;
    void update(){
        if(!pressed)return;
        auto* actor=smart_cast<CActor*>(Level().CurrentControlEntity());
        if(!actor){pressed=false;return;}
        auto* item=smart_cast<CWeapon*>(actor->inventory().ActiveItem());
        if(item&&item->ID()==weapon&&item->GetAmmoElapsed()>=rounds&&Device.dwTimeGlobal-tick<220u)return;
        actor->IR_OnKeyboardRelease(kWPN_FIRE);
        pressed=false;
    }
} gammaTrigger;
void GammaPlayResetTrigger(){gammaTrigger.pressed=false;}

static int GammaPlayCapacity(lua_State* vm){
    const int id=luaL_checkint(vm,1);
    if(id<1||id>=65535)return luaL_error(vm,"Invalid weapon ID");
    auto* item=smart_cast<CWeapon*>(Level().Objects.net_Find(u16(id)));
    if(!item)return luaL_error(vm,"No weapon");
    lua_pushinteger(vm,item->GetAmmoMagSize());
    return 1;
}
static const char* GammaTrigger(int action){
    if(action<0||action>2)return "Invalid weapon action";
    CActor* actor=smart_cast<CActor*>(Level().CurrentControlEntity());
    if(!actor||!actor->g_Alive()||actor->IsTalking())return "No player control";
    const int commands[]={kWPN_FIRE,kWPN_RELOAD,kWPN_FIREMODE_NEXT};
    if(gammaTrigger.pressed)return "Fire in progress";
    if(action==0){
        auto* item=smart_cast<CWeapon*>(actor->inventory().ActiveItem());
        if(!item||item->GetAmmoElapsed()<=0)return "No loaded firearm";
        gammaTrigger.weapon=item->ID();
        gammaTrigger.rounds=item->GetAmmoElapsed();
        gammaTrigger.tick=Device.dwTimeGlobal;
        gammaTrigger.pressed=true;
    }
    actor->IR_OnKeyboardPress(commands[action]);
    if(action!=0)actor->IR_OnKeyboardRelease(commands[action]);
    return nullptr;
}
static int GammaPlayWeapon(lua_State* vm){
    if(const char* error=GammaTrigger(luaL_checkint(vm,1)))return luaL_error(vm,"%s",error);
    return 0;
}
// World-space ray segment in X-Ray metres, resolved by the actual game collision database.
static int GammaPlayTrace(lua_State* vm){
    Fvector origin,dir;
    origin.set(float(luaL_checknumber(vm,1)),float(luaL_checknumber(vm,2)),float(luaL_checknumber(vm,3)));
    dir.set(float(luaL_checknumber(vm,4)),float(luaL_checknumber(vm,5)),float(luaL_checknumber(vm,6)));
    if(!_valid(origin)||!_valid(dir))return luaL_error(vm,"Invalid ray");
    const float distance=dir.magnitude();
    if(!(distance>=.001f&&distance<=5000.f)||origin.square_magnitude()>1.e12f)return luaL_error(vm,"Invalid trace extent");
    dir.mul(1.f/distance);
    const bool staticOnly=lua_toboolean(vm,7)!=0;
    collide::rq_result hit;
    const bool found=Level().ObjectSpace.RayPick(origin,dir,distance,staticOnly?collide::rqtStatic:collide::rqtBoth,hit,
        lua_toboolean(vm,8)?Level().CurrentControlEntity():nullptr);
    lua_pushboolean(vm,found);
    lua_pushnumber(vm,found?hit.range:distance);
    lua_pushinteger(vm,found&&hit.O?int(hit.O->ID()):-1);
    lua_pushinteger(vm,found?int(hit.element):-1);
    return 4;
}

// Safe graph lookup for authored markers. level.vertex_id assumes an in-bounds
// position and can assert before Lua can handle a bad placement.
static int GammaPlayVertex(lua_State* vm){
    Fvector p;
    p.x=float(luaL_checknumber(vm,1));
    p.y=float(luaL_checknumber(vm,2));
    p.z=float(luaL_checknumber(vm,3));
    const auto& graph=ai().level_graph();
    if(!_valid(p)||!graph.valid_vertex_position(p))
        return luaL_error(vm,"Position outside the active level");
    const u32 node=graph.vertex_id(p);
    if(!graph.valid_vertex_id(node))
        return luaL_error(vm,"No navigation cell at this position");
    const float ground=graph.vertex_plane_y(node,p.x,p.z);
    if(p.y<ground-.35f || p.y>ground+3.f)
        return luaL_error(vm,"Position too far from walkable ground");
    lua_pushinteger(vm,node);
    lua_pushnumber(vm,ground);
    return 2;
}

#include "PhysicsShellHolder.h"
#include "../xrPhysics/PhysicsShell.h"
#include "GammaPlayDynamics.inl"
#include "GammaPlayEntity.inl"
#include "GammaPlayCharacter.inl"
#include "GammaPlayAction.inl"
static int GammaPlayEvent(lua_State* vm){
    size_t n=0,m=0;
    const char* name=luaL_checklstring(vm,1,&n);
    const char* value=luaL_optlstring(vm,2,"",&m);
    auto* h=GammaPlayActive;
    if(!h||!h->event||!n||n>=96||m>=1024||strlen(name)!=n||strlen(value)!=m)
        return luaL_error(vm,"Invalid GRE event");
    h->event(h->self,name,value);return 0;
}
static unsigned GammaPlayResidents(unsigned from,GammaPlay::Resident* rows,unsigned limit){
    auto* sim=ai().get_alife();
    if(!g_pGameLevel||!sim||!rows||from>=65535)return 0;
    const auto &all=sim->objects().objects();
    unsigned n=0;
    for(auto it=all.lower_bound(u16(from));it!=all.end()&&n<limit;++it){
        auto* o=it->second;
        if(!o)continue;
        auto &r=rows[n++];
        r.id=o->ID;r.parent=o->ID_Parent;r.graph=o->m_tGraphID;
        r.node=o->m_tNodeID;r.online=!!o->m_bOnline;
        auto* local=r.online?Level().Objects.net_Find(o->ID):nullptr;
        const auto& p=local?local->Position():o->o_Position;
        r.x=p.x;r.y=p.y;r.z=-p.z;
        strncpy_s(r.section,*o->s_name,_TRUNCATE);
    }
    return n;
}
static bool GammaPlayBody(unsigned id,GammaPlay::Body* out,float x,float y,float z){
    if(!g_pGameLevel||id>=65535||!out||GammaDynamics::contains(id))return false;
    auto *o=smart_cast<CPhysicsShellHolder*>(Level().Objects.net_Find(u16(id)));
    if(!o||o->getDestroy()||o->H_Parent())return false;
    auto* shell=o->PPhysicsShell();
    if(!shell||!shell->isActive())return false;
    Fvector velocity,impulse;
    impulse.set(x,y,-z);
    const float magnitude=impulse.magnitude();
    if(!_valid(impulse)||!(magnitude<=10000.f))return false;
    if(magnitude>EPS_S){
        impulse.mul(1.f/magnitude);
        shell->applyImpulse(impulse,magnitude);
    }
    o->PHGetLinearVell(velocity);
    out->mass=shell->getMass();
    out->vx=velocity.x;out->vy=velocity.y;out->vz=-velocity.z;
    return _valid(velocity);
}
static void GammaPlayCommand(const GammaPlay::Command& request,const CALifeSimulator* sim,lua_State* vm,GammaPlay::Reply* immediate=nullptr){
    GammaPlay::Reply out{};
    out.token=request.token;
    if(request.lookup==GammaPlay::nativeRequest){
        GammaPlay::Intent intent{};
        memcpy(&intent,request.code,sizeof(intent));
        if(const char* reason=GammaAction(intent,out)){out.status=-1;strcpy_s(out.text,reason);}
    }else if(request.lookup>=0){
        auto* o=sim?sim->objects().object((u16)request.lookup,true):nullptr;
        if(o){
            out.id=o->ID;out.parent=o->ID_Parent;out.graph=o->m_tGraphID;out.node=o->m_tNodeID;
            out.online=!!o->m_bOnline;
            out.x=o->o_Position.x;out.y=o->o_Position.y;out.z=-o->o_Position.z;
            strncpy_s(out.text,*o->s_name,_TRUNCATE);
        }else out.status=-1;
    }else if(vm){
        const int top=lua_gettop(vm);
        lua_register(vm,"gre_emit",GammaPlayEvent);
        lua_register(vm,"gre_level_vertex",GammaPlayVertex);
        lua_register(vm,"gre_character_impulse",GammaCharacterImpulse);
        lua_register(vm,"gre_character_state",GammaCharacterState);
        lua_register(vm,"gre_character_backend",GammaCharacterBackend);
        lua_register(vm,"gre_floor_material",GammaFloorMaterial);
        lua_register(vm,"gre_character_gravity",GammaCharacterGravity);
        lua_register(vm,"gre_r4_lights",GammaPlayLights::status);
        lua_register(vm,"gre_weapon_action",GammaPlayWeapon);
        lua_register(vm,"gre_trace",GammaPlayTrace);
        lua_register(vm,"gre_air",GammaPlayAir);
        lua_register(vm,"gre_horizon",GammaPlayHorizon);
        lua_register(vm,"gre_capacity",GammaPlayCapacity);
        int rc=luaL_loadbuffer(vm,request.code,strlen(request.code),"@GRE");
        if(!rc)rc=lua_pcall(vm,0,1,0);
        out.status=rc;
        const char* text=lua_tostring(vm,-1);
        if(!text&&lua_isboolean(vm,-1))text=lua_toboolean(vm,-1)?"true":"false";
        if(text)strncpy_s(out.text,text,_TRUNCATE);
        else if(!lua_isnil(vm,-1))out.status=-3;
        lua_settop(vm,top);
    }else out.status=-2;
    if(immediate)*immediate=out;
    else GammaPlayActive->reply(GammaPlayActive->self,&out);
}

// Only the X-Ray level update accesses the live CDB. GRE consumes the
// resulting bounded window on its own physics tick, in GRE coordinates.
static void GammaPlayCollision(CLevel& level){
    auto *host=GammaPlayActive;
    GammaPlay::Window w{};
    if(!host->requestWindow(host->self,&w))return;
    auto *model=level.ObjectSpace.GetStaticModel();
    if(!model){host->publishWindow(host->self,w,nullptr,GammaPlay::maxFaces+1);return;}
    Fvector centre,extent;
    centre.set(w.x*16.f+8,w.y*16.f+8,-w.z*16.f-8);
    extent.set(24,24,24);
    CDB::COLLIDER c;
    c.box_options(CDB::OPT_FULL_TEST);
    c.box_query(model,centre,extent);
    unsigned count=0;
    for(int i=0;i<c.r_count();++i){
        const auto id=unsigned(c.r_begin()[i].id);
        if(!host->firstAuthored || id<host->firstAuthored || id-host->firstAuthored>=host->authoredCount)++count;
    }
    if(count>GammaPlay::maxFaces){host->publishWindow(host->self,w,nullptr,count);return;}
    xr_vector<GammaPlay::CollisionFace> faces;
    faces.resize(count);
    unsigned written=0;
    for(int i=0;i<c.r_count();++i){
        const auto &triangle=c.r_begin()[i];
        const auto id=unsigned(triangle.id);
        if(host->firstAuthored && id>=host->firstAuthored && id-host->firstAuthored<host->authoredCount)continue;
        auto& dst=faces[written++];
        dst.flags=unsigned(triangle.dummy);
        for(unsigned j=0;j<3;++j){
            const auto &p=triangle.verts[j?3-j:0];
            dst.xyz[j*3]=p.x;dst.xyz[j*3+1]=p.y;dst.xyz[j*3+2]=-p.z;
        }
    }
    host->publishWindow(host->self,w,faces.data(),count);
}
static void GammaPlayPublish(CLevel& level){
    if(!GammaPlayActive || !level.bReady || !level.game || Device.dwPrecacheFrame)return;
    GammaPlayActive->residents=GammaPlayResidents;
    GammaPlayActive->body=GammaPlayBody;
    GammaPlayActive->dynamics=GammaDynamics::transfer;
    GammaPlayActive->entity=GammaPlayEntity;
    GammaPlayActive->rig=GammaDynamics::rig;
    GammaPlayActive->controller=GammaMotion::transfer;
    GammaPlayActive->script=[](const GammaPlay::Command* c,GammaPlay::Reply* r){
        if(!g_pGameLevel){r->status=-2;return;}
        GammaPlayCommand(*c,ai().get_alife(),ai().script_engine().lua(),r);
    };
    GammaPlayCollision(level);
    gammaTrigger.update();
    GammaPlayLights::tick();
    GammaPlay::Command command{};
    for(unsigned n=0;n<4&&GammaPlayActive->next(GammaPlayActive->self,&command);++n)
        GammaPlayCommand(command,ai().get_alife(),ai().script_engine().lua());
    static GammaPlay::State snapshot{};
    if(snapshot.frame && Device.dwFrame-snapshot.frame<4)return;
    snapshot.frame=Device.dwFrame;
    snapshot.online=level.Objects.o_count();
    auto* life=ai().get_alife();
    snapshot.population=life?unsigned(life->objects().objects().size()):0;
    snapshot.count=0;
    for(u32 i=0;i<snapshot.online&&snapshot.count<GammaPlay::limit;i++){
        auto* o=level.Objects.o_get_by_iterator(i);
        if(!o||o->getDestroy())continue;
        auto& dst=snapshot.objects[snapshot.count++];
        const auto& p=o->Position();
        dst.id=o->ID();dst.x=p.x;dst.y=p.y;dst.z=-p.z;
        const char* name=o->cNameSect().c_str();
        strncpy_s(dst.section,name?name:"",_TRUNCATE);
    }
    // Use the running level VM, including its real game bindings.
    lua_State* L=ai().script_engine().lua();
    snapshot.luaHour=-1;
    if(L){
        const int top=lua_gettop(L);
        lua_getglobal(L,"level");
        if(lua_istable(L,-1)){
            lua_getfield(L,-1,"get_time_hours");
            if(lua_isfunction(L,-1)&&lua_pcall(L,0,1,0)==0&&lua_isnumber(L,-1))
                snapshot.luaHour=lua_tointeger(L,-1);
        }
        lua_settop(L,top);
    }
    auto& weather=g_pGamePersistent->Environment();
    snapshot.hour=weather.GetGameTime()/3600.f;
    if(auto* e=weather.CurrentEnv){
        snapshot.density=e->fog_density;
        memcpy(snapshot.sun,&e->sun_color.x,12);
        memcpy(snapshot.fog,&e->fog_color.x,12);
    }
    GammaPlayActive->publish(GammaPlayActive->self,&snapshot);
}
