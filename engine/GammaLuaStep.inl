// Included inside CLevel::script_gc. Preserve the live console setting for
// ordinary maps. Yanov uses the same policy with or without tracing.
{
    static const int yanovStep=[](){
        if(!strstr(Core.Params,"-gamma_yanov"))return 0;
        const char* key="-gamma_gcstep ";
        const char* arg=strstr(Core.Params,key);
        if(!arg)return 40;
        char* end=nullptr;
        const auto value=strtol(arg+strlen(key),&end,10);
        if((*end && *end!=' ' && *end!='\t')||value<1||value>1000)return 40;
        return int(value);
    }();
    const int step=yanovStep?yanovStep:psLUA_GCSTEP;
    auto* L=ai().script_engine().lua();
    if(const auto start=GammaThreadTrace::beginSection()){
        const int before=lua_gc(L,LUA_GCCOUNT,0);
        const int cycle=lua_gc(L,LUA_GCSTEP,step);
        GammaThreadTrace::luaSample(before,lua_gc(L,LUA_GCCOUNT,0),step,cycle,start);
    }else lua_gc(L,LUA_GCSTEP,step);
}
