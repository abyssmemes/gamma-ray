#pragma once
#include <cmath>
#include <cstdint>
#include <algorithm>
#include <vector>
#include <array>
#include <tuple>
#include <map>

// All ownership and adjacency use integer metres. The GPU receives only
// camera-relative tile origins. Nothing here depends on a game level.
namespace GammaHorizon {
constexpr int cell=2, cells=32, side=cells+1, leaf=cell*cells;
constexpr int extent=16384, halfExtent=extent/2;
constexpr int maxTiles=512, slots=2*maxTiles;
struct Tile {
    int x,z,size;
    bool operator<(const Tile& t)const{return std::tie(size,z,x)<std::tie(t.size,t.z,t.x);}
    bool operator==(const Tile& t)const{return x==t.x&&z==t.z&&size==t.size;}
    bool contains(int px,int pz)const{return px>=x&&px<x+size&&pz>=z&&pz<z+size;}
};
using Cover=std::vector<Tile>;
inline void select(Cover& out,Tile t,double x,double z){
    const int s=t.size/2;
    const double distance=std::max(std::abs(x-t.x-s),std::abs(z-t.z-s))-s;
    if(t.size==leaf||distance>=2*t.size){out.push_back(t);return;}
    for(int j=0;j<2;++j)for(int i=0;i<2;++i)
        select(out,{t.x+i*s,t.z+j*s,s},x,z);
}
inline Cover cover(double x,double z){
    Cover out;
    out.reserve(maxTiles);
    select(out,{-halfExtent,-halfExtent,extent},x,z);
    return out;
}
// The 2*size split radius limits touching tiles to one level apart.
// Remove the unmatched odd vertices on the fine edge in the vertex shader.
inline unsigned edges(const Tile& t,const std::map<Tile,unsigned>& tiles){
    auto larger=[&](int x,int z){
        if(x<-halfExtent||z<-halfExtent||x>=halfExtent||z>=halfExtent)return false;
        const int s=t.size*2;
        return tiles.count({(x+halfExtent)/s*s-halfExtent,(z+halfExtent)/s*s-halfExtent,s})!=0;
    };
    return unsigned(larger(t.x-1,t.z)) | (larger(t.x+t.size,t.z)<<1) |
           (larger(t.x,t.z-1)<<2) | (larger(t.x,t.z+t.size)<<3);
}
inline float mix(float a,float b,float t){return a+(b-a)*t;}
inline float smooth(float a){a=std::clamp(a,0.f,1.f);return a*a*(3-2*a);}
inline float hash(int x,int z){
    unsigned h=unsigned(x)*0x9e3779b9u+unsigned(z)*0x85ebca6bu+12345u;
    h^=h>>16;h*=0x7feb352du;h^=h>>15;h*=0x846ca68bu;h^=h>>16;
    return float(h>>8)*(1.f/16777216.f);
}
inline float noise(float x,float z){
    const int i=int(std::floor(x)),j=int(std::floor(z));
    const float a=smooth(x-i),b=smooth(z-j);
    return mix(mix(hash(i,j),hash(i+1,j),a),mix(hash(i,j+1),hash(i+1,j+1),a),b);
}
// Stand-in height source. Every level samples the same integer lattice.
struct Range {
    float operator()(int ix,int iz)const{
        const float x=float(ix),z=float(iz);
        const float valley=x-510*std::sin(z*.0011f)-160*std::sin(z*.0027f);
        const float banks=smooth((std::abs(valley)-260.f)/1950.f);
        const float basin=smooth((std::abs(valley)-35.f)/520.f);
        const float wild=smooth((std::abs(z)-2650.f)/2900.f);
        const float ridge=std::max(banks,wild);
        const float warp=noise(x/913,z/913)*350;
        float rock=0,amp=1,scale=1790;
        for(int i=0;i<8;++i){
            const float n=1-std::abs(2*noise((x+warp)/scale+19,(z-warp)/scale-25)-1);
            rock+=amp*n*n;
            amp*=.45f;scale*=.487f;
        }
        return -16+basin*82+ridge*(117+645*rock)+
            (noise(x/154,z/154)-.5f)*24+(noise(x/45,z/45)-.5f)*6+
            (noise(x/10,z/10)-.5f)*.95f;
    }
};
// Interpolate the exact two triangles used by the index buffer, including
// the diagonal. This is also the ground support for the walking camera.
template<class Height> float surface(const Height& h,double x,double z,int step=cell){
    const int i=int(std::floor(x/step))*step,j=int(std::floor(z/step))*step;
    const float u=float(x-i)/step,v=float(z-j)/step;
    const float b=h(i+step,j),c=h(i,j+step);
    if(u+v<=1)return h(i,j)*(1-u-v)+b*u+c*v;
    return h(i+step,j+step)*(u+v-1)+b*(1-v)+c*(1-u);
}
struct Sample {float height,dx,dz,parent,px,pz;};
struct Page {
    Sample points[side*side];
    struct Paint {uint32_t layers,tint;};
    std::array<Paint,side*side> paint{};
    template<class Height> void fill(Tile t,const Height& h){
        const int step=t.size/cells;
        constexpr int width=side+4;
        float halo[width*width];
        for(int j=-2;j<side+2;++j)for(int i=-2;i<side+2;++i)
            halo[(j+2)*width+i+2]=h(t.x+i*step,t.z+j*step);
        for(int j=0;j<side;++j)for(int i=0;i<side;++i){
            auto& a=points[j*side+i];
            const int k=(j+2)*width+i+2;
            a.height=halo[k];
            a.dx=(halo[k+1]-halo[k-1])/(2*step);
            a.dz=(halo[k+width]-halo[k-width])/(2*step);
            const int delta=(j&1)*width-(i&1);
            const int l=k-delta,r=k+delta;
            a.parent=(halo[l]+halo[r])*.5f;
            a.px=((halo[l+2]-halo[l-2])+(halo[r+2]-halo[r-2]))/(8*step);
            a.pz=((halo[l+2*width]-halo[l-2*width])+(halo[r+2*width]-halo[r-2*width]))/(8*step);
        }
    }
};

// Project the four horizontal faces onto slope bins. Only a near edge
// which spans an entire bin can raise its horizon. A candidate is hidden
// only if its highest possible slope is below every touched bin.
struct Horizon {
    static constexpr int bins=256;
    float line[4][bins];
    Horizon(){for(auto& face:line)std::fill_n(face,bins,-1e20f);}
    struct Box {
        float nearD,farD,left,right,lo,hi;
        int face;
        unsigned index;
    };
    static Box project(float x,float z,float size,float lo,float hi,unsigned index){
        const bool alongZ=std::abs(z)>std::abs(x);
        const float depth=alongZ?z:x,across=alongZ?x:z;
        return {std::abs(depth)-size*.5f,std::abs(depth)+size*.5f,
            across-size*.5f,across+size*.5f,lo,hi,(alongZ?2:0)+(depth<0),index};
    }
    // Caller orders all boxes by increasing nearD. This test assumes a
    // continuous solid height field. It must not be applied to caves.
    bool hidden(const Box& b){
        if(b.nearD<1.f)return false;
        auto* row=line[b.face];
        const float a=(1+b.left/b.nearD)*(.5f*bins);
        const float d=(1+b.right/b.nearD)*(.5f*bins);
        const float upper=b.hi/(b.hi>0?b.nearD:b.farD);
        if(a>0&&d<bins){
            const int first=int(std::floor(std::min(a,(1+b.left/b.farD)*(.5f*bins))));
            const int last=int(std::floor(std::max(d,(1+b.right/b.farD)*(.5f*bins))));
            bool occluded=true;
            for(int i=first;i<=std::min(last,bins-1);++i)
                if(row[i]<=upper+.0001f){occluded=false;break;}
            if(occluded)return true;
        }
        const float lower=b.lo/b.nearD;
        const int end=std::min(bins,int(std::floor(d-.001f)));
        for(int i=std::max(0,int(std::ceil(a+.001f)));i<end;++i)
            row[i]=std::max(row[i],lower);
        return false;
    }
};
}
