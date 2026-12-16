// The renderer has a dedicated Lua VM which outlives all levels. Collect
// temporary compiler bindings only after the level has dropped its shaders.
void GammaCollectShaderTemps(){
    auto* resources=dxRenderDeviceRender::Instance().Resources;
    if(!resources||!resources->LSVM)return;
    lua_State* state=resources->LSVM;
    const bool probe=strstr(Core.Params,"-gamma_cycles ")&&strstr(Core.Params,"-gamma_smoke");
    LARGE_INTEGER hz{},start{},end{};
    const auto top=lua_gettop(state);
    const auto before=lua_gc(state,LUA_GCCOUNT,0);
    if(probe){QueryPerformanceFrequency(&hz);QueryPerformanceCounter(&start);}
    // Finalizable userdata can survive the pass that runs its finalizer.
    lua_gc(state,LUA_GCCOLLECT,0);
    const auto finalizers=lua_gc(state,LUA_GCCOUNT,0);
    lua_gc(state,LUA_GCCOLLECT,0);
    if(probe){
        QueryPerformanceCounter(&end);
        Msg("* Gamma R4: compiler before %d first %d after %d stack %d us %lld",
            before,finalizers,lua_gc(state,LUA_GCCOUNT,0),lua_gettop(state)-top,
            (end.QuadPart-start.QuadPart)*1000000LL/hz.QuadPart);
    }
}
