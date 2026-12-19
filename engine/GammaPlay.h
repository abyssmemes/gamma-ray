#pragma once
// The host and gameplay share a thread. Exchange values at the completed-frame
// boundary only. Neither side retains pointers into the other's object graph.
namespace GammaFrame12 { struct Scene; }
namespace GammaPlay {
constexpr unsigned version=24, limit=4096;
constexpr unsigned maxFaces=65536;
struct CollisionFace {float xyz[9];unsigned flags;};
struct Window {int x,y,z;unsigned epoch;};
struct Object { unsigned id; float x,y,z; char section[64]; };
struct Camera { float x,y,z,dx,dy,dz,ux,uy,uz,lens; unsigned rgba16f,sceneRevision; };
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
enum Feature : unsigned {
    Living=1,Actor=2,Stalker=4,Monster=8,Owner=16,Item=32,Weapon=64,
    Ammo=128,Outfit=256,Artifact=512,Container=1024,Physics=2048
};
struct Entity {
    unsigned id,features,parent,frame,alive,money,cost,quest;
    int active,team,loaded,capacity,ammoType;
    float x,y,z,health,weight,condition;
    char section[64];
    unsigned total,first,count,contents[64];
};
enum ShapeKind : unsigned { Cuboid=1, Ball=2, Cylinder=3 };
struct Primitive {
    unsigned kind;
    float axis[9],origin[3],size[3];
};
struct Dynamics {
    unsigned shapeCount;
    float massCenter[3];
    Primitive shapes[32];
    unsigned token;
    float mass;
    float axis[9],origin[3],linear[3],angular[3],size[3],center[3];
};
using FitCapsule=bool(*)(void*,unsigned,unsigned,unsigned,const float*,const float*);
struct Controller {
    void* space;
    FitCapsule fit;
    bool (*sweep)(void*,unsigned,unsigned,const float*,float*);
    unsigned overrideVelocity,ignoreGravity;
    float floorNormal[3];
    int grabTarget;
    int floorMaterial; // Runtime GMLib index, -1 without a mapped contact.
    int stance;
    unsigned token,grounded,jump;
    float mass,minimum,maximum,impact,normal[3],hitPower,damageScale;
    float position[3],velocity[3],desired[3],center[3],size[3],kick[3];
};
struct Articulation {
    unsigned type,a,b;
    float maxForce,maxTorque;
    // 0 pin, 1 hinge, 3 angular, 4 linear guide. Effort is N or Nm.
    float anchor[3],axis[9],low[3],high[3],speed[3],effort[3];
};
struct Rig {
    unsigned token,count,joints,fracture;
    unsigned bones[32],fixed[32];
    Dynamics parts[32];
    Articulation links[32];
};
enum Ownership : unsigned { Inspect, Acquire, Commit, Return, Cancel, ReadRelocation, Relocate, RequestStance, Gravity, Grip };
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
    bool (*dynamics)(unsigned,Ownership,Dynamics*);
    bool (*controller)(unsigned,Ownership,Controller*);
    bool (*rig)(unsigned,Ownership,Rig*);
    bool (*entity)(unsigned,unsigned,Entity*);
    // Snapshot sampled by GRE only at a yielded game step.
    unsigned loadCycle,loadStage,loadTotal,loadDraws,loading;
    // Borrowed only while the game fiber is running. Never retained by R4.
    const GammaFrame12::Scene* scene;
    // R4 owns this entry point only for the lifetime of a loaded level.
    bool (*drawLevel12)();
    unsigned directPasses,legacyPasses;
    // Valid between level_Load and level_Unload, on the host thread at a yield.
    int (*horizon)(const int*,unsigned,char*,unsigned);
    unsigned directPrecache,legacyPrecache;
    unsigned coverDistance,coverDraws,coverInstances;
};
}
#ifdef ENGINE_API
extern ENGINE_API GammaPlay::Host* GammaPlayActive;
#endif
