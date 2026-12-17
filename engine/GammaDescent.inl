// Shared device and swap chain. Mesh and mip payloads stream separately.
// Only the bend needs both views. The controller, weather clock and menu live
// above the cells, not in either renderer.
static std::unique_ptr<Renderer> loadVaultCell(Renderer& shore,HWND wnd){
    underground=true;
    auto cell=std::make_unique<Renderer>(shore.outputHeight,shore.height);
    auto& r=*cell;
    r.rayRequested=shore.rayRequested;r.prefer12=shore.prefer12;
    r.weather.temporalRequested=true;
    r.weather.path=L"vault/environment.grw";
    const auto file=L"vault/scenes/marsh.grm";
    r.probes.open(file);r.weather.readLights(file);r.weather.readAir(file);
    r.init(wnd,true,&shore);
    r.stream.source.open(L"vault/terrain/basin.grh",r.owner);
    r.scene.open(file,r.device.Get(),r.depth.Get());
    if(r.probes.file)r.weather.readCubes(r.device.Get(),r.context.Get(),file,r.probes.h.hash);
    // Open only directories and pipeline state. The approach triggers
    // geometry, terrain and texture-tail reads while the shore is visible.
    shore.scene.allowBackgroundRoots=r.scene.allowBackgroundRoots=true;
    shore.portal.state=GammaStreaming::Portal::Ready;
    applyVideo(r,wnd,menu.current);
    r.landing=shore.landing=std::make_shared<LandingBlend>();
    r.landing->init(r.device.Get(),r.width,r.height);
    r.peer=&shore;shore.peer=&r;
    underground=false;
    shore.context->ClearState();shore.bindView();
    return cell;
}

static bool heldForStream=false;
static void followPassage(Renderer*& current,Camera& eye,float dt=1.f/60){
    heldForStream=false;
    current->serviceNeighbour(cam,walker.vx,walker.vz,dt);
    auto p=Passage::local(cam.x,cam.z,underground);
    // Never step onto an absent floor after unusually slow I/O. The
    // player can still back out and no CPU or GPU queue is waited on.
    if(!current->peer->portalReady()&&p.z>=5&&p.z<=7&&
       (underground?p.x<4.75:p.x>2.05)){
        heldForStream=true;
        p.x=underground?4.75:2.05;
        const auto safe=Passage::world(p,underground);
        cam.x=safe.x;cam.z=safe.z;
        eye=walker.step(cam,tour,{},0);
    }
    Passage::hint=p.z<3.2?0:p.z<7.1?1:p.z<15?2:3;
    if(!Passage::crosses(p,underground))return;
    const bool below=!underground;
    const float delta=below?-float(Passage::angle):float(Passage::angle);
    // Rotate velocity as well as the view, including strafing and lean.
    const float a=std::cos(delta),b=std::sin(delta);
    float vx=walker.vx;
    walker.vx=vx*a+walker.vz*b;
    walker.vz=walker.vz*a-vx*b;
    const auto dest=Passage::world(p,below);
    cam.x=dest.x;cam.z=dest.z;cam.yaw+=delta;cam.forest=!below;
    underground=menu.vault=below;
    eye=walker.step(cam,tour,{},0);
    tour.lampFocus=false;tour.focusMix=0;cam.materialMode=eye.materialMode=0;
    showPlantMotion=false;vault.firing=false;
    current=current->peer;
    current->motion={};
    current->context->ClearState();current->bindView();
    current->scene.needsDispatch=true;current->forest->prepared=0;
    current->hud.lastChoice=-1;current->hud.reset();
}

