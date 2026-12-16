// The exhibit has a bounded shore and jetty. Keep body position separate
// from eye offsets so leaning cannot move the collision anchor.
struct WalkController {
    struct Input {
        float forward=0,side=0,lean=0;
        bool fast=false,crouch=false,zoom=false;
    };
    float vx=0,vz=0,rise=0,vertical=0,crouch=0,lean=0,settle=0;
    float sensitivity=.0021f;
    bool jump=false,sprint=false;
    void cancel(){
        jump=sprint=false;vx=vz=0;
    }
    void look(Camera& eye,float x,float y){
        const float gain=sensitivity*eye.lens/.66f;
        eye.yaw+=x*gain;
        eye.pitch=std::clamp(eye.pitch-y*gain,-1.48f,1.48f);
    }
    Camera step(Camera& body,MarshTour& world,Input in,float dt){
        const float blend=1-std::exp(-14*dt);
        const float turn=std::sin(body.yaw),ahead=std::cos(body.yaw);
        body.lens+=((in.zoom?.39f:.66f)-body.lens)*blend;
        if(in.crouch||in.zoom||in.forward<0)sprint=false;
        const bool fast=(sprint||in.fast)&&!in.zoom&&!in.crouch;
        const float speed=(in.crouch?.84f:in.zoom?1.12f:fast?3.65f:1.65f)/
            std::max(1.f,std::sqrt(in.forward*in.forward+in.side*in.side));
        const float accel=1-std::exp(-(rise>0?5.f:21.f)*dt);
        vx+=((turn*in.forward+ahead*in.side)*speed-vx)*accel;
        vz+=((ahead*in.forward-turn*in.side)*speed-vz)*accel;
        double x=body.x,z=body.z;
        body.x+=vx*dt;body.z+=vz*dt;
        world.walk(body,x,z);
        crouch+=((in.crouch?1.f:0.f)-crouch)*blend;
        lean+=(in.lean-lean)*blend;
        if(jump&&rise==0&&!in.crouch)vertical=3.25f;
        jump=false;
        settle*=std::exp(-13*dt);
        if(vertical!=0||rise>0){
            rise+=(vertical-4.905f*dt)*dt;
            vertical-=9.81f*dt;
            if(rise<=0){rise=vertical=0;settle=.055f;}
        }
        Camera eye=body;
        eye.x+=ahead*lean*.26f;eye.z-=turn*lean*.26f;
        world.walk(eye,body.x,body.z);
        eye.hasBody=true;eye.rise=rise;eye.crouch=crouch;
        eye.bodyAnchor={float(body.x),body.y-1.78f+rise,float(body.z)};
        eye.y=body.y+rise-.56f*crouch-.048f*lean*lean-settle;
        eye.roll=-lean*.125f;
        return eye;
    }
};
#ifdef GAMMA_MARSH_DEMO
static void verifyWalk(){
    for(int hz:{30,60,144}){
        WalkController test;
        MarshTour world;
        Camera body;
        const float dt=1.f/hz;
        auto simulate=[&](WalkController::Input input){
            Camera view;
            for(int i=0;i<hz;i++)view=test.step(body,world,input,dt);
            return view;
        };
        const Camera lowered=simulate({0,0,-1,false,true,true});
        check(body.x==-74&&body.z==-780&&lowered.y<1.26f&&lowered.roll>.12f&&lowered.lens<.4f,"lean or crouch");
        simulate({});
        test.jump=true;
        float peak=0;
        for(int i=0;i<hz;i++){
            const auto eye=test.step(body,world,{},dt);
            peak=std::max(peak,eye.y-1.78f);
        }
        check(peak>.52f&&peak<.55f&&test.rise==0,"jump trajectory");
        const auto edge=simulate({1,0,0,true});
        check(edge.z<-779.67&&edge.z>-779.9,"crossed shore");
        test.cancel();
        test.look(body,5000,5000);
        check(body.yaw>6.28f&&body.pitch>=-1.48f,"mouse look");
    }
}
#endif
static WalkController walker;
struct LookCapture {
    bool active=false,freeCursor=false,registered=false;
    bool skipDelta=false;
    void release(){
        if(!active)return;
        active=false;walker.cancel();
        ClipCursor(nullptr);
        SetCursor(LoadCursor(nullptr,IDC_ARROW));
    }
    void capture(HWND window){
        if(!tour.enabled||freeCursor||GetForegroundWindow()!=window||!IsWindowVisible(window)||IsIconic(window))return;
        RECT area{};
        if(!GetClientRect(window,&area)||area.right<=0||area.bottom<=0)return;
        MapWindowPoints(window,nullptr,reinterpret_cast<POINT*>(&area),2);
        if(!registered){
            RAWINPUTDEVICE mouse{1,2,0,window};
            registered=RegisterRawInputDevices(&mouse,1,sizeof mouse)!=FALSE;
        }
        if(!ClipCursor(&area))return;
        active=true;skipDelta=true;
        SetCursor(nullptr);
        if(!registered)SetCursorPos((area.left+area.right)/2,(area.top+area.bottom)/2);
    }
    void raw(LPARAM lp){
        if(!active||!registered)return;
        RAWINPUT input{};UINT bytes=sizeof input;
        if(GetRawInputData(reinterpret_cast<HRAWINPUT>(lp),RID_INPUT,&input,&bytes,sizeof(RAWINPUTHEADER))!=sizeof input||
           input.header.dwType!=RIM_TYPEMOUSE)return;
        const auto& mouse=input.data.mouse;
        if(mouse.usFlags&MOUSE_MOVE_ABSOLUTE){
            RAWINPUTDEVICE mouseDevice{1,2,RIDEV_REMOVE,nullptr};
            if(RegisterRawInputDevices(&mouseDevice,1,sizeof mouseDevice)){registered=false;skipDelta=true;}
            return;
        }
        if(skipDelta){skipDelta=false;return;}
        walker.look(cam,float(mouse.lLastX),float(mouse.lLastY));
    }
    void fallback(HWND window){
        if(!active||registered)return;
        RECT r{};POINT p{};
        if(!GetClientRect(window,&r)||!GetCursorPos(&p))return;
        POINT centre{r.right/2,r.bottom/2};ClientToScreen(window,&centre);
        if(p.x!=centre.x||p.y!=centre.y){
            if(!skipDelta)walker.look(cam,float(p.x-centre.x),float(p.y-centre.y));
            skipDelta=false;
            SetCursorPos(centre.x,centre.y);
        }
    }
    void reset(){
        release();
        if(registered){
            RAWINPUTDEVICE mouse{1,2,RIDEV_REMOVE,nullptr};
            RegisterRawInputDevices(&mouse,1,sizeof mouse);
            registered=false;
        }
    }
    ~LookCapture(){reset();}
};
static LookCapture mouseLook;
static Camera walkFrame(HWND window,float dt){
    mouseLook.fallback(window);
    auto held=[](int k){return mouseLook.active&&(GetAsyncKeyState(k)&0x8000)!=0;};
    cam.yaw+=(held(VK_RIGHT)-held(VK_LEFT))*1.4f*dt;
    cam.pitch=std::clamp(cam.pitch+(held(VK_UP)-held(VK_DOWN))*dt,-1.48f,1.48f);
    WalkController::Input keys;
    keys.forward=float(held('W')-held('S'));keys.side=float(held('D')-held('A'));
    keys.lean=float(held('E')-held('Q'));
    keys.fast=held(VK_SHIFT);keys.crouch=held(VK_CONTROL);keys.zoom=held(VK_RBUTTON);
    return walker.step(cam,tour,keys,dt);
}
