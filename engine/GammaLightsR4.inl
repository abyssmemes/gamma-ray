#include "GammaLightsR4.h"
namespace GammaLightsR4 {
static GammaLighting::Grid grid;
static GammaLighting::Selection previous;
static ref_light lamps[GammaLighting::Grid::capacity];
static void clear(){
    for(auto& lamp:lamps)if(lamp){lamp->set_active(false);lamp.destroy();}
    grid={};previous={};
}
static void open(){
    clear();
    if(auto* input=FS.r_open("$level$","gamma.lights")){
        if(!GammaLighting::parseR4(grid,(const char*)input->pointer(),input->length()))
            Msg("! Gamma: invalid gamma.lights");
        FS.r_close(input);
    }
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
