// Stereo playback for the standalone Marsh exhibit. All PCM lives in
// one immutable bank. XAudio2 owns the mixing thread and loop cursors.
static bool soundMuted=false,soundReady=false;
static int soundLevel=7;
struct MarshSound {
    enum Clip:UINT { Canopy,Rain,Drizzle,Water,Frogs,Reeds,Crow,Drip,Growl,Thunder,Roll,
                     Brush,Wood,Dry=Wood+4,Mud=Dry+4,Gun=Mud+4,Arc=Gun+1,Count=Arc+1 };
    static constexpr UINT loops=8,channels=24,rate=24000;
    struct Channel {
        IXAudio2SourceVoice* voice=nullptr;
        float x=0,z=0,gain=0,range=0,pan=0;
        bool positioned=false;
        UINT source=0;
        double position=0;
        float pitch=1,left=0,right=0;
        bool loop=false,playing=false;
    } channel[channels];
    std::vector<short> bank[Count];
    FILE* offline=nullptr;
    static constexpr UINT layers[loops]={Canopy,Canopy,Rain,Rain,Drizzle,Water,Frogs,Reeds};
    void startOffline(){
        check(load(),"missing PCM bank for film");
        wchar_t output[32768]{};
        DWORD length=GetEnvironmentVariableW(L"GAMMA_CAPTURE_PCM",output,32768);
        check(length&&length<32768&&!_wfopen_s(&offline,output,L"wbx"),"exclusive PCM output");
        for(UINT i=0;i<loops;i++)submit(channel[i],layers[i],i==1?.893f:i==3?1.076f:1.f,true);
        active=true;
    }
    void writeFrame(int fps,int frame,int total){
        check((fps==24||fps==60)&&offline,"capture cadence");
        const int samples=rate/fps;
        short pcm[(rate/24)*2];
        for(int i=0;i<samples;i++){
            float l=0,r=0;
            for(auto& c:channel)if(c.playing){
                const auto& wave=bank[c.source];
                size_t n=size_t(c.position);
                float t=float(c.position-n);
                float value=(1-t)*wave[n]+t*wave[n+1<wave.size()?n+1:c.loop?0:n];
                l+=value*c.left;r+=value*c.right;
                c.position+=c.pitch;
                if(c.position>=wave.size()){
                    if(c.loop)c.position-=wave.size();
                    else c.playing=false;
                }
            }
            float fade=std::clamp(std::min(frame*samples+i,(total-frame)*samples-i)/float(rate),0.f,1.f);
            pcm[2*i]=short(std::clamp(l*fade,-32767.f,32767.f));
            pcm[2*i+1]=short(std::clamp(r*fade,-32767.f,32767.f));
        }
        check(fwrite(pcm,sizeof(short)*2*samples,1,offline)==1,"capture PCM write");
    }
    ComPtr<IXAudio2> device;
    IXAudio2MasteringVoice* master=nullptr;
    bool com=false,paused=false,active=false,havePosition=false;
    UINT seed=0x19770426,foot=0,events[Count]{};
    float lastX=0,lastZ=0,waitCrow=5,waitDrip=.42f,waitGrowl=18,waitThunder=-1;
    float gust=0,rain=0,night=0;
    bool lit=false;
    // World coordinates in the deck's authored frame (examples/marsh.mjs).
    float x=0,z=0,yaw=0;
    static constexpr float angle=.14f;
    float random(){
        seed=seed*1664525u+1013904223u;
        return (seed>>8)*(1.f/16777216.f);
    }
    static float unit(float a){return std::clamp(a,0.f,1.f);}
    static float range(float u,float v){return std::sqrt(u*u+v*v);}
    ~MarshSound(){
        audioWorker.close();
        for(auto& c:channel)if(c.voice)c.voice->DestroyVoice();
        if(offline)fclose(offline);
        if(master)master->DestroyVoice();
        device.Reset();
        if(com)CoUninitialize();
    }
    // Short non-tonal pressure transient and delayed wall reflections.
    void buildReport(){
        auto& pcm=bank[Gun];pcm.resize(rate);
        unsigned state=9143;
        float low=0,body=0;
        for(UINT i=0;i<rate;i++){
            state=1664525u*state+1013904223u;
            float noise=(int(state>>8)-8388608)*(1.f/8388608);
            low+=.085f*(noise-low);body+=.018f*(noise-body);
            float t=i/float(rate);
            float attack=.91f*noise*std::exp(-145*t)+1.85f*low*std::exp(-42*t)+3.1f*body*std::exp(-9*t);
            float early=0;
            for(UINT offset:{509u,907u,1637u,2417u,3671u})
                if(i>=offset)early+=.211f*pcm[i-offset]/32768;
            pcm[i]=short(std::tanh(1.55f*attack+early)*30500.f*(1-t));
        }
    }
    void buildArc(){
        // Short broadband electrical snap with a second, weaker discharge
        // and three reflections from the masonry.
        auto& pcm=bank[Arc];pcm.resize(rate/2);
        unsigned seed=0x17ad;float previous=0;
        for(UINT i=0;i<pcm.size();i++){
            seed=1664525u*seed+1013904223u;
            float noise=float(seed>>8)/8388608.f-1;
            float t=i/float(rate);
            float burst=std::exp(-65*t)+.47f*std::exp(-110*std::abs(t-.102f));
            float value=(noise-.74f*previous)*burst;
            previous=noise;
            for(UINT delay:{427u,691u,1383u})if(i>=delay)value+=.215f*pcm[i-delay]/32768;
            pcm[i]=short(29400*std::tanh(1.23f*value)*(1-2*t));
        }
    }
    // Long weather one-shots are not part of the permanent loop bank.
    // Read them independently of mesh/mip jobs as the listener approaches
    // the surface. Never move an allocation while a voice owns its data.
    struct PendingSound {
        long offset[Count]{};
        UINT samples[Count]{};
        std::vector<short> decoded;
        UINT id=0;
        bool valid=false;
        static void read(void* raw,const std::atomic<bool>& stop){
            auto& job=*static_cast<PendingSound*>(raw);
            FILE* file=nullptr;
            if(stop.load()||fopen_s(&file,"marsh.sfx","rb"))return;
            std::unique_ptr<FILE,decltype(&fclose)> handle(file,fclose);
            if(fseek(file,job.offset[job.id],SEEK_SET))return;
            const auto n=job.samples[job.id];
            try{job.decoded.resize(n);}catch(...){return;}
            job.valid=fread(job.decoded.data(),sizeof(short),n,file)==n&&!stop.load();
        }
    } audioRead;
    GammaTasks::Pool audioWorker;
    std::unique_ptr<GammaTasks::Batch> audioBatch;
    bool streaming=false;
    static bool regional(UINT id){return id==Thunder||id==Roll||id==Crow||id==Brush;}
    void serviceAudio(bool outside){
        if(!streaming)return;
        if(audioBatch){
            if(!audioWorker.completed())return;
            const bool ok=audioWorker.wait()&&audioRead.valid;
            audioBatch.reset();
            if(ok&&outside)bank[audioRead.id].swap(audioRead.decoded);
            if(!ok)audioRead.samples[audioRead.id]=0;
            std::vector<short>().swap(audioRead.decoded);
        }
        for(UINT id:{Thunder,Roll,Crow,Brush}){
            if(outside){
                if(!bank[id].empty()||!audioRead.samples[id])continue;
                audioRead.id=id;audioRead.valid=false;
                audioBatch=std::make_unique<GammaTasks::Batch>();
                check(audioBatch->add(PendingSound::read,&audioRead)&&audioWorker.submit(*audioBatch),"audio submission");
                return;
            }
            if(bank[id].empty())continue;
            bool busy=false;
            for(UINT i=loops;i<channels;++i)if(channel[i].source==id){
                XAUDIO2_VOICE_STATE state{};
                channel[i].voice->GetState(&state,XAUDIO2_VOICE_NOSAMPLESPLAYED);
                busy|=state.BuffersQueued!=0;
            }
            if(!busy)std::vector<short>().swap(bank[id]);
        }
    }
    bool load(){
        FILE* raw=nullptr;
        if(fopen_s(&raw,"marsh.sfx","rb"))return false;
        std::unique_ptr<FILE,decltype(&fclose)> file(raw,fclose);
        char tag[4];
        if(fread(tag,1,4,raw)!=4||memcmp(tag,"GSF1",4))return false;
        UINT total=0;
        for(UINT id=0;id<Gun;id++){
            auto& clip=bank[id];
            UINT n=0;
            if(fread(&n,4,1,raw)!=1||n<32||n>rate*32||(total+=n)>rate*240)return false;
            if(streaming&&regional(id)){
                audioRead.offset[id]=ftell(raw);audioRead.samples[id]=n;
                if(audioRead.offset[id]<0||fseek(raw,long(n*sizeof(short)),SEEK_CUR))return false;
                continue;
            }
            clip.resize(n);
            if(fread(clip.data(),2,n,raw)!=n)return false;
        }
        if(underground||Passage::enabled){buildReport();buildArc();}
        return fgetc(raw)==EOF;
    }
    bool submit(Channel& c,UINT id,float pitch,bool loop){
        if(offline){c.source=id;c.position=0;c.pitch=pitch;c.loop=loop;c.playing=true;return true;}
        if(bank[id].empty())return false;
        c.source=id;
        XAUDIO2_BUFFER b{};
        b.AudioBytes=UINT(bank[id].size()*2);
        b.pAudioData=reinterpret_cast<const BYTE*>(bank[id].data());
        if(loop)b.LoopCount=XAUDIO2_LOOP_INFINITE;
        else b.Flags=XAUDIO2_END_OF_STREAM;
        return SUCCEEDED(c.voice->SetFrequencyRatio(pitch))&&SUCCEEDED(c.voice->SubmitSourceBuffer(&b));
    }
    bool start(){
        streaming=Passage::enabled&&audioWorker.open(1);
        if(!load())return false;
        com=SUCCEEDED(CoInitializeEx(nullptr,COINIT_MULTITHREADED));
        if(FAILED(XAudio2Create(device.GetAddressOf()))||
           FAILED(device->CreateMasteringVoice(&master,2,48000)))return false;
        master->SetVolume(0);
        WAVEFORMATEX fmt{WAVE_FORMAT_PCM,1,rate,rate*2,2,16,0};
        for(UINT i=0;i<channels;i++){
            auto& c=channel[i];
            if(FAILED(device->CreateSourceVoice(&c.voice,&fmt,0,2)))return false;
            c.voice->SetVolume(0);
            if(i<loops&&!submit(c,layers[i],i==1?.893f:i==3?1.076f:1.f,true))return false;
            if(FAILED(c.voice->Start()))return false;
        }
        active=true;
        master->SetVolume(soundMuted?0:soundLevel*.095f);
        return true;
    }
    void pause(bool stop){
        if(!active||stop==paused)return;
        paused=stop;
        if(stop)device->StopEngine();
        else device->StartEngine();
    }
    float right(float dx,float dz)const{
        return (dx*std::cos(yaw)-dz*std::sin(yaw))/std::max(.15f,range(dx,dz));
    }
    void mix(Channel& c){
        float pan=c.pan,level=c.gain;
        if(c.positioned){
            float dx=c.x-x,dz=c.z-z;
            pan=.9f*right(dx,dz);
            float d=range(dx,dz)/c.range;
            level/=1+d*d;
        }
        const float matrix[]={std::sqrt(.5f*(1-pan)),std::sqrt(.5f*(1+pan))};
        c.left=level*matrix[0];c.right=level*matrix[1];
        if(offline)return;
        c.voice->SetOutputMatrix(master,1,2,matrix);
        c.voice->SetVolume(level);
    }
    void shot(UINT id,float gain,float pitch,float u,float v,float reach=0){
        for(UINT i=loops;i<channels;i++){
            auto& c=channel[i];
            XAUDIO2_VOICE_STATE status{};
            if(!offline)c.voice->GetState(&status,XAUDIO2_VOICE_NOSAMPLESPLAYED);
            if(offline?c.playing:status.BuffersQueued!=0)continue;
            c={c.voice,u,v,gain,reach,u,reach>0};
            mix(c);
            if(submit(c,id,pitch,false))++events[id];
            break;
        }
    }
    GammaContact::Gait gait;
    static float windAt(const Weather::Data& d,float px,float pz){
        // Same moving gust crests as windField in GammaHorizon.hlsl.
        float speed=range(d.wind.x,d.wind.y);
        float u=d.wind.x/std::max(.001f,speed),v=d.wind.y/std::max(.001f,speed);
        float t=d.marsh.w;
        float phase=(px*u+pz*v)*.28f-1.44f*t+.47f*std::sin((pz*u-px*v)*.29f-t*.46f);
        float a=unit((std::sin(phase)+.28f*std::sin(phase*1.61f+t*.21f)+.28f)/1.31f);
        return unit(speed*(std::max(.14f,1-.86f*d.wind.z)+2.65f*d.wind.z*a*a*(3-2*a))*.18f);
    }
    void update(const Camera& eye,const WalkController& body,const Weather::Data& d,float dt){
        if(!active)return;
        pause(false);
        if(!offline)master->SetVolume(soundMuted?0:soundLevel*.095f);
        float px=eye.hasBody?eye.bodyAnchor.x:float(eye.x);
        float pz=eye.hasBody?eye.bodyAnchor.z:float(eye.z);
        float cs=std::cos(angle),sn=std::sin(angle);
        x=(px+74)*cs-(pz+780)*sn;
        z=(px+74)*sn+(pz+780)*cs;
        yaw=eye.yaw-angle;
        if(underground){x=px+74;z=pz+780;yaw=eye.yaw;}
        serviceAudio(!underground||z<0);
        float moved=range(x-lastX,z-lastZ);
        bool cut=!havePosition||moved>.45f;
        lastX=x;lastZ=z;havePosition=true;
        if(cut)moved=0;
        float speed=moved/std::max(.001f,dt);
        float fast=unit((speed-1.6f)*.55f);
        bool jumping=body.rise>0;
        const auto contact=gait.advance(px,pz,jumping,body.crouch,dt);
        bool landing=contact==GammaContact::Gait::Landing;
        float wet=unit(d.climate.y);
        float brush=MarshTour::deck(x,z)?0:unit((std::abs(x)-1.45f)*.86f+.24f)*unit((z+4)*.5f);
        if(contact!=GammaContact::Gait::None){
                float side=(++foot%2?.14f:-.14f);
                bool planks=MarshTour::deck(x+side*std::cos(yaw),z-side*std::sin(yaw));
                float volume=(landing?.61f:.38f+.11f*fast)*(1-.46f*body.crouch);
                float pitch=(landing?.77f:.94f+.10f*fast)+random()*.09f;
                UINT base=underground?(z>9&&z<20?(x<1.1f?Mud:Wood):Dry):planks?Wood:wet>.68f?Mud:Dry;
                shot(base+UINT(random()*4),volume,pitch,side,0);
                if(!underground&&brush>.12f&&!planks)shot(Brush,.28f*brush,pitch*.9f,-side,0);
        }
        float follow=1-std::exp(-4*dt);
        float outside=1;
        if(Passage::enabled){
            auto p=Passage::local(px,pz,underground);
            outside=std::clamp(float(5.9-p.z)/2.6f,0.f,1.f);
        }
        gust+=(windAt(d,px,pz)-gust)*follow;
        rain+=(unit(d.rates.x)-rain)*follow;
        night+=(unit(1-d.cycle.x)-night)*follow;
        // Directed shore, frog and reed beds. Diffuse wind and precipitation
        // stay wide when the player turns away from the marsh.
        auto layer=[&](UINT n,float gain,float u,float v=0,float reach=0){
            auto& c=channel[n];
            if(Passage::enabled&&!underground)gain*=.08f+.92f*outside;
            c.gain+=(gain-c.gain)*follow;
            c.x=u;c.z=v;c.range=reach;c.positioned=reach>0;c.pan=u;
            mix(c);
        };
        if(underground){
            if(Passage::enabled){waitThunder=-1;lit=false;layer(2,0,-.72f);layer(3,0,.72f);layer(6,0,0);}
            layer(0,.047f,-.62f);layer(1,.05f,.56f);
            layer(4,.038f,-1.7f,3,3.2f);
            layer(5,.38f,-.6f,14,6);
            layer(7,.42f*vault.surge,.14f,22.34f,3.9f);
            for(UINT i=loops;i<channels;i++)if(channel[i].positioned)mix(channel[i]);
            if(z>=9&&z<=20){
                for(unsigned i=0;i<3;i++)if(vault.drips&(1u<<i)){
                    const auto& leak=VaultEvents::leaks[i];
                    shot(Drip,leak.strength*.54f,.85f+.11f*i,leak.x,leak.z,3.4f);
                }
            }else if((waitDrip-=dt)<=0){
                shot(Drip,.27f,.71f+.39f*random(),random()<.5f?-2.f:2.f,z+random()*6-2.3f,2.8f);
                waitDrip=.48f+random()*2.92f;
            }
            if((waitGrowl-=dt)<=0){
                shot(Growl,.42f,.59f+.14f*random(),1.8f,z>16?13.f:19.f,11.f);
                waitGrowl=22+random()*22;
            }
            if(vault.crack)shot(Arc,.72f,1.f,VaultEvents::arc.x,VaultEvents::arc.z,10.f);
            if(vault.shot)shot(Gun,.79f,.93f+.09f*random(),.12f,0);
            return;
        }
        float canopy=.055f+.17f*gust;
        float breeze=right(d.wind.x*cs-d.wind.y*sn,d.wind.x*sn+d.wind.y*cs);
        layer(0,canopy,-.59f+breeze*.26f);
        layer(1,canopy,.59f+breeze*.26f);
        layer(2,.295f*rain,-.72f);
        layer(3,.295f*rain,.72f);
        layer(4,.21f*unit(d.rates.y),.03f);
        layer(5,.32f+.07f*gust,.65f,3.6f,5);
        layer(6,(.018f+.144f*night)*(1-.76f*rain),5,6,10);
        layer(7,(.04f+.13f*gust+.06f*brush),-3.2f,.9f,5);
        for(UINT i=loops;i<channels;i++)if(channel[i].positioned)mix(channel[i]);
        if((waitDrip-=dt)<=0){
            float moisture=unit(.17f*wet+rain+.65f*d.rates.y);
            if(moisture>.04f)shot(Drip,.085f*std::sqrt(moisture),.72f+.52f*random(),
                -2.7f+5.8f*random(),1.6f+random()*2.7f,4);
            waitDrip=(.21f+random()*1.3f)/std::max(.12f,moisture);
        }
        if((waitCrow-=dt)<=0){
            if(outside>.5f&&night<.56f&&rain<.7f)shot(Crow,.29f,.79f+.24f*random(),random()<.5f?-9.f:10.f,6,10);
            waitCrow=12+random()*23;
        }
        if((waitGrowl-=dt)<=0){
            if(night>.48f||d.climate.z>.88f)
                shot(Growl,.31f,.59f+.20f*random(),random()<.5f?-12.f:13.f,9,14);
            waitGrowl=27+random()*32;
        }
        // Use the same flash envelope as the sky. One delayed event per
        // rising edge, even when weather changes before the sound arrives.
        bool flash=d.marsh.y>.68f;
        if(flash&&!lit)waitThunder=.80f+random()*1.22f;
        lit=flash;
        if(waitThunder>=0&&(waitThunder-=dt)<=0){
            shot(random()<.5f?Thunder:Roll,.82f,.84f+.20f*random(),random()<.5f?-160.f:160.f,420,840);
            waitThunder=-1;
        }
    }
};

