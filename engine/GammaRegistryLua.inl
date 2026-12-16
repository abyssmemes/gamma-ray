#include "GammaRegistry.h"
#include "GammaAccessLua.inl"
#include "../xrCDB/GammaContact.h"

// Stable IDs always cross the Lua boundary as 16 hex digits. Passing all 64
// bits through lua_Number would alias distinct IDs above the 53-bit limit.
namespace GammaRegistry {
static int pushIdentity(lua_State* L,u64 id){
    if(!id)lua_pushnil(L);
    else{
        char text[17];
        sprintf_s(text,"%016llx",id);
        lua_pushlstring(L,text,16);
    }
    return 1;
}
static u16 slotArgument(lua_State* L){
    if(lua_type(L,1)!=LUA_TSTRING)return 0xffff;
    size_t size=0;
    const char* text=lua_tolstring(L,1,&size);
    if(size!=16)return 0xffff;
    u64 value=0;
    for(size_t i=0;i<size;++i){
        const char c=text[i];
        if(c>='0'&&c<='9')value=(value<<4)+u64(c-'0');
        else if(c>='a'&&c<='f')value=(value<<4)+u64(c-'a'+10);
        else return 0xffff;
    }
    return resolve(value);
}
static CSE_ALifeDynamicObject* lookup(u16 slot){
    if(slot==0xffff||!ai().get_alife())return nullptr;
    return ai().alife().objects().object(slot,true);
}
static int scriptId(lua_State* L){
    if(lua_type(L,1)!=LUA_TNUMBER)return pushIdentity(L,0);
    const auto n=lua_tonumber(L,1);
    if(!(n>=0&&n<65535)||n!=u16(n)||!lookup(u16(n)))return pushIdentity(L,0);
    return pushIdentity(L,identity(u16(n)));
}
static int scriptSlot(lua_State* L){
    auto slot=slotArgument(L);
    if(!lookup(slot))lua_pushnil(L);
    else lua_pushinteger(L,slot);
    return 1;
}
static int scriptOwner(lua_State* L){
    auto* object=lookup(slotArgument(L));
    if(!object||!lookup(object->ID_Parent))return pushIdentity(L,0);
    return pushIdentity(L,identity(object->ID_Parent));
}
// Consult the last published pose. A stale slot or an online replacement
// must never receive an event addressed to its former offline occupant.
static bool validPerson(u64 id){
    const u16 slot=resolve(id);
    auto* object=lookup(slot);
    if(!object||object->m_bOnline||Level().Objects.net_Find(slot))return false;
    auto* human=smart_cast<CSE_ALifeHumanStalker*>(object);
    return human&&human->g_Alive()&&human->ID_Parent==u16(-1);
}
static bool people(GammaContact::Frame& frame){
    return g_pGameLevel&&g_pGameLevel->bReady&&g_pGameLevel->CurrentEntity()&&
        GammaContact::snapshot(g_pGameLevel->ObjectSpace.GetStaticModel(),frame);
}
static int scriptFeet(lua_State* L){
    GammaContact::Frame frame;
    const auto id=identity(slotArgument(L));
    if(id&&people(frame)&&validPerson(id)){
        for(unsigned i=0;i<frame.count;++i){
            const auto& person=frame.people[i];
            if(person.id!=id)continue;
            lua_pushnumber(L,person.feet.x);
            lua_pushnumber(L,person.feet.y);
            lua_pushnumber(L,person.feet.z);
            return 3;
        }
    }
    lua_pushnil(L);return 1;
}
static u64 focus(){
    GammaContact::Frame frame;
    if(!people(frame))return 0;
    const auto& eye=Device.vCameraPosition;
    const auto& dir=Device.vCameraDirection;
    const auto* actor=g_pGameLevel->CurrentEntity();
    float nearest=2.5f;
    u64 target=0;
    for(unsigned i=0;i<frame.count;++i){
        const auto& p=frame.people[i];
        if(actor->Position().distance_to_sqr(p.feet)>2.5f*2.5f||!validPerson(p.id))continue;
        // Intersect the view ray with the finite upright contact cylinder.
        const float x=eye.x-p.feet.x,z=eye.z-p.feet.z;
        const float a=dir.x*dir.x+dir.z*dir.z;
        if(a<.0001f)continue;
        const float b=x*dir.x+z*dir.z;
        const float c=x*x+z*z-GammaContact::radius*GammaContact::radius;
        const float disc=b*b-a*c;
        if(disc<0)continue;
        float start=std::max(0.f,(-b-_sqrt(disc))/a);
        float end=std::min(nearest,(-b+_sqrt(disc))/a);
        const float y=eye.y-p.feet.y;
        if(_abs(dir.y)<.0001f){
            if(y<0||y>GammaContact::height)continue;
        }else{
            float lo=-y/dir.y,hi=(GammaContact::height-y)/dir.y;
            if(lo>hi)std::swap(lo,hi);
            start=std::max(start,lo);end=std::min(end,hi);
        }
        if(start>end||start>=nearest)continue;
        target=p.id;nearest=start;
    }
    if(!target)return 0;
    collide::rq_result hit;
    if(nearest>EPS&&Level().ObjectSpace.RayPick(eye,dir,nearest,collide::rqtBoth,hit,Level().CurrentEntity()))return 0;
    return target;
}
static int scriptFocus(lua_State* L){return pushIdentity(L,focus());}
bool use(){
    if(!ai().get_alife())return false;
    lua_State* L=ai().script_engine().lua();
    const int top=lua_gettop(L);
    lua_getglobal(L,"level");
    if(!lua_istable(L,-1)){lua_settop(L,top);return false;}
    lua_pushliteral(L,"gamma_on_use");
    lua_rawget(L,-2);
    const u64 id=lua_isfunction(L,-1)?focus():0;
    if(!id){lua_settop(L,top);return false;}
    pushIdentity(L,id);
    const int result=lua_pcall(L,1,1,0);
    const bool consumed=!result&&lua_isboolean(L,-1)&&lua_toboolean(L,-1);
    if(result)Msg("! Gamma Lua: resident interaction failed");
    if(strstr(Core.Params,"-gamma_smoke"))Msg("* Gamma Lua: use %llu handled %d",id,int(consumed));
    lua_settop(L,top);
    return consumed;
}
static void exportScripts(lua_State* L){
    lua_getglobal(L,"level");
    lua_pushcfunction(L,scriptId);lua_setfield(L,-2,"gamma_id");
    lua_pushcfunction(L,routeInfo);lua_setfield(L,-2,"gamma_route");
    lua_pushcfunction(L,setLink);lua_setfield(L,-2,"gamma_set_link");
    lua_pushcfunction(L,scriptSlot);lua_setfield(L,-2,"gamma_slot");
    lua_pushcfunction(L,scriptOwner);lua_setfield(L,-2,"gamma_owner");
    lua_pushcfunction(L,scriptFeet);lua_setfield(L,-2,"gamma_near_position");
    lua_pushcfunction(L,scriptFocus);lua_setfield(L,-2,"gamma_focus");
    lua_pop(L,1);
}
void testScripts(u16 zaton,u16 jupiter,u16 child){
    lua_State* L=ai().script_engine().lua();
    const int top=lua_gettop(L);
    const char* test=R"LUA(
        local z,j,item,contact=...
        local id,slot,owner=level.gamma_id,level.gamma_slot,level.gamma_owner
        local actor=id(0)
        assert(type(actor)=="string" and #actor==16 and slot(actor)==0 and owner(actor)==nil)
        assert(id(z)~=id(j) and slot(id(z))==z and slot(id(j))==j)
        assert(slot(id(item))==item and owner(id(item))==actor)
        assert(id(-1)==nil and id(0.5)==nil and id(65535)==nil and id("0")==nil)
        assert(slot(0)==nil and slot("ffffffffffffffff")==nil and slot("bad")==nil)
        assert(owner("0000000000000000")==nil)
        if contact then
            assert(level.gamma_focus()==nil and level.gamma_near_position(actor)==nil)
            local used=false
            level.gamma_on_use=function(person)
                local x,y,z=level.gamma_near_position(person)
                assert(not used and level.gamma_focus()==person and id(slot(person))==person)
                assert(owner(person)==nil and x and y and z and z < -900)
                used=true
                return true
            end
        end
        return actor
    )LUA";
    int result=luaL_loadstring(L,test);
    if(!result){
        lua_pushinteger(L,zaton);lua_pushinteger(L,jupiter);lua_pushinteger(L,child);
        lua_pushboolean(L,strstr(Core.Params,"-gamma_world_contact")!=nullptr);
        result=lua_pcall(L,4,1,0);
    }
    if(result)Msg("! Gamma Lua: identity check failed %s",lua_tostring(L,-1));
    else Msg("* Gamma Lua: actor %s regions 2 owner 1",lua_tostring(L,-1));
    lua_settop(L,top);
}
}