static void checkDescent(Renderer& shore,HWND wnd){
    MarshSound sound;
    check(sound.load()&&!sound.bank[MarshSound::Gun].empty()&&!sound.bank[MarshSound::Arc].empty(),"incomplete sound bank");
    Renderer* current=&shore;
    float time=0;
    unsigned switches=0;
    auto walk=[&](float yaw,float length){
        cam.yaw=yaw+(underground?0.f:float(Passage::angle));
        walker.cancel();
        unsigned blocked=0;
        for(int i=0;i<int(length*60/1.65f+.5f)+3;i++){
            const auto from=Passage::local(cam.x,cam.z,underground);
            Camera eye=walker.step(cam,tour,{1},1.f/60);
            bool old=underground;
            followPassage(current,eye);
            if(heldForStream){
                check(++blocked<5000,"portal streaming timeout");
                Sleep(1);--i;continue;
            }
            const auto to=Passage::local(cam.x,cam.z,underground);
            if(to.x>2.35&&to.x<4.45&&to.z>=5&&to.z<=7)
                check(std::abs(eye.y-(underground?3.7f:.26f)-1.78f)<.001,"vertical seam");
            check(std::hypot(to.x-from.x,to.z-from.z)<.03,"passage discontinuity");
            if(old!=underground){
                ++switches;
                check(std::abs(std::sin(eye.yaw-(underground?0.f:float(Passage::angle))-yaw))<.001,"turn discontinuity");
                current->update(eye,true);current->render(eye,time+=.016f);
            }
            time+=1.f/60;
        }
        walker.cancel();
    };
    auto shot=[&](const char* path,float yaw,float pitch){
        cam.yaw=yaw+(underground?0.f:float(Passage::angle));cam.pitch=pitch;
        Camera eye=walker.step(cam,tour,{},0);
        current->update(eye,true);
        for(int i=0;i<9;i++)current->render(eye,time+=1.f/60);
        current->snapshot(path);
    };
    constexpr float right=1.57079633f;
    shot("shore.bmp",2*right,-.11f);
    shot("entry.bmp",0,-.09f);
    tour.choice=2;
    walk(0,6);
    shot("bend.bmp",right,0);
    walk(right,3.52f);
    shot("before.bmp",right,0);
    walk(right,.17f);
    check(underground&&current==shore.peer,"missed upper landing");
    shot("after.bmp",right,0);
    walk(right,3.11f);
    shot("stairs.bmp",0,-.46f);
    walk(0,6);
    shot("flight.bmp",0,-.28f);
    walk(0,14);
    check(underground&&cam.z>-770&&cam.y<2,"missed pump house");
    shot("pump.bmp",0,-.07f);
    if(RayShadows::requested()){
        check(shore.native&&current->native&&shore.rays&&current->rays&&
              shore.rays->traced&&current->rays->traced,"missing DXR on descent");
    }
    SendMessageW(wnd,WM_KEYDOWN,VK_ESCAPE,0);
    check(menu.page==GammaVideo::Menu::Pause&&menu.vault,"underground pause");
    menu.key(VK_DOWN);menu.key(VK_RETURN);
    check(menu.page==GammaVideo::Menu::Options,"settings page");
    menu.draw(current->outputWidth,current->outputHeight);
    menu.key(VK_ESCAPE);menu.page=GammaVideo::Menu::Closed;
    auto test=menu.current;
    test.v[GammaVideo::Autofocus]=0;test.v[GammaVideo::Contacts]=0;
    applyVideo(*current,wnd,test);
    const UINT old=shore.outputHeight;
    check(changeDisplay(*current,old==720?810:720)&&shore.outputHeight==current->outputHeight,"shared resize");
    check(changeDisplay(*current,old),"restore resolution");
    walk(2*right,20);
    walk(-right,6.8f);
    walk(2*right,6);
    check(!underground&&current==&shore&&switches==2&&std::hypot(cam.x+74,cam.z+780)<.3,"return to shore");
    check(tour.choice==2,"lost exterior weather");
    tour.choice=0;
    check(!walkAutoFocus&&contactView==1,"lost video settings");
    applyVideo(shore,wnd,menu.current);
    shot("return.bmp",2*right,-.11f);
}
