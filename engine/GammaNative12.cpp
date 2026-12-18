// GRE-owned scene submission. No game DLL, swap chain or legacy device.
#define NOMINMAX
#include "GammaNative12.h"
#include "GammaLevel12.h"
#include "GammaDetail12.h"
#include <memory>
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
struct StaticLevel {
    GammaLevel12::Level data;
    std::unique_ptr<GammaDetail12::Field> cover;
    std::vector<std::vector<F::Vertex>> vertices;
    std::vector<std::vector<uint16_t>> indices;
    void* host=nullptr;
    TextureReader reader=nullptr;
};
struct CharacterPart {
    std::vector<F::SkinVertex> vertices;
    std::vector<unsigned short> indices;
    std::vector<unsigned char> pixels;
    std::vector<Vec> palette;
    std::string texture;
    Vec model[4]{};
    bool visible=false;
};
struct World {
    void* queue;
    std::vector<CharacterPart> skins;
    std::vector<Part> parts;
    struct Range {unsigned first,end;};
    std::vector<Range> moving;
    std::vector<F::Rigid> poses;
    std::vector<F::ScenePart> partsView;
    std::vector<F::SceneSkin> skinsView;
    std::vector<F::SceneImage> imagesView;
    F::Scene submission{};
    std::vector<std::vector<unsigned char>> images;
    unsigned points=0,bytes=0,index=0;
    Image* output=nullptr;
    bool sealed=false;
    std::unique_ptr<StaticLevel> level;
};
// Frame12 owns one level per binary. Only the main render thread enters here.
static World* current=nullptr;
World* begin(void* queue){
    if(!queue||current)return nullptr;
    current=new(std::nothrow) World{queue};
    return current;
}
bool load_level(World* w,const unsigned char* file,unsigned fileSize,const unsigned char* geom,unsigned geomSize,
                const float* pose,void* host,TextureReader reader,const unsigned char* details,unsigned detailSize){
    if(!w||current!=w||w->sealed||w->level||!pose||!file||!geom||!reader||fileSize>(128u<<20)||geomSize>(512u<<20))return false;
    try{
        GammaLevel12::Layout layout;
        auto level=std::make_unique<StaticLevel>();
        if(!layout.parse({geom,geomSize})||!level->data.parse({file,fileSize},layout,true))return false;
        if(details&&detailSize){
            auto field=std::make_unique<GammaDetail12::Field>();
            if(field->init({details,detailSize},layout,level->data,pose))level->cover=std::move(field);
        }
        level->vertices.resize(layout.vb.size());
        size_t bytes=0;
        for(size_t i=0;i<layout.vb.size();++i){
            bytes+=sizeof(F::Vertex)*layout.vb[i].count;
            if(bytes>(512ull<<20)||!GammaLevel12::Layout::unpack(layout.vb[i],level->vertices[i]))return false;
        }
        level->indices.resize(layout.ib.size());
        for(size_t i=0;i<layout.ib.size();++i){
            const auto& span=layout.ib[i];
            auto& indices=level->indices[i];
            indices.resize(span.n/2);
            std::memcpy(indices.data(),span.p,span.n);
        }
        // The level root is rigid. Apply the same transform to draw matrices,
        // culling bounds and camera-local ray geometry as the CFORM body.
        auto place=[pose](Vec v,float position){
            auto coord=[&](unsigned j){return v.x*pose[j]+v.y*pose[j+3]+v.z*pose[j+6]+position*pose[j+9];};
            return Vec{coord(0),coord(1),coord(2),v.w};
        };
        for(auto& m:level->data.meshes){
            m.bounds=place(m.bounds,1);
            for(unsigned j=0;j<4;++j)m.model[j]=place(m.model[j],j==3?1.f:0.f);
            const auto* index=level->indices[m.ib].data()+m.start;
            for(unsigned k=0;k<m.length;++k)if(index[k]>=m.count)return false;
        }
        level->host=host;level->reader=reader;
        w->level=std::move(level);
        return true;
    }catch(...){return false;}
}
World* begin_shared(){return new(std::nothrow) World{};}
unsigned seal_shared(World* w){
    if(!w||w->queue||w->sealed||(w->parts.empty()&&w->skins.empty())||w->poses.size()!=w->parts.size()||
       w->images.size()+w->skins.size()>4096)return 0;
    static unsigned next=0;
    try{
        w->partsView.resize(w->parts.size());
        w->imagesView.resize(w->images.size()+w->skins.size());
        w->skinsView.resize(w->skins.size());
        // These spans stay valid until end_level_geometry. Only the model,
        // palette and bounds may change between calls to GammaR4::step.
        for(unsigned i=0;i<w->skins.size();++i){
            const auto& part=w->skins[i];
            const unsigned slot=unsigned(w->images.size())+i;
            auto& view=w->skinsView[i];
            view.texture=slot;
            view.bounds.w=-1;
            view.draw={0,part.vertices.data(),part.indices.data(),unsigned(part.vertices.size()),
                       unsigned(part.indices.size()),part.model,part.palette.data(),
                       unsigned(part.palette.size()/4),nullptr,false};
            w->imagesView[slot]={part.pixels.data(),unsigned(part.pixels.size())};
        }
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
    w->submission={next,unsigned(w->parts.size()),unsigned(w->imagesView.size()),
                   w->partsView.data(),w->imagesView.data(),w->poses.data(),
                   w->skinsView.data(),unsigned(w->skins.size())};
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
int add_skin(World* w,const F::SkinVertex* vertices,unsigned count,const unsigned short* indices,unsigned length,
             const unsigned char* rgba,unsigned bytes,unsigned width,unsigned height,unsigned bones){
    if(!w||(w->queue&&current!=w)||w->sealed||!vertices||!count||count>65536||!indices||!length||length%3||length>2000000||
       !bones||bones>256||!rgba||!width||!height||width>4096||height>4096||bytes!=width*height*4||
       w->skins.size()>=2048||bytes>256u*1024*1024-w->bytes||count>6000000-w->points)return -1;
    try{
        CharacterPart part;
        part.vertices.assign(vertices,vertices+count);
        part.indices.assign(indices,indices+length);
        part.palette.resize(4*bones);
        unsigned header[32]={};
        header[0]=0x20534444;header[1]=124;header[3]=height;header[4]=width;
        header[7]=1;header[22]=32;header[23]=255;
        part.pixels.resize(bytes+128);
        memcpy(part.pixels.data(),header,128);
        memcpy(part.pixels.data()+128,rgba,bytes);
        part.texture="@gre_skin_"+std::to_string(w->skins.size());
        w->skins.push_back(std::move(part));
        w->bytes+=bytes;w->points+=count;
        return int(w->skins.size()-1);
    }catch(...){return -1;}
}
bool pose_skin(World* w,unsigned handle,const float* model,const float* palette,unsigned bones,const float* bounds){
    if(!w||(w->queue&&current!=w)||handle>=w->skins.size()||(!w->queue&&!w->sealed))return false;
    auto& part=w->skins[handle];
    part.visible=false;
    if(!w->queue)w->skinsView[handle].bounds.w=-1;
    if(!model)return true;
    if(!palette||part.palette.size()!=4*bones||!bounds)return false;
    if(!w->queue)memcpy(&w->skinsView[handle].bounds,bounds,sizeof(Vec));
    memcpy(part.model,model,sizeof(part.model));
    memcpy(part.palette.data(),palette,part.palette.size()*sizeof(Vec));
    part.visible=true;
    return true;
}
static void gather(const F::Controls&,void* context,F::Visit visit){
    for(unsigned i=0;i<current->skins.size();++i){
        const auto& part=current->skins[i];
        if(!part.visible)continue;
        F::SkinDraw draw={0x8000000000000000ull+i,part.vertices.data(),part.indices.data(),
            unsigned(part.vertices.size()),unsigned(part.indices.size()),part.model,part.palette.data(),
            unsigned(part.palette.size()/4),part.texture.c_str(),false};
        visit(context,draw);
    }
}
static void readSkin(const char* name){
    for(const auto& part:current->skins)if(part.texture==name){
        F::skinTexture(name,part.pixels.data(),unsigned(part.pixels.size()));
        return;
    }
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
    if(current->level){
        auto& level=*current->level;
        unsigned vb=unsigned(current->parts.size()),ib=1;
        for(auto& stream:level.vertices)F::vertices(vb++,stream.data(),unsigned(stream.size()));
        for(auto& stream:level.indices)F::indices(ib++,stream.data(),unsigned(stream.size()));
        for(;i<F::materials();++i){
            const auto* name=F::textureName(i);
            if(name&&*name)level.reader(level.host,name,i,F::texture);
        }
    }
    return true;
}
static unsigned read(void* context,Vec eye,GammaLightR4::Vertex* out,unsigned limit){
    unsigned count=0;
    for(auto& part:static_cast<World*>(context)->parts){
        if(part.moving||(part.kind&2))continue;
        for(auto& v:part.data){
            if(count>=limit*3)return limit;
            out[count++]={v.x,v.y,v.z};
        }
    }
    // Only gather nearby opaque surfaces for the camera-local DXR build.
    const auto* level=static_cast<World*>(context)->level.get();
    if(level&&count<limit*3){
        struct Candidate {float distance;const F::Mesh* mesh;};
        std::vector<Candidate> nearby;
        for(const auto& m:level->data.meshes){
            if(m.kind&3)continue;
            const auto& b=m.bounds;
            float x=b.x-eye.x,y=b.y-eye.y,z=b.z-eye.z;
            float squared=x*x+y*y+z*z;
            if(squared<=(b.w+72)*(b.w+72))nearby.push_back({squared,&m});
        }
        std::sort(nearby.begin(),nearby.end(),[](const Candidate& a,const Candidate& b){
            return a.distance==b.distance?a.mesh<b.mesh:a.distance<b.distance;
        });
        for(const auto& item:nearby){
            const auto& m=*item.mesh;
            const auto* matrix=m.model;
            const auto* vertices=level->vertices[m.vb].data()+m.base;
            const auto* indices=level->indices[m.ib].data()+m.start;
            for(unsigned k=0;k<m.length;++k){
                if(count==limit*3)return limit;
                const auto& v=vertices[indices[k]];
                out[count++]={v.x*matrix[0].x+v.y*matrix[1].x+v.z*matrix[2].x+matrix[3].x,
                              v.x*matrix[0].y+v.y*matrix[1].y+v.z*matrix[2].y+matrix[3].y,
                              v.x*matrix[0].z+v.y*matrix[1].z+v.z*matrix[2].z+matrix[3].z};
            }
        }
    }
    return count/3;
}
static bool present(const F::Params&,bool,void* color,void* depth){
    current->output->color=color;current->output->depth=depth;
    return true;
}
bool frame(World* w,const Camera& c,Image& result){
    if(!w||w!=current||(!w->level&&w->parts.empty()&&w->skins.empty())||!c.width||!c.height||c.width>7680||c.height>4320||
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
            if(w->level){
                const auto& data=w->level->data;
                const unsigned base=unsigned(w->images.size());
                if(base+data.materials.size()>65534)return false;
                for(unsigned i=1;i<data.materials.size();++i){
                    const auto& mat=data.materials[i];
                    F::material(base+i,mat.shader.c_str(),mat.texture.c_str());
                }
                if(w->level->cover)w->level->cover->bind();
                for(auto m:data.meshes){
                    m.shader+=base;m.vb+=id;m.ib+=1;
                    F::mesh(m);
                }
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
    if(!w->skins.empty()){view.gather=gather;view.readSkin=readSkin;}
    if(w->level)view.cover=w->level->cover.get();
    view.coverDistance=c.coverDistance;
    view.hostQueue=w->queue;view.wantsDepth=true;view.load=upload;view.present=present;
    w->output=&result;
    bool ok=F::render(nullptr,view,{w,read});
    w->output=nullptr;
    const auto stats=F::report();
    result.coverDraws=stats.coverDraws;result.coverInstances=stats.coverInstances;
    result.skinDraws=stats.bodies;result.skinBones=stats.bones;
    result.draws=stats.opaque+stats.transparent;result.triangles=stats.triangles;
    if(w->level){
        result.levelMeshes=unsigned(w->level->data.meshes.size());
        result.levelTextures=stats.textures>unsigned(w->images.size())?stats.textures-unsigned(w->images.size()):0;
    }
    const auto report=GammaLightR4::status();
    result.rays=report.triangles;result.builds=report.builds;
    return ok;
}
}
