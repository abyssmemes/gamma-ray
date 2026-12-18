// Read the level before the legacy loader creates any visuals or materials.
// No references into the archive survive the call.
#include "GammaLevel12.h"
#include "GammaDetail12.h"
#include <memory>
#include "../../xrEngine/Environment.h"
#include "../../xrEngine/GammaPlay.h"
namespace GammaPostR4 {
extern "C" int __cdecl GammaHorizonOptionsV1(const int*,unsigned,char*,unsigned);
}
namespace GammaFrame12 {
bool drawLevel12();
static std::unique_ptr<GammaDetail12::Field> plants;
GammaDetail12::Field* groundCover(){return plants.get();}
static void releaseCover(){
    plants.reset();
    if(GammaPlayActive)GammaPlayActive->coverDraws=GammaPlayActive->coverInstances=0;
}
static GammaLevel12::Bytes contents(IReader* data){
    if(!data||data->length()<=0||data->tell()<0||data->tell()>data->length())return {};
    return {static_cast<const u8*>(data->pointer())-data->tell(),size_t(data->length())};
}
static bool prepareLevel(IReader* fs){
    auto* file=FS.r_open("$level$","level.geom");
    if(!file)return false;
    GammaLevel12::Layout layout;
    GammaLevel12::Level level;
    const bool ok=layout.parse(contents(file))&&level.parse(contents(fs),layout,false);
    if(ok&&FS.exist("$level$","level.details")){
        if(auto* details=FS.r_open("$level$","level.details")){
            auto field=std::make_unique<GammaDetail12::Field>();
            if(field->init(contents(details),layout,level)){
                Msg("* GRE cover: %u species, %u slots, %u terrain triangles",unsigned(field->species.size()),unsigned(field->slots.size()),unsigned(field->triangles.size()));
                plants=std::move(field);
            }else Msg("! GRE cover: unsupported field or no terrain");
            FS.r_close(details);
        }
    }
    FS.r_close(file);
    if(!ok){Msg("! GRE: unsupported static level data, using compatibility renderer");return false;}
    for(unsigned i=0;i<level.materials.size();++i){
        const auto& mat=level.materials[i];
        material(i,mat.shader.c_str(),mat.texture.c_str());
    }
    if(plants)plants->bind();
    for(const auto& m:level.meshes)mesh(m);
    Msg("* GRE Frame12: decoded %u static meshes and %u materials before legacy visual creation",
        unsigned(level.meshes.size()),unsigned(level.materials.size()));
    return true;
}
static bool loadGeometry(GammaLevel12::Bytes data){
    GammaLevel12::Layout layout;
    if(!layout.parse(data))return false;
    std::vector<Vertex> decoded;
    for(unsigned i=0;i<layout.vb.size();++i){
        if(!GammaLevel12::Layout::unpack(layout.vb[i],decoded))return false;
        vertices(i,decoded.data(),unsigned(decoded.size()));
    }
    std::vector<u16> decodedIndices;
    for(unsigned i=0;i<layout.ib.size();++i){
        const auto& span=layout.ib[i];
        decodedIndices.resize(span.n/2);
        std::memcpy(decodedIndices.data(),span.p,span.n);
        indices(i,decodedIndices.data(),unsigned(decodedIndices.size()));
    }
    return true;
}
void loadSky(){
    for(int j=0;j<2;j++){
        auto* active=g_pGamePersistent->Environment().Current[j];
        if(!active||!active->sky_texture_name.size())continue;
        string_path skyName;sprintf_s(skyName,"%s.dds",active->sky_texture_name.c_str());
        if(auto* image=FS.r_open("$game_textures$",skyName)){
            skyTexture(j,(const unsigned char*)image->pointer(),image->length());
            FS.r_close(image);
        }
    }
}
bool loadLevel(){
    auto* src=FS.r_open("$level$","level.geom");
    if(!src)return false;
    const bool ok=loadGeometry(contents(src));
    FS.r_close(src);
    if(!ok)return false;
    loadSky();
    for(unsigned id=1;id<materials();id++){
        auto* name=textureName(id);
        if(!name||!*name)continue;
        string_path file;sprintf_s(file,"%s.dds",name);
        auto* tex=FS.r_open("$level$",file);
        if(!tex)tex=FS.r_open("$game_textures$",file);
        if(tex){
            texture(id,(const unsigned char*)tex->pointer(),tex->length());
            FS.r_close(tex);
        }
    }
    return true;
}
}
