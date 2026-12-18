#pragma once
#include "GammaLightR4.h"
namespace GammaFrame12 {
using GammaLightR4::Params;
using GammaLightR4::Vec;
struct Mesh {
    unsigned vb,base,count,ib,start,length,shader,kind;
    Vec bounds,model[4];
};
struct Vertex { float x,y,z,nx,ny,nz,u,v; };
struct Controls {
    unsigned distance=0;
    bool transparency=false;
    unsigned detail=0;
    float focus=0,aperture=0,peak=0;
};
struct Report {
    unsigned frames=0,opaque=0,transparent=0,triangles=0,textures=0,returned=0;
    int error=0;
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
};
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
bool render(ID3D11Device*,ID3D11DeviceContext*,const View&,GammaLightR4::Geometry);
bool submitted(unsigned frame);
Report report();
Controls controls();
void acknowledge(const View&,unsigned active);
bool renderWorld();
}
