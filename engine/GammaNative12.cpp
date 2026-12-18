// GRE-owned scene submission. No game DLL, swap chain or legacy device.
#define NOMINMAX
#include "GammaNative12.h"
#include "GammaFrame12.h"
#include <algorithm>
#include <cmath>
#include <cstring>
#include <vector>
#include <numeric>
#include <string>
#include <new>

namespace GammaNative12 {
namespace F=GammaFrame12;
using F::Vec;
struct Part {
    std::vector<F::Vertex> data;
    unsigned material,kind;
    Vec bounds;
    bool moving=false;
};
struct World {
    void* queue;
    std::vector<Part> parts;
    struct Range {unsigned first,end;};
    std::vector<Range> moving;
    std::vector<F::Rigid> poses;
    std::vector<F::ScenePart> partsView;
    std::vector<F::SceneImage> imagesView;
    F::Scene submission{};
    std::vector<std::vector<unsigned char>> images;
    unsigned points=0,bytes=0,index=0;
    Image* output=nullptr;
    bool sealed=false;
};
// Frame12 owns one level per binary. Only the main render thread enters here.
static World* current=nullptr;
World* begin(void* queue){
    if(!queue||current)return nullptr;
    current=new(std::nothrow) World{queue};
    return current;
}
World* begin_shared(){return new(std::nothrow) World{};}
unsigned seal_shared(World* w){
    if(!w||w->queue||w->sealed||w->parts.empty()||w->poses.size()!=w->parts.size())return 0;
    static unsigned next=0;
    try{
        w->partsView.resize(w->parts.size());
        w->imagesView.resize(w->images.size());
        for(unsigned i=0;i<w->parts.size();++i){
            const auto& part=w->parts[i];
            if(w->poses[i].mesh!=i)return 0;
            w->partsView[i]={part.data.data(),unsigned(part.data.size()),part.material-1,part.kind};
        }
        for(unsigned i=0;i<w->images.size();++i){
            const auto& d=w->images[i];
            w->imagesView[i]={d.data(),unsigned(d.size())};
        }
    }catch(...){return 0;}
    if(!++next)++next;
    w->submission={next,unsigned(w->parts.size()),unsigned(w->images.size()),
                   w->partsView.data(),w->imagesView.data(),w->poses.data()};
    w->sealed=true;
    return next;
}
const F::Scene* shared_scene(World* w){return w&&w->submission.revision?&w->submission:nullptr;}
void close(World* w){
    if(!w)return;
    if(current==w){F::endLevel();current=nullptr;}
    delete w;
}
bool add(World* w,const float* stream,unsigned floats,const unsigned char* rgba,unsigned bytes,
         unsigned width,unsigned height,unsigned kind){
    if(!w||(w->queue&&current!=w)||w->sealed||!stream||!floats||floats%24||!rgba||
       (kind>2&&kind!=6&&kind!=16)||!width||!height||width>4096||height>4096||
       bytes!=width*height*4||bytes>256u*1024*1024-w->bytes||floats/8>6000000-w->points||
       w->images.size()>=4096)return false;
    for(unsigned i=0;i<floats;++i)if(!std::isfinite(stream[i])||std::abs(stream[i])>1.e7f)return false;
    const auto start=w->parts.size();
    try{
        unsigned header[32]={};
        header[0]=0x20534444;header[1]=124;header[3]=height;header[4]=width;
        header[7]=1;header[22]=32;header[23]=255;
        std::vector<unsigned char> image(bytes+128);
        memcpy(image.data(),header,128);
        memcpy(image.data()+128,rgba,bytes);
        for(unsigned first=0;first<floats/8;first+=65535){
            Part part{};
            part.material=unsigned(w->images.size()+1);
            part.kind=kind;
            part.data.resize(std::min(65535u,floats/8-first));
            static_assert(sizeof(F::Vertex)==8*sizeof(float));
            memcpy(part.data.data(),stream+first*8,part.data.size()*sizeof(F::Vertex));
            auto lo=part.data.front(),hi=lo;
            for(auto& v:part.data){
                lo.x=std::min(lo.x,v.x);lo.y=std::min(lo.y,v.y);lo.z=std::min(lo.z,v.z);
                hi.x=std::max(hi.x,v.x);hi.y=std::max(hi.y,v.y);hi.z=std::max(hi.z,v.z);
            }
            part.bounds={(lo.x+hi.x)*.5f,(lo.y+hi.y)*.5f,(lo.z+hi.z)*.5f,
                         .5f*std::hypot(hi.x-lo.x,hi.y-lo.y,hi.z-lo.z)};
            w->parts.push_back(std::move(part));
        }
        w->images.push_back(std::move(image));
        w->points+=floats/8;w->bytes+=bytes;
        return true;
    }catch(...){w->parts.resize(start);return false;}
}
int track(World* w){
    if(!w||(w->queue&&w!=current)||w->sealed||w->parts.empty()||w->parts.back().moving)return -1;
    const unsigned material=w->parts.back().material;
    size_t first=w->parts.size()-1;
    while(first&&w->parts[first-1].material==material)--first;
    const auto begin=w->poses.size();
    try{
        w->poses.resize(begin+w->parts.size()-first);
        w->moving.push_back({unsigned(begin),unsigned(w->poses.size())});
    }catch(...){w->poses.resize(begin);return -1;}
    for(size_t i=first;i<w->parts.size();++i){
        auto& entry=w->poses[begin+i-first];
        entry.mesh=unsigned(i);
        entry.bounds=w->parts[i].bounds;
        entry.model[0].x=entry.model[1].y=entry.model[2].z=entry.model[3].w=1;
        w->parts[i].moving=true;
    }
    return int(w->moving.size()-1);
}
bool pose(World* w,unsigned handle,const float* axes,bool visible){
    if(!w||(w->queue&&w!=current)||handle>=w->moving.size()||(visible&&!axes))return false;
    const auto span=w->moving[handle];
    for(unsigned i=span.first;i<span.end;++i){
        auto& r=w->poses[i];
        if(!visible){r.bounds.w=-1;continue;}
        const auto b=w->parts[r.mesh].bounds;
        for(int j=0;j<4;++j)r.model[j]={axes[3*j],axes[3*j+1],axes[3*j+2],j==3?1.f:0.f};
        auto transform=[&](int d){return axes[d]*b.x+axes[d+3]*b.y+axes[d+6]*b.z+axes[d+9];};
        r.bounds={transform(0),transform(1),transform(2),b.w};
    }
    return true;
}
static bool upload(){
    std::vector<unsigned short> indices(65535);
    std::iota(indices.begin(),indices.end(),0);
    F::indices(0,indices.data(),unsigned(indices.size()));
    unsigned i=0;
    for(auto& part:current->parts)F::vertices(i++,part.data.data(),unsigned(part.data.size()));
    i=1;
    for(auto& image:current->images)F::texture(i++,image.data(),unsigned(image.size()));
    return true;
}
static unsigned read(void* context,Vec,GammaLightR4::Vertex* out,unsigned limit){
    unsigned count=0;
    for(auto& part:static_cast<World*>(context)->parts){
        if(part.moving||(part.kind&2))continue;
        for(auto& v:part.data){
            if(count>=limit*3)return limit;
            out[count++]={v.x,v.y,v.z};
        }
    }
    return count/3;
}
static bool present(const F::Params&,bool,void* color,void* depth){
    current->output->color=color;current->output->depth=depth;
    return true;
}
bool frame(World* w,const Camera& c,Image& result){
    if(!w||w!=current||w->parts.empty()||!c.width||!c.height||c.width>7680||c.height>4320||
       c.width*c.height>16777216||c.distance<1||c.distance>20000||!(c.tangent>0&&c.tangent<50))return false;
    if(!w->sealed){
        try{
            F::beginLevel();
            for(unsigned i=1;i<=w->images.size();++i)
                F::material(i,"default",("surface"+std::to_string(i)).c_str());
            unsigned id=0;
            for(auto& part:w->parts){
                F::Mesh m{};
                m.vb=id++;m.count=m.length=unsigned(part.data.size());m.kind=part.kind;
                m.model[0].x=m.model[1].y=m.model[2].z=m.model[3].w=1;
                m.shader=part.material;m.bounds=part.bounds;
                F::mesh(m);
            }
            w->sealed=true;
        }catch(...){F::endLevel();return false;}
    }
    auto vec=[](const float* a,float t=0.f)->Vec{return {a[0],a[1],a[2],t};};
    F::View view{};
    const unsigned flags=GammaLightR4::Direct12|GammaLightR4::Hdr|GammaLightR4::Water|
        (c.rayTracing?GammaLightR4::Rays:0u);
    view.camera={vec(c.right,c.tangent*c.width/c.height),vec(c.up,c.tangent),vec(c.forward,c.time),
                 vec(c.eye,c.wetness),vec(c.sun,c.fog),vec(c.light),vec(c.ambient),c.width,c.height,flags,2};
    view.mode={c.distance,true,3,c.focus,c.aperture,c.peak};
    view.haze=vec(c.haze);view.curve={1,1,1,.12f};view.frame=++w->index;
    view.rigid=w->poses.data();view.rigidCount=unsigned(w->poses.size());
    view.hostQueue=w->queue;view.wantsDepth=true;view.load=upload;view.present=present;
    w->output=&result;
    bool ok=F::render(nullptr,nullptr,view,{w,read});
    w->output=nullptr;
    const auto stats=F::report();
    result.draws=stats.opaque+stats.transparent;result.triangles=stats.triangles;
    const auto report=GammaLightR4::status();
    result.rays=report.triangles;result.builds=report.builds;
    return ok;
}
}
