// Extract readable OGF bind data while the model pool still owns the stream.
// Instances share it independently of the legacy GPU buffers.
#include "../xrRender/SkeletonCustom.h"
#include "../../xrEngine/CustomHUD.h"
#include <memory>
#include <mutex>
#include <unordered_map>
#include "../xrRender/FVisual.h"
namespace GammaLevelResidency {bool deferred();}
namespace GammaFrame12 {
namespace {
// Keep one compatibility buffer pair per OGF, shared across the model pool.
// Restoring a clone first must also work if its source has never been drawn.
struct LegacyMesh final:IRender_Mesh {
    ~LegacyMesh() override{
        HW.stats_manager.decrement_stats_vb(p_rm_Vertices);
        HW.stats_manager.decrement_stats_ib(p_rm_Indices);
    }
};
void copyBuffers(IRender_Mesh& to,const IRender_Mesh& from){
    VERIFY(!to.p_rm_Vertices&&!to.p_rm_Indices);
    to.p_rm_Vertices=from.p_rm_Vertices;to.p_rm_Vertices->AddRef();
    to.p_rm_Indices=from.p_rm_Indices;to.p_rm_Indices->AddRef();
    to.rm_geom=from.rm_geom;
}
struct Part {
    std::unique_ptr<LegacyMesh> compatibility;
    unsigned long long key=0;
    std::vector<SkinVertex> vertices;
    std::vector<unsigned short> indices;
    std::string texture;
    unsigned maxJoint=0;
};
struct SkinMaterial {
    std::string shader,textures;
    int weights;
};
struct Registry {
    std::unordered_map<dxRender_Visual*,std::shared_ptr<SkinMaterial>> pending;
    std::mutex lock;
    std::unordered_map<const void*,std::shared_ptr<Part>> parts;
    unsigned long long next=0;
    unsigned deferred=0,restored=0,reused=0;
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
// Keep the resolved shader name after visual overrides, and the exact
// skinning permutation. The native path reads albedo from the OGF itself.
bool deferSkinMaterial(dxRender_Visual* visual,const char* shader,const char* textures,int weights){
    if(!GammaLevelResidency::deferred()||weights<0||weights>4||visual->shader)return false;
    auto& r=registry();std::lock_guard<std::mutex> guard(r.lock);
    r.pending[visual]=std::make_shared<SkinMaterial>(SkinMaterial{shader,textures,weights});
    return true;
}
void restoreSkinMaterials(){
    if(!GammaPlayActive)return;
    auto& r=registry();std::lock_guard<std::mutex> guard(r.lock);
    if(r.pending.empty())return;
    const auto saved=RImplementation.m_skinning;
    unsigned restored=0;
    for(auto& entry:r.pending){
        if(entry.first->shader)continue;
        const auto& m=*entry.second;
        RImplementation.shader_option_skinning(m.weights);
        entry.first->shader.create(m.shader.c_str(),m.textures.c_str());
        ++restored;
    }
    RImplementation.shader_option_skinning(saved);
    Msg("* GRE skin materials restored=%u",restored);
    r.pending.clear();
}
bool deferSkin(){
    if(!GammaLevelResidency::deferred())return false;
    auto& r=registry();std::lock_guard<std::mutex> guard(r.lock);
    ++r.deferred;
    return true;
}
bool shareSkin(Fvisual& visual,bool save){
    auto& r=registry();std::lock_guard<std::mutex> guard(r.lock);
    const auto found=r.parts.find(&visual);
    if(save)++r.restored;
    if(found==r.parts.end())return false;
    auto& mesh=found->second->compatibility;
    if(save){
        if(!mesh){
            mesh=std::make_unique<LegacyMesh>();
            copyBuffers(*mesh,visual);
        }
    }else if(mesh){
        copyBuffers(visual,*mesh);
        ++r.reused;
        return true;
    }
    return false;
}
void reportSkins(const char* stage,bool reset){
    auto& r=registry();std::lock_guard<std::mutex> guard(r.lock);
    if(!r.pending.empty())Msg("* GRE skin materials %s pending=%u",stage,unsigned(r.pending.size()));
    if(r.deferred||r.restored||r.reused)
        Msg("* GRE skin buffers %s deferred=%u restored=%u reused=%u",stage,r.deferred,r.restored,r.reused);
    if(reset)r.deferred=r.restored=r.reused=0;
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
void clonePart(Fvisual* target,Fvisual* source){
    if(!GammaPlayActive)return;
    auto& r=registry();std::lock_guard<std::mutex> guard(r.lock);
    auto mat=r.pending.find(source);
    if(mat!=r.pending.end()){auto ref=mat->second;r.pending[target]=ref;}
    auto it=r.parts.find(source);
    if(it!=r.parts.end()){auto ref=it->second;r.parts[target]=ref;}
}
void forgetPart(Fvisual* visual){
    if(!GammaPlayActive)return;
    auto& r=registry();std::lock_guard<std::mutex> guard(r.lock);
    r.pending.erase(visual);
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
