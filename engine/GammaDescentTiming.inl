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
    Renderer* active=&shore;
    std::ofstream out("descent-frames.csv");
    check(bool(out),"timing report");
    out<<"frame,section,x,z,ms,width,height,dxr,overlap,localBytes,budgetBytes,ramFree,pressure,uploads,fenceUs\n";
    struct Sample {int section;double x,z,ms;unsigned width,height;bool pair;UINT64 local,budget,ram;unsigned pressure,uploads;double stall;};
    std::vector<Sample> series;
    series.reserve(4500);
    unsigned held=0;
    float now=0;
    const float dt=1.f/60;
    auto frame=[&](float direction,float forward,bool record){
        auto start=Clock::now();
        const double stall=shore.native->stallUs();
        cam.yaw=direction+(underground?0.f:float(Passage::angle));
        auto eye=walker.step(cam,tour,{forward},dt);
        followPassage(active,eye,dt);
        active->motion.step(cam.x,cam.z,dt);active->scene.predict(active->motion);
        active->update(eye,false);
        active->render(eye,now+=dt);
        const double ms=std::chrono::duration<double,std::milli>(Clock::now()-start).count();
        if(!record)return;
        if(heldForStream)++held;
        auto p=Passage::local(cam.x,cam.z,underground);
        auto& m=*shore.monitor;
        const bool pair=active->blendWeight>0;
        series.push_back({pair?4:Passage::hint,p.x,p.z,ms,active->weather.drawW,active->weather.drawH,pair,
            m.used,m.limit,m.freeRam,m.policy.level,shore.scene.uploads+shore.peer->scene.uploads,shore.native->stallUs()-stall});
    };
    constexpr float turn=1.57079633f;
    for(int i=0;i<60;++i)frame(2*turn,0,false);
    shore.native->drain();
    float yaw=2*turn;
    auto leg=[&](float angle,float metres){
        walker.cancel();
        for(int i=1;i<=45;++i)frame(yaw+(angle-yaw)*(i/45.f),0,true);
        yaw=angle;
        for(int i=0;i<int(metres*60/1.65f+.5f)+3;++i)frame(yaw,1,true);
    };
    leg(0,6);leg(turn,6.8f);leg(0,23);
    check(!held,"timing: streaming stalled before vault");
    check(underground&&cam.z>-768,"timing route blocked");
    leg(2*turn,23);leg(3*turn,6.8f);leg(2*turn,6);
    shore.native->drain();
    check(!held,"timing: streaming stalled on return");
    check(!underground&&std::hypot(cam.x+74,cam.z+780)<.3,"timing return blocked");
    if(rt)check(shore.rays&&shore.peer->rays&&shore.rays->traced&&shore.peer->rays->traced,"DXR fallback");
    unsigned id=0;
    for(auto& s:series)out<<id++<<','<<s.section<<','<<s.x<<','<<s.z<<','<<s.ms<<','<<s.width<<','<<s.height<<','<<rt<<','<<s.pair<<','<<s.local<<','<<s.budget<<','<<s.ram<<','<<s.pressure<<','<<s.uploads<<','<<s.stall<<'\n';
    out.close();check(bool(out),"timing write");
}
