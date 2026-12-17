#include "GammaLightsR4.h"
#include "../xrCDB/GammaAtlas.h"
#include "xrLevel.h"
#include "_d3d_extensions.h"
namespace GammaLightsR4 {
static GammaLighting::Grid grid;
static GammaLighting::Selection previous;
static ref_light lamps[GammaLighting::Grid::capacity];
static void clear(){
    for(auto& lamp:lamps)if(lamp){lamp->set_active(false);lamp.destroy();}
    grid={};previous={};
}
static void open(IGame_Level& level){
    clear();
    if(auto* input=FS.r_open("$level$","gamma.lights")){
        if(!GammaLighting::parseR4(grid,(const char*)input->pointer(),input->length()))
            Msg("! Gamma: invalid gamma.lights");
        FS.r_close(input);
    }
    const auto* atlas=GammaAtlas::current(level.ObjectSpace.GetStaticModel());
    if(!atlas||atlas->count!=GammaAtlas::capacity)return;
    const auto initial=grid.count;
    // Additional lights use the same capped, hysteretic shadow selection
    // as SDK-authored points. Do not load a second directional light.
    for(unsigned i=GammaAtlas::Underpass;i<atlas->count;++i){
        const auto& region=atlas->zones[i];
        string_path path;sprintf_s(path,"%s\\level",region.name);
        auto* file=FS.r_open("$game_levels$",path);
        if(!file)continue;
        if(auto* chunk=file->open_chunk(fsL_LIGHT_DYNAMIC)){
            while(chunk->elapsed()>=sizeof(Flight)+4&&grid.count<grid.capacity){
                Flight src{};chunk->r_u32();chunk->r(&src,sizeof src);
                if(src.type==3||src.range<=.05f)continue;
                auto p=region.global(src.position);
                const auto& c=src.diffuse;
                float peak=std::max({c.r,c.g,c.b});
                if(!(peak>.001f))continue;
                grid.add({p.x,p.y,p.z,std::clamp(src.range,1.f,45.f),
                    std::max(0.f,c.r/peak),std::max(0.f,c.g/peak),std::max(0.f,c.b/peak),
                    std::min(6.f,peak)});
            }
            chunk->close();
        }
        FS.r_close(file);
    }
    Msg("* Gamma indoor: %u point lights, shadow budget %u",grid.count-initial,GammaLighting::Selection::maxShadow);
}
static void update(const Fvector& eye){
    if(!grid.count)return;
    auto next=previous.next(grid,eye.x,eye.y,eye.z);
    for(unsigned i=0;i<grid.count;i++){
        auto& lamp=lamps[i];
        if(!next.active.has(i)){
            if(previous.active.has(i)&&lamp)lamp->set_active(false);
            continue;
        }
        const auto& p=grid.points[i];
        if(!lamp){
            lamp=::Render->light_create();
            if(!lamp)continue;
            lamp->set_type(IRender_Light::POINT);
            lamp->set_position(Fvector{p.x,p.y,p.z});
            lamp->set_range(p.radius);
            auto rgb=[&](float c){return GammaLighting::encodeChannel(c*p.power);};
            lamp->set_color(rgb(p.red),rgb(p.green),rgb(p.blue));
            lamp->set_volumetric_quality(.5f);
            lamp->set_volumetric_distance(1.f);
            lamp->set_volumetric_intensity(.32f);
        }
        const bool shadow=next.shadow.has(i);
        if(!lamp->get_active()||shadow!=previous.shadow.has(i)){
            lamp->set_shadow(shadow);lamp->set_volumetric(shadow);
        }
        if(!lamp->get_active())lamp->set_active(true);
    }
    previous=next;
}
}
