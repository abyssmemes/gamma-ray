#include "../xrEngine/GammaAccess.h"
namespace GammaRegistry {
static int routeInfo(lua_State* L){
    GammaAccess::Status s;
    if(!GammaAccess::query(s)){lua_pushnil(L);return 1;}
    lua_createtable(L,0,9);
    lua_pushboolean(L,!(s.closed&1));lua_setfield(L,-2,"north_open");
    lua_pushboolean(L,!(s.closed&2));lua_setfield(L,-2,"south_open");
    lua_pushboolean(L,s.delivered);lua_setfield(L,-2,"delivered");
    lua_pushboolean(L,s.nearby);lua_setfield(L,-2,"nearby");
    lua_pushnumber(L,s.changes);lua_setfield(L,-2,"changes");
    lua_pushnumber(L,s.waited);lua_setfield(L,-2,"waited");
    lua_pushnumber(L,s.tick);lua_setfield(L,-2,"tick");
    lua_pushnumber(L,s.travelMm);lua_setfield(L,-2,"travel_mm");
    if(s.waiting){
        lua_pushstring(L,s.waiting==1?"north":"south");lua_setfield(L,-2,"waiting");
    }
    return 1;
}
static int setLink(lua_State* L){
    unsigned link=0;
    if(lua_type(L,1)==LUA_TSTRING&&lua_isboolean(L,2)){
        size_t n=0;
        const char* name=lua_tolstring(L,1,&n);
        if(n==5){
            if(!memcmp(name,"north",5))link=1;
            if(!memcmp(name,"south",5))link=2;
        }
    }
    lua_pushboolean(L,link&&GammaAccess::setOpen(link,lua_toboolean(L,2)!=0));
    return 1;
}
// In the two hidden gate checks Lua drives the same commands available to
// the mod. All progress and crossing evidence comes from the actual controller.
void gateScript(){
    GammaAccess::Status s;
    if(!GammaAccess::query(s))return;
    static unsigned changes=~0u,initial=0;
    if(changes!=s.changes){changes=s.changes;initial=s.waited;}
    if(s.changes&&(!s.waiting||s.waited-initial<20)&&!(s.changes==5&&s.delivered))return;
    if(strstr(Core.Params,"-gamma_gate_save")&&s.changes)return;
    if(s.changes>=8)return;
    auto* L=ai().script_engine().lua();
    const int top=lua_gettop(L);
    const char* test=R"LUA(
        local s,change=level.gamma_route(),level.gamma_set_link
        assert(s and not change('other',false) and not change('north',1))
        if s.changes==0 then
            assert(s.north_open and s.south_open and change('north',false))
            assert(not change('north',false) and change('south',false))
        elseif s.changes==2 then
            assert(not s.north_open and not s.south_open and s.waiting=='north' and s.nearby)
            assert(change('north',true))
        elseif s.changes==3 then
            assert(s.waiting=='south' and not s.delivered and not s.nearby)
            assert(change('south',true) and change('north',false))
        elseif s.changes==5 then
            assert(s.delivered and change('south',false))
        elseif s.changes==6 then
            assert(s.waiting=='south' and s.delivered and change('south',true))
        elseif s.changes==7 then
            assert(s.waiting=='north' and s.delivered and s.nearby and change('north',true))
        else error('invalid link sequence') end
    )LUA";
    if(luaL_loadstring(L,test)||lua_pcall(L,0,0,0)){
        Msg("! Gamma access: script failed %s",lua_tostring(L,-1));
    }
    lua_settop(L,top);
}
}
