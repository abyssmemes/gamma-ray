// R4 keeps material references stable. Only level-specific image payloads
// participate here. Shared props, actors and user texture handles are excluded.
struct MapStream {
    struct Image {
        ref_texture tex;
        std::string name;
        unsigned zone;
        unsigned retry=0,hold=0;
        bool unloaded=false;
    };
    std::vector<Image> images;
    std::set<std::string> known;
    unsigned frame=~0u,evicted=0,published=0,discarded=0;
    unsigned long long freed=0;
    unsigned last[GammaAtlas::capacity]{};
    unsigned neighbours=0;
    GammaStreaming::Motion motion;
    GammaMemoryMonitor monitor;
    struct Request {
        std::string name;
        size_t index=0;
        u32 bytes=0;
        ComPtr<ID3D11Resource> surface;
        static void run(void* address,const std::atomic<bool>& stop){
            auto& q=*static_cast<Request*>(address);
            // texture_load(false) uses the per-call DDS reader and D3D11
            // device. Context binding and SRV publication stay on this thread.
            if(!stop.load())q.surface.Attach(RImplementation.texture_load(q.name.c_str(),q.bytes,false));
        }
    } request;
    std::unique_ptr<GammaTasks::Batch> batch;
    GammaTasks::Pool worker;
    ~MapStream(){
        worker.close();
        Msg("* Gamma maps: tracked %u warm %u discarded %u evicted %u cumulativeBytes %llu",
            unsigned(images.size()),published,discarded,evicted,freed);
    }
    void remember(const std::string& name,unsigned zone){
        if(!known.insert(name).second)return;
        Image entry{};entry.name=name;entry.zone=zone;
        entry.tex.create(name.c_str());
        if(entry.tex)images.push_back(entry);
    }
    void update(const GammaAtlas::World& w,unsigned current){
        if(frame==Device.dwFrame)return;
        frame=Device.dwFrame;
        const auto eye=Device.vCameraPosition;
        motion.step(eye.x,eye.z,Device.fTimeDelta);
        monitor.update(HW.pDevice);
        const auto pressure=monitor.policy.level;
        bool wanted[GammaAtlas::capacity]{};
        unsigned retired=0;
        Fvector ahead=eye;
        ahead.x+=motion.vx*motion.lead();ahead.z+=motion.vz*motion.lead();
        const float reach=pressure==2?24.f:pressure?42.f:68.f;
        const auto nearby=w.approach(current,eye,ahead,reach)|
            (neighbours&w.approach(current,eye,ahead,reach+12.f));
        if(neighbours!=nearby){
            neighbours=nearby;
            Msg("* Gamma thresholds: camera %u preload %u",current,neighbours);
        }
        for(unsigned i=1;i<w.count;++i){
            const auto& b=w.zones[i].bounds;
            float x=ahead.x,z=ahead.z;
            float dx=x-std::clamp(x,b.min.x,b.max.x);
            float dz=z-std::clamp(z,b.min.z,b.max.z);
            const float range=pressure==2?110.f:pressure?210.f:370.f;
            wanted[i]=current==i||(neighbours&(1u<<i))||(i<GammaAtlas::Underpass&&current<GammaAtlas::Underpass&&dx*dx+dz*dz<=range*range);
            if(wanted[i]||!last[i])last[i]=Device.dwTimeGlobal;
        }
        if(batch&&worker.completed()){
            const bool ok=worker.wait();
            batch.reset();
            auto& image=images[request.index];
            auto* tex=image.tex._get();
            if(ok&&request.surface&&wanted[image.zone]&&!tex->flags.bLoaded){
                tex->surface_set(request.surface.Get());
                tex->flags.bLoaded=TRUE;tex->flags.bLoadedAsStaging=FALSE;
                tex->flags.MemoryUsage=request.bytes;
                tex->PostLoad();image.unloaded=false;
                ++published;
            }else{
                image.retry=frame+120;
                ++discarded;
            }
            request.surface.Reset();
        }
        size_t pick=images.size();
        for(size_t i=0;i<images.size();i++){
            auto& image=images[i];
            auto* tex=image.tex._get();
            // If a shadow or mirror needed an evicted map, keep it warm
            // across subsequent views rather than forcing synchronous reloads.
            if(image.unloaded&&tex->flags.bLoaded){
                image.hold=frame+(pressure==2?150:900);image.unloaded=false;
            }
            if(!wanted[image.zone]){
                if(frame<image.hold)continue;
                if(tex->flags.bLoaded&&Device.dwTimeGlobal-last[image.zone]>(pressure?900u:3500u)&&retired<3){
                    freed+=tex->flags.MemoryUsage;
                    tex->Unload();image.unloaded=true;++retired;++evicted;
                }
            }else if(!batch&&!tex->flags.bLoaded&&image.retry<=frame&&
                     (pick==images.size()||image.zone==current))pick=i;
        }
        if(pick==images.size()||batch||!worker.size())return;
        request.index=pick;request.name=images[pick].name;request.bytes=0;
        batch=std::make_unique<GammaTasks::Batch>();
        if(!batch->add(Request::run,&request)||!worker.submit(*batch))batch.reset();
    }
};
static MapStream* stream=nullptr;
