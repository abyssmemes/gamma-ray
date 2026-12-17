// Optional Horizon exhibit. Keep project settings and the normal free camera
// untouched. Coordinates below are local to the landing in examples/marsh.mjs.
static bool underground=false;
// Shared metres in the pump house. +Z points from the shore into the
// doorway, +X along the dogleg. The two cells overlap at the upper landing.
struct Passage {
    static inline bool enabled=false;
    static constexpr double angle=3.141592653589793+.14;
    static constexpr float floorShift=3.70f-.26f;
    static constexpr double c=-.9902159962126371,s=-.1395431146442365;
    struct Point {double x,z;};
    static Point local(double x,double z,bool below){
        x+=74;z+=780;
        return below?Point{x+6.8,z+15}:Point{x*c-z*s,x*s+z*c};
    }
    static Point world(Point p,bool below){
        return below?Point{p.x-80.8,p.z-795}:Point{-74+p.x*c+p.z*s,-780+p.z*c-p.x*s};
    }
    static bool inside(double x,double z){
        if(z<2.98)return z>=-.32&&std::abs(x)<=3.38;
        if(z<=5.34)return x>=-.51&&x<=.64;
        if(z<=6.66)return x>=-.66&&x<=7.46;
        if(z<15.32)return std::abs(x-6.8)<=.56;
        double u=x-6.8,v=z-15;
        if(std::abs(u)>1.85||v>31.15||(v>28.99&&std::abs(u)>1.2))return false;
        if(v>9.94&&v<19.51&&(u<-.84||(std::abs(u-1.16)<.21&&(v<14.84||v>16.66))))return false;
        return true;
    }
    static void constrain(Camera& eye,double oldX,double oldZ,bool below){
        Point a=local(oldX,oldZ,below),b=local(eye.x,eye.z,below);
        // Resolve motion per axis, including the narrow route onto the jetty.
        auto fits=[](double x,double z){
            return inside(x,z)||(z<=-.30&&z>=-2.14&&x>=1.05&&x<=1.74);
        };
        if(fits(b.x,a.z))a.x=b.x;
        if(fits(a.x,b.z))a.z=b.z;
        auto pos=world(a,below);
        eye.x=pos.x;eye.z=pos.z;
        if(below){
            double v=a.z-15;
            // Smooth camera ramp along the twenty 18 cm treads.
            eye.y=1.88f+.18f*std::clamp(float(-v/.34),0.f,20.f);
            if(v>9&&v<20&&a.x<7.9)eye.y-=.10f;
            eye.y+=.18f*std::clamp(float((v-28.98)/.34),0.f,8.f);
        }else eye.y=1.78f+.05f*std::clamp(float(-a.z-.18)*2,0.f,1.f)
                +.26f*std::clamp(float(a.z-1.85)*1.65f,0.f,1.f);
    }
    static bool crosses(Point p,bool below){
        return p.z>=5.3&&p.z<=6.7&&(below?p.x<3.18:p.x>3.62);
    }
    static inline int hint=0;
};

