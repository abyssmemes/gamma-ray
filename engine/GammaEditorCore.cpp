#define GAMMA_GRE_CORE
#define GAMMA_MARSH_DEMO
#include "GammaHorizon.cpp"
#include "GammaEditorCore.h"

namespace GammaCore {
static_assert(image_bytes==GammaView::bytes);
static_assert(grid_size==3*GammaHorizon::cells+1);
// Horizon currently owns one set of camera and temporal state per process.
static std::atomic_flag occupied=ATOMIC_FLAG_INIT;
struct View {
    GammaView::Shared mailbox{};
    GammaHorizon::StudioDepth plane{};
    std::thread thread;
    std::atomic<bool> running{true};
    std::wstring folder,models,heights;

    void draw(){
        using namespace GammaHorizon;
        editorChannel=&mailbox;
        editorCache=std::filesystem::path(folder).parent_path().parent_path()/L"shader-cache";
        tour=MarshTour{};
        tour.enabled=true;
        cam=Camera{};
        cam.forest=!models.empty();
        cam.fly=true;
        while(!mailbox.lock())std::this_thread::yield();
        const auto first=mailbox.pose;
        mailbox.unlock();
        cam.x=first.x;cam.y=first.y;cam.z=first.z;
        cam.yaw=first.yaw;cam.pitch=first.pitch;cam.roll=first.roll;cam.lens=first.lens;
        const auto settings=studioSettings(folder,true,true);
        auto renderer=std::make_unique<Renderer>(GammaView::height,GammaView::height);
        auto& r=*renderer;
        r.weather.editorProfile=true;
        r.weather.temporalRequested=true;
        r.weather.path=folder+L"environment.grw";
        r.rayRequested=settings.v[GammaVideo::Shadows]==2;
        r.prefer12=r.rayRequested||settings.provider()!=0;
        const auto transforms=folder+L"placements.grx";
        if(!models.empty()){
            if(GetFileAttributesW(transforms.c_str())!=INVALID_FILE_ATTRIBUTES)r.scene.studioOverlay=transforms;
            r.probes.open(models.c_str());
            r.weather.readLights(models.c_str());
            r.weather.readAir(models.c_str());
        }
        r.init(nullptr,!models.empty());
        r.stream.source.open(heights.c_str(),r.owner);
        r.openPaint();
        if(!models.empty()){
            r.scene.open(models.c_str(),r.device.Get(),r.depth.Get());
            if(r.probes.file)r.weather.readCubes(r.device.Get(),r.context.Get(),models.c_str(),r.probes.h.hash);
        }
        r.update(cam,true,false);
        applyVideo(r,nullptr,settings);
        studioViewLoop(r,mailbox,&plane);
        studioReport(r,folder);
    }
    void run() noexcept {
        try{draw();}
        catch(const std::exception& e){
            if(mailbox.alive())std::ofstream(std::filesystem::path(folder)/L"horizon-error.log")<<e.what()<<'\n';
        }catch(...){}
        running=false;
    }
};

View* start(const wchar_t* dir,const wchar_t* models,const wchar_t* heights,const uint8_t* pose) noexcept{
    if(!pose||!*heights||!*dir||occupied.test_and_set())return nullptr;
    try{
        auto v=std::make_unique<View>();
        v->folder=std::wstring(dir)+L"/";
        v->models=models;
        v->heights=heights;
        memcpy(&v->mailbox.pose,pose,sizeof(GammaView::Pose));
        GammaHorizon::check(v->mailbox.pose.valid(),"Invalid editor camera");
        v->mailbox.heartbeat=LONG(GetTickCount());
        v->thread=std::thread(&View::run,v.get());
        return v.release();
    }catch(...){occupied.clear();return nullptr;}
}
bool alive(View* view) noexcept{return view&&view->running;}
bool exchange(View* view,const uint8_t* pose,uint8_t* rgba,uint8_t* depth,unsigned* dimensions) noexcept{
    if(!alive(view))return false;
    auto& channel=view->mailbox;
    InterlockedExchange(&view->plane.requested,depth?1:0);
    GammaView::Pose camera;
    memcpy(&camera,pose,sizeof(camera));
    if(!camera.valid())return false;
    InterlockedExchange(&channel.heartbeat,LONG(GetTickCount()));
    if(channel.lock()){
        channel.pose=camera;
        channel.unlock();
    }
    if(!InterlockedCompareExchange(&channel.ready,0,0))return false;
    if(depth){
        if(!dimensions||!view->plane.width){
            InterlockedExchange(&channel.ready,0);
            return false;
        }
        dimensions[0]=view->plane.width;
        dimensions[1]=view->plane.height;
        memcpy(depth,view->plane.pixels,dimensions[0]*dimensions[1]*sizeof(float));
    }
    memcpy(rgba,channel.pixels,image_bytes);
    InterlockedExchange(&channel.ready,0);
    return true;
}
void stop(View* view) noexcept{
    if(!view)return;
    InterlockedExchange(&view->mailbox.stop,1);
    view->thread.join();
    delete view;
    occupied.clear();
}
struct Ground{
    GammaMemory::Ledger ledger{{2*1024*1024,0}};
    GammaMemory::Owner owner{ledger,0};
    GammaHorizon::HeightFile source;
    GammaHorizon::GroundPages<GammaHorizon::HeightFile> pages;
    GammaHorizon::Tile previous{};
    ~Ground(){pages.close();source.retire(owner);}
};
Ground* open(const wchar_t* path) noexcept{
    try{
        auto g=std::make_unique<Ground>();
        g->source.open(path,g->owner);
        g->pages.open();
        return g.release();
    }catch(...){return nullptr;}
}
int update(Ground* g,double x,double z,float* output) noexcept{
    if(!g)return -1;
    if(!(std::abs(x)<8192&&std::abs(z)<8192)){g->previous={};return -1;}
    try{
        g->pages.update(g->source,x,-z);
        if(!g->pages.grid(g->previous,output+2))return 0;
        output[0]=float(g->previous.x+GammaHorizon::leaf/2);
        output[1]=-float(g->previous.z+GammaHorizon::leaf/2);
        return 1;
    }catch(...){return -1;}
}
void close(Ground* ground) noexcept{delete ground;}
}
