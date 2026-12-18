#pragma once
// C ABI. Callbacks execute on the X-Ray thread. No Godot object, xrCore
// allocation or pointer to frame data may escape its owning thread.
namespace GammaPlay {
constexpr unsigned version=4, limit=4096;
struct Object { unsigned id; float x,y,z; char section[64]; };
struct Camera { float x,y,z,dx,dy,dz,ux,uy,uz,lens; unsigned rgba16f; };
struct Input { unsigned char keys[256]; unsigned buttons; int dx,dy,wheel; };
struct Command { unsigned token; int lookup; char code[8192]; };
struct Reply {
    unsigned token;
    int status;
    char text[2048];
    unsigned id,parent,graph,node,online;
    float x,y,z;
};
struct State {
    unsigned frame,online,population,count;
    int luaHour;
    float hour,sun[3],fog[3],density;
    Object objects[limit];
};
struct Host {
    unsigned abi;
    void* self;
    bool (*stopping)(void*);
    bool (*wantsFrame)(void*);
    void (*frame)(void*,const void*,unsigned,unsigned,unsigned,bool,const Camera*,const void*,unsigned);
    bool (*needsDepth)(void*);
    bool (*profile)(void*,int*,unsigned);
    void (*publish)(void*,const State*);
    void (*lighting)(void*,float*,float*,float*,float*);
    void (*input)(void*,Input*);
    bool (*next)(void*,Command*);
    void (*reply)(void*,const Reply*);
};
}
#ifdef ENGINE_API
extern ENGINE_API GammaPlay::Host* GammaPlayActive;
#endif
