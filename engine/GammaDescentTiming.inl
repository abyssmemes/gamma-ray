// Opt-in measurement of the actual shared swap chain. Collect wall times
// around the whole frame (both views in the bend), not just the active GPU pass.
static void timeDescent(Renderer& shore,HWND wnd){
    using Clock=std::chrono::steady_clock;
    using namespace GammaVideo;
    auto spec=menu.current;
    spec.preset(Settings::Ultra);
    spec.v[Vsync]=0;spec.v[Dynamic]=NativeSize;
    bool rt=RayShadows::requested();
    spec.v[Shadows]=rt?2:1;
    spec.v[RayGI]=spec.v[RayFog]=spec.v[RayReflection]=1;
    applyVideo(shore,wnd,spec);
    check(shore.native&&shore.peer&&(!rt||(shore.rays&&shore.peer->rays)),"timing requires requested DX12 / DXR");
    // Run real voice servicing and bank I/O. Mute only this instance.
    MarshSound sound;
    soundMuted=true;
    check(sound.start(),"timing requires audio device and bank");
    Renderer* active=&shore;
    std::ofstream out("descent-frames.csv");
    check(bool(out),"timing report");
    out<<"frame,section,x,z,ms,width,height,dxr,overlap,localBytes,budgetBytes,ramFree,pressure,uploads,fenceUs,streamingHold,meshMiB,textureMiB,visibleTerrain,drops\n";
    struct Sample {int section;double x,z,ms;unsigned width,height;bool pair;UINT64 local,budget,ram;unsigned pressure,uploads;double stall;bool blocked;double meshes,images;unsigned terrain,drops;};
    std::vector<Sample> series;
    series.reserve(4500);
    unsigned held=0;
    float now=0;
    const float dt=1.f/60;
    const bool sprint=GetEnvironmentVariableW(L"GAMMA_DESCENT_SPRINT",nullptr,0)!=0;
    const float speed=sprint?3.65f:1.65f;
    auto frame=[&](float direction,float forward,bool record){
        auto start=Clock::now();
        const double stall=shore.native->stallUs();
        cam.yaw=direction+(underground?0.f:float(Passage::angle));
        auto eye=walker.step(cam,tour,{forward,0,0,sprint},dt);
        followPassage(active,eye,dt);
        active->motion.step(cam.x,cam.z,dt);active->scene.predict(active->motion);
        active->update(eye,false);
        active->render(eye,now+=dt);
        sound.update(eye,walker,active->weather.data,dt);
        const double ms=std::chrono::duration<double,std::milli>(Clock::now()-start).count();
        if(!record)return;
        if(heldForStream)++held;
        auto p=Passage::local(cam.x,cam.z,underground);
        auto& m=*shore.monitor;
        const bool pair=active->blendWeight>0;
        series.push_back({pair?4:Passage::hint,p.x,p.z,ms,active->weather.drawW,active->weather.drawH,pair,
            m.used,m.limit,m.freeRam,m.policy.level,shore.scene.uploads+shore.peer->scene.uploads,shore.native->stallUs()-stall,heldForStream,
            (shore.scene.owner.snapshot().live.video+shore.peer->scene.owner.snapshot().live.video)/1048576.,
            (shore.scene.textures.resident()+shore.peer->scene.textures.resident())/1048576.,
            active->visible,shore.scene.drops+shore.peer->scene.drops});
    };
    constexpr float turn=1.57079633f;
    for(int i=0;i<60;++i)frame(2*turn,0,false);
    shore.native->drain();
    float yaw=2*turn;
    auto leg=[&](float angle,float metres){
        walker.cancel();
        for(int i=1;i<=45;++i)frame(yaw+(angle-yaw)*(i/45.f),0,true);
        yaw=angle;
        const auto steps=int(metres*60/speed+.5f)+3;
        for(int i=0;i<steps;){
            frame(yaw,1,true);
            if(!heldForStream)++i;
            else check(held<=600,"timing: portal timeout");
        }
    };
    leg(0,6);leg(turn,6.8f);leg(0,23);
    check(underground&&cam.z>-768,"timing route blocked");
    leg(2*turn,23);leg(3*turn,6.8f);leg(2*turn,6);
    shore.native->drain();
    check(!underground&&std::hypot(cam.x+74,cam.z+780)<.3,"timing return blocked");
    if(rt)for(auto* view:{&shore,shore.peer}){
        auto* r=view->rays.get();
        check(r&&r->traced&&r->reflections&&r->bounces&&r->fogBuilds,"DXR incomplete on route");
    }
    unsigned id=0;
    for(auto& s:series)out<<id++<<','<<s.section<<','<<s.x<<','<<s.z<<','<<s.ms<<','<<s.width<<','<<s.height<<','<<rt<<','<<s.pair<<','<<s.local<<','<<s.budget<<','<<s.ram<<','<<s.pressure<<','<<s.uploads<<','<<s.stall<<','<<s.blocked<<','<<s.meshes<<','<<s.images<<','<<s.terrain<<','<<s.drops<<'\n';
    out.close();check(bool(out),"timing write");
    check(!held,"timing: portal stalled, inspect streamingHold in descent-frames.csv");
}
