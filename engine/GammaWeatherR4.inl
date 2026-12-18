// Optional GRW3 adapter. Called after the native weather mixer, before the
// rain and render callbacks. No Godot dependency or per-frame file access.
namespace GammaWeatherR4 {
#include "GammaWeatherProfile.inl"
struct Adapter : WeatherProfile {
    bool ready=false,logged=false;
    float start=0;
    Adapter(bool live=false){
        if(live)return;
        ready=read(L"gamma-weather.grw");
        start=Device.fTimeGlobal;
        if(!ready)Msg("! Gamma weather: rejected profile");
    }
    void apply(CEnvDescriptorMixer& e,float& wetness){
        if(!ready)return;
        constexpr float rad=0.01745329252f;
        auto f=[&](int i){return .01f*float(values[i]);};
        auto saturate=[](float n){return n<=0?0.f:n>=1?1.f:n;};
        auto ramp=[&](float n){n=saturate(n);return n*n*(3-2*n);};
        const float seconds=Device.fTimeGlobal-start;
        const bool cycle=values[DayMinutes]>0;
        const float hour=cycle?std::fmod(values[StartHour]+seconds*.4f/values[DayMinutes],24.f):float(values[StartHour]);
        const float phase=values[FrontSeconds]?std::fmod(seconds/values[FrontSeconds],1.f):0.f;
        const float front=ramp((phase-.10f)/.17f)*ramp((.54f-phase)/.20f);
        const float rain=ramp((phase-.17f)/.13f)*ramp((.49f-phase)/.11f);
        const float orbit=cycle?(hour-6)*15*rad:0.f;
        const float altitude=cycle?std::sin(orbit):1.f;
        const bool moon=altitude<0.f;
        const float day=ramp((altitude+.18f)/.41f);
        const float ambient=f(NightSky)+(1.f-f(NightSky))*day;
        const float yaw=values[Azimuth]*rad+orbit+(moon?180*rad:0.f);
        const float pitch=(std::max)(.004f,std::abs(altitude)*values[Elevation]*rad);
        const float direct=(moon?f(MoonPower):f(Intensity))*ramp(std::abs(altitude)/.26f);
        e.sun_dir.set(-std::sin(yaw)*std::cos(pitch),-std::sin(pitch),-std::cos(yaw)*std::cos(pitch));
        e.sun_color.set(moon?.48f:f(Red),moon?.67f:f(Green),moon?1.f:f(Blue)).mul(direct);
        e.ambient.mul(ambient*f(Ambient));
        e.hemi_color.x*=ambient;e.hemi_color.y*=ambient;e.hemi_color.z*=ambient;
        e.sky_color.mul(ambient);
        e.clouds_color.w=saturate(f(Cloud)+(f(CloudPeak)-f(Cloud))*front);
        e.m_fSunShaftsIntensity=f(Shafts)*direct;
        e.wind_direction=values[Heading]*rad;
        e.wind_velocity=f(Speed)*10.f*(1.f+.35f*f(Gusts)*std::sin(seconds*1.13f));
        e.rain_density=saturate(f(Rain)+(f(RainPeak)-f(Rain))*rain+.25f*f(Drizzle));
        const float mist=f(Mist)*(1.f+.6f*front);
        // R4's linear fog distances approximate the Horizon extinction curve.
        e.fog_density=saturate(.36f*mist+.18f*f(Haze));
        e.fog_distance=(std::max)(12.f,e.far_plane/(1.f+1.15f*f(Haze)+.48f*mist));
        e.fog_near=(1.f-e.fog_density)*.85f*e.fog_distance;
        e.fog_far=.99f*e.fog_distance;
        e.fog_color.set(f(FogRed),f(FogGreen),f(FogBlue)).mul(.62f*ambient);
        e.lowland_fog_height=float(values[SeaLevel]);
        // Horizon extinction is per metre. The R4 height shader integrates
        // distance * height below the ceiling, so its coefficient is per m².
        const float column=(std::max)(1.f,std::abs(e.lowland_fog_height));
        e.lowland_fog_density=(.00255f*mist+.00115f*f(Bank))/column;
        if(!logged){
            wetness=f(Wet);
            Msg("* Gamma weather: GRW3 mist %d haze %d rain %d shafts %d",values[Mist],values[Haze],values[Rain],values[Shafts]);
            logged=true;
        }
    }
};
static void update(CEnvDescriptorMixer* env,float& wetness){
    if(GammaPlayActive&&env&&g_pGameLevel){
        static Adapter live(true);
        int next[WeatherProfile::Count]{};
        auto* host=GammaPlayActive;
        if(!host->profile(host->self,next,WeatherProfile::Count)){
            live.ready=false;
            return;
        }
        for(int i=0;i<WeatherProfile::Count;i++)
            if(next[i]<WeatherProfile::schema[i][0]||next[i]>WeatherProfile::schema[i][1])return;
        if(!live.ready||memcmp(live.values,next,sizeof(next))){
            if(!live.ready||live.values[WeatherProfile::StartHour]!=next[WeatherProfile::StartHour])
                live.start=Device.fTimeGlobal;
            live.ready=true;
            live.logged=false;
            std::copy_n(next,WeatherProfile::Count,live.values);
        }
        live.apply(*env,wetness);
        return;
    }
    static const bool enabled=strstr(Core.Params,"-gamma_godot_weather")!=nullptr;
    if(enabled&&env&&g_pGameLevel){
        static Adapter profile;
        profile.apply(*env,wetness);
    }
}
}