// Short, silent device test. Never changes the system volume.
static void verifyMarshSound(){
    soundMuted=true;
    MarshSound s;
    check(s.start(),"XAudio2 device or marsh.sfx");
    // Exercise the live XAudio path and the same gains used in the film.
    auto& probe=s.channel[0];
    const auto saved=probe;
    s.x=s.z=s.yaw=0;
    probe.positioned=true;probe.x=1;probe.z=0;probe.range=1;probe.gain=1;
    s.mix(probe);
    const float right=probe.right;
    check(right>4*probe.left&&std::abs(right*right+probe.left*probe.left-.25f)<.0001f,"sound right / falloff");
    s.yaw=3.14159265f;s.mix(probe);
    check(std::abs(probe.left-right)<.0001f,"sound rotation");
    probe.x=3;s.mix(probe);
    check(std::abs(probe.left-right*.2f)<.0001f,"sound distance");
    probe=saved;s.yaw=0;
    Weather::Data d{};d.cycle.x=1;d.wind={3,1,.6f,.2f};
    WalkController body;
    Camera eye;
    auto move=[&](float u,float v){
        eye.x=-74+u*std::cos(.14)+v*std::sin(.14);
        eye.z=-780+v*std::cos(.14)-u*std::sin(.14);
        s.update(eye,body,d,.05f);
    };
    auto count=[&](UINT type){return s.events[type]+s.events[type+1]+s.events[type+2]+s.events[type+3];};
    if(underground){
        vault.shot=true;move(0,0);vault.shot=false;
        for(int i=1;i<=10;i++)move(0,i*.09f);
        check(count(s.Dry)&&s.events[s.Gun]==1&&s.events[s.Drip]&&!s.events[s.Crow],"vault events");
        const auto before=s.events[s.Drip];
        eye.x=-74;eye.z=-768;
        for(float t:{.15f,.21f,.21f,.24f}){
            vault.advance(t,0,false);
            s.update(eye,body,d,.03f);
        }
        check(s.events[s.Drip]==before+1,"leak event repeated or missing");
        eye.z=-763;
        for(float t:{2.90f,2.94f,2.94f,2.98f}){
            vault.advance(t,0,false);
            s.update(eye,body,d,.03f);
        }
        check(s.events[s.Arc]==1,"arc event repeated or missing");
        s.pause(true);s.pause(false);
        return;
    }
    move(0,0);
    for(int i=1;i<=10;i++)move(0,-i*.09f);
    check(count(s.Dry)==1,"dry shore step");
    s.waitCrow=0;
    move(-1.4f,.33f);
    for(int i=1;i<=10;i++)move(-1.4f,.33f+.085f*i);
    check(count(s.Wood)==1&&s.events[s.Crow]==1,"deck and crow");
    d.climate.y=1;d.rates.x=1;d.cycle.x=0;
    move(2.7f,-1);
    body.rise=.4f;
    for(int i=0;i<10;++i)move(2.7f,-1+.09f*i);
    check(!count(s.Mud),"footstep in air");
    body.rise=0;
    s.waitGrowl=s.waitDrip=0;
    d.marsh.y=1;
    move(2.7f,0);
    check(count(s.Mud)==1&&s.events[s.Brush]&&s.events[s.Growl]&&s.events[s.Drip],"wet landing and wildlife");
    check(!s.events[s.Thunder]&&!s.events[s.Roll],"instant thunder");
    for(int i=0;i<44;++i)move(2.7f,0);
    check(s.events[s.Thunder]+s.events[s.Roll]==1&&s.channel[2].gain>.25f,"storm response");
    check(count(s.Mud)==1&&s.gust>0&&s.night>.95f,"stationary listener");
    s.pause(true);s.pause(false);
    Sleep(90);
    XAUDIO2_VOICE_STATE status{};
    s.channel[0].voice->GetState(&status);
    check(status.SamplesPlayed>0&&status.BuffersQueued==1,"no XAudio2 rendering");
}
