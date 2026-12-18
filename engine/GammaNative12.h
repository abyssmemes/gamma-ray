#pragma once
namespace GammaNative12 {
struct World;
struct Image {
    void *color=nullptr,*depth=nullptr;
    unsigned draws=0,triangles=0,rays=0;
};
struct Camera {
    float right[3],up[3],forward[3],eye[3],sun[3],light[3],ambient[3],haze[3];
    unsigned width,height,distance;
    float tangent,time,fog,peak,wetness,focus,aperture;
    bool rayTracing;
};
World* begin(void* direct);
bool add(World*,const float* stream,unsigned floats,const unsigned char* rgba,unsigned bytes,
         unsigned w,unsigned h,unsigned kind);
bool frame(World*,const Camera&,Image&);
void close(World*);
}
