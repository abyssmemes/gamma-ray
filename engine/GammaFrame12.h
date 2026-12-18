#pragma once
#include "GammaLighting12.h"
struct IDXGIAdapter;
namespace GammaDetail12 {struct Field;}
namespace GammaFrame12 {
using GammaLightR4::Params;
using GammaLightR4::Vec;
struct Mesh {
    unsigned vb,base,count,ib,start,length,shader,kind;
    Vec bounds,model[4];
};
struct Vertex { float x,y,z,nx,ny,nz,u,v; };
struct SkinVertex {
    Vertex bind;
    unsigned short joints[4];
    float weights[4];
};
struct SkinDraw {
    unsigned long long key;
    const SkinVertex* vertices;
    const unsigned short* indices;
    unsigned vertexCount,indexCount;
    const Vec* model;
    const Vec* palette; // four consecutive rows per bone
    unsigned bones;
    const char* texture;
    bool hands;
};
using Visit=void(*)(void*,const SkinDraw&);
struct Controls {
    unsigned distance=0;
    bool transparency=false;
    unsigned detail=0;
    float focus=0,aperture=0,peak=0;
    bool characters=true,hands=true;
    unsigned actorDistance=120;
    bool rayGeometry=true;
};
struct Report {
    unsigned frames=0,opaque=0,transparent=0,triangles=0,textures=0,returned=0;
    int error=0;
    unsigned bodies=0,hands=0,bones=0,rayTriangles=0;
    unsigned coverDraws=0,coverInstances=0;
};
// GRE-owned expanded triangle lists, one immutable VB per part.
struct Rigid { unsigned mesh; Vec bounds,model[4]; };
// Main-thread GRE submission. CPU streams live in GRE and are only read
// when the revision or the underlying D3D12 device changes.
struct ScenePart {const Vertex* vertices;unsigned count,texture,kind;};
struct SceneImage {const unsigned char* data;unsigned bytes;};
// The host owns the bind mesh, current palette and world-space bounds.
// Texture indices are relative to the scene, never to the game's library.
struct SceneSkin { SkinDraw draw; Vec bounds; unsigned texture; };
struct Scene {
    unsigned revision,partCount,imageCount;
    const ScenePart* parts;
    const SceneImage* images;
    const Rigid* poses;
    const SceneSkin* skins;
    unsigned skinCount;
};
struct View {
    Params camera;
    Vec haze,curve;
    Controls mode;
    unsigned frame;
    bool wantsDepth;
    bool (*load)();
    bool (*send)(const Params&,bool,const void*,unsigned,const void*,unsigned);
    Vec weather{};
    const char* sky[2]{};
    void (*reloadSky)()=nullptr;
    bool (*ready)()=nullptr;
    void (*gather)(const Controls&,void*,Visit)=nullptr;
    void (*readSkin)(const char*)=nullptr;
    float hudScale=1;
    void* hostQueue=nullptr;
    bool (*present)(const Params&,bool,void*,void*)=nullptr;
    const Rigid* rigid=nullptr;
    unsigned rigidCount=0;
    const Scene* authored=nullptr;
    GammaDetail12::Field* cover=nullptr;
    unsigned coverDistance=0;
};
void gatherSkins(const Controls&,void*,Visit);
void readSkin(const char*);
void skinTexture(const char*,const unsigned char*,unsigned);
void beginLevel();
void endLevel();
void material(unsigned,const char*,const char*);
void mesh(const Mesh&);
void vertices(unsigned,const Vertex*,unsigned);
void indices(unsigned,const unsigned short*,unsigned);
void skyTexture(unsigned,const unsigned char*,unsigned);
void texture(unsigned,const unsigned char*,unsigned);
unsigned materials();
const char* textureName(unsigned);
bool render(IDXGIAdapter*,const View&,GammaLightR4::Geometry);
bool submitted(unsigned frame);
Report report();
Controls controls();
void acknowledge(const View&,unsigned active);
bool renderWorld();
}
