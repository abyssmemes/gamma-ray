#pragma once
#include "GammaLevel12.h"
#include <algorithm>
#include <array>
#include <unordered_map>

// level.details v3. Keep the compact density grid, and project only nearby
// samples onto the original terrain triangles. Coordinates here are X-Ray local.
namespace GammaDetail12 {
namespace F=GammaFrame12;
using GammaLevel12::Bytes;
using F::Vec;
struct Species {
    std::string texture;
    unsigned flags,base,start,count,material=0;
    float lo,hi;
    std::vector<Vec> instances;
};
struct Slot { uint32_t first,second;uint16_t weights[4]; };
static_assert(sizeof(Slot)==16);
struct Plant { Vec position,yaw; unsigned model; };
struct Cell { int x=INT32_MIN,z=INT32_MIN; std::vector<Plant> plants; };
struct Triangle {float x,z,y,ux,uz,uy,vx,vz,vy,reciprocal;};
struct Field {
    Vec axes[4]={{1,0,0,0},{0,1,0,0},{0,0,1,0},{}};
    std::vector<F::Vertex> vertices;
    std::vector<uint16_t> indices;
    std::vector<Species> species;
    std::vector<Slot> slots;
    int offsetX=0,offsetZ=0,width=0,height=0;
    std::vector<Triangle> triangles;
    std::unordered_map<uint32_t,std::vector<unsigned>> tiles;
    std::vector<Cell> ring;
    static uint32_t key(int x,int z){return (uint32_t(x)&65535u)|(uint32_t(z)<<16);}
    static uint32_t mix(uint32_t x){
        x^=x>>16;x*=0x7feb352du;x^=x>>15;x*=0x846ca68bu;return x^(x>>16);
    }
    bool decode(Bytes file){
        Bytes chunks[3]{};
        if(!GammaLevel12::directory(file,chunks))return false;
        uint32_t header[6];
        if(!chunks[0].copy(header,24)||header[0]!=3||!header[1]||header[1]>63||
           !header[4]||!header[5]||header[4]>8192||header[5]>8192)return false;
        width=int(header[4]);height=int(header[5]);offsetX=int32_t(header[2]);offsetZ=int32_t(header[3]);
        if(offsetX < -16384 || offsetX>16384 || offsetZ < -16384 || offsetZ>16384 ||
           size_t(width)*height>4194304 || size_t(width)*height*sizeof(Slot)!=chunks[2].n)return false;
        Bytes models[63]{};
        if(!GammaLevel12::directory(chunks[1],models))return false;
        species.resize(header[1]);
        for(unsigned id=0;id<species.size();++id){
            auto b=models[id];
            if(!b.p)return false;
            auto& s=species[id];
            std::string shader;
            unsigned nv;
            if(!b.text(shader)||!b.text(s.texture)||s.texture.empty()||s.texture.size()>220||
               s.texture.find("..")!=std::string::npos||s.texture.find(':')!=std::string::npos||
               s.texture.find_first_of("/\\$")==0||!b.word(s.flags)||!b.copy(&s.lo,4)||!b.copy(&s.hi,4)||
               !(s.lo>=0 && s.hi>=s.lo && s.hi<=32)||!b.word(nv)||!nv||nv>65535||
               !b.word(s.count)||!s.count||s.count%3||s.count>262144||b.n!=nv*20+s.count*2||
               vertices.size()+nv>262144||indices.size()+s.count>1048576)return false;
            s.base=unsigned(vertices.size());s.start=unsigned(indices.size());
            vertices.resize(s.base+nv);
            for(unsigned i=s.base;i<vertices.size();++i){
                auto& v=vertices[i];v={};v.ny=1;
                if(!b.copy(&v.x,12)||!b.copy(&v.u,8)||!(std::abs(v.x)<64&&std::abs(v.y)<64&&std::abs(v.z)<64&&
                   std::abs(v.u)<1024&&std::abs(v.v)<1024))return false;
            }
            indices.resize(s.start+s.count);
            if(!b.copy(indices.data()+s.start,s.count*2))return false;
            for(unsigned i=s.start;i<indices.size();++i)if(indices[i]>=nv)return false;
        }
        slots.resize(size_t(width)*height);
        return chunks[2].copy(slots.data(),slots.size()*sizeof(Slot));
    }
    bool terrain(const GammaLevel12::Layout& layout,const GammaLevel12::Level& level){
        size_t refs=0;
        for(const auto& m:level.meshes){
            const auto& mat=level.materials[m.shader];
            if(m.kind || (mat.shader.find("terrain")==std::string::npos &&
                          mat.texture.find("terrain")==std::string::npos))continue;
            const auto& vb=layout.vb[m.vb];
            const auto& ib=layout.ib[m.ib];
            for(unsigned j=0;j<m.length;j+=3){
                uint16_t ids[3];std::memcpy(ids,ib.p+size_t(m.start+j)*2,6);
                Vec p[3]{};
                for(unsigned k=0;k<3;k++){
                    if(ids[k]>=m.count)return false;
                    std::memcpy(&p[k],vb.data.p+size_t(m.base+ids[k])*vb.stride,12);
                    if(!(std::abs(p[k].x)<65536&&std::abs(p[k].z)<65536&&std::abs(p[k].y)<65536))return false;
                }
                const auto &a=p[0],&b=p[1],&c=p[2];
                Triangle t={a.x,a.z,a.y,b.x-a.x,b.z-a.z,b.y-a.y,c.x-a.x,c.z-a.z,c.y-a.y,0};
                const float det=t.ux*t.vz-t.uz*t.vx;
                if(std::abs(det)<.00001f)continue;
                t.reciprocal=1.f/det;
                auto bin=[](float f){return int(std::floor(f*.125f));};
                const int x0=bin(std::min({a.x,b.x,c.x})),x1=bin(std::max({a.x,b.x,c.x}));
                const int z0=bin(std::min({a.z,b.z,c.z})),z1=bin(std::max({a.z,b.z,c.z}));
                refs+=size_t(x1-x0+1)*(z1-z0+1);
                if(refs>4000000||triangles.size()>=1000000)return false;
                const auto index=unsigned(triangles.size());triangles.push_back(t);
                for(int z=z0;z<=z1;z++)for(int x=x0;x<=x1;x++)tiles[key(x,z)].push_back(index);
            }
        }
        if(triangles.empty())return false;
        ring.resize(64*64);
        return true;
    }

