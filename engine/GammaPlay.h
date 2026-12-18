#pragma once
// The host and gameplay share a thread. Exchange values at the completed-frame
// boundary only. Neither side retains pointers into the other's object graph.
namespace GammaPlay {
constexpr unsigned version=7, limit=4096;
constexpr unsigned maxFaces=65536;
struct CollisionFace {float xyz[9];unsigned flags;};
struct Window {int x,y,z;unsigned epoch;};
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
struct Resident {unsigned id,parent,graph,node,online;float x,y,z;char section[64];};
struct Body {float mass,vx,vy,vz;};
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
    bool (*requestWindow)(void*,Window*);
    void (*publishWindow)(void*,Window,const CollisionFace*,unsigned);
    // Immutable GRE scene snapshot, owned by the session until the R4 thread exits.
    const CollisionFace* authored;
    unsigned authoredCount;
    char level[64];
    // X-Ray thread only. Never import a second copy into GRE physics.
    unsigned firstAuthored;
    void (*finishStep)(void*);
    double seconds;
    unsigned exiting, gameFrame, gameTime, owner;
    // Valid only between a completed level frame and the next step.
    unsigned (*residents)(unsigned,Resident*,unsigned);
    bool (*body)(unsigned,Body*,float,float,float);
    void (*script)(const Command*,Reply*);
    void (*event)(void*,const char*,const char*);
    bool (*surface)(void*,void*,void*,void*,unsigned long long,const Camera*);
};
}
#ifdef ENGINE_API
extern ENGINE_API GammaPlay::Host* GammaPlayActive;
#endif
