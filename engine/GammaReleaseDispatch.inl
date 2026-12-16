// Only the original object_binder.net_Relcase default is eligible for a
// direct C++ call. Keep the closure in the VM that registered it, so a
// restart, an override or an assignment at runtime cannot reuse a stale hit.
namespace GammaReleaseDispatch {
static char registryKey;
struct Audit {
    unsigned direct=0,forwarded=0;
    bool tried=false,passed=false;
};
static Audit audit;

static bool enabled(){
    static const bool active=strstr(Core.Params,"-gamma_yanov")&&!strstr(Core.Params,"-gamma_legacy_release");
    return active;
}
static bool profiling(){
    static const bool active=strstr(Core.Params,"-gamma_threads")&&strstr(Core.Params,"-gamma_smoke");
    return active;
}

static bool original(lua_State* L){
    if(!lua_iscfunction(L,-1))return false;
    lua_pushlightuserdata(L,&registryKey);
    lua_rawget(L,LUA_REGISTRYINDEX);
    const bool same=lua_rawequal(L,-1,-2)!=0;
    lua_pop(L,1);
    return same;
}

// The function was selected by luabind and is already on the stack. Use
// its normal argument conversion, pcall and error propagation for overrides.
static void forward(lua_State* L,const luabind::wrapped_self_t& self,CScriptGameObject* object){
    self.get(L);
    using Call=luabind::detail::proxy_member_void_caller<CScriptGameObject* const*>;
    Call invoke(L,std::make_tuple(&object));
}

static bool testOverride(lua_State* L,const luabind::wrapped_self_t& self,CScriptGameObject* object){
    const int top=lua_gettop(L);
    // Private table and function only. No game classes or globals are edited.
    static const char probe[]=
        "local seen=...; return function(s,o) if s~=nil and o~=nil then seen[1]=seen[1]+1 end end";
    bool ok=false;
    lua_newtable(L);
    lua_pushinteger(L,0);
    lua_rawseti(L,-2,1);
    if(luaL_loadbuffer(L,probe,sizeof(probe)-1,"gamma_release_test")==0){
        lua_pushvalue(L,-2);
        if(lua_pcall(L,1,1,0)==0&&!original(L)){
            forward(L,self,object);
            if(lua_gettop(L)==top+1){
                lua_rawgeti(L,-1,1);
                ok=lua_tointeger(L,-1)==1;
            }
        }
    }
    lua_settop(L,top);
    return ok;
}
}

void GammaRememberRelease(lua_State* L){
    using namespace GammaReleaseDispatch;
    if(!enabled())return;
    lua_getglobal(L,"object_binder");
    if(lua_isuserdata(L,-1)){
        lua_getfield(L,-1,"net_Relcase");
        if(lua_iscfunction(L,-1)){
            lua_pushlightuserdata(L,&registryKey);
            lua_pushvalue(L,-2);
            lua_rawset(L,LUA_REGISTRYINDEX);
        }
        lua_pop(L,1);
    }
    lua_pop(L,1);
}

void GammaReportRelease(){
    using namespace GammaReleaseDispatch;
    if(!profiling()||!enabled())return;
    Msg("* Gamma release: direct %u forwarded %u override %u",audit.direct,audit.forwarded,unsigned(audit.passed));
    audit=Audit{};
}

void CScriptBinderObjectWrapper::net_Relcase(CScriptGameObject* object){
    using namespace GammaReleaseDispatch;
    if(!enabled()){
        luabind::call_member<void>(this,"net_Relcase",object);
        return;
    }
    const auto& self=luabind::detail::wrap_access::ref(*this);
    lua_State* L=self.state();
    if(profiling()&&!audit.tried&&object){
        audit.tried=true;
        audit.passed=testOverride(L,self,object);
    }
    self.get(L);
    luabind::detail::do_call_member_selection(L,"net_Relcase");
    if(original(L)){
        lua_pop(L,1);
        if(profiling())++audit.direct;
        CScriptBinderObject::net_Relcase(object);
        return;
    }
    if(profiling())++audit.forwarded;
    GammaReleaseDispatch::forward(L,self,object);
}
