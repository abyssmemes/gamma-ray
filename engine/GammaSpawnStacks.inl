// Standalone diagnostic for the scripted walk. The LuaJIT timer owns this
// VM only for the remainder of a large ProcessGameEvents batch. This test
// must not be combined with a second LuaJIT profiler on the same VM.
extern "C" {
#include "../xrScripts/luajit/luajit.h"
}
namespace GammaSpawnStacks {
struct Sample {
    int weight;
    char state;
    char stack[512];
};
static Sample samples[256];
static bool busy=false;

class Batch {
    lua_State* vm=nullptr;
    unsigned packets=0,count=0,lost=0;
    static void capture(void* user,lua_State* L,int weight,int state){
        auto& batch=*static_cast<Batch*>(user);
        if(batch.count>=_countof(samples)){batch.lost+=weight;return;}
        size_t size=0;
        const char* data=luaJIT_profile_dumpstack(L,"F lZ|",6,&size);
        auto& row=samples[batch.count++];
        row.weight=weight;
        row.state=char(state);
        if(size>=sizeof(row.stack))size=sizeof(row.stack)-1;
        for(size_t i=0;i<size;++i)row.stack[i]=static_cast<unsigned char>(data[i])<' '?' ':data[i];
        row.stack[size]=0;
    }
public:
    void packet(){
        static const bool enabled=strstr(Core.Params,"-gamma_spawn_stacks")&&
            strstr(Core.Params,"-gamma_threads")&&strstr(Core.Params,"-gamma_smoke");
        if(!enabled||busy||Device.dwFrame<300||Device.dwPrecacheFrame||++packets!=4)return;
        auto* L=ai().script_engine().lua();
        if(!L||lua_gethook(L))return;
        busy=true;
        vm=L;
        luaJIT_profile_start(vm,"i1l",capture,this);
    }
    ~Batch(){
        if(!vm)return;
        luaJIT_profile_stop(vm);
        busy=false;
        Msg("* Gamma spawn stacks: frame %u rows %u dropped %u",Device.dwFrame,count,lost);
        for(unsigned i=0;i<count;++i){
            const auto& row=samples[i];
            Msg("* Gamma spawn sample: frame %u weight %d state %c %s",Device.dwFrame,row.weight,row.state,row.stack);
        }
    }
};
}
