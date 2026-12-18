// Extract readable OGF bind data while the model pool still owns the stream.
// Instances share it independently of the legacy GPU buffers.
#include "../xrRender/SkeletonCustom.h"
#include "../../xrEngine/CustomHUD.h"
#include <memory>
#include <mutex>
#include <unordered_map>
namespace GammaFrame12 {
namespace {
struct Part {
    unsigned long long key=0;
    std::vector<SkinVertex> vertices;
    std::vector<unsigned short> indices;
    std::string texture;
    unsigned maxJoint=0;
};
struct Registry {
    std::mutex lock;
    std::unordered_map<const void*,std::shared_ptr<Part>> parts;
    unsigned long long next=0;
};
Registry& registry(){static Registry r;return r;}
struct Collector {
    const Controls& mode;
    void* context;
    Visit visit;
};
thread_local Collector* collecting=nullptr;

void influence(SkinVertex& v,const vertBoned1W& x){
    v.joints[0]=u16(x.matrix);v.weights[0]=1;
}
void influence(SkinVertex& v,const vertBoned2W& x){
    v.joints[0]=x.matrix0;v.joints[1]=x.matrix1;
    v.weights[0]=1-x.w;v.weights[1]=x.w;
}
template<class T> void influence(SkinVertex& v,const T& x){
    float remaining=1;
    constexpr unsigned n=sizeof(x.m)/sizeof(x.m[0]);
    for(unsigned j=0;j<n;j++){
        v.joints[j]=x.m[j];
        v.weights[j]=j+1==n?remaining:x.w[j];
        remaining-=v.weights[j];
    }
}
template<class T> bool readBind(Part& part,IReader* data,unsigned count,unsigned bytes){
    if(count>bytes/sizeof(T))return false;
    part.vertices.resize(count);
    for(auto& v:part.vertices){
        T x;data->r(&x,sizeof(x));
        v.bind={x.P.x,x.P.y,x.P.z,x.N.x,x.N.y,x.N.z,x.u,x.v};
        influence(v,x);
        for(auto joint:v.joints)part.maxJoint=std::max(part.maxJoint,unsigned(joint));
    }
    return true;
}
}
void registerPart(const void* visual,IReader* data,unsigned offset,unsigned length){
    if(!GammaPlayActive||!data||!length)return;
    unsigned bytes=data->find_chunk(OGF_INDICES);
    if(bytes<4)return;
    unsigned indices=data->r_u32();
    if(indices>(bytes-4)/2||offset>indices||length>indices-offset||length%3)return;
    auto part=std::make_shared<Part>();
    part->indices.resize(length);data->advance(2*offset);
    data->r(part->indices.data(),2*length);
    if(data->find_chunk(OGF_TEXTURE)){
        string256 name;data->r_stringZ(name,sizeof(name));
        part->texture=name;part->texture=part->texture.substr(0,part->texture.find(','));
        if(part->texture.find("..")!=std::string::npos||part->texture.size()>220)part->texture.clear();
    }
    bytes=data->find_chunk(OGF_VERTICES);
    if(bytes<8)return;
    unsigned format=data->r_u32(),count=data->r_u32();
    if(!count||count>65536)return;
    bool ok=false;
    switch(format){
    case 1:case OGF_VERTEXFORMAT_FVF_1L:ok=readBind<vertBoned1W>(*part,data,count,bytes-8);break;
    case 2:case OGF_VERTEXFORMAT_FVF_2L:ok=readBind<vertBoned2W>(*part,data,count,bytes-8);break;
    case 3:case OGF_VERTEXFORMAT_FVF_3L:ok=readBind<vertBoned3W>(*part,data,count,bytes-8);break;
    case 4:case OGF_VERTEXFORMAT_FVF_4L:ok=readBind<vertBoned4W>(*part,data,count,bytes-8);break;
    }
    if(!ok||*std::max_element(part->indices.begin(),part->indices.end())>=count)return;
    auto& r=registry();std::lock_guard<std::mutex> guard(r.lock);
    part->key=++r.next;r.parts[visual]=part;
}
void clonePart(const void* target,const void* source){
    if(!GammaPlayActive)return;
    auto& r=registry();std::lock_guard<std::mutex> guard(r.lock);
    auto it=r.parts.find(source);
    if(it!=r.parts.end()){auto ref=it->second;r.parts[target]=ref;}
}
void forgetPart(const void* visual){
    if(!GammaPlayActive)return;
    auto& r=registry();std::lock_guard<std::mutex> guard(r.lock);
    r.parts.erase(visual);
}
bool captureVisual(IRenderVisual* visual,const Fmatrix* transform,BOOL hud,BOOL invisible){
    if(!collecting)return false;
    if(!visual||!transform||invisible||(hud?!collecting->mode.hands:!collecting->mode.characters))return true;
    auto* skeleton=PCKinematics(static_cast<dxRender_Visual*>(visual));
    if(!skeleton)return true;
    unsigned n=skeleton->LL_BoneCount();
    if(!n||n>256)return true;
    skeleton->CalculateBones(TRUE);
    Vec palette[4*256],model[4];
    static_assert(sizeof(model)==sizeof(Fmatrix));
    memcpy(model,transform,sizeof(model));
    for(unsigned i=0;i<n;i++)memcpy(palette+4*i,&skeleton->LL_GetTransform_R(u16(i)),sizeof(Fmatrix));
    for(auto* child:skeleton->children){
        std::shared_ptr<Part> part;
        {
            auto& r=registry();std::lock_guard<std::mutex> guard(r.lock);
            auto it=r.parts.find(child);
            if(it!=r.parts.end())part=it->second;
        }
        if(!part||part->maxJoint>=n)continue;
        SkinDraw draw={part->key,part->vertices.data(),part->indices.data(),unsigned(part->vertices.size()),
            unsigned(part->indices.size()),model,palette,n,part->texture.c_str(),hud!=FALSE};
        collecting->visit(collecting->context,draw);
    }
    return true;
}
void gatherSkins(const Controls& mode,void* context,Visit visit){
    if(!g_pGameLevel||!GammaPlayActive)return;
    Collector collector={mode,context,visit};
    struct Scope {
        ~Scope(){
            collecting=nullptr;
            RImplementation.set_Object(nullptr);RImplementation.set_HUD(FALSE);RImplementation.set_Invisible(FALSE);
            RImplementation.set_Transform(&Fidentity);
        }
    } scope;
    collecting=&collector;
    if(mode.hands&&g_hud)g_hud->Render_Last();
    if(!mode.characters)return;
    CFrustum frustum;
    frustum.CreateFromMatrix(Device.mFullTransform,FRUSTUM_P_LRTB|FRUSTUM_P_FAR);
    xr_vector<ISpatial*> visible;
    g_SpatialSpace->q_frustum(visible,ISpatial_DB::O_ORDERED,STYPE_RENDERABLE,frustum);
    const float range=float(std::min(mode.actorDistance,mode.distance));
    for(auto* s:visible){
        auto& bounds=s->spatial.sphere;
        if(bounds.P.distance_to_sqr(Device.vCameraPosition)>(range+bounds.R)*(range+bounds.R))continue;
        auto* object=s->dcast_Renderable();
        if(!object||!object->renderable.visual||!object->renderable.visual->dcast_PKinematics())continue;
        RImplementation.set_Object(object);
        object->renderable_Render();
    }
}
void readSkin(const char* name){
    if(!name||!*name)return;
    string_path file;sprintf_s(file,"%s.dds",name);
    if(auto* image=FS.r_open("$game_textures$",file)){
        skinTexture(name,(const unsigned char*)image->pointer(),image->length());
        FS.r_close(image);
    }
}
}
