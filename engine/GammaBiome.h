#pragma once
// Localised, horizontal water tables. The same dimensions drive excavation,
// shoreline planting and the R4 surface mesh. Axes are metres in atlas space.
namespace GammaBiome {
constexpr int columns=129,mid=columns/2;
struct Basin {
    float x,z,rx,rz;
    float weight(float u,float v)const{
        float a=(u-x)/rx,b=(v-z)/rz;
        if(_abs(a)>1.4f||_abs(b)>1.4f)return 0;
        const float r=a*a+b*b+.085f*sinf(12*b+3*a)+.068f*cosf(15*a-4*b);
        return std::clamp((1.44f-r)*1.65f,0.f,1.f);
    }
};
constexpr Basin roadPools[]={{-78,-465,8.5f,10.f},{-113,-598,10.f,13.f},{-109,-842,10.f,18.f}};
constexpr Basin basins[]={
    {13,-2024,22,29},{91,-2066,36,42},{8,-2120,28,49},{73,-2158,25,29},
    {15,-2202,22,36},{90,-2250,32,41},{-2,-2303,46,38},{89,-2349,21,32}
};
struct Crown {Fvector4 root,shape;};
static_assert(sizeof(Crown)==32);
struct Plant {Fvector root;unsigned seed;bool shrub;};
XRCDB_API const Plant* plants(const CDB::MODEL* owner,unsigned& n);
}
