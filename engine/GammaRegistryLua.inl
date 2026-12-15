#include "GammaRegistry.h"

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
static void exportScripts(lua_State* L){
    lua_getglobal(L,"level");
    lua_pushcfunction(L,scriptId);lua_setfield(L,-2,"gamma_id");
    lua_pushcfunction(L,scriptSlot);lua_setfield(L,-2,"gamma_slot");
    lua_pushcfunction(L,scriptOwner);lua_setfield(L,-2,"gamma_owner");
    lua_pop(L,1);
}
void testScripts(u16 zaton,u16 jupiter,u16 child){
    lua_State* L=ai().script_engine().lua();
    const int top=lua_gettop(L);
    const char* test=R"LUA(
        local z,j,item=...
        local id,slot,owner=level.gamma_id,level.gamma_slot,level.gamma_owner
        local actor=id(0)
        assert(type(actor)=="string" and #actor==16 and slot(actor)==0 and owner(actor)==nil)
        assert(id(z)~=id(j) and slot(id(z))==z and slot(id(j))==j)
        assert(slot(id(item))==item and owner(id(item))==actor)
        assert(id(-1)==nil and id(0.5)==nil and id(65535)==nil and id("0")==nil)
        assert(slot(0)==nil and slot("ffffffffffffffff")==nil and slot("bad")==nil)
        assert(owner("0000000000000000")==nil)
        return actor
    )LUA";
    int result=luaL_loadstring(L,test);
    if(!result){
        lua_pushinteger(L,zaton);lua_pushinteger(L,jupiter);lua_pushinteger(L,child);
        result=lua_pcall(L,3,1,0);
    }
    if(result)Msg("! Gamma Lua: identity check failed %s",lua_tostring(L,-1));
    else Msg("* Gamma Lua: actor %s regions 2 owner 1",lua_tostring(L,-1));
    lua_settop(L,top);
}
}