struct VaultEvents {
    bool firing=false,shot=false;
    // Fixed pipe joints above the flooded bay. Rendering and sound share
    // world positions and timestamps, independent of camera and frame rate.
    struct Leak {float x,z,period,delay,strength;};
    static constexpr Leak leaks[]={
        {-.62f,12.43f,1.84f,.19f,.56f},{.46f,15.07f,2.41f,.82f,.48f},
        {-.46f,17.69f,2.79f,1.33f,.62f}};
    // Relative to the pump house datum, in metres. The arc can retrigger
    // only once per contact. Rendering, positional sound and FX use this clock.
    static constexpr Vec arc{1.09f,2.38f,17.86f};
    float arcAge=10,arcPower=0;
    bool crack=false;
    float lastTick=-1;
    unsigned drips=0;
    float lastShot=-100,lastDust=-100,flash=0,surge=0;
    void advance(float t,float filmTime,bool scripted){
        firing=scripted?((filmTime>=37&&filmTime<38.3f)||(filmTime>=44&&filmTime<45)||
            (filmTime>=91&&filmTime<92.35f)||(filmTime>=116&&filmTime<117.1f)||
            (filmTime>=126&&filmTime<127.35f)||(filmTime>=156&&filmTime<157.2f)):firing;
        drips=0;
        if(lastTick>=0&&t>lastTick&&t-lastTick<=.25f){
            for(unsigned i=0;i<3;i++){
                const auto& leak=leaks[i];
                if(t>=leak.delay&&std::floor((t-leak.delay)/leak.period)>
                    std::floor((lastTick-leak.delay)/leak.period))drips|=1u<<i;
            }
        }
        constexpr float period=8.4f;
        const float phase=std::fmod(std::max(0.f,t),period);
        arcAge=phase>=7.18f?phase-7.18f:phase>=2.93f?phase-2.93f:phase+period-7.18f;
        crack=lastTick>=0&&t>lastTick&&t-lastTick<=.25f&&arcAge<t-lastTick;
        arcPower=std::exp(-arcAge*21.f)+.64f*std::exp(-std::abs(arcAge-.102f)*42.f);
        lastTick=t;
        shot=firing&&t-lastShot>=.146f;
        if(shot)lastShot=t;
        flash=std::exp(-std::max(0.f,t-lastShot)*31);
        surge=std::pow(.5f+.5f*std::sin(t*1.41f),8.f);
    }
} vault;
struct MarshTour {
    bool enabled=false;
    int choice=0,clock=0;
    float mix[6]{1},last=-1,hour=9,stormAge=0,windDistance=0;
    float retained=-1,wetTime=-1,sheltered=-1;
    bool showcase=false,scout=false,lampFocus=false;
    float focusMix=0;
    static constexpr int bayDuration=28;
    static void walkBay(Camera& eye,float seconds){
        // Hold a steady first view during the pre-roll. Only steer the
        // camera here. The live depth meter owns the lens throughout.
        auto ease=[](float t){
            t=std::clamp(t,0.f,1.f);
            return t*t*t*(10+t*(-15+6*t));
        };
        const float progress=std::clamp(seconds/bayDuration,0.f,1.f);
        const float travel=progress*progress*(3-2*progress);
        const float x=-.54f+.86f*travel,z=10.4f+4.96f*travel;
        eye.forest=false;eye.x=x-74;eye.z=z-780;
        eye.y=1.29f+.23f*travel;
        eye.hasBody=true;eye.bodyAnchor={float(eye.x),0,float(eye.z)};

        // Local sightlines in the pump house. Interpolate the bearings,
        // not the world points, to avoid a whip as a near object passes.
        auto look=[&](float u,float h,float v,float blend){
            float dx=u-x,dz=v-z;
            eye.yaw+=blend*(std::atan2(dx,dz)-eye.yaw);
            eye.pitch+=blend*(std::atan2(h-eye.y,std::hypot(dx,dz))-eye.pitch);
        };
        eye.yaw=eye.pitch=0;
        look(-1.64f,.62f,12.72f,1);                    // blue colony
        look(1.16f,1.06f,14.52f,ease((seconds-3.2f)/6.6f)); // wet railing
        look(2.27f,2.59f,16.65f,ease((seconds-11.1f)/4.3f)); // caged lamp
        look(-.34f,2.87f,17.93f,ease((seconds-16.f)/5.3f));  // neon and wire
        look(0,1.52f,30.4f,ease((seconds-22.55f)/4.9f));     // far doorway
        eye.lens=.55f+.075f*ease((seconds-3)/6)-.114f*ease((seconds-14)/6)
            +.104f*ease((seconds-22.55f)/4.9f);
    }
    static constexpr int frontPeriod=36;
    bool fastFront=false,holdSun=false;
    int sunset=0;
    bool rainView=false;
    // Presets position an ordinary walk camera. Movement, zoom and crouch
    // remain available, and T returns control to the running clock.
    void bookmark(Camera& eye,int evening,bool rain){
        *this=MarshTour{};
        enabled=holdSun=true;sunset=evening;rainView=rain;
        eye=Camera{};eye.y=1.78f;
        if(evening){
            constexpr float hours[]={0,17.26f,17.49f,17.9f};
            eye.x=-75.03;eye.z=-777.91;eye.y=1.83f;eye.yaw=.665f;eye.pitch=-.06f;
            hour=hours[evening];choice=evening==3?0:1;
        }else if(rain){
            eye.yaw=-.41f;eye.pitch=-.09f;hour=0;choice=3;
        }else{
            eye.x=-73.06;eye.yaw=-.69f;eye.pitch=.83f;hour=11.5f;
        }
        mix[0]=0;mix[choice]=1;
    }
    float frontAge=0,leadingCloud=0;
    float focusDistance=0,blurRadius=0,showTime=0;
    float windScale()const{
        return mix[0]+.92f*mix[1]+.78f*mix[2]+1.55f*mix[3]+.35f*mix[4]+2.47f*mix[5];
    }
    static constexpr const wchar_t* names[]={L"Профиль",L"Ясно",L"Морось",L"Дождь",L"Туман",L"Гроза"};
    static bool deck(float u,float v){
        float centre=-1.45f-.055f*(v-2)+.1f*std::sin(1.7f*v);
        return v>.17f&&v<6.7f&&std::abs(u-centre)<.82f;
    }
    static bool onDeck(float x,float z){
        const float c=std::cos(.14f),s=std::sin(.14f);
        return deck((x+74)*c-(z+780)*s,(x+74)*s+(z+780)*c);
    }
    static bool inside(double x,double z){
        if(z>=-6.2&&z<=.32&&std::abs(x)<=3.38)return true;
        return z>=.30&&z<=2.14&&x>=-1.74&&x<=-1.05;
    }
    void walk(Camera& eye,double oldX,double oldZ){
        if(Passage::enabled)return Passage::constrain(eye,oldX,oldZ,underground);
        if(underground){
            // Resolve each axis against the same boundaries for body and lean.
            auto allowed=[](double u,double z){
                if(std::abs(u)>1.85||z<.65||z>31.15)return false;
                if(z>28.99&&std::abs(u)>1.2)return false;
                if(z>9.94&&z<19.51){
                    if(u<-.84)return false;
                    if(std::abs(u-1.16)<.21&&(z<14.84||z>16.66))return false;
                }
                return true;
            };
            if(!allowed(eye.x+74,oldZ+780))eye.x=oldX;
            if(!allowed(eye.x+74,eye.z+780))eye.z=oldZ;
            float z=float(eye.z+780);
            eye.y=1.78f+(z>9&&z<20&&eye.x< -72.9?0.f:.10f);
            eye.y+=.18f*std::clamp((z-28.98f)/.34f,0.f,8.f);
            return;
        }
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
        static constexpr Mark marshTrack[]={
            {  0, -.35f,-4.87f,1.57f,-19, -2,60, 8,0, 6.12f},
            {  8,-.60f,-2.45f,1.65f,-10, -6,58, 8,0, 7.05f},
            { 16, .00f,-.03f,1.78f,  8, -6.6f,66.85f, 8,0, 8.65f},
            { 22, .04f,-.02f,1.76f,  8, -6,64, 8,0, 9.05f},
            { 30,-.48f,-.18f,1.65f,-16,  1,41, 4,0, 9.50f},
            { 36,-1.27f, .19f,1.63f,-12, -1,36, 4,0, 9.86f},
            { 43,-1.32f,1.32f,1.59f, 11,  0,41, 4,0,10.30f},
            { 49,-1.30f,1.85f,1.51f, 31,  5,31, 3,0,10.71f},
            { 54,-1.28f, .20f,1.57f, 34,  8,42, 4,0,11.04f},
            { 62, .78f,-.20f,1.67f, 37, -4,44, 4,0,11.70f},
            { 68,1.43f, .07f,1.68f, 38,  3,35, 3,0,12.32f},
            { 76,1.10f,-.08f,1.52f, 30,-12,39, 4,0,12.95f},
            { 85, .18f,-.18f,1.59f, 19,  6,56, 4,0,13.72f},
            { 92,-.32f, .04f,1.38f,  6,-20,42, 3,0,14.29f},
            {100,-.84f,-.28f,1.52f,-20,-35,48, 3,0,15.22f},
            {107,-1.30f, .16f,1.68f,-20,-22,51, 3,0,16.37f},
            {115,-1.38f, .80f,1.68f, -6, -6,48, 4,0,17.33f},
            {121,-1.30f,1.12f,1.59f, -3, -7,37, 2,0,17.95f},
            {128,-1.13f,1.48f,1.49f,-12, -7,24, 1.4f,0,18.91f},
            {135,-1.09f,1.58f,1.47f,-18, -8,21, 1.3f,0,20.13f},
            {141,-1.24f,1.34f,1.56f, -8,-11,28, 1.5f,0,21.70f},
            {150,-1.36f, .12f,1.64f,  3,-12,50, 3,0,24.14f},
            {158,-.49f,-.58f,1.72f, 16, -4,54, 6,0,27.78f},
            {165, .60f,-1.71f,1.67f, 23,  6,53, 6,0,29.94f},
            {173, .25f,-.73f,1.70f, 14, -4,54, 8,0,31.36f},
            {180, .00f, .00f,1.78f,  8, -6.59f,66.85f, 8,0,33.00f}
        };
        static constexpr Mark vaultTrack[]={
            {0, .25f,1,1.53f, -8, 1,66,9,0,0},
            {9, .06f,2.6f,1.62f,-18,-3,58,8,0,0},
            {17,-.72f,3.64f,1.34f,-51,-11,45,2,4,0},
            {24,-1.14f,4.07f,.85f,-64,-2,44,1.16f,4,0},
            {30,-1.02f,4.2f,1.09f,-64,-2,37,1.54f,5,0},
            {39,-.3f,4.85f,1.64f,14,1,67,9,0,0},
            {47,.23f,6.4f,1.52f,54,9,52,3,2,0},
            {56,.65f,7.5f,1.28f,22,-24,65,4,0,0},
            {63,.4f,8.75f,1.22f,-12,-14,60,4,0,0},
            {71,-.08f,10.4f,1.17f,19,14,65,8,0,0},
            {79,-.23f,11.9f,1.23f,55,23,61,4,1,0},
            {88,.05f,13.2f,1.58f,24,24,67,5,0,0},
            {95,.75f,14.1f,1.48f,46,6,49,3,2,0},
            {102,1.32f,15.4f,1.38f,26,-4,50,5,0,0},
            {111,1.54f,16.1f,1.49f,-12,-7,61,6,0,0},
            {121,1.38f,17.7f,1.44f,-15,-6,54,6,0,0},
            {128,.76f,19.4f,1.61f,-23,-5,56,5,0,0},
            {137,-.12f,21.4f,1.28f,-38,-12,48,3,2,0},
            {145,-.93f,22.8f,.72f,-58,-1,47,1.52f,4,0},
            {153,-.78f,23.4f,1.36f,-17,3,60,8,0,0},
            {162,.01f,25.45f,1.62f,13,6,55,6,0,0},
            {171,.5f,26.5f,1.54f,92,3,63,4,0,0},
            {180,.11f,27.6f,1.12f,179,2,61,8,0,0}
        };
        const auto* track=underground?vaultTrack:marshTrack;
        const int lastKey=int((underground?sizeof vaultTrack:sizeof marshTrack)/sizeof(Mark))-1;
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
        check(underground||inside(u,v),"showcase left walkable shore");
        eye.x=-74+u*std::cos(.14)+v*std::sin(.14);
        eye.z=-780+v*std::cos(.14)-u*std::sin(.14);
        eye.y=value(&Mark::y);
        constexpr float rad=.01745329252f;
        eye.yaw=value(&Mark::yaw)*rad;
        eye.pitch=value(&Mark::pitch)*rad;
        eye.lens=std::tan(.5f*rad*value(&Mark::fov));
        focusDistance=value(&Mark::focusM);blurRadius=value(&Mark::blur);
        if(underground){
            eye.x=-74+u;eye.z=-780+v;hour=0;showTime=s;choice=0;
            eye.hasBody=true;eye.bodyAnchor={float(eye.x),v>9&&v<20&&u<1.1?0.f:.10f,float(eye.z)};
            return;
        }
        // Foreground to skyline rack, then follow precipitation onto
        // the water. Interpolate optical power, with zero blur at joins.
        if(s>=42&&s<56){
            const float rise=std::clamp((s-42)/4.f,0.f,1.f),fall=std::clamp((56-s)/4.f,0.f,1.f);
            float rack=std::clamp((s-44)/4.f,0.f,1.f);
            rack=rack*rack*(3-2*rack);
            blurRadius=12*rise*fall;focusDistance=1/((1-rack)/2.1f+rack/72.f);
        }
        showTime=s;hour=std::fmod(value(&Mark::solarHour),24.f);
        choice=s<21?0:s<61?1:s<69?4:s<77?2:s<82?3:s<89?5:s<104?3:s<113?2:s<137?1:s<146?2:s<165?1:0;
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
        }else{
            goal[choice]=1;
            if(showcase)ceiling=std::clamp((showTime-61)/7,0.f,1.f)*std::clamp((113-showTime)/10,0.f,1.f);
        }
        const float follow=1-std::exp(-(scout?1.f:dt)*1.65f);
        leadingCloud+=(ceiling-leadingCloud)*follow;
        for(int i=0;i<6;i++){
            mix[i]+=(goal[i]-mix[i])*follow;
            if(mix[i]<.0001f)mix[i]=0;
        }
        windDistance+=dt*windScale();
        stormAge=choice==5?(showcase?showTime-82.f:stormAge+dt):0;
        if(showcase||holdSun)return; // directed take or interactive backlight bookmark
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
        if(underground){
            d.skyScale={.022f,.033f,.047f,0};d.sunDir={0,1,0,0};
            d.solar={.36f,.58f,.73f,.047f};
            // GRW coefficients use outdoor distances. Shorten mean free
            // paths for suspended moisture in an enclosed pump station.
            d.fog.x*=39;d.fog.y*=24;
            d.cycle={0,0,3,.82f};
            const float drop=std::remainder(last,8.35f);
            const float blink=1-.74f*std::exp(-drop*drop*113)-.31f*std::exp(-(drop-.39f)*(drop-.39f)*175);
            d.lampPos[0]={-74,3,-777.3f,6.4f};d.lampRGB[0]={.43f,.87f,.85f,1.95f*blink};
            d.beam={-.769f,-.606f,.204f,.26f};
            d.lampPos[1]={-71.49f,3.54f,-767.49f,8.75f};d.lampRGB[1]={.38f,.81f,1,24.f*blink};
            d.lampPos[2]={-71.98f,2.55f,-772.5f,5.55f};d.lampRGB[2]={1,.052f,.013f,6.4f};
            d.optics={focusDistance,blurRadius,.52f,0};
            d.marsh={-1,0,blink,0};
            d.wind={.046f,0,.03f,.27f};
            return;
        }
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