    bool init(Bytes bytes,const GammaLevel12::Layout& layout,const GammaLevel12::Level& level,const float* pose=nullptr){
        if(!bytes.p||bytes.n>(68u<<20))return false;
        if(pose){
            for(unsigned j=0;j<4;j++){
                std::memcpy(&axes[j].x,pose+3*j,12);
                if(j==2){axes[j].x*=-1;axes[j].y*=-1;axes[j].z*=-1;}
            }
        }
        return decode(bytes)&&terrain(layout,level);
    }
    void bind(){
        for(auto& s:species){
            s.material=F::materials();
            F::material(s.material,"flora",s.texture.c_str());
        }
    }
    void populate(Cell& cell,int x,int z,const Slot& slot){
        cell.plants.clear();cell.x=x;cell.z=z;
        const auto it=tiles.find(key(int(std::floor(x*.25f)),int(std::floor(z*.25f))));
        if(it==tiles.end())return;
        const unsigned ids[]={slot.first>>20&63,slot.first>>26,slot.second&63,slot.second>>6&63};
        const float low=(slot.first&4095)*.2f-200.f;
        const float high=low+((slot.first>>12)&255)*.1f;
        for(unsigned i=0;i<16;i++){
            uint32_t seed=mix(key(x,z)^((i+1)*0x9e3779b9u));
            auto random=[&](){seed=seed*1664525u+1013904223u;return float(seed>>8)*(1.f/16777216.f);};
            const float u=((i&3)+.05f+random()*.9f)*.25f,v=((i>>2)+.05f+random()*.9f)*.25f;
            unsigned id=63;float total=0;
            for(unsigned k=0;k<4;k++){
                if(ids[k]>=species.size())continue;
                const auto w=slot.weights[k];
                float p=(1-v)*((1-u)*(w&15)+u*((w>>4)&15))+v*((1-u)*((w>>8)&15)+u*(w>>12));
                total+=p;
                if(random()*total<p)id=ids[k];
            }
            if(id==63||random()*15>=total)continue;
            const float px=2*(x+u),pz=2*(z+v);
            float y=low-.4f;
            for(auto index:it->second){
                const auto& t=triangles[index];
                const float dx=px-t.x,dz=pz-t.z;
                const float a=(dx*t.vz-dz*t.vx)*t.reciprocal,b=(dz*t.ux-dx*t.uz)*t.reciprocal;
                if(a<-.0001f||b<-.0001f||a+b>1.0001f)continue;
                const float point=t.y+t.uy*a+t.vy*b;
                if(point>y&&point<=high+.18f)y=point;
            }
            if(y<low-.18f)continue;
            const auto& s=species[id];
            const float angle=random()*6.2831853f;
            const float scale=s.lo+(s.hi-s.lo)*random();
            cell.plants.push_back({{px,y-.015f,pz,scale},
                {std::cos(angle),std::sin(angle),float((slot.second>>16)&15)/15.f,(s.flags&1)?0.f:1.f},id});
        }
    }
    unsigned gather(const F::Params& p,unsigned range){
        for(auto& s:species)s.instances.clear();
        if(!range||ring.empty())return 0;
        auto dot=[](Vec a,Vec b){return a.x*b.x+a.y*b.y+a.z*b.z;};
        const Vec rel={p.eye.x-axes[3].x,p.eye.y-axes[3].y,p.eye.z-axes[3].z,0};
        auto local=[&](Vec a){return Vec{dot(a,axes[0]),dot(a,axes[1]),dot(a,axes[2]),0};};
        const Vec eye=local(rel),forward=local(p.forward),right=local(p.right),up=local(p.up);
        if(!(std::abs(eye.x)<65536&&std::abs(eye.z)<65536))return 0;
        const int cx=int(std::floor(eye.x*.5f)),cz=int(std::floor(eye.z*.5f));
        const int half=int(std::min(range,56u)/2)+2;
        unsigned n=0;
        for(int z=std::max(cz-half,-offsetZ);z<=std::min(cz+half,height-offsetZ-1);z++)
        for(int x=std::max(cx-half,-offsetX);x<=std::min(cx+half,width-offsetX-1);x++){
            const Slot& slot=slots[(z+offsetZ)*width+x+offsetX];
            if((slot.first>>20)==4095&&(slot.second&4095)==4095)continue;
            const float h=((slot.first>>12)&255)*.05f;
            const Vec v={2.f*x+1-eye.x,(slot.first&4095)*.2f-200.f+h-eye.y,2.f*z+1-eye.z,0};
            float zview=dot(v,forward),r=3.5f+h;
            if(zview < -r || std::abs(dot(v,right))>zview*p.right.w+r*(1+p.right.w) ||
                std::abs(dot(v,up))>zview*p.up.w+r*(1+p.up.w))continue;
            if(v.x*v.x+v.z*v.z>(range+2.f)*(range+2.f))continue;
            auto& cell=ring[(unsigned(z)&63)*64+(unsigned(x)&63)];
            if(cell.x!=x||cell.z!=z)populate(cell,x,z,slot);
            for(auto& a:cell.plants){
                Vec pos=a.position;
                Vec d={pos.x-eye.x,pos.y-eye.y,pos.z-eye.z,0};
                const float dist=dot(d,d);
                if(dist>=range*range)continue;
                const float fade=std::min(1.f,(1.f-dist/(range*range))*2.4f);
                pos.w*=fade*fade*(3-2*fade);
                if(pos.w<.015f)continue;
                auto& output=species[a.model].instances;
                output.push_back(pos);output.push_back(a.yaw);n++;
            }
        }
        return n;
    }
};
}
