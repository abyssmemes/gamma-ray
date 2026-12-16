// Optional Horizon exhibit. Keep project settings and the normal free camera
// untouched. Coordinates below are local to the landing in examples/marsh.mjs.
struct MarshTour {
    bool enabled=false;
    int choice=0,clock=0;
    float mix[6]{1},last=-1,hour=9,stormAge=0,windDistance=0;
    float retained=-1,wetTime=-1,sheltered=-1;
    bool showcase=false,scout=false,lampFocus=false;
    float focusMix=0;
    static constexpr int frontPeriod=36;
    bool fastFront=false;
    float frontAge=0,leadingCloud=0;
    float focusDistance=0,blurRadius=0,showTime=0;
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
    // Director for the three-minute Marsh take. Metres in the walker's
    // shoreline frame, then eye height, angles in degrees and lens settings.
    // Monotone Hermite joins pass through the marks without overshooting.
    static constexpr int duration=180;
    void direct(Camera& eye,float second){
        struct Mark{float t,u,v,y,yaw,pitch,fov,focusM,blur,solarHour;};
        static constexpr Mark track[]={
            {  0, .18f,-3.60f,1.56f,-14, -3,54, 8,0, 6.12f},
            {  8,-.26f,-2.04f,1.66f, -6, -4,55, 8,0, 7.05f},
            { 16, .00f,-.18f,1.78f,  8, -6,65, 8,0, 8.65f},
            { 22, .22f,-.04f,1.72f,  5, -5,61, 8,0, 9.05f},
            { 30,-.48f,-.18f,1.65f,-16,  1,41, 4,0, 9.50f},
            { 36,-1.27f, .19f,1.63f,-12, -1,36, 4,0, 9.86f},
            { 43,-1.32f,1.18f,1.48f, 14, -8,36, 4,0,10.30f},
            { 49,-1.30f,1.61f,1.28f, 26, -9,28, 3,0,10.71f},
            { 54,-1.28f, .20f,1.52f, 29, -8,41, 4,0,11.04f},
            { 62, .78f,-.20f,1.67f, 37, -4,44, 4,0,11.70f},
            { 68,1.49f, .07f,1.63f, 40, -6,34, 3,0,12.32f},
            { 76,1.10f,-.08f,1.52f, 30,-12,39, 4,0,12.95f},
            { 85, .04f,-.12f,1.44f,  9,-23,42, 4,0,13.72f},
            { 92,-.32f, .04f,1.47f,  2,-32,40, 3,0,14.29f},
            {100,-.64f,-.10f,1.57f,-24,-36,49, 3,0,15.22f},
            {107,-1.30f, .16f,1.68f,-20,-22,51, 3,0,16.37f},
            {115,-1.38f, .80f,1.68f, -6, -6,48, 4,0,17.33f},
            {121,-1.30f,1.12f,1.59f, -3, -7,37, 2,0,17.95f},
            {128,-1.13f,1.48f,1.49f,-12, -7,24, 1.4f,0,18.91f},
            {135,-1.09f,1.58f,1.47f,-18, -8,21, 1.3f,0,20.13f},
            {141,-1.24f,1.34f,1.56f, -8,-11,28, 1.5f,0,21.70f},
            {150,-1.36f, .12f,1.64f,  3,-12,50, 3,0,24.14f},
            {158,-.49f,-.58f,1.72f, 16, -4,54, 6,0,27.78f},
            {165, .42f,-1.40f,1.67f, 20,  0,51, 6,0,29.94f},
            {173, .25f,-.73f,1.70f, 14, -4,54, 8,0,31.36f},
            {180, .00f, .00f,1.78f,  8, -6.59f,66.85f, 8,0,33.00f}
        };
        constexpr int lastKey=int(sizeof track/sizeof track[0])-1;
        float s=std::clamp(second,0.f,float(duration));
        int i=0;
        while(i+1<lastKey&&track[i+1].t<s)++i;
        const float dt=track[i+1].t-track[i].t,f=(s-track[i].t)/dt;
        auto value=[&](float Mark::*field){
            auto speed=[&](int k){return (track[k+1].*field-track[k].*field)/(track[k+1].t-track[k].t);};
            auto tangent=[&](int k){
                if(k==0||k==lastKey)return 0.f;
                float a=speed(k-1),b=speed(k);
                return a*b>0?2*a*b/(a+b):0.f;
            };
            float a=track[i].*field,b=track[i+1].*field;
            return a+(b-a)*f*f*(3-2*f)+dt*f*(1-f)*((1-f)*tangent(i)-f*tangent(i+1));
        };
        const double u=value(&Mark::u),v=value(&Mark::v);
        check(inside(u,v),"showcase left walkable shore");
        eye.x=-74+u*std::cos(.14)+v*std::sin(.14);
        eye.z=-780+v*std::cos(.14)-u*std::sin(.14);
        eye.y=value(&Mark::y);
        constexpr float rad=.01745329252f;
        eye.yaw=value(&Mark::yaw)*rad;
        eye.pitch=value(&Mark::pitch)*rad;
        eye.lens=std::tan(.5f*rad*value(&Mark::fov));
        focusDistance=value(&Mark::focusM);blurRadius=value(&Mark::blur);
        if(s>=42&&s<56){
            const float rise=std::clamp((s-42)/4.f,0.f,1.f),fall=std::clamp((56-s)/4.f,0.f,1.f);
            blurRadius=5*rise*fall;focusDistance=3.1f;
        }
        showTime=s;hour=std::fmod(value(&Mark::solarHour),24.f);
        choice=s<21?0:s<61?1:s<69?4:s<87?2:s<104?3:s<113?2:s<137?1:s<146?2:s<165?1:0;
    }
    void tick(float time){
        const float dt=last<0?0:std::clamp(time-last,0.f,.1f);
        last=time;
        float goal[6]{},ceiling=0;
        if(fastFront){
            // Clouds arrive before precipitation. Let the rain stop while
            // the bank is still in shade. Never select the lightning preset.
            frontAge=std::fmod(frontAge+dt,float(frontPeriod));
            auto ramp=[&](float a,float b){
                float u=std::clamp((frontAge-a)/(b-a),0.f,1.f);
                return u*u*(3-2*u);
            };
            ceiling=ramp(3,12)*(1-ramp(23,33));
            float damp=ramp(9,13)*(1-ramp(22,26));
            float rain=ramp(13,17)*(1-ramp(19,23));
            goal[1]=1-damp;goal[2]=damp-rain;goal[3]=rain;
        }else goal[choice]=1;
        const float follow=1-std::exp(-dt*1.65f);
        leadingCloud+=(ceiling-leadingCloud)*follow;
        for(int i=0;i<6;i++){
            mix[i]+=(goal[i]-mix[i])*follow;
            if(mix[i]<.0001f)mix[i]=0;
        }
        windDistance+=dt*windScale();
        stormAge=choice==5?stormAge+dt:0;
        if(showcase)return; // solar time is sampled from the camera track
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
        d.climate.z=std::max(d.climate.z,.81f*leadingCloud);
        // Wet quickly, then dry over tens of seconds. Only advance once
        // per simulation time, even when the film takes four sub-samples.
        const float target=blend(d.climate.y,.36f,.83f,1,.88f,1);
        const float dt=std::clamp(last-wetTime,0.f,.25f);
        if(retained<0)retained=target;
        const float drying=.009f+.043f*d.cycle.x*(1-d.climate.z)+.008f*windScale();
        const float rate=target>retained?.38f+1.1f*d.rates.x:drying;
        retained+=(target-retained)*(1-std::exp(-dt*rate));
        // A second reservoir receives mostly drifting mist. It dries more
        // slowly in shade. The material resolves exposure at each fragment.
        const float seep=.12f+.19f*d.rates.y+.095f*d.rates.x;
        if(sheltered<0)sheltered=target*.24f;
        sheltered+=(seep-sheltered)*(1-std::exp(-dt*(seep>sheltered?.19f:.58f*drying)));
        d.optics={focusDistance,blurRadius,std::min(retained,sheltered),0};
        // More airborne pollen on warm dry days, with the profile as a floor.
        d.climate.x=std::max(d.climate.x,(showcase?.84f:.52f)*mix[1]*d.cycle.x);
        wetTime=last;
        d.climate.y=retained;
        d.fog.x*=blend(1,.53f,1,1.31f,2.9f,1.55f);
        d.fog.y*=blend(1,.40f,1.12f,1.37f,3.3f,1.6f);
        d.water.z*=blend(1,.31f,.92f,1,1.75f,1.12f);
        d.water.w*=blend(1,.54f,1,1.71f,.49f,2.15f);
        d.water.y=blend(d.water.y,.23f,.71f,.87f,.80f,.95f);
        d.water.y=std::max(d.water.y,.72f*leadingCloud);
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
