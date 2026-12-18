// Owned by the active CLevel. All mutations run on the xrGame thread.
namespace GammaPlayLights {
#define FIELD(name,lo,hi,a,b,c,d,e) name,
enum Setting {
#include "GammaWeather.inc"
    Count
};
#undef FIELD
struct Rig {
    ref_light sources[5];
    float start=0;
    int hour=-1;
    unsigned active=0;
    bool shadows=true;

    void drop(unsigned i){
        auto& light=sources[i];
        if(light){light->set_active(false);light.destroy();}
    }
    void clear(){
        for(unsigned i=0;i<5;i++)drop(i);
        active=0;
        hour=-1;
    }
    void apply(int* v){
        if(v[StartHour]!=hour){
            start=Device.fTimeGlobal;
            hour=v[StartHour];
        }
        float solar=float(hour);
        if(v[DayMinutes]>0)
            solar=std::fmod(hour+(Device.fTimeGlobal-start)*.4f/v[DayMinutes],24.f);
        const float night=(std::clamp)((std::abs(solar-12.f)-5.5f),0.f,1.f);
        active=0;
        for(unsigned i=0;i<5;i++){
            const bool beam=i==4;
            const int base=beam?BeamX:LampX+int(i)*8;
            const int power=v[beam?BeamPower:base+7];
            const float scale=.01f*std::abs(power)*(power<0?night:1.f);
            if(scale<=.001f){drop(i);continue;}
            auto& light=sources[i];
            if(!light){
                light=::Render->light_create();
                light->set_type(beam?IRender_Light::SPOT:IRender_Light::POINT);
                light->set_moveable(true);
            }
            Fvector pos;
            pos.set(.1f*v[base],.1f*v[base+1],.1f*v[base+2]);
            light->set_position(pos);
            light->set_shadow(shadows);
            if(beam){
                const float yaw=deg2rad(float(v[BeamYaw])), tilt=deg2rad(float(v[BeamTilt]));
                Fvector axis,right;
                axis.set(std::sin(yaw)*std::cos(tilt),-std::sin(tilt),std::cos(yaw)*std::cos(tilt));
                right.set(std::cos(yaw),0.f,-std::sin(yaw));
                light->set_rotation(axis,right);
                light->set_range((std::max)(.5f,.1f*v[BeamLength]));
                light->set_cone((std::clamp)(2.f*std::atan2(float(v[BeamWidth]),float(v[BeamLength])),.06f,2.09f));
                light->set_color(.01f*v[SkyRed]*scale,.01f*v[SkyGreen]*scale,.01f*v[SkyBlue]*scale);
                light->set_volumetric(shadows);
                light->set_volumetric_quality(.65f);
                light->set_volumetric_distance(1.f);
                light->set_volumetric_intensity(scale);
            }else{
                light->set_range((std::max)(.5f,.1f*v[base+3]));
                light->set_color(.01f*v[base+4]*scale,.01f*v[base+5]*scale,.01f*v[base+6]*scale);
            }
            light->set_active(true);
            if(light->get_active())active|=1u<<i;
        }
    }
};
static Rig rig;
static int status(lua_State* vm){
    if(lua_isboolean(vm,1))rig.shadows=lua_toboolean(vm,1)!=0;
    lua_pushinteger(vm,rig.active);
    return 1;
}
static void tick(){
    int values[Count]{};
    auto* host=GammaPlayActive;
    if(!host->profile(host->self,values,Count)){
        if(rig.hour!=-1)rig.clear();
        return;
    }
    static const int bounds[Count][2]={
#define FIELD(name,lo,hi,a,b,c,d,e) {lo,hi},
#include "GammaWeather.inc"
#undef FIELD
    };
    for(unsigned i=0;i<Count;i++)
        if(values[i]<bounds[i][0]||values[i]>bounds[i][1])return;
    rig.apply(values);
}
}
void GammaPlayReleaseLights(){GammaPlayLights::rig.clear();}
