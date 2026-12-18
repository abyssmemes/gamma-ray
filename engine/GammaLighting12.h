#pragma once
namespace GammaLightR4 {
struct Vec { float x,y,z,w; };
enum : unsigned {Contact=8,Hdr=128, Reflection=256, Direct12=512, Shadow=1024, Mirror=2048, Bounce=4096, Fog=8192, Rays=15360, Probe=16384, Second=32768, Water=1u<<30};
struct Params {
    Vec right,up,forward,eye,sun,light,sky;
    unsigned w,h,flags,quality;
};
struct Vertex { float x,y,z; };
struct Geometry {
    void* owner;
    unsigned (*read)(void*,Vec,Vertex*,unsigned);
};
struct Report {
    unsigned active=0,triangles=0,builds=0,dispatches=0;
    int error=0;
    unsigned probeDraws=0,resolves=0,history=0,transport=0;
};
Report status();
void release();
}
