#pragma once
namespace GammaFrame12 {struct Scene;}
namespace GammaNative12 {
struct World;
struct Image {
    void *color=nullptr,*depth=nullptr;
    unsigned draws=0,triangles=0,rays=0,builds=0;
    unsigned levelMeshes=0,levelTextures=0;
};
struct Camera {
    float right[3],up[3],forward[3],eye[3],sun[3],light[3],ambient[3],haze[3];
    unsigned width,height,distance;
    float tangent,time,fog,peak,wetness,focus,aperture;
    bool rayTracing;
};
World* begin(void* direct);
// Synchronous DDS reader on the GRE thread. Source byte spans are borrowed only during parsing.
using TextureSink=void(*)(unsigned,const unsigned char*,unsigned);
using TextureReader=void(*)(void*,const char*,unsigned,TextureSink);
bool load_level(World*,const unsigned char*,unsigned,const unsigned char*,unsigned,const float* pose,void*,TextureReader);
bool add(World*,const float* stream,unsigned floats,const unsigned char* rgba,unsigned bytes,
         unsigned w,unsigned h,unsigned kind);
// Track the last surface before sealing. Pose axes are columns in GRE space.
int track(World*);
World* begin_shared();
unsigned seal_shared(World*);
const GammaFrame12::Scene* shared_scene(World*);
bool pose(World*,unsigned handle,const float* axes,bool visible);
bool frame(World*,const Camera&,Image&);
void close(World*);
}
