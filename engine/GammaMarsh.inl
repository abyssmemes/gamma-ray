// Optional Horizon exhibit. Keep project settings and the normal free camera
// untouched. Coordinates below are local to the landing in examples/marsh.mjs.
struct MarshTour {
    bool enabled=false;
    int choice=0,clock=0;
    float mix[6]{1},last=-1,hour=9,stormAge=0,windDistance=0;
    float retained=-1,wetTime=-1;
    float windScale()const{
        return mix[0]+.92f*mix[1]+.78f*mix[2]+1.55f*mix[3]+.35f*mix[4]+2.47f*mix[5];
    }
    static constexpr const wchar_t* names[]={L"Профиль",L"Ясно",L"Морось",L"Дождь",L"Туман",L"Гроза"};
    static bool inside(double x,double z){
        if(z>=-6.2&&z<=.32&&std::abs(x)<=3.38)return true;
        return z>=.30&&z<=2.14&&x>=-1.74&&x<=-1.05;
    }
    void walk(Camera& eye,double oldX,double oldZ){
        const double c=std::cos(.14),s=std::sin(.14);
        double u=(oldX+74)*c-(oldZ+780)*s,v=(oldX+74)*s+(oldZ+780)*c;
        double x=(eye.x+74)*c-(eye.z+780)*s,z=(eye.x+74)*s+(eye.z+780)*c;
        // Project the two axes separately so we can follow the shoreline.
        if(inside(x,v))u=x;
        if(inside(u,z))v=z;
        eye.x=-74+u*c+v*s;eye.z=-780+v*c-u*s;
        eye.y=1.78f+.05f*std::clamp(float(v-.18)*2,0.f,1.f);
    }
    void tick(float time){
        const float dt=last<0?0:std::clamp(time-last,0.f,.1f);
        last=time;
        for(int i=0;i<6;i++){
            mix[i]+=((choice==i?1.f:0.f)-mix[i])*(1-std::exp(-dt*1.65f));
            if(mix[i]<.0001f)mix[i]=0;
        }
        windDistance+=dt*windScale();
        stormAge=choice==5?stormAge+dt:0;
        constexpr float hours[]={0,6.4f,12,17.6f,0};
        if(clock){
            float delta=std::remainder(hours[clock]-hour,24.f);
            hour+=std::clamp(delta,-dt*3,dt*3);
        }else hour+=dt/18;
        if(hour<0)hour+=24;
        if(hour>=24)hour-=24;
    }
    float flash()const{
        // Slow, single-peaked sheet lightning. Only the explicit storm mode
        // uses it. A profile rain front never enables flashes.
        if(choice!=5)return 0;
        float d=std::remainder(stormAge-3.5f,10.7f);
        return std::exp(-d*d*(d<0?32.f:5.f))*mix[5];
    }
    template<class Data> void apply(Data& d){
        auto blend=[&](float base,float clear,float drizzle,float rain,float fog,float storm){
            return base*mix[0]+clear*mix[1]+drizzle*mix[2]+rain*mix[3]+fog*mix[4]+storm*mix[5];
        };
        d.rates.x=blend(d.rates.x,0,0,.87f,0,1);
        d.rates.y=blend(d.rates.y,0,.91f,.32f,.12f,.47f);
        d.rates.z=blend(d.rates.z,.74f,.45f,.36f,.22f,.88f);
        d.climate.z=blend(d.climate.z,.23f,.84f,.97f,.91f,1);
        // Wet quickly, then dry over tens of seconds. Only advance once
        // per simulation time, even when the film takes four sub-samples.
        const float target=blend(d.climate.y,.36f,.83f,1,.88f,1);
        const float dt=std::clamp(last-wetTime,0.f,.25f);
        if(retained<0)retained=target;
        const float drying=.009f+.043f*d.cycle.x*(1-d.climate.z)+.008f*windScale();
        const float rate=target>retained?.38f+1.1f*d.rates.x:drying;
        retained+=(target-retained)*(1-std::exp(-dt*rate));
        wetTime=last;
        d.climate.y=retained;
        d.fog.x*=blend(1,.53f,1,1.31f,2.9f,1.55f);
        d.fog.y*=blend(1,.40f,1.12f,1.37f,3.3f,1.6f);
        d.water.z*=blend(1,.31f,.92f,1,1.75f,1.12f);
        d.water.w*=blend(1,.54f,1,1.71f,.49f,2.15f);
        d.water.y=blend(d.water.y,.23f,.71f,.87f,.80f,.95f);
        float wind=windScale();
        d.wind.x*=wind;d.wind.y*=wind;
        float flashLight=flash();
        float sky=blend(1,1.12f,.86f,.68f,.82f,.48f);
        d.skyScale.x=d.skyScale.x*sky+.84f*flashLight;
        d.skyScale.y=d.skyScale.y*sky+1.06f*flashLight;
        d.skyScale.z=d.skyScale.z*sky+1.48f*flashLight;
        d.solar.w=d.solar.w*sky+1.4f*flashLight;
        d.marsh={1,flashLight,(1-d.rates.x)*(1-.66f*d.rates.y)*(.65f+.35f*d.cycle.y),windDistance/wind};
    }
};
static MarshTour tour;
