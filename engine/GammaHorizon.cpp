// Separate terrain lab in the engine executable, before AXR game startup.
#define NOMINMAX
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <shellapi.h>
#include <shlobj.h>
#include "GammaVideo.h"
#include "GammaHeadroom.h"
#include "GammaRegionPlan.h"
#include "GammaDetail.h"
#include "GammaPageFeedback.h"
#include "GammaBackend12.h"
#include "GammaDevelop12.h"
#include "GammaUpscale12.h"
#include "GammaWaterTrail.h"
#include "GammaLightGrid.h"
#include "GammaScattering.h"
#include <unordered_map>
#include <fstream>
#include <filesystem>
#ifdef GAMMA_MARSH_DEMO
#include "GammaViewBridge.h"
#include <xaudio2.h>
#pragma comment(lib,"xaudio2.lib")
#pragma comment(lib,"ole32.lib")
#endif
#pragma comment(lib,"shell32.lib")
#include <d3d11.h>
#include <d3dcompiler.h>
#include <wrl/client.h>
#include <cstdio>
#include <memory>
#include <stdexcept>
#include <chrono>
#include <string>
#include "GammaHorizon.h"
#include "GammaFramePacer.h"
#include "GammaBatch.h"
#include "GammaBudget.h"
#include "GammaHeightFile.h"
#include "GammaGroundPages.h"
#pragma comment(lib,"d3d11.lib")
#pragma comment(lib,"d3dcompiler.lib")

#ifdef GAMMA_MARSH_DEMO
#include "GammaPause.inl"
#endif
namespace GammaHorizon {
using Microsoft::WRL::ComPtr;
static const char* const shaderSections[]={
#include "GammaHorizon.inc"
};
static void check(bool ok,const char* message){
    if(!ok)throw std::runtime_error(message);
}
static void dx(HRESULT hr){check(SUCCEEDED(hr),"DX11 operation failed");}
struct Vec {
    float x,y,z;
    float dot(Vec b)const{return x*b.x+y*b.y+z*b.z;}
    Vec operator+(Vec b)const{return {x+b.x,y+b.y,z+b.z};}
    Vec operator*(float k)const{return {x*k,y*k,z*k};}
};
struct View {
    Vec right; float tx;
    Vec up; float ty;
    Vec forward; float debug;
    float camX,camZ,alt,time;
    float fx,fz,culling,foliage;
    float viewport[4];
    // Sample offset in NDC, resolve enabled, history weight. The previous
    // basis describes the unjittered pixel grid of the stored HDR image.
    float jitter[4]{};
    Vec oldRight{};float oldTx=0;
    Vec oldUp{};float oldTy=0;
    Vec oldForward{};float oldTime=0;
    Vec eyeStep{};float plantMotion=0;
    float oldWind[4]{};
    // Projection of the image actually stored in the planar target.
    Vec mirrorRight{};float mirrorTx=0;
    Vec mirrorUp{};float mirrorTy=0;
    Vec mirrorForward{};float mirrorJx=0;
    Vec mirrorStep{};float mirrorJy=0;
    float frame[4]{}; // allocated texture and display dimensions
    // Guard band for waves and small turns between mirror updates.
    // Culling and drawing must use the same expanded frustum.
    View mirrorFrustum()const{
        View v=*this;
        v.tx*=1.04f;v.ty*=1.04f;
        v.jitter[0]=v.jitter[1]=0;
        return v;
    }
    bool sees(Vec mid,Vec half)const{
        auto inside=[&](Vec plane){
            return plane.dot(mid)+std::abs(plane.x)*half.x+
                std::abs(plane.y)*half.y+std::abs(plane.z)*half.z>=-.01f;
        };
        return inside(forward)&&inside(forward*tx+right)&&inside(forward*tx+right*(-1))&&
            inside(forward*ty+up)&&inside(forward*ty+up*(-1));
    }
};
struct Camera {
    double x=-74,z=-780;
    float y=0,yaw=.14f,pitch=-.115f,lens=.66f;
    bool fly=false,debug=false,forest=true;
    float roll=0;
    Vec bodyAnchor{};
    bool hasBody=false;
    float rise=0,crouch=0;
    static constexpr unsigned clayMode=11,probeMode=12,skyAccessMode=13,wetMode=14;
    unsigned materialMode=0;
    void move(float dt,float tourSpeed=0){
        auto down=[](int k){return (GetAsyncKeyState(k)&0x8000)?1.f:0.f;};
        yaw+=(down(VK_RIGHT)-down(VK_LEFT))*1.4f*dt;
        pitch=std::clamp(pitch+(down(VK_UP)-down(VK_DOWN))*dt,-1.48f,1.48f);
        const float a=down('W')-down('S'),b=down('D')-down('A');
        const float speed=dt*(tourSpeed>0?tourSpeed:fly?(down(VK_SHIFT)?460.f:72.f):(down(VK_SHIFT)?11.f:3.8f));
        const float step=speed/std::max(1.f,std::sqrt(a*a+b*b));
        x=std::clamp(x+step*(a*std::sin(yaw)+b*std::cos(yaw)),-8190.,8190.);
        z=std::clamp(z+step*(a*std::cos(yaw)-b*std::sin(yaw)),-8190.,8190.);
        if(fly)y+=speed*(down('E')-down('Q'));
    }
    View view(float time,float aspect,int sx,int sz)const{
        float c=std::cos(yaw),s=std::sin(yaw),p=std::sin(pitch),q=std::cos(pitch);
        auto focus=[](double d){return float(d-std::clamp(d,-6.,6.));};
        Vec right{c,0,-s},up{-s*p,q,-c*p};
        if(roll!=0){
            const float a=std::cos(roll),b=std::sin(roll);
            const Vec old=right;right=right*a+up*b;up=up*a+old*(-b);
        }
        return {right,lens*aspect,up,lens,{s*q,p,c*q},debug?1.f:0.f,
            float(x),float(z),y,time,focus(sx-x),focus(sz-z),{}};
    }
};
struct Patch {float x,z,size;unsigned address;};
struct Job {
    HeightFile* source;
    Tile tile;
    unsigned slot;
    Page page;
    static void run(void* data,const std::atomic<bool>& cancel){
        auto& job=*static_cast<Job*>(data);
        if(!cancel.load())job.source->fill(job.tile,job.page);
    }
};
struct Resident {Tile tile;unsigned slot,mask;};
struct Heights {float lo,hi;};
struct Stream {
    using Map=std::map<Tile,unsigned>;
    Map current,next;
    std::vector<Resident> draw;
    std::vector<Tile> misses;
    std::array<Heights,slots> bounds{};
    HeightFile source;
    GroundPages<HeightFile> collision;
    // At most five 128 m parents split on either axis. Keep ground support
    // for their 100 leaves in each of the two overlapping covers only.
    static constexpr unsigned maxGround=200;
    struct Ground {float y[side*side];};
    std::unique_ptr<Ground[]> ground;
    std::array<int,slots> groundSlot{};
    std::vector<unsigned> freeGround;
    static constexpr unsigned chunk=16;
    std::unique_ptr<Job[]> jobs;
    std::unique_ptr<GammaTasks::Batch> batch;
    GammaTasks::Pool workers;
    int centerX=0,centerZ=0,targetX=0,targetZ=0;
    unsigned maxBatch=chunk;
    unsigned building=0,uploads=0,reused=0,evicted=0,changes=0;
    ~Stream(){workers.close();}
    void init(){
        collision.open();
        ground=std::make_unique<Ground[]>(maxGround);
        groundSlot.fill(-1);
        for(unsigned i=0;i<maxGround;++i)freeGround.push_back(i);
        jobs=std::make_unique<Job[]>(chunk);
        check(workers.open(std::min(4u,GammaTasks::Batch::automatic())),"terrain workers");
    }
    bool retire(){
        if(!collision.retire())return false;
        if(batch){
            if(!workers.completed())return false;
            workers.wait();batch.reset();
        }
        building=0;
        misses.clear();current.clear();next.clear();draw.clear();
        groundSlot.fill(-1);freeGround.clear();
        for(unsigned i=0;i<maxGround;++i)freeGround.push_back(i);
        ++changes;
        return true;
    }
    bool groundHeight(double px,double pz,float& height)const{
        if(collision.lookup(px,pz,height))return true;
        const int x=int(px+halfExtent)/leaf*leaf-halfExtent;
        const int z=int(pz+halfExtent)/leaf*leaf-halfExtent;
        const auto it=current.find({x,z,leaf});
        if(it==current.end()||groundSlot[it->second]<0)return false;
        const auto& g=ground[groundSlot[it->second]];
        auto sample=[&](int a,int b){return g.y[((b-z)/cell)*side+(a-x)/cell];};
        height=surface(sample,px,pz);
        return true;
    }
    void support(Camera& cam)const{
        float base=0;
        check(groundHeight(cam.x,cam.z,base),"missing ground");
        const float floorY=std::max(0.f,base)+1.78f;
        cam.y=cam.fly?std::clamp(cam.y,floorY,12000.f):floorY;
    }
    void plan(int x,int z){
        const auto tiles=cover(x,z);
        check(tiles.size()<=maxTiles,"terrain tile budget");
        targetX=x;targetZ=z;
        std::array<bool,slots> pinned{};
        for(auto& it:current)pinned[it.second]=true;
        for(auto& tile:tiles){
            auto old=current.find(tile);
            if(old==current.end())misses.push_back(tile);
            else next.emplace(*old);
        }
        unsigned slot=0;
        for(auto& tile:misses){
            while(slot<slots&&pinned[slot])++slot;
            check(slot<slots,"no free terrain slot");
            next.emplace(tile,slot++);
        }
    }
    template<class Upload> void update(double x,double z,Upload upload,bool blocking){
        if(batch){
            if(!blocking&&!workers.completed())return;
            check(workers.wait(),"terrain job cancelled");
            batch.reset();
            for(unsigned i=0;i<building;++i){
                auto& job=jobs[i];
                Heights limits{1e8f,-1e8f};
                for(auto& a:job.page.points){
                    limits.lo=std::min(limits.lo,std::min(a.height,a.parent));
                    limits.hi=std::max(limits.hi,std::max(a.height,a.parent));
                }
                bounds[job.slot]=limits;
                if(job.tile.size==leaf){
                    check(!freeGround.empty(),"ground budget");
                    const auto id=freeGround.back();freeGround.pop_back();
                    groundSlot[job.slot]=int(id);
                    for(int p=0;p<side*side;++p)ground[id].y[p]=job.page.points[p].height;
                }
                upload(job.slot,job.page);
                ++uploads;
            }
        }
        if(next.empty()){
            int sx=int(std::round(x/8))*8,sz=int(std::round(z/8))*8;
            if(!current.empty()&&sx==centerX&&sz==centerZ)return;
            plan(sx,sz);
        }
        if(!misses.empty()){
            batch=std::make_unique<GammaTasks::Batch>();
            building=std::min(blocking?chunk:maxBatch,unsigned(misses.size()));
            for(unsigned i=0;i<building;++i){
                Job& job=jobs[i];
                job.source=&source;
                job.tile=misses.back();misses.pop_back();
                job.slot=next.at(job.tile);
                check(batch->add(Job::run,&job)!=0,"terrain batch capacity");
            }
            check(workers.submit(*batch),"terrain submission");
            return;
        }
        // The full previous cover stayed pinned until the final upload.
        for(auto& it:current){
            if(next.count(it.first)){++reused;continue;}
            ++evicted;
            int& id=groundSlot[it.second];
            if(id>=0){freeGround.push_back(unsigned(id));id=-1;}
        }
        current.swap(next);next.clear();
        centerX=targetX;centerZ=targetZ;
        draw.clear();
        for(auto& it:current)draw.push_back({it.first,it.second,edges(it.first,current)});
        ++changes;
    }
};
#include "GammaTextures.inl"
#include "GammaScene.inl"
#include "GammaForest.inl"
#include "GammaMarsh.inl"
#include "GammaWeather.inl"
#include "GammaRayShadows.inl"
#include "GammaProbes.inl"
#include "GammaLampShadows.inl"
#include "GammaGpuBudget.inl"
#include "GammaHud.inl"
#ifdef GAMMA_MARSH_DEMO
static GammaVideo::Menu menu;
#endif
#ifdef GAMMA_MARSH_DEMO
#include "GammaDrawStats.inl"
#endif
#include "GammaLanding.inl"
#include "GammaMemoryMonitor.inl"
struct Renderer {
    std::shared_ptr<LandingBlend> landing;
    float blendWeight=0;
    std::shared_ptr<Gamma12::Backend> native;
    Renderer* peer=nullptr;
    std::shared_ptr<GammaMemoryMonitor> monitor=std::make_shared<GammaMemoryMonitor>();
    const UINT width,height;
    UINT outputWidth,outputHeight,frameCap=144,quality=0;
    bool vsync=true,dynamic=false,prefer12=false;
    int provider=Gamma12::Upscale::requested();
    GammaVideo::Scale scale;
    explicit Renderer(UINT rows,UINT capacity=0):width(std::max(rows,capacity)*16/9),
        height(std::max(rows,capacity)),outputWidth(rows*16/9),outputHeight(rows){}
    static constexpr UINT indices=cells*cells*6;
    static constexpr GammaMemory::Amount payload{GroundPages<HeightFile>::bytes+sizeof(Job)*Stream::chunk+sizeof(Stream::Ground)*Stream::maxGround,
        sizeof(Page::points)*slots+sizeof(Patch)*maxTiles+sizeof(unsigned short)*indices+sizeof(View)};
    static constexpr GammaMemory::Amount terrainPages{0,sizeof(Page::points)*slots};
    static constexpr GammaMemory::Amount basePayload{payload.ram,payload.video-terrainPages.video};
    const GammaMemory::Amount foliage{Forest::sideCount*Forest::sideCount*sizeof(UINT),Forest::bytes(width,height)};
    std::unique_ptr<Forest> forest;
    // Preserve the existing streaming headroom after widening scene and
    // reflection to FP16 and adding the packed HDR composite.
    // Full-res HDR + composite (12), GTAO (8), TAA (12), motion (4)
    // and four half-res buffers (7), including the previous mist. Include two tiled visibility grids.
    const UINT hdrExtra=ScatterVolume::bytes+sizeof(GammaAtmosphere::Table)+17*sizeof(Weather::Row)+8*Weather::cubeBytes+sizeof(GammaLighting::Grid)+Forest::cacheBytes+Weather::wetBytes+(32+GammaContact::Trail::capacity)*sizeof(Weather::Row)+CloudLayer::bytes+width*height*43+((width+7)/8)*((height+7)/8)*8+sizeof(float)+2*Weather::grassBytes+Weather::rippleBytes+18*sizeof(Weather::Row)+UINT(LampShadows::cost.video);
    GammaMemory::Ledger budget{{2*1024*1024,46*1024*1024+hdrExtra}};
    GpuBudget effects;
    MarshHud hud;
#ifdef GAMMA_MARSH_DEMO
    DrawStats materialStats;
    bool captureHud=false;
#endif
    Weather weather{budget};
    Probes probes{budget};
    LampShadows lamps{budget};
    GammaMemory::Owner owner{budget,1};
    GammaMemory::Owner forestOwner{budget,2};
    StaticScene scene{budget};
    bool rayRequested=RayShadows::requested(),rayFailed=false;
    std::unique_ptr<RayShadows> rays;
    ComPtr<ID3D11Buffer> rayControl;
    UINT lastRayFlags=~0u;
    void disableRays(const char* reason=nullptr){
        if(reason)OutputDebugStringA(reason);
        rays.reset();rayFailed=reason!=nullptr;scene.trackRays=false;
        for(auto& c:scene.cells)scene.releaseRays(c);
    }
    bool forestReady=false;
    bool allocated=false;
    Stream stream;
    GammaStreaming::Motion motion;
    ComPtr<ID3D11Device> device;
    ComPtr<ID3D11DeviceContext> context;
    ComPtr<IDXGISwapChain> swap;
    ComPtr<ID3D11Texture2D> color,depth;
    ComPtr<ID3D11RenderTargetView> target;
    ComPtr<ID3D11DepthStencilView> zview;
    ComPtr<ID3D11DepthStencilState> zstate,readOnlyDepth;
    bool previousJitter=false;
    bool earlyCull=GetEnvironmentVariableW(L"GAMMA_SKIP_EARLY_CULL",nullptr,0)==0;
    bool earlyDepth=GetEnvironmentVariableW(L"GAMMA_SKIP_PREPASS",nullptr,0)==0;
    ComPtr<ID3D11RasterizerState> raster;
    ComPtr<ID3D11VertexShader> skyVS,landVS;
    ComPtr<ID3D11PixelShader> skyPS,landPS;
    ComPtr<ID3D11Buffer> pages,patches,ib,constants;
    ComPtr<ID3D11ShaderResourceView> heights,instances;
    #include "GammaTerrainPaint.inl"
    unsigned visible=0,inView=0;
    Camera previous{};
    unsigned lastCover=0,lists=0;
    bool lastCull=false;
    ~Renderer(){
        stream.workers.close();
        stream.collision.close();
        stream.source.retire(owner);
        if(context)context->ClearState();
        forest.reset();
        if(forestReady)forestOwner.release(foliage);
        if(paintBytes)owner.release({0,paintBytes});
        if(allocated&&pages)owner.release(terrainPages);
        heights.Reset();instances.Reset();
        pages.Reset();patches.Reset();ib.Reset();constants.Reset();stream.jobs.reset();stream.ground.reset();
        if(allocated)owner.release(basePayload);
    }
    void buffer(ID3D11Buffer** dst,UINT size,UINT flags,const void* src=nullptr,UINT stride=0){
        D3D11_BUFFER_DESC desc{};
        desc.ByteWidth=size;desc.BindFlags=flags;
        if(stride){desc.MiscFlags=D3D11_RESOURCE_MISC_BUFFER_STRUCTURED;desc.StructureByteStride=stride;}
        D3D11_SUBRESOURCE_DATA initial{src,0,0};
        dx(device->CreateBuffer(&desc,src?&initial:nullptr,dst));
    }
    void structured(ComPtr<ID3D11Buffer>& data,ComPtr<ID3D11ShaderResourceView>& srv,UINT stride,UINT count){
        buffer(data.GetAddressOf(),stride*count,D3D11_BIND_SHADER_RESOURCE,nullptr,stride);
        D3D11_SHADER_RESOURCE_VIEW_DESC d{};
        d.ViewDimension=D3D11_SRV_DIMENSION_BUFFER;
        d.Buffer.NumElements=count;
        dx(device->CreateShaderResourceView(data.Get(),&d,&srv));
    }
    void init(HWND window,bool withScene,Renderer* parent=nullptr){
        D3D_FEATURE_LEVEL level=D3D_FEATURE_LEVEL_11_0;
        DXGI_SWAP_CHAIN_DESC chain{};
        chain.BufferDesc.Width=outputWidth;chain.BufferDesc.Height=outputHeight;
        chain.BufferDesc.Format=DXGI_FORMAT_R8G8B8A8_UNORM;
        chain.BufferCount=2;chain.OutputWindow=window;chain.Windowed=TRUE;
        chain.SampleDesc.Count=1;chain.BufferUsage=DXGI_USAGE_RENDER_TARGET_OUTPUT;
        if(parent){
            monitor=parent->monitor;
            device=parent->device;context=parent->context;native=parent->native;
            swap=parent->swap;color=parent->color;
        }else if(Gamma12::Backend::requested()||prefer12){
            try{
                native=std::make_shared<Gamma12::Backend>();
                native->open(window,outputWidth,outputHeight,device);
                context=native->context;
                if(window){
                    dx(native->chain.As(&swap));
                    color=Gamma12::Backend::colour(device.Get(),outputWidth,outputHeight);
                }
            }catch(const std::exception&){
                OutputDebugStringW(L"Gamma-Ray: DX12 init failed, using D3D11");
                color.Reset();swap.Reset();device.Reset();context.Reset();native.reset();
            }
        }
        if(!parent&&!native&&window){
            dx(D3D11CreateDeviceAndSwapChain(nullptr,D3D_DRIVER_TYPE_HARDWARE,nullptr,0,&level,1,
                D3D11_SDK_VERSION,&chain,&swap,&device,nullptr,&context));
            dx(swap->GetBuffer(0,IID_PPV_ARGS(&color)));
        }else if(!parent&&!native){
            dx(D3D11CreateDevice(nullptr,D3D_DRIVER_TYPE_HARDWARE,nullptr,0,&level,1,
                D3D11_SDK_VERSION,&device,nullptr,&context));
        }
        D3D11_TEXTURE2D_DESC d{};
        d.Width=width;d.Height=height;d.MipLevels=d.ArraySize=d.SampleDesc.Count=1;
        d.Format=chain.BufferDesc.Format;d.BindFlags=D3D11_BIND_RENDER_TARGET;
        if(!window)dx(device->CreateTexture2D(&d,nullptr,&color));
        dx(device->CreateRenderTargetView(color.Get(),nullptr,&target));
        d.Format=DXGI_FORMAT_R32_TYPELESS;d.BindFlags=D3D11_BIND_DEPTH_STENCIL|D3D11_BIND_SHADER_RESOURCE;
        dx(device->CreateTexture2D(&d,nullptr,&depth));
        D3D11_DEPTH_STENCIL_VIEW_DESC dv{};
        dv.Format=DXGI_FORMAT_D32_FLOAT;dv.ViewDimension=D3D11_DSV_DIMENSION_TEXTURE2D;
        dx(device->CreateDepthStencilView(depth.Get(),&dv,&zview));
        D3D11_DEPTH_STENCIL_DESC ds{};
        ds.DepthEnable=TRUE;ds.DepthWriteMask=D3D11_DEPTH_WRITE_MASK_ALL;ds.DepthFunc=D3D11_COMPARISON_GREATER_EQUAL;
        dx(device->CreateDepthStencilState(&ds,&zstate));
        ds.DepthWriteMask=D3D11_DEPTH_WRITE_MASK_ZERO;
        ds.DepthFunc=D3D11_COMPARISON_EQUAL;
        dx(device->CreateDepthStencilState(&ds,&readOnlyDepth));
        D3D11_RASTERIZER_DESC rs{};
        rs.FillMode=D3D11_FILL_SOLID;rs.CullMode=D3D11_CULL_NONE;rs.DepthClipEnable=TRUE;
        dx(device->CreateRasterizerState(&rs,&raster));
        std::string shader;
        for(auto section:shaderSections)shader+=section;
        D3D_SHADER_MACRO switches[4]{};
        UINT define=0;
        if(underground)switches[define++]={"GAMMA_VAULT","1"};
        if(GetEnvironmentVariableW(L"GAMMA_RIGID_TIPS",nullptr,0))switches[define++]={"GAMMA_RIGID_TIPS","1"};
#ifdef GAMMA_INLINE_DXR
        if(native&&rayRequested&&withScene&&earlyDepth)switches[define++]={"GAMMA_DXR_CONTACT","1"};
#endif
        // Cache compiler output next to the standalone executable. A change
        // in any included HLSL section, macro or compiler flag gets a new key.
        auto hashBytes=[](uint64_t h,const void* memory,size_t length){
            auto bytes=static_cast<const unsigned char*>(memory);
            for(size_t i=0;i<length;i++)h=(h^bytes[i])*1099511628211ull;
            return h;
        };
        uint64_t sourceKey=hashBytes(14695981039346656037ull,shader.data(),shader.size());
        for(UINT i=0;i<define;i++)sourceKey=hashBytes(sourceKey,switches[i].Name,strlen(switches[i].Name));
        bool diskCache=false;
#ifdef GAMMA_MARSH_DEMO
        std::error_code cacheError;
        std::filesystem::create_directories("shader-cache",cacheError);
        diskCache=!cacheError;
#endif
        auto compile=[&](const char* name,const char* profile){
            ComPtr<ID3DBlob> code,errors;
            const UINT options=D3DCOMPILE_OPTIMIZATION_LEVEL3|(profile[0]=='c'?D3DCOMPILE_IEEE_STRICTNESS:0);
            const auto cache="shader-cache/"+std::string(Passage::enabled&&underground?"vault-":"")+std::string(rayRequested&&native?"rt-":"")+std::string(name)+"-"+profile+".dxbc";
            const auto key=hashBytes(sourceKey,&options,sizeof options);
            if(diskCache){
                std::ifstream input(cache,std::ios::binary|std::ios::ate);
                auto bytes=std::streamoff(input.tellg())-16;
                if(bytes>32&&bytes<=16*1024*1024){
                    uint64_t header[2]{};
                    input.seekg(0);
                    if(input.read((char*)header,sizeof header)&&header[0]==key&&SUCCEEDED(D3DCreateBlob(size_t(bytes),&code))&&
                       input.read((char*)code->GetBufferPointer(),bytes)&&hashBytes(key,code->GetBufferPointer(),bytes)==header[1]&&
                       memcmp(code->GetBufferPointer(),"DXBC",4)==0)return code;
                    code.Reset();
                }
            }
            auto hr=D3DCompile(shader.data(),shader.size(),"GammaHorizon",switches,nullptr,name,profile,
                options,0,&code,&errors);
            if(FAILED(hr)&&errors)throw std::runtime_error((const char*)errors->GetBufferPointer());
            dx(hr);
            if(diskCache){
                const uint64_t header[]={key,hashBytes(key,code->GetBufferPointer(),code->GetBufferSize())};
                std::ofstream out(cache,std::ios::binary);
                out.write((const char*)header,sizeof header);
                out.write((const char*)code->GetBufferPointer(),code->GetBufferSize());
            }
            return code;
        };
        auto vs=[&](const char* name,ID3D11VertexShader** output){
            auto code=compile(name,"vs_5_0");
            dx(device->CreateVertexShader(code->GetBufferPointer(),code->GetBufferSize(),nullptr,output));
        };
        auto ps=[&](const char* name,ID3D11PixelShader** output){
            auto code=compile(name,"ps_5_0");
            dx(device->CreatePixelShader(code->GetBufferPointer(),code->GetBufferSize(),nullptr,output));
        };
        vs("skyVS",&skyVS);vs("landVS",&landVS);ps("skyPS",&skyPS);ps("landPS",&landPS);
        const auto initial=parent?basePayload:payload;
        check(owner.ensure(initial),"terrain memory limit");
        forest=std::make_unique<Forest>();
        forest->init(device.Get(),compile);
        weather.init(device.Get(),depth.Get(),target.Get(),compile);
        if(native&&rayRequested&&withScene&&earlyDepth){
            try{
                rays=std::make_unique<RayShadows>(*native,device.Get(),width,height);
                buffer(&rayControl,16,D3D11_BIND_CONSTANT_BUFFER);
                scene.trackRays=true;
            }catch(const std::exception& error){disableRays(error.what());}
        }
        if(native){
            try{weather.output12=std::make_unique<Gamma12::Develop>(*native,shader);}
            catch(const std::exception& e){OutputDebugStringA(e.what());}
        }
        weather.displayW=outputWidth;weather.displayH=outputHeight;
        target=weather.raw;
        if(window&&tour.enabled){
            ps("hudPS",&hud.shader);
            hud.status.init(device.Get(),720,outputHeight);
            hud.keys.init(device.Get(),1360,outputHeight);
        }
        if(withScene){
            // 44 MiB of opaque 32-byte vertices plus one in-flight 6 MiB
            // replacement require at most 27.1 MiB of CPU-side DXR data.
            budget.resize({(40u+(rays?28u:0u))*1024*1024+(probes.file?Probes::cost.ram:0),
                276*1024*1024+hdrExtra+(probes.file?Probes::cost.video:0)});
            probes.init(device.Get(),compile);
            scene.init(device.Get(),compile);
        }
        stream.init();
        if(!parent)structured(pages,heights,sizeof(Sample),slots*side*side);
        structured(patches,instances,sizeof(Patch),maxTiles);
        buffer(&constants,sizeof(View),D3D11_BIND_CONSTANT_BUFFER);
        unsigned short data[indices];
        unsigned n=0;
        for(unsigned j=0;j<cells;++j)for(unsigned i=0;i<cells;++i){
            unsigned short a=(unsigned short)(j*side+i);
            for(unsigned k:{0u,side+0u,1u,1u,side+0u,side+1u})data[n++]=(unsigned short)(a+k);
        }
        buffer(&ib,sizeof(data),D3D11_BIND_INDEX_BUFFER,data);
        check(owner.commit(initial),"terrain allocation");allocated=true;
        bindView();
    }
    void bindView(){
        D3D11_VIEWPORT viewport{0,0,float(width),float(height),0,1};
        context->RSSetViewports(1,&viewport);context->RSSetState(raster.Get());
        context->OMSetDepthStencilState(zstate.Get(),0);
        context->OMSetRenderTargets(1,target.GetAddressOf(),zview.Get());
        context->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
        context->VSSetConstantBuffers(0,1,constants.GetAddressOf());
        context->PSSetConstantBuffers(0,1,constants.GetAddressOf());
        context->IASetIndexBuffer(ib.Get(),DXGI_FORMAT_R16_UINT,0);
    }
    void update(const Camera& cam,bool sync,bool start=false){
        if(!sync){
            monitor->update(device.Get());
            const auto& pressure=monitor->policy;
            stream.maxBatch=pressure.terrainCount();
            scene.memoryPressure(pressure.level);
            scene.textures.stripeLimit=pressure.uploadBytes();
            scene.textureBudget(pressure.textureBytes());
        }
        if(!pages){
            check(owner.ensure(terrainPages),"terrain reactivation budget");
            structured(pages,heights,sizeof(Sample),slots*side*side);
            check(owner.commit(terrainPages),"terrain reactivation");
        }
        if(scene.feedback&&scene.feedback->poll(context.Get()))scene.centerX=INT_MAX;
        const auto revision=scene.uploads+scene.drops+scene.sceneVersion;
        scene.update(device.Get(),cam,sync&&!start);
        if(revision!=scene.uploads+scene.drops+scene.sceneVersion)forest->prepared=0;
        auto upload=[&](unsigned slot,const Page& page){
            D3D11_BOX box{UINT(slot*sizeof(page.points)),0,0,UINT((slot+1)*sizeof(page.points)),1,1};
            context->UpdateSubresource(pages.Get(),0,&box,page.points,0,0);
            slotPaint[slot]=paintPages&&std::any_of(page.paint.begin(),page.paint.end(),[](const auto& v){return v.layers!=0;});
            if(slotPaint[slot]){
                box.left=UINT(slot*sizeof(page.paint));box.right=box.left+sizeof(page.paint);
                context->UpdateSubresource(paintPages.Get(),0,&box,page.paint.data(),0,0);
                ++paintUploads;
            }
        };
        // Shift the cover centre by at most 24 m. The previous complete
        // cover stays pinned and supports the body throughout a handoff.
        const float ahead=sync?0.f:motion.lead();
        stream.collision.update(stream.source,std::clamp(cam.x+motion.vx*ahead,-8190.,8190.),
                                std::clamp(cam.z+motion.vz*ahead,-8190.,8190.));
        do{stream.update(std::clamp(cam.x+motion.vx*ahead,-8190.,8190.),
                         std::clamp(cam.z+motion.vz*ahead,-8190.,8190.),upload,sync);}while(sync&&stream.batch);
    }
    void prepare(const Camera& cam,const View& view,bool cull){
        if(lastCover==stream.changes&&cull==lastCull&&cam.x==previous.x&&cam.z==previous.z&&
            cam.y==previous.y&&cam.yaw==previous.yaw&&cam.pitch==previous.pitch&&cam.lens==previous.lens&&cam.roll==previous.roll)return;
        previous=cam;lastCover=stream.changes;lastCull=cull;++lists;
        Patch list[maxTiles];
        Horizon horizon;
        Horizon::Box boxes[maxTiles];
        visible=inView=0;
        for(unsigned i=0;i<stream.draw.size();++i){
            const auto& r=stream.draw[i];
            auto& t=r.tile;
            float x=float(t.x-cam.x),z=float(t.z-cam.z),s=float(t.size);
            const auto h=stream.bounds[r.slot];
            if(cull&&!view.sees({x+s*.5f,(h.lo+h.hi)*.5f-cam.y,z+s*.5f},{s*.5f,(h.hi-h.lo)*.5f,s*.5f}))continue;
            boxes[inView++]=Horizon::project(x+s*.5f,z+s*.5f,s,h.lo-cam.y,h.hi-cam.y,i);
        }
        std::sort(boxes,boxes+inView,[](auto& a,auto& b){return a.nearD<b.nearD;});
        for(unsigned i=0;i<inView;++i){
            if(cull&&horizon.hidden(boxes[i]))continue;
            const auto& r=stream.draw[boxes[i].index];
            list[visible++]={float(r.tile.x-cam.x),float(r.tile.z-cam.z),float(r.tile.size),r.slot|(r.mask<<16)|(slotPaint[r.slot]?0x80000000u:0u)};
        }
        if(visible){
            D3D11_BOX box{0,0,0,UINT(visible*sizeof(Patch)),1,1};
            context->UpdateSubresource(patches.Get(),0,&box,list,0,0);
        }
    }
    void vegetation(bool enable){
        if(enable==forestReady)return;
        if(enable){
            if(!forestOwner.ensure(foliage))return;
            try{
                forest->allocate(device.Get(),depth.Get(),width,height);
                check(forestOwner.commit(foliage),"forest reservation");
            }catch(...){
                forest->release();forestOwner.cancel();throw;
            }
        }else{
            ID3D11ShaderResourceView* empty=nullptr;
            ID3D11SamplerState* sampler=nullptr;
            context->PSSetShaderResources(6,1,&empty);
            context->PSSetShaderResources(15,1,&empty);
            context->PSSetShaderResources(16,1,&empty);
            context->PSSetSamplers(0,1,&sampler);
            forest->release();
            check(forestOwner.release(foliage),"forest release");
        }
        forestReady=enable;
    }
    GammaStreaming::Portal portal;
    bool portalReady()const{return portal.state==GammaStreaming::Portal::Ready;}
    void serviceNeighbour(const Camera& body,float vx,float vz,float dt){
        if(!peer)return;
        auto& other=*peer;
        const auto p=Passage::local(body.x,body.z,underground);
        const auto q=Passage::local(body.x+.1*vx,body.z+.1*vz,underground);
        using Portal=GammaStreaming::Portal;
        const auto distance=Portal::distance(p.x,p.z,underground);
        const float closing=(distance-Portal::distance(q.x,q.z,underground))*10;
        const auto old=other.portal.state;
        using State=GammaStreaming::Portal;
        auto state=other.portal.plan(distance,closing,dt,monitor->policy.level,false);
        if(state==State::Retiring){
            // Bound retirement on the main thread. Worker results are
            // discarded on completion, never freed beneath an active read.
            if(other.scene.retire(device.Get())&&(!other.rays||other.rays->retire())&&other.stream.retire()){
                if(other.pages){
                    other.heights.Reset();other.pages.Reset();
                    check(other.owner.release(terrainPages),"terrain page retirement");
                }
                other.vegetation(false);
                other.portal.state=State::Empty;
                other.weather.historyValid=other.weather.mirrorValid=other.weather.tracking=false;
            }
        }else if(state==State::Loading){
            if(old!=State::Loading)other.scene.resume();
            Camera target;
            const auto anchor=Passage::world({3.4,6},!underground);
            target.x=anchor.x;target.z=anchor.z;
            other.update(target,false);
            other.scene.preload(device.Get(),context.Get());
            if(other.scene.settled&&other.scene.textures.settled&&!other.stream.draw.empty())
                other.portal.state=State::Ready;
        }else if(state==State::Ready&&distance>5&&monitor->policy.level){
            other.scene.textureBudget(monitor->policy.textureBytes(true));
            other.scene.preload(device.Get(),context.Get());
        }
    }
    void render(const Camera& cam,float time,bool cull=true){
        blendWeight=0;
        if(peer){
            auto p=Passage::local(cam.x,cam.z,underground);
            if(peer->portalReady()&&p.x>2.35&&p.x<4.45&&p.z>=5&&p.z<=7){
                float t=float((p.x-2.35)/2.10);
                t=t*t*(3-2*t);
                blendWeight=underground?1-t:t;
                Camera other=cam;
                const auto dest=Passage::world(p,!underground);
                const float deltaY=underground?-Passage::floorShift:Passage::floorShift;
                other.x=dest.x;other.z=dest.z;other.y+=deltaY;
                other.yaw+=underground?float(Passage::angle):-float(Passage::angle);
                other.forest=underground;
                if(other.hasBody){
                    auto& b=other.bodyAnchor;
                    auto q=Passage::world(Passage::local(b.x,b.z,underground),!underground);
                    b={float(q.x),b.y+deltaY,float(q.z)};
                }
                // No second input, step, sound or present. Tick with the
                // identical clock so the shared tour advances only once.
                const int event=airEvent;const bool burst=airBurst;
                airEvent=-1;airBurst=false;underground=!underground;
                context->ClearState();peer->bindView();
                peer->update(other,false);
                peer->renderView(other,other.view(time,float(width)/height,peer->stream.centerX,peer->stream.centerZ),cull,true);
                context->ClearState();
                context->CopySubresourceRegion(landing->copy.Get(),0,0,0,0,color.Get(),0,nullptr);
                underground=!underground;airEvent=event;airBurst=burst;
                bindView();
            }
        }
        renderView(cam,cam.view(time,float(width)/height,stream.centerX,stream.centerZ),cull);
    }
    void renderView(const Camera& cam,View view,bool cull,bool secondary=false){
        const bool regular=swap&&!weather.measure&&!cam.debug&&!cam.materialMode&&contactView<2&&!showPlantMotion;
        if(native&&regular&&provider&&!weather.upscaleFailed){
            weather.refresh(view.time);
            if(useTAA&&weather.temporalRequested&&weather.values[Weather::Quality]>=3)
                weather.configureUpscale(*native,device.Get(),provider);
            else weather.releaseUpscale();
        }
        const bool upscale=provider&&regular&&weather.upscale&&weather.temporalRequested&&useTAA&&
            weather.values[Weather::Quality]>=3;
        if(upscale!=weather.upscaleFrame){
            weather.historyValid=false;
            weather.upscaleFrame=upscale;
            if(weather.upscale)weather.upscale->pendingReset=true;
        }
        const UINT seen=effects.samples;
        const bool rescale=regular&&dynamic&&!upscale;
        effects.begin(device.Get(),context.Get(),rescale||(regular&&adaptiveEffects&&useTAA&&!contactView));
        if(!weather.measure)weather.effectLevel=adaptiveEffects?effects.policy.level:quality;
        if(rescale&&effects.samples!=seen)
            scale.observe(effects.lastMs,frameCap,GammaVideo::Scale::minimum(outputHeight,!adaptiveEffects&&quality==2));
        const UINT rows=upscale?weather.upscale->h:rescale?scale.rows(outputHeight):outputHeight;
        if(weather.resizeView(rows)){
            scene.needsDispatch=true;forest->prepared=0;
            // Timestamps in the ring describe the old workload. Discard
            // them without stalling the queue or losing the active query.
            effects.discardPending();
        }
        vegetation(cam.forest);
        view.viewport[0]=float(weather.drawW);view.viewport[1]=float(weather.drawH);
        view.frame[0]=float(width);view.frame[1]=float(height);
        view.frame[2]=float(outputWidth);view.frame[3]=float(outputHeight);
        view.viewport[2]=cam.materialMode==Camera::clayMode?-1.f:float(cam.materialMode);
        view.culling=cull?1.f:0.f;view.foliage=forestReady?1.f:0.f;
        prepare(cam,view,cull);
        if(scene.feedback){
            scene.feedback->issue(context.Get(),{{view.camX,view.alt,view.camZ},view.viewport[1],
                {view.right.x,view.right.y,view.right.z},view.tx,{view.up.x,view.up.y,view.up.z},view.ty,
                {view.forward.x,view.forward.y,view.forward.z},0});
            context->CSSetConstantBuffers(0,1,constants.GetAddressOf());
        }
        scene.streamTextures(device.Get(),context.Get(),view,!swap,lists);
        context->UpdateSubresource(constants.Get(),0,nullptr,&view,0,0);
        weather.begin(context.Get(),view,constants.Get(),!cam.fly,stream,scene,heights.Get(),indices,
            stream.changes+scene.uploads+scene.drops+scene.sceneVersion,cam.hasBody?&cam.bodyAnchor:nullptr,cam.rise,cam.crouch);
        if(scene.textures.wind&&weather.data.climate.w>0){
            scene.needsDispatch=true;
            if(forestReady)forest->prepared=0;
        }
        if(forestReady){
            forest->shadowPass(context.Get(),stream,heights.Get(),constants.Get(),lists,scene,view,weather,indices);
        }
        if(weather.measure)context->End(weather.lampStart.Get());
        lamps.update(device.Get(),context.Get(),weather,scene,stream,heights.Get(),view,indices,
            forestReady?forest.get():nullptr,constants.Get());
        if(weather.measure)context->End(weather.lampEnd.Get());
        probes.update(context.Get(),view,constants.Get(),*forest,weather,!swap);
        // Keep shadow cameras, simulation and streamed visibility stable.
        weather.temporalView(view,context.Get(),constants.Get(),forestReady||scene.textures.wind||scene.poseCount>0||scene.skin.count>0,scene.lodRevision);
        if(weather.measure)context->End(weather.mirrorStart.Get());
        UINT flags=rays&&rayRequested&&!view.debug&&view.viewport[2]==0?rays->features:0;
        if(weather.data.reflectionControl.x<=0)flags&=~1u;
        if(underground&&(flags&1)&&rays->hasTrace){
            weather.mirrorValid=false;
            context->UpdateSubresource(constants.Get(),0,nullptr,&view,0,0);
        }else weather.reflectScene(context.Get(),scene,view,constants.Get(),earlyDepth?readOnlyDepth.Get():nullptr,zstate.Get());
        UINT activeRays=0;
        if(weather.measure)context->End(weather.mirrorEnd.Get());
        weather.viewport(context.Get(),weather.drawW,weather.drawH);
        context->OMSetRenderTargets(1,target.GetAddressOf(),zview.Get());
        if(weather.data.climate.w>=3){
            context->PSSetShaderResources(13,1,weather.mirror.GetAddressOf());
            context->PSSetShaderResources(24,1,weather.mirrorZ.GetAddressOf());
        }
        context->ClearDepthStencilView(zview.Get(),D3D11_CLEAR_DEPTH,0,0);
        ID3D11RenderTargetView* targets[]={target.Get(),view.plantMotion>0?weather.motionTarget.Get():nullptr,
            weather.surfaceTarget.Get()};
        const UINT targetCount=targets[2]?3u:targets[1]?2u:1u;
        if(targets[1]){
            const float zero[4]{};
            context->ClearRenderTargetView(targets[1],zero);
            context->VSSetShaderResources(26,1,weather.oldGrassRead.GetAddressOf());
        }
        // Match the main pass projection, wind, skin, jitter and alpha.
        // Only the front layer needs the full material and light evaluation.
        const bool prepass=earlyDepth&&!scene.regions.empty()&&view.viewport[2]==0;
        if(prepass){
            context->OMSetRenderTargets(0,nullptr,zview.Get());
            scene.drawGroups(context.Get(),StaticScene::Early,false,false,nullptr,true);
            if(rayRequested&&rays){
                context->OMSetRenderTargets(0,nullptr,nullptr);
                try{
                    if(!scene.trackRays)throw std::runtime_error("DXR host memory exhausted");
                    auto* mask=rays->trace(scene,view,weather.data.sunDir,depth.Get(),
                        weather.data.lampPos,LampShadows::enabled?UINT(weather.data.cycle.z):0u,
                        weather.data.lampRGB,flags);
                    if(mask)activeRays=flags;
                    context->PSSetShaderResources(46,1,&mask);
                }catch(const std::exception& error){disableRays(error.what());}
            }
            context->OMSetRenderTargets(targetCount,targets,zview.Get());
        }
        // Only pixels with opaque depth read the surface target. Sky never
        // contributes a blocker, so this attachment needs no full-frame clear.
        if(targetCount>1)context->OMSetRenderTargets(targetCount,targets,zview.Get());
        if(visible){
            ID3D11ShaderResourceView* views[]={heights.Get(),instances.Get()};
            context->VSSetShaderResources(0,2,views);
            context->VSSetShader(landVS.Get(),nullptr,0);context->PSSetShader(landPS.Get(),nullptr,0);
            if(paintPages)bindPaint(true);
            context->DrawIndexedInstanced(indices,visible,0,0,0);
            if(paintPages)bindPaint(false);
            views[0]=views[1]=nullptr;
            context->VSSetShaderResources(0,2,views);
        }
        // A complete current-frame depth prepass lets a single conservative
        // reduction serve nearby material shading and distant instances.
        const bool compact=prepass&&earlyCull&&cull&&scene.earlyCount;
        if(view.jitter[2]!=0||previousJitter){scene.needsDispatch=true;if(forestReady)forest->prepared=0;}
        previousJitter=view.jitter[2]!=0;
        if(compact)scene.filterGroups(context.Get(),constants.Get(),targets,targetCount,zview.Get(),true,weather.drawW,weather.drawH);
        if(prepass)context->OMSetDepthStencilState(readOnlyDepth.Get(),0);
#ifdef GAMMA_MARSH_DEMO
        if(prepass&&materialStats.pending)materialStats.replay(context.Get(),scene,readOnlyDepth.Get(),compact);
#endif
        if(compact)scene.drawGroups(context.Get(),StaticScene::Early,true);
        else scene.draw(context.Get(),view,false);
        if(prepass&&rays){
            ID3D11ShaderResourceView* empty=nullptr;context->PSSetShaderResources(46,1,&empty);
        }
        if(prepass)context->OMSetDepthStencilState(zstate.Get(),0);
        if(scene.lateCount){
            if(cull&&!compact)scene.filterGroups(context.Get(),constants.Get(),targets,targetCount,zview.Get(),false,weather.drawW,weather.drawH);
            scene.drawGroups(context.Get(),StaticScene::Late,cull);
        }
        if(forestReady){
            forest->prepare(context.Get(),stream,heights.Get(),constants.Get(),weather.drawW,weather.drawH,lists,cull);
            context->OMSetRenderTargets(targetCount,targets,zview.Get());
            forest->draw(context.Get());
        }
        // Reversed Z leaves uncovered sky at zero. Shade it only after
        // opaque geometry has filled depth, without touching its MRTs.
        context->OMSetRenderTargets(1,target.GetAddressOf(),zview.Get());
        context->VSSetShader(skyVS.Get(),nullptr,0);context->PSSetShader(skyPS.Get(),nullptr,0);
        context->Draw(3,0);
        if(rayControl){
            if(lastRayFlags!=activeRays){
                const UINT opts[4]={activeRays};
                context->UpdateSubresource(rayControl.Get(),0,nullptr,opts,0,0);
                lastRayFlags=activeRays;
            }
            context->PSSetConstantBuffers(8,1,rayControl.GetAddressOf());
        }
        if(activeRays){
            ID3D11ShaderResourceView* fields[]={rays->lighting[0].Get(),rays->lighting[1].Get(),rays->lighting[2].Get()};
            context->PSSetShaderResources(48,3,fields);
        }
        weather.outputView=view;
        weather.finish(context.Get(),skyVS.Get(),constants.Get(),!cam.debug&&view.viewport[2]<=0&&!weather.contactDebug(),cam.materialMode==9);
        if(activeRays){
            ID3D11ShaderResourceView* none[3]{};
            context->PSSetShaderResources(48,3,none);
        }
        scene.finishMovement();
        if(secondary){effects.finish(context.Get());return;}
        if(blendWeight>0)landing->draw(context.Get(),weather,skyVS.Get(),blendWeight);
        if(swap&&tour.enabled)hud.draw(context.Get(),weather,skyVS.Get(),cam.materialMode==9);
        effects.finish(context.Get());
#ifdef GAMMA_MARSH_DEMO
        if(captureHud){snapshot("walk-hud.bmp");captureHud=false;}
#endif
        if(swap)present(vsync?1:0);
    }
    void present(UINT interval){
        if(native)native->present(color.Get(),interval);
        else dx(swap->Present(interval,0));
    }

    std::vector<UINT> pixels(bool rgb=false){
        auto* src=rgb?color.Get():depth.Get();
        D3D11_TEXTURE2D_DESC desc;
        src->GetDesc(&desc);
        desc.Usage=D3D11_USAGE_STAGING;desc.BindFlags=0;desc.CPUAccessFlags=D3D11_CPU_ACCESS_READ;
        ComPtr<ID3D11Texture2D> dest;
        dx(device->CreateTexture2D(&desc,nullptr,&dest));
        context->CopyResource(dest.Get(),src);
        std::vector<UINT> values(width*height);
        D3D11_MAPPED_SUBRESOURCE m{};
        dx(context->Map(dest.Get(),0,D3D11_MAP_READ,0,&m));
        for(unsigned j=0;j<height;++j)
            memcpy(values.data()+j*width,static_cast<char*>(m.pData)+j*m.RowPitch,width*sizeof(UINT));
        context->Unmap(dest.Get(),0);
        return values;
    }
    void snapshot(const char* path,bool requireContrast=true,const wchar_t* wide=nullptr){
        D3D11_TEXTURE2D_DESC desc;
        color->GetDesc(&desc);
        desc.Usage=D3D11_USAGE_STAGING;desc.BindFlags=0;desc.CPUAccessFlags=D3D11_CPU_ACCESS_READ;
        ComPtr<ID3D11Texture2D> dest;
        dx(device->CreateTexture2D(&desc,nullptr,&dest));
        context->CopyResource(dest.Get(),color.Get());
        D3D11_MAPPED_SUBRESOURCE m{};
        dx(context->Map(dest.Get(),0,D3D11_MAP_READ,0,&m));
        FILE* f=nullptr;
        if(wide)_wfopen_s(&f,wide,L"wb");else fopen_s(&f,path,"wb");
        check(f!=nullptr,"image output");
        BITMAPFILEHEADER head{};
        head.bfType=0x4d42;head.bfOffBits=sizeof(head)+sizeof(BITMAPINFOHEADER);
        const UINT width=desc.Width,height=desc.Height;
        head.bfSize=head.bfOffBits+width*height*4;
        BITMAPINFOHEADER info{};
        info.biSize=sizeof(info);info.biWidth=width;info.biHeight=wide?int(height):-int(height);
        info.biPlanes=1;info.biBitCount=32;
        fwrite(&head,sizeof head,1,f);fwrite(&info,sizeof info,1,f);
        unsigned lo=255,hi=0;
        std::vector<unsigned char> out(width*4);
        for(unsigned j=0;j<height;++j){
            // The Godot BMP loader requires a bottom-up scan order.
            auto* row=static_cast<unsigned char*>(m.pData)+(wide?height-1-j:j)*m.RowPitch;
            for(unsigned i=0;i<width*4;i+=4){
                out[i]=row[i+2];out[i+1]=row[i+1];out[i+2]=row[i];out[i+3]=255;
                lo=std::min(lo,unsigned(out[i+1]));hi=std::max(hi,unsigned(out[i+1]));
            }
            fwrite(out.data(),out.size(),1,f);
        }
        context->Unmap(dest.Get(),0);
        const bool ok=!ferror(f);
        check(!fclose(f)&&ok&&(!requireContrast||hi-lo>45),"empty GPU frame");
    }
};
static Camera cam;
#include "GammaWalk.inl"
#ifdef GAMMA_MARSH_DEMO
#include "GammaMarshSound.inl"
#endif
static constexpr DWORD windowStyle=WS_OVERLAPPED|WS_SYSMENU|WS_CAPTION|WS_MINIMIZEBOX;
static bool borderless=false;
static RECT windowBounds{};
static void toggleDisplay(HWND window){
    RECT target=windowBounds;
    if(!borderless){
        GetWindowRect(window,&windowBounds);
        MONITORINFO monitor{sizeof(MONITORINFO)};
        if(!GetMonitorInfoW(MonitorFromWindow(window,MONITOR_DEFAULTTONEAREST),&monitor))return;
        target=monitor.rcMonitor;
    }
    borderless=!borderless;
    const auto visible=GetWindowLongPtrW(window,GWL_STYLE)&WS_VISIBLE;
    SetWindowLongPtrW(window,GWL_STYLE,(borderless?WS_POPUP:windowStyle)|visible);
    SetWindowPos(window,nullptr,target.left,target.top,target.right-target.left,target.bottom-target.top,
        SWP_FRAMECHANGED|SWP_NOZORDER|SWP_NOACTIVATE);
}
#ifdef GAMMA_MARSH_DEMO
static RECT previousWindow{},previousBounds{};
static void fitVideoWindow(HWND window,UINT height){
    if(borderless)return;
    MONITORINFO info{sizeof(MONITORINFO)};
    RECT frame{},old{};
    if(!GetWindowRect(window,&old)||!AdjustWindowRect(&frame,windowStyle,FALSE)||
       !GetMonitorInfoW(MonitorFromWindow(window,MONITOR_DEFAULTTONEAREST),&info))return;
    const RECT& work=info.rcWork;
    int dx=frame.right-frame.left,dy=frame.bottom-frame.top;
    int units=GammaVideo::fitWindow(height,work.right-work.left-dx,work.bottom-work.top-dy);
    LONG w=16*units+dx,h=9*units+dy;
    LONG x=std::clamp((old.left+old.right-w)/2,work.left,std::max(work.left,work.right-w));
    LONG y=std::clamp((old.top+old.bottom-h)/2,work.top,std::max(work.top,work.bottom-h));
    SetWindowPos(window,nullptr,x,y,w,h,SWP_NOZORDER|SWP_NOACTIVATE);
}
static void openPause(){
    using namespace GammaVideo;
    Settings live=menu.current;
    live.v[Fullscreen]=borderless;
    live.v[Effects]=adaptiveEffects?0:std::max(1,live.v[Effects]);
    live.v[Reflections]=!showMirror?0:hybridReflection?2:1;
    live.v[Clouds]=CloudLayer::enabled;live.syncLamp(LampShadows::enabled);
    live.v[Contacts]=contactView!=1;live.v[Taa]=useTAA;
    live.v[MultipleScatter]=multipleScattering;
    live.v[Autofocus]=walkAutoFocus;live.v[Volume]=soundMuted?0:soundLevel;
    live.normalizeScale();
    menu.open(live);
    mouseLook.release();SetCursor(LoadCursor(nullptr,IDC_ARROW));
}
static void applyVideo(Renderer& r,HWND window,const GammaVideo::Settings& s,bool syncPeer=true){
    if(syncPeer&&r.peer)applyVideo(*r.peer,window,s,false);
    using namespace GammaVideo;
    if(borderless!=bool(s.v[Fullscreen]))toggleDisplay(window);
    r.frameCap=s.cap();r.vsync=s.v[Vsync]!=0;
    if(r.provider!=s.provider()){
        r.weather.releaseUpscale();
        r.weather.upscaleFailed=false;
    }
    r.provider=s.provider();
    r.dynamic=s.v[Dynamic]==AdaptiveSize;r.scale={};
    adaptiveEffects=s.v[Effects]==0;
    r.quality=unsigned(std::max(0,s.v[Effects]-1));r.effects.policy={};
    r.effects.discardPending();
    showMirror=s.v[Reflections]>0;hybridReflection=s.v[Reflections]==2;
    CloudLayer::enabled=s.v[Clouds]!=0;LampShadows::enabled=s.v[Shadows]!=0;
    r.rayRequested=s.v[Shadows]==2;
    if(!r.rayRequested&&r.rays)r.disableRays();
    if(r.rays)r.rays->features=s.rayFlags();
    contactView=s.v[Contacts]?0:1;useTAA=s.v[Taa]!=0;
    showPlantMotion=false;walkAutoFocus=s.v[Autofocus]!=0;
    tour.focusMix=0;tour.lampFocus=false;
    multipleScattering=s.v[MultipleScatter]!=0;
    soundLevel=s.v[Volume];soundMuted=!soundLevel;
    ++historyRevision;
    r.weather.historyValid=r.weather.mirrorValid=r.weather.tracking=false;
    r.hud.lastChoice=-1;r.hud.reset();
}
static bool changeDisplay(Renderer& r,UINT rows){
    if(rows==r.outputHeight)return true;
    if(rows>r.height)return false;
    auto ctx=r.context.Get();
    ctx->OMSetRenderTargets(0,nullptr,nullptr);
    ComPtr<ID3D11Texture2D> next;
    if(r.native){
        try{next=Gamma12::Backend::colour(r.device.Get(),rows*16/9,rows);}
        catch(const std::exception&){return false;}
        r.native->drain();
    }
    if(r.peer){r.peer->weather.finalView.Reset();r.peer->color.Reset();}
    r.weather.finalView.Reset();
    if(!r.native)r.color.Reset();
    HRESULT result=r.swap->ResizeBuffers(0,rows*16/9,rows,DXGI_FORMAT_UNKNOWN,0);
    // A failed resize leaves the existing swap chain usable.
    if(r.native){if(SUCCEEDED(result))r.color=next;}
    else dx(r.swap->GetBuffer(0,IID_PPV_ARGS(&r.color)));
    dx(r.device->CreateRenderTargetView(r.color.Get(),nullptr,&r.weather.finalView));
    if(r.peer){
        r.peer->color=r.color;
        r.peer->weather.finalView=r.weather.finalView;
    }
    if(FAILED(result))return false;
    if(r.peer){
        auto& other=*r.peer;
        other.weather.releaseUpscale();other.weather.upscaleFailed=false;
        other.outputHeight=other.weather.displayH=rows;
        other.outputWidth=other.weather.displayW=rows*16/9;
        other.hud.status.init(r.device.Get(),720,rows);
        other.hud.keys.init(r.device.Get(),1360,rows);
        other.hud.lastChoice=-1;
    }
    r.weather.releaseUpscale();
    r.weather.upscaleFailed=false;
    r.outputWidth=r.weather.displayW=rows*16/9;
    r.outputHeight=r.weather.displayH=rows;
    r.hud.status.init(r.device.Get(),720,rows);
    r.hud.keys.init(r.device.Get(),1360,rows);
    return true;
}
static void pauseFrame(Renderer& r,HWND window){
    using namespace GammaVideo;
    if(menu.finish){DestroyWindow(window);return;}
    menu.tick(GetTickCount64());
    if(menu.rollback){
        menu.rollback=menu.commit=false;
        menu.notice=!changeDisplay(r,menu.current.height());
        if(menu.notice)menu.current.rows(r.outputHeight);
        if(borderless!=bool(menu.current.v[Fullscreen]))toggleDisplay(window);
        windowBounds=previousBounds;
        if(!borderless&&!IsRectEmpty(&previousWindow))
            SetWindowPos(window,nullptr,previousWindow.left,previousWindow.top,
                previousWindow.right-previousWindow.left,previousWindow.bottom-previousWindow.top,
                SWP_NOZORDER|SWP_NOACTIVATE);
        menu.draft=menu.current;
        menu.page=Menu::Options;menu.selected=Resolution;menu.dirty=true;
    }
    if(menu.commit){
        menu.commit=false;
        const bool preview=menu.page!=Menu::Confirm&&
            (menu.draft.height()!=r.outputHeight||bool(menu.draft.v[Fullscreen])!=borderless);
        if(!changeDisplay(r,menu.draft.height()))menu.notice=true;
        else if(preview){
            previousWindow={};GetWindowRect(window,&previousWindow);
            previousBounds=windowBounds;
            if(borderless!=bool(menu.draft.v[Fullscreen]))toggleDisplay(window);
            fitVideoWindow(window,menu.draft.height());
            menu.draft.v[Fullscreen]=borderless;
            menu.preview(GetTickCount64());
        }else{
            applyVideo(r,window,menu.draft);
            menu.current=menu.draft;menu.notice=!menu.save();
            menu.page=Menu::Pause;menu.selected=0;
        }
        menu.dirty=true;
    }
    if(menu.restore){
        menu.release();mouseLook.capture(window);
        return;
    }
    if(menu.dirty){
        menu.dx12=bool(r.native);
        menu.rayReady=bool(r.rays);menu.rayFailed=r.rayFailed;
        menu.unavailable=(r.weather.upscaleFailed&&menu.draft.provider()==r.provider)||!Gamma12::Upscale::installed(menu.draft.provider())||
            (!r.native&&(r.prefer12||Gamma12::Backend::requested()));
        menu.profileAllowed=r.weather.values[Weather::Quality]>=3&&r.weather.temporalRequested;
        menu.draw(r.outputWidth,r.outputHeight);
        r.context->OMSetRenderTargets(0,nullptr,nullptr);
        r.context->UpdateSubresource(r.color.Get(),0,nullptr,menu.pixels.data(),r.outputWidth*4,0);
        r.present(1);
    }
    MsgWaitForMultipleObjects(0,nullptr,FALSE,100,QS_ALLINPUT);
}
#endif
static LRESULT CALLBACK proc(HWND wnd,UINT msg,WPARAM key,LPARAM lp){
#ifdef GAMMA_MARSH_DEMO
    if(menu.page!=GammaVideo::Menu::Closed){
        if(msg==WM_SETCURSOR&&LOWORD(lp)==HTCLIENT){SetCursor(LoadCursor(nullptr,IDC_ARROW));return TRUE;}
        if(msg==WM_ACTIVATE||msg==WM_PAINT||msg==WM_SIZE)menu.dirty=true;
        if(msg==WM_KEYDOWN){
            if(!(lp&(1<<30))||key==VK_UP||key==VK_DOWN||key==VK_LEFT||key==VK_RIGHT)
                menu.key(UINT(key));
            return 0;
        }
        if(msg==WM_MOUSEMOVE||msg==WM_LBUTTONDOWN||msg==WM_RBUTTONDOWN){
            RECT rc{};GetClientRect(wnd,&rc);
            if(rc.right&&rc.bottom)menu.pointer(short(LOWORD(lp))*1280/rc.right,short(HIWORD(lp))*720/rc.bottom,
                msg!=WM_MOUSEMOVE,msg==WM_RBUTTONDOWN);
            return 0;
        }
        if(msg!=WM_DESTROY)return DefWindowProcW(wnd,msg,key,lp);
    }
    if(msg==WM_KEYDOWN&&key==VK_ESCAPE&&!(lp&(1<<30))&&tour.enabled){
        openPause();return 0;
    }
    if(msg==WM_KEYDOWN&&(key==VK_OEM_4||key==VK_OEM_6)){
        soundLevel=std::clamp(soundLevel+(key==VK_OEM_4?-1:1),0,10);
        soundMuted=false;
        return 0;
    }
    if(key==VK_F10&&(msg==WM_KEYDOWN||msg==WM_SYSKEYDOWN||msg==WM_SYSKEYUP)){
        if(msg!=WM_SYSKEYUP&&!(lp&(1<<30)))soundMuted=!soundMuted;
        return 0;
    }
#endif
    if(msg==WM_DESTROY){mouseLook.reset();PostQuitMessage(0);return 0;}
    if(tour.enabled){
        if(msg==WM_INPUT)mouseLook.raw(lp);
        if(msg==WM_KILLFOCUS||msg==WM_ENTERSIZEMOVE||msg==WM_ENTERMENULOOP||
            (msg==WM_ACTIVATE&&LOWORD(key)==WA_INACTIVE))mouseLook.release();
        if(msg==WM_SETFOCUS||msg==WM_EXITSIZEMOVE||msg==WM_EXITMENULOOP||
            (msg==WM_ACTIVATE&&LOWORD(key)!=WA_INACTIVE))mouseLook.capture(wnd);
        if(msg==WM_SETCURSOR&&LOWORD(lp)==HTCLIENT&&mouseLook.active){SetCursor(nullptr);return TRUE;}
        if(msg==WM_LBUTTONDOWN){
            mouseLook.freeCursor=false;mouseLook.capture(wnd);return 0;
        }
    }
    if(msg==WM_KEYDOWN&&!(lp&(1<<30))){
        if(key==VK_F11){mouseLook.release();toggleDisplay(wnd);mouseLook.capture(wnd);return 0;}
        if(key==VK_ESCAPE){DestroyWindow(wnd);return 0;}
        if(tour.enabled&&key==VK_F1){MarshHud::mode=(MarshHud::mode+1)%3;return 0;}
        if(tour.enabled&&key==VK_TAB){
            mouseLook.freeCursor=!mouseLook.freeCursor;
            if(mouseLook.freeCursor)mouseLook.release();else mouseLook.capture(wnd);
            return 0;
        }
        if(tour.enabled&&mouseLook.active){
            if(key==VK_SPACE)walker.jump=true;
            if(key=='X')walker.sprint=!walker.sprint;
            if(key==VK_OEM_PLUS||key==VK_ADD)walker.sensitivity=std::min(.012f,walker.sensitivity*1.15f);
            if(key==VK_OEM_MINUS||key==VK_SUBTRACT)walker.sensitivity=std::max(.0002f,walker.sensitivity/1.15f);
        }
        if(Passage::enabled&&key=='R'){
            const float gain=walker.sensitivity;
            walker={};walker.sensitivity=gain;cam=Camera{};cam.forest=!underground;
            if(underground){cam.y=1.88f;cam.z=-779;cam.yaw=0;}
            tour.lampFocus=false;tour.focusMix=0;airClear=true;airBurst=false;airEvent=-1;
            ++historyRevision;return 0;
        }
        if(key==VK_TAB||key==VK_F3)cam.debug=!cam.debug;
        if(underground&&((key>='0'&&key<='5')||key=='Y'||key=='T'||key=='V'||key=='F'||key=='C'))return 0;
        if(key=='V')cam.forest=!cam.forest;
        if(key>='0'&&key<='5'){
            if(tour.enabled){tour.fastFront=false;tour.choice=int(key-'0');}
            else weatherChoice=int(key-'0');
        }
        if(tour.enabled&&key=='Y'){
            tour.fastFront=!tour.fastFront;tour.frontAge=0;tour.choice=0;
        }
        if(tour.enabled&&key=='T'){
            if(tour.holdSun){tour.holdSun=false;tour.sunset=0;tour.rainView=false;}
            else tour.clock=(tour.clock+1)%5;
        }
        if(underground&&(key==VK_F4||key==VK_F5||key==VK_F8||key==VK_F9))return 0;
        if(tour.enabled&&(key==VK_F4||key==VK_F5||key==VK_F8)){
            const float sensitivity=walker.sensitivity;
            walker=WalkController{};walker.sensitivity=sensitivity;
            tour.bookmark(cam,key==VK_F5?tour.sunset%3+1:0,key==VK_F4);
            contactView=0;showMist=true;showPlantMotion=false;airClear=true;
            ++historyRevision;
        }
        if(tour.enabled&&key==VK_F9){
            cam.materialMode=cam.materialMode==9?0:9;
            contactView=0;showPlantMotion=false;++historyRevision;
        }
        if(tour.enabled&&key=='R'){
            const float sensitivity=walker.sensitivity;walker=WalkController{};walker.sensitivity=sensitivity;
            cam=Camera{};tour=MarshTour{};tour.enabled=true;airEvent=-1;airClear=true;airBurst=false;autoExposure=false;LampShadows::enabled=true;showMist=showMirror=hybridReflection=true;}
        if(key=='R'&&underground){cam.forest=false;cam.y=1.88f;cam.z=-779;cam.yaw=0;}
        if(key=='B')airBurst=true;
        if(key=='U')airEvent=LocalAir::Smoke;
        if(key=='Z')airEvent=LocalAir::Dust;
        if(key==(tour.enabled?'N':'X'))airEvent=LocalAir::Sand;
        if(key=='G')showMist=!showMist;
        if(key=='C'){CloudLayer::enabled=!CloudLayer::enabled;++historyRevision;}
        if(key=='O'){contactView=(contactView+1)%4;++historyRevision;}
        if(key=='I'){Probes::visibility=!Probes::visibility;++historyRevision;}
        if(key=='R'&&tour.enabled){contactView=0;Probes::visibility=true;CloudLayer::enabled=!underground;}
        if(key=='P')showMirror=!showMirror;
        if(key=='J'){useTAA=!useTAA;showPlantMotion=false;}
        if(key=='K'&&useTAA)showPlantMotion=!showPlantMotion;
        if(key=='R'&&tour.enabled){useTAA=true;showPlantMotion=false;}
        if(key=='R'||key=='G'||key=='P'||key=='V'||key=='L'||key=='J')++historyRevision;
        if(key=='L')LampShadows::enabled=!LampShadows::enabled;
        if(key==VK_F7){hybridReflection=!hybridReflection;++historyRevision;}
        if(key==VK_F6){adaptiveEffects=!adaptiveEffects;++historyRevision;}
        if(key=='H')autoExposure=!autoExposure;
        if(key=='M')cam.materialMode=(cam.materialMode+1)%(Camera::wetMode+1);
        if(key==VK_F2&&tour.enabled){
            walkAutoFocus=tour.lampFocus||!walkAutoFocus;
            tour.lampFocus=false;tour.focusMix=0;
        }
        if(key=='F'){
            if(tour.enabled)tour.lampFocus=!tour.lampFocus;
            else cam.fly=!cam.fly;
        }
    }
    static POINT drag{};
    if(!tour.enabled&&msg==WM_LBUTTONDOWN){SetCapture(wnd);GetCursorPos(&drag);}
    if(msg==WM_LBUTTONUP&&GetCapture()==wnd)ReleaseCapture();
    if(!tour.enabled&&msg==WM_MOUSEMOVE&&GetCapture()==wnd){
        POINT p;GetCursorPos(&p);
        cam.yaw+=(p.x-drag.x)*.004f;
        cam.pitch=std::clamp(cam.pitch-(p.y-drag.y)*.004f,-1.48f,1.48f);
        drag=p;
    }
    return DefWindowProcW(wnd,msg,key,lp);
}
static void updateCaption(HWND wnd,Renderer&,double){
    SetWindowTextW(wnd,underground?L"Gamma-Ray  /  Грибные подземелья":
        tour.enabled?L"Gamma-Ray  /  Топь":L"Gamma-Ray  /  Horizon");
}
static void inspect(Renderer& renderer){
    auto& s=renderer.stream;
    auto& scene=renderer.scene;
    renderer.render(cam,0);
    const auto groups=scene.visible,triangles=scene.triangles,proxies=scene.proxies;
    const auto meshBytes=scene.owner.snapshot().live.video,expanded=scene.expanded;
    const auto draws=scene.drawCount;
    UINT tested=0,hidden=0;
    auto& textures=scene.textures;
    const auto loaded=textures.resident();
    const auto read=textures.bytesRead;
    check(read==loaded&&loaded<=TextureBank::limit&&textures.settled,"initial texture reads");
    renderer.snapshot("horizon-walk.bmp");
    if(loaded){
        Camera debugView=cam;
        debugView.materialMode=2;
        renderer.render(debugView,0);
        renderer.snapshot("horizon-normals.bmp");
    }
    const unsigned initial=s.uploads;
    const auto count=s.draw.size();
    const unsigned seen=renderer.visible,inView=renderer.inView;
    check(seen&&seen<count&&count<=maxTiles,"frustum rejection");
    renderer.update(cam,false);
    renderer.render(cam,.1f);
    check(renderer.lists==1&&!s.batch&&s.uploads==initial&&(textures.wind||renderer.forest->dispatches==1),"idle terrain work");
    check(textures.bytesRead==read,"idle texture read");
    unsigned drawn=0,available=0;
    std::array<unsigned,3> first{};
    auto reference=[&](){
        const auto view=cam.view(0,float(renderer.width)/renderer.height,s.centerX,s.centerZ);
        renderer.renderView(cam,view,true);
        const auto culled=renderer.pixels();
        const auto rgb=renderer.pixels(true);
        tested+=scene.lateCount;
        hidden+=scene.hiddenCount(renderer.device.Get(),renderer.context.Get());
        auto used=renderer.forest->counts(renderer.device.Get(),renderer.context.Get());
        renderer.renderView(cam,view,false);
        auto all=renderer.forest->counts(renderer.device.Get(),renderer.context.Get());
        if(!available)first=used;
        for(unsigned i=0;i<3;++i){
            check(used[i]<=all[i],"culling gained trees");
            drawn+=used[i];available+=all[i];
        }
        check(culled==renderer.pixels(),"culling changed GPU depth");
        check(rgb==renderer.pixels(true),"culling changed GPU colour");
    };
    reference();
    cam.yaw+=3.14159265f;
    renderer.update(cam,false);
    check(!s.batch&&s.uploads==initial,"turn reloaded terrain");
    renderer.render(cam,0);
    check(renderer.visible&&renderer.visible<count,"turn culling");
    reference();
    cam.yaw-=3.14159265f;
    cam.x+=184;cam.z+=254;
    renderer.update(cam,false);
    check(s.batch&&s.draw.size()==count&&s.uploads==initial,"old cover lost");
    renderer.update(cam,true);
    s.support(cam);
    check(s.reused&&s.evicted&&s.uploads>initial,"no replacement");
    check(!s.source.requests||s.source.requests==s.uploads,"unexpected terrain requests");
    cam.y+=228;cam.pitch=-.215f;
    renderer.render(cam,0);
    renderer.snapshot("horizon-fly.bmp");
    reference();
    cam.debug=true;
    if(!s.source.requests)check(drawn>0&&drawn<available,"forest selection");
    cam.forest=false;
    renderer.render(cam,0);
    check(renderer.forestOwner.snapshot().empty()&&!renderer.forest->args,"forest release");
    cam.forest=true;
    const auto limits=renderer.budget.snapshot().limit;
    renderer.budget.resize({limits.ram,Renderer::payload.video});
    renderer.render(cam,0);
    check(!renderer.forestReady&&renderer.forestOwner.snapshot().empty(),"forest budget denial");
    renderer.budget.resize(limits);
    renderer.render(cam,0);
    check(renderer.forestReady&&renderer.forest->args,"forest reactivation");
    renderer.snapshot("horizon-lod.bmp");
    unsigned long long area=0;
    unsigned seamCount=0;
    for(const auto& r:s.draw){
        area+=r.tile.size*r.tile.size;
        seamCount+=r.mask!=0;
    }
    check(seamCount&&area==extent*extent,"incomplete world");
    bool lodSwap=false;
    if(!scene.cells.empty()){
        auto device=renderer.device.Get();
        // Exercise both sides of the hysteresis band on small author fixtures.
        if(!scene.regions.empty()&&scene.regions.size()<=64&&scene.cells.size()<=64){
            for(auto& g:scene.regions){
                if(!g.hasFar()||g.current!=0||g.distance>350)continue;
                unsigned long long total=0;
                for(auto& mesh:scene.cells)total+=mesh.bytes(0);
                if(total>scene.limit)break;
                Camera move=cam;
                move.z=(g.index.lo.z+g.index.hi.z)*.5;
                move.x=g.index.hi.x+512;
                scene.update(device,move,false);
                check(g.wanted==1&&(g.current==0||g.current==1),"missing group during transition");
                scene.update(device,move,true);
                check(g.current==1,"group proxy missing");
                move.x=g.index.hi.x+416;
                scene.update(device,move,true);
                check(g.current==1,"group proxy hysteresis");
                scene.update(device,cam,true);
                check(g.current==0,"group detail not restored");
                lodSwap=true;break;
            }
        }else if(scene.regions.empty()&&scene.cells.size()<=8)for(auto& group:scene.cells){
            const auto& e=group.index;
            if(group.current!=0||!e.count[1]||group.distance>350)continue;
            auto move=cam;
            move.z=.5*(e.lo.z+e.hi.z);
            move.x=e.hi.x+512;
            scene.update(device,move,false);
            check(group.current==0&&group.wanted==1&&scene.batch,"premature proxy swap");
            scene.update(device,move,true);
            check(group.current==1,"proxy missing");
            move.x=e.hi.x+416;
            scene.update(device,move,true);
            check(group.current==1,"proxy hysteresis");
            scene.update(device,cam,true);
            check(group.current==0,"detail not restored");
            lodSwap=true;break;
        }
        auto away=cam;away.x=12000;
        scene.update(device,away,true);
        check(!scene.owner.snapshot().live.video,"scene eviction");
        scene.update(device,cam,false);
        const bool pending=bool(scene.batch);
        scene.update(device,away,true);
        check(!scene.owner.snapshot().live.video&&!scene.owner.snapshot().held.ram&&
            (!pending||scene.discarded),"stale mesh published");
        scene.update(device,cam,true);
    }
    const auto distant=textures.resident();
    auto stats=renderer.budget.snapshot();
    const bool mipSwap=textures.inspect(renderer.device.Get(),renderer.context.Get());
    check(textures.peakRead<=TextureBank::stripe,"texture upload limit");
    FILE* report=nullptr;
    fopen_s(&report,"horizon.json","wb");
    check(report!=nullptr,"report output");
    fprintf(report,"{\"extent\":%d,\"initial\":%u,\"inView\":%u,\"visible\":%u,\"resident\":%u,\"seams\":%u,"
        "\"reused\":%u,\"evicted\":%u,\"newPages\":%u,\"workers\":%u,\"requests\":%u,\"diskPages\":%u,"
        "\"cacheBytes\":%llu,\"payloadBytes\":%llu,\"bufferBytes\":%llu,"
        "\"firstTrees\":[%u,%u,%u],\"drawn3\":%u,\"candidates3\":%u,"
        "\"sceneGroups\":%u,\"sceneTriangles\":%u,\"sceneProxies\":%u,\"sceneBytes\":%llu,"
        "\"firstMeshBytes\":%llu,\"expandedBytes\":%llu,\"drawBatches\":%u,"
        "\"placements\":%u,\"depthCandidates3\":%u,\"depthHidden3\":%u,"
        "\"sceneUploads\":%u,\"sceneDrops\":%u,\"sceneDiscarded\":%u,\"lodSwap\":%s,"
        "\"materials\":%u,\"firstTextureBytes\":%u,\"firstTextureRead\":%llu,\"flyTextureBytes\":%u,"
        "\"maxTextureRead\":%u,\"mipSwap\":%s}\n",
        extent,unsigned(count),inView,seen,unsigned(s.draw.size()),seamCount,s.reused,s.evicted,s.uploads-initial,
        s.workers.size(),s.source.requests,s.source.reads,s.source.cacheBytes(),stats.total.live.ram,stats.total.live.video,
        first[0],first[1],first[2],drawn,available,groups,triangles,proxies,
        scene.owner.snapshot().live.video,meshBytes,expanded,draws,UINT(scene.placements.size()),tested,hidden,
        scene.uploads,scene.drops,scene.discarded,lodSwap?"true":"false",
        UINT(textures.all.size()),loaded,read,distant,textures.peakRead,mipSwap?"true":"false");
    check(fclose(report)==0,"report flush");
}
// Probe only. Inspect the actual FP16 scene before fog and the SDR transform.
static std::string inspectHighlights(Renderer& r){
    ComPtr<ID3D11Resource> scene;
    r.weather.raw->GetResource(&scene);
    ComPtr<ID3D11Texture2D> texture,copy;
    dx(scene.As(&texture));
    D3D11_TEXTURE2D_DESC d{};texture->GetDesc(&d);
    check(d.Format==DXGI_FORMAT_R16G16B16A16_FLOAT,"HDR scene format");
    d.BindFlags=0;d.Usage=D3D11_USAGE_STAGING;d.CPUAccessFlags=D3D11_CPU_ACCESS_READ;
    dx(r.device->CreateTexture2D(&d,nullptr,&copy));
    r.context->CopyResource(copy.Get(),texture.Get());
    D3D11_MAPPED_SUBRESOURCE data{};
    dx(r.context->Map(copy.Get(),0,D3D11_MAP_READ,0,&data));
    UINT peak=0,over=0,invalid=0;
    for(UINT y=0;y<d.Height;y++){
        auto row=reinterpret_cast<const unsigned short*>(static_cast<const BYTE*>(data.pData)+y*data.RowPitch);
        for(UINT x=0;x<d.Width;x++,row+=4){
            UINT high=0;
            for(UINT c=0;c<3;c++){
                UINT h=row[c];
                if((h&0x7c00)==0x7c00)++invalid;
                if(!(h&0x8000))high=std::max(high,h);
            }
            peak=std::max(peak,high);over+=high>0x3c00;
        }
    }
    r.context->Unmap(copy.Get(),0);
    check(!invalid,"non-finite scene radiance");
    const double value=std::ldexp(double((peak&1023)+(peak>=1024?1024:0)),std::max(1,int(peak>>10))-25);
    return ",\"scenePeak\":"+std::to_string(value)+",\"pixelsAboveOne\":"+std::to_string(over);
}
static void inspectMeter(Renderer& r){
    auto& w=r.weather;
    auto ctx=r.context.Get();
    D3D11_TEXTURE2D_DESC desc{};w.eye->GetDesc(&desc);
    desc.BindFlags=0;desc.Usage=D3D11_USAGE_STAGING;desc.CPUAccessFlags=D3D11_CPU_ACCESS_READ;
    ComPtr<ID3D11Texture2D> buffer;
    dx(r.device->CreateTexture2D(&desc,nullptr,&buffer));
    auto sample=[&](float light,bool enabled){
        const float rgb[]={light,light,light,1};
        ctx->ClearRenderTargetView(w.lit.Get(),rgb);
        w.meter(ctx,enabled);
        ctx->CopyResource(buffer.Get(),w.eye.Get());
        D3D11_MAPPED_SUBRESOURCE data{};
        dx(ctx->Map(buffer.Get(),0,D3D11_MAP_READ,0,&data));
        float value=*static_cast<const float*>(data.pData);
        ctx->Unmap(buffer.Get(),0);
        return value;
    };
    w.data.clock.x=1.f/30;w.bind(ctx);
    float dark=sample(.004f,true);
    float bright=sample(2.f,true);
    check(dark>0&&dark<.1f&&bright<0&&bright>-.2f,"exposure adaptation");
    check(sample(.004f,false)==0,"manual exposure reset");
}
// Probe the real UAV without rendering an entire scene for each spring step.
static void inspectGrass(Renderer& r){
    auto& w=r.weather;
    auto ctx=r.context.Get();
    D3D11_BUFFER_DESC desc{};
    desc.ByteWidth=Weather::grassBytes;desc.Usage=D3D11_USAGE_STAGING;desc.CPUAccessFlags=D3D11_CPU_ACCESS_READ;
    ComPtr<ID3D11Buffer> staging;
    dx(r.device->CreateBuffer(&desc,nullptr,&staging));
    auto displacement=[&](){
        ctx->CopyResource(staging.Get(),w.grass.Get());
        D3D11_MAPPED_SUBRESOURCE mapped{};
        dx(ctx->Map(staging.Get(),0,D3D11_MAP_READ,0,&mapped));
        // World position (-73.75, -780), one cell to the right of the feet.
        constexpr UINT probeIndex=((-295)&63)+64*((-3120)&63);
        float amount=static_cast<float*>(mapped.pData)[probeIndex*(Weather::grassStride/sizeof(float))+2];
        ctx->Unmap(staging.Get(),0);
        return amount;
    };
    Camera actor;
    actor.x=-74;actor.z=-780;actor.y=1.78f;actor.yaw=1.5707963f;
    auto step=[&](int tick,bool walk){
        auto v=actor.view(tick/30.f,1.78f,0,0);
        ctx->UpdateSubresource(r.constants.Get(),0,nullptr,&v,0,0);
        w.data.climate.w=2;w.data.clock.x=1.f/30;
        w.updateGrass(ctx,v,r.constants.Get(),true,walk);
    };
    for(int i=0;i<12;++i)step(i,true);
    float held=displacement();
    check(held>.5f&&held<.65f,"grass contact");
    step(11,true);
    check(displacement()==held,"duplicate grass step");
    actor.x+=4;
    step(12,false);
    check(displacement()>.4f,"grass trail behind camera");
    actor.yaw=-actor.yaw;
    step(13,false);
    check(displacement()>.3f,"grass turn");
    for(int i=14;i<67;++i)step(i,false);
    check(std::abs(displacement())<.002f,"grass recovery");
    actor.x=-74;
    step(67,true);
    check(displacement()>.05f,"grass re-entry");
    actor.x+=16;
    step(68,false);
    check(displacement()==0,"grass window alias");
}
// Read back only in -WeatherProbe. Isolate a fixed local light so changing
// the shadow cascade centre cannot affect the window-overlap check.
static std::string inspectProbes(Renderer& r){
    auto& p=r.probes;
    if(!p.file)return "";
    auto ctx=r.context.Get();
    auto& w=r.weather;
    auto previous=w.data;
    D3D11_TEXTURE3D_DESC desc{};
    p.volume->GetDesc(&desc);
    desc.Usage=D3D11_USAGE_STAGING;desc.CPUAccessFlags=D3D11_CPU_ACCESS_READ;desc.BindFlags=0;
    ComPtr<ID3D11Texture3D> readback;
    dx(r.device->CreateTexture3D(&desc,nullptr,&readback));
    Camera eye=cam;
    // Test inside the file even when the user's spawn is outside it.
    auto center=[](int a,int n){return 8*(a+n/2);};
    const auto a=p.h.first,s=p.h.size;
    eye.x=center(a.x,s.x);eye.y=float(center(a.y,s.y));eye.z=center(a.z,s.z);
    w.data.climate.w=3;w.data.cycle={0,0,1,1};
    std::fill_n(w.data.localShadow,4,0.f);
    w.data.solar={};w.data.sunDir={0,.6f,.8f,0};
    w.data.lampPos[0]={float(eye.x)+1,eye.y+2,float(eye.z)+2,13};
    w.data.lampRGB[0]={1,.5f,.2f,2};
    w.bind(ctx);
    auto capture=[&](bool async){
        View v=eye.view(6,1.78f,0,0);
        ctx->UpdateSubresource(r.constants.Get(),0,nullptr,&v,0,0);
        p.update(ctx,v,r.constants.Get(),*r.forest,w,!async);
        if(async)p.update(ctx,v,r.constants.Get(),*r.forest,w,true);
        ctx->CopyResource(readback.Get(),p.volume.Get());
        D3D11_MAPPED_SUBRESOURCE data{};
        dx(ctx->Map(readback.Get(),0,D3D11_MAP_READ,0,&data));
        std::vector<UINT64> values(32*32*192);
        for(UINT z=0;z<192;z++)for(UINT y=0;y<32;y++){
            auto row=static_cast<const char*>(data.pData)+data.DepthPitch*z+data.RowPitch*y;
            memcpy(values.data()+(z*32+y)*32,row,32*8);
        }
        ctx->Unmap(readback.Get(),0);
        return values;
    };
    const auto first=capture(false);
    UINT count=p.uploads;
    eye.yaw+=3.14159265f;
    check(first==capture(false)&&p.uploads==count,"probe changed on turn");
    eye.x+=8;
    const auto shifted=capture(true);
    check(p.uploads==count+16,"probe slab reuse");
    UINT lit=0;
    for(UINT i=0;i<shifted.size();i++)if(i%32<24){
        check(first[i+8]==shifted[i],"probe seam");
        if(shifted[i]&0x0000ffffffffffffULL)++lit;
    }
    w.data.cycle.z=0;w.bind(ctx);
    for(auto v:capture(false))check(!(v&0x0000ffffffffffffULL),"probe light persisted");
    if(p.stride==Probes::brickBytes){
        // Exercise both sides of the wall, floor and Z partition, an
        // opening and a half-covered jamb using the production HLSL.
        std::string source;
        for(auto section:shaderSections)source+=section;
        source+=R"gr(
[numthreads(1,1,1)]
void partitionCS(uint3 id:SV_DispatchThreadID){
    if(any(id>=uint3(2,1,1)))return;
    float3 f=.25+.5*float(id.x);
    float3 closed=probeCell(f,uint2(0x88888888,0xbbbb));
    float3 open=probeCell(f,uint2(0,0));
    float3 jamb=probeCell(float3(f.x,.5,.5),uint2(0x0088,0));
    probeWrite[id]=float4(closed,open.x);
    probeWrite[id+uint3(2,0,0)]=float4(jamb,1);
}
)gr";
        ComPtr<ID3DBlob> code,errors;
        auto hr=D3DCompile(source.data(),source.size(),"ProbeCheck",nullptr,nullptr,"partitionCS","cs_5_0",
            D3DCOMPILE_OPTIMIZATION_LEVEL3,0,&code,&errors);
        if(FAILED(hr)&&errors)throw std::runtime_error((const char*)errors->GetBufferPointer());
        dx(hr);
        ComPtr<ID3D11ComputeShader> test;
        dx(r.device->CreateComputeShader(code->GetBufferPointer(),code->GetBufferSize(),nullptr,&test));
        p.compute.Swap(test);
        const auto samples=capture(false);
        p.compute.Swap(test);
        // RGBA16F. Closed selects exactly one side, open retains 25/75%,
        // and interpolation along the edge of the opening gives 12.5/87.5%.
        check(samples[0]==0x3400000000000000ULL&&samples[1]==0x3a003c003c003c00ULL,"probe partitions");
        check(samples[2]==0x3c00380038003000ULL&&samples[3]==0x3c00380038003b00ULL,"probe jamb");
        capture(false);
    }
    w.data=previous;w.bind(ctx);
    return ",\"probeLitOverlap\":"+std::to_string(lit)+",\"probeSlabUploads\":"+std::to_string(p.uploads-count);
}
static void inspectAir(Renderer& r){
    auto& w=r.weather;
    auto ctx=r.context.Get();
    struct Particle {Vec p;float age;Vec v;float type;};
    auto states=[&](){
        D3D11_BUFFER_DESC desc{};
        desc.ByteWidth=Weather::capacity*32;desc.Usage=D3D11_USAGE_STAGING;desc.CPUAccessFlags=D3D11_CPU_ACCESS_READ;
        ComPtr<ID3D11Buffer> buffer;
        dx(r.device->CreateBuffer(&desc,nullptr,&buffer));
        ctx->CopyResource(buffer.Get(),w.particles.Get());
        D3D11_MAPPED_SUBRESOURCE data{};
        dx(ctx->Map(buffer.Get(),0,D3D11_MAP_READ,0,&data));
        auto* p=static_cast<Particle*>(data.pData);
        std::vector<Particle> result(p,p+w.slots);
        ctx->Unmap(buffer.Get(),0);
        return result;
    };
    std::string json="{\"gpuResourceBytes\":"+std::to_string(w.owner.snapshot().live.video)+",\"profiles\":[";
    const char* names[]={"project","dawn","drizzle","storm","autumn"};
    auto read=[&](ID3D11Query* query,void* dest,UINT n){
        HRESULT hr;
        do{hr=ctx->GetData(query,dest,n,0);if(hr==S_FALSE)Sleep(1);}while(hr==S_FALSE);
        dx(hr);
    };
    for(int k=w.path.empty()?1:0;k<=4;++k){
        weatherChoice=k;
        float t=6.f+k;
        r.render(cam,t);
        ctx->Flush();
        D3D11_QUERY_DATA_TIMESTAMP_DISJOINT result{};
        read(w.disjoint.Get(),&result,sizeof result);
        w.revision=UINT_MAX;
        r.render(cam,t+.033f);
        ctx->Flush();
        read(w.disjoint.Get(),&result,sizeof result);
        UINT64 stamps[6]{};
        for(int i=0;i<6;++i)read(w.timing[i].Get(),&stamps[i],sizeof(UINT64));
        UINT64 grassEnd=0,movementEnd=0,rippleEnd=0,volumeEnd=0;
        read(w.volumeEnd.Get(),&volumeEnd,sizeof volumeEnd);
        UINT64 mirrorStart=0,mirrorEnd=0;
        read(w.mirrorStart.Get(),&mirrorStart,sizeof mirrorStart);
        read(w.mirrorEnd.Get(),&mirrorEnd,sizeof mirrorEnd);
        read(w.movementEnd.Get(),&movementEnd,sizeof movementEnd);
        read(w.rippleEnd.Get(),&rippleEnd,sizeof rippleEnd);
        read(w.grassEnd.Get(),&grassEnd,sizeof grassEnd);
        double grassMs=result.Disjoint||!result.Frequency?-1.:1000.*(grassEnd-stamps[0])/result.Frequency;
        UINT64 cloudStart=0,cloudEnd=0;
        read(w.clouds.start.Get(),&cloudStart,sizeof cloudStart);
        read(w.clouds.finish.Get(),&cloudEnd,sizeof cloudEnd);
        const double cloudsMs=result.Disjoint||!result.Frequency?-1.:1000.*(cloudEnd-cloudStart)/result.Frequency;
        stamps[0]=grassEnd;
        auto ms=[&](int i){return result.Disjoint||!result.Frequency?-1.:1000.*(stamps[i+1]-stamps[i])/result.Frequency;};
        const bool valid=!result.Disjoint&&result.Frequency;
        const double reflectionMs=valid?1000.*(mirrorEnd-mirrorStart)/result.Frequency:-1.;
        const double rippleMs=valid?1000.*(rippleEnd-movementEnd)/result.Frequency:-1.;
        const double particleMs=valid?ms(3)+1000.*(movementEnd-stamps[2])/result.Frequency:-1.;
        const double volumeMs=valid?1000.*(volumeEnd-rippleEnd)/result.Frequency:-1.;
        const double fogMs=valid?1000.*(stamps[3]-rippleEnd)/result.Frequency:-1.;
        std::string file=std::string("horizon-")+names[k]+".bmp";
        r.snapshot(file.c_str());
        auto before=states();
        UINT counts[6]{};
        for(auto& s:before){
            if(s.type<0)continue;
            check(StaticScene::finite(s.p)&&StaticScene::finite(s.v)&&s.type<=5,"invalid atmospheric state");
            ++counts[int(s.type)];
        }
        if(k==1)check(counts[3]&&counts[4]&&!counts[0],"dry atmosphere");
        if(k==2)check(counts[1]&&!counts[0],"drizzle");
        if(k==3)check(counts[0]&&!counts[4],"storm");
        if(k==4)check(counts[2],"leaves");
        UINT moved=0;
        if(k==1){
            airBurst=true;
            r.render(cam,t+.033f);
            auto after=states();
            for(UINT i=0;i<before.size();++i)if(before[i].type>=2&&before[i].type<=4){
                auto dv=after[i].v+before[i].v*(-1.f);
                auto radial=before[i].p+Vec{-w.data.pulse.x,-w.data.pulse.y,-w.data.pulse.z};
                if(dv.dot(dv)>.01f&&dv.dot(radial)>0)++moved;
            }
            check(moved,"air impulse");
        }
        UINT reflected=0,casters=0;
        if(w.data.climate.w>=3)for(const auto& set:r.scene.sets){
            reflected+=set.mirrorCount;
            casters+=set.pass[StaticScene::Light].count;
        }
        char row[600];
        sprintf_s(row,"%s{\"name\":\"%s\",\"grassMs\":%.4f,\"cloudsMs\":%.4f,\"roofMs\":%.4f,\"sceneMs\":%.4f,\"fogColourMs\":%.4f,"
            "\"reflectionMs\":%.4f,\"mirrorCandidates\":%u,\"mirrorVisible\":%u,"
            "\"rippleMs\":%.4f,\"volumeMs\":%.4f,\"particleMs\":%.4f,\"outputMs\":%.4f,\"active\":[%u,%u,%u,%u,%u,%u],\"pushed\":%u}",
            json.back()=='['?"":",",names[k],grassMs,cloudsMs,valid?std::max(0.,ms(0)-cloudsMs):-1.,ms(1),fogMs,reflectionMs,casters,reflected,
            rippleMs,volumeMs,particleMs,ms(4),counts[0],counts[1],counts[2],counts[3],counts[4],counts[5],moved);
        json+=row;
        if(k==0){
            // Keep the initial measurement. Report subsequent GPU frame times
            // separately, without forcing the roof map to refresh.
            json.pop_back();
            json+=inspectHighlights(r);
            // Same HDR composite, particles and camera. Only change exposure.
            const float exposure=w.data.grade.x;
            w.data.grade.x=exposure*.25f;w.bind(ctx);
            w.output(ctx,r.skyVS.Get());
            r.snapshot("horizon-minus2ev.bmp",false);
            w.data.grade.x=exposure;w.bind(ctx);
            // Same clock, geometry, weather and particle state for all variants.
            Camera test=cam;
            test.materialMode=Camera::clayMode;
            r.render(test,t+.033f);
            r.snapshot("horizon-clay.bmp",false);
            test.materialMode=10;
            r.render(test,t+.033f);
            r.snapshot("horizon-sky-fill.bmp",false);
            const auto sky=r.pixels(true);
            const int beam=w.values[Weather::BeamPower],fill=w.values[Weather::SkyPower];
            w.values[Weather::BeamPower]=0;
            r.render(test,t+.033f);
            if(r.pixels(true)!=sky){
                r.snapshot("horizon-sky-recheck.bmp",false);
                // Indirect instance compaction can reorder equal-depth
                // fragments. Compare again with the stable placement list.
                w.values[Weather::BeamPower]=beam;
                r.render(test,t+.033f,false);
                const auto reference=r.pixels(true);
                w.values[Weather::BeamPower]=0;
                r.render(test,t+.033f,false);
                check(r.pixels(true)==reference,"sky fill coupled to shaft");
            }
            r.render(cam,t+.033f);
            r.snapshot("horizon-no-beam.bmp",false);
            w.values[Weather::BeamPower]=beam;
            w.values[Weather::SkyPower]=0;
            r.render(cam,t+.033f);
            r.snapshot("horizon-no-fill.bmp",false);
            w.values[Weather::SkyPower]=fill;
            json+=",\"followingGpuMs\":[";
            for(int sample=0;sample<5;++sample){
                r.render(cam,t+.033f+(sample+1)/60.f);
                ctx->Flush();
                read(w.disjoint.Get(),&result,sizeof result);
                read(w.timing[0].Get(),&stamps[0],sizeof(UINT64));
                read(w.timing[5].Get(),&stamps[5],sizeof(UINT64));
                const double elapsed=result.Disjoint||!result.Frequency?-1.:
                    1000.*(stamps[5]-stamps[0])/result.Frequency;
                if(sample)json+=',';
                json+=std::to_string(elapsed);
            }
            json+="]}";
        }
    }
    FILE* f=nullptr;
    if(!w.path.empty()){
        weatherChoice=0;
        Camera gi=cam;gi.materialMode=Camera::probeMode;
        r.render(gi,6.033f);
        r.snapshot("horizon-probes.bmp",false);
        gi.yaw-=1.6f;
        r.render(gi,6.033f);
        r.snapshot("horizon-probes-turn.bmp",false);
        for(UINT mode:{8u,9u}){
            Camera debug=cam;debug.materialMode=mode;
            r.render(debug,6.033f);
            r.snapshot(mode==8?"horizon-sun-visibility.bmp":"horizon-beam-visibility.bmp",false);
            if(mode==9){
                const int power=w.values[Weather::Intensity],moon=w.values[Weather::MoonPower];
                w.values[Weather::Intensity]=w.values[Weather::MoonPower]=0;
                r.render(debug,6.033f);
                for(auto pixel:r.pixels(true))check((pixel&0xffffff)==0,"sun shaft without sunlight");
                w.values[Weather::Intensity]=power;
                w.values[Weather::MoonPower]=moon;
            }
        }
    }
    json+="]"+inspectProbes(r);
    inspectMeter(r);
    inspectGrass(r);
    // Exercise the normal world clock without rendering hours of frames.
    weatherChoice=5;w.chosen=-1;
    auto sample=[&](float seconds){
        w.prepare(cam.view(seconds,1.78f,0,0));
        return w.data;
    };
    auto morning=sample(0),storm=sample(112),evening=sample(1620),night=sample(2700);
    check(morning.skyScale.w==0&&morning.cycle.z==0&&night.skyScale.w==1&&night.cycle.z==1,"moon and lamp handoff");
    check(storm.rates.x>morning.rates.x&&storm.climate.z>morning.climate.z&&storm.fog.y>morning.fog.y,"weather front");
    check(evening.sunDir.w<.001f&&night.sunDir.w>0&&night.solar.w<morning.solar.w,"twilight transition");
    auto next=sample(4320);
    check(std::abs(next.sunDir.x-morning.sunDir.x)<.0001f&&std::abs(next.rates.x-morning.rates.x)<.0001f,"day wrap");
    w.values[Weather::Lamp4Power]=75;
    check(sample(0).cycle.z==1&&sample(2700).cycle.z==2,"independent lamp slots");
    check(!fopen_s(&f,"weather.json","wb"),"weather report");
    fprintf(f,"%s}\n",json.c_str());check(!fclose(f),"weather report flush");
}
// A camera take uses the regular Horizon renderer. Only this offscreen tool
// streams readbacks to a parent process, never the interactive viewport.
static void filmTake(Renderer& r,bool stationary,bool orbit){
    HANDLE out=GetStdHandle(STD_OUTPUT_HANDLE);
    check(GetFileType(out)==FILE_TYPE_PIPE,"film requires a stdout pipe");
    const auto start=cam;
    const bool waterTake=underground&&r.weather.waterDemo;
    if(waterTake)walkAutoFocus=true;
#ifdef GAMMA_MARSH_DEMO
    MarshSound audio;
    if((tour.showcase&&!tour.scout)||waterTake)audio.startOffline();
#endif
    const int fps=tour.scout?1:waterTake?60:24,count=(tour.showcase?MarshTour::duration:tour.fastFront?MarshTour::frontPeriod:r.weather.neonTake?MarshTour::bayDuration:8)*fps;
    for(int i=-fps;i<count;++i){
        float a=stationary?0.f:3.14159265f*std::max(i,0)/(count-1);
        float t=.5f-.5f*std::cos(a);
        cam.x=start.x+.28*t;cam.z=start.z+.49*t;
        cam.y=start.y+.028f*std::sin(a);
        cam.yaw=start.yaw-.036f*t;
        cam.pitch=start.pitch+.016f*t;
        if(r.weather.lanternDemo&&!stationary){
            cam.yaw=start.yaw-.94f*t;
            cam.pitch=start.pitch-.075f*t;
        }
        if(orbit){
            // Sweep around a point 2.8 m ahead, then pull back to show the crown.
            const float rise=t*t*(3-2*t),distance=2.8f+1.6f*rise;
            cam.yaw=start.yaw+1.09f*t;
            cam.x=start.x+2.8*std::sin(start.yaw)-distance*std::sin(cam.yaw);
            cam.z=start.z+2.8*std::cos(start.yaw)-distance*std::cos(cam.yaw);
            cam.y=start.y+.63f*t;
            cam.pitch=start.pitch+1.07f*rise;
        }
        if(r.weather.airDemo){
            cam.x=start.x-.32*t;cam.z=start.z+.40*t;
            cam.yaw=start.yaw+.08f*t;cam.pitch=start.pitch+.065f*t;
            if(i==20||i==49||i==76)
                r.weather.localAir.spawn({-75.0f,1.12f,-777.37f},LocalAir::Smoke,.115f);
            if(i==94)r.weather.impulse({-75.6f,1.1f,-777.2f},10.f);
            if(i==118)tour.choice=2;
        }else if(tour.fastFront){
            float seconds=float(std::max(0,i))/fps;
            auto ease=[](float x){x=std::clamp(x,0.f,1.f);return x*x*(3-2*x);};
            float up=ease(seconds/7)-ease((seconds-10)/7);
            float down=ease((seconds-16)/5)-ease((seconds-23)/6);
            float clearing=ease((seconds-24)/6)-ease((seconds-31)/5);
            cam.x=start.x;cam.z=start.z;cam.y=start.y;
            cam.pitch=-.06f+.66f*up-.32f*down+.52f*clearing;
            cam.yaw=.38f+.09f*std::sin(seconds*.174533f);
        }else if(tour.showcase){
            tour.direct(cam,float(i)/fps);
        }else if(r.weather.deckDemo){
            if(!stationary){
                cam.x=start.x-.34*t;cam.z=start.z+.55*t;
                cam.yaw=start.yaw+.25f*t;
                cam.pitch=start.pitch+.46f*t;
            }
        }else if(r.weather.reedsDemo){
            if(!stationary){
                cam.x=start.x+.37*t;cam.z=start.z+.19*t;
                cam.yaw=start.yaw+.28f*t;
                cam.pitch=start.pitch-.085f*t;
            }
        }else if(waterTake&&r.weather.neonTake){
            MarshTour::walkBay(cam,float(std::max(0,i))/fps);
        }else if(waterTake){
            // Begin still, pan past the near tube, wade towards the far one.
            float seconds=std::max(0,i)/float(fps);
            float u=std::clamp((seconds-1)/6,0.f,1.f);
            float slide=u*u*(3-2*u);
            cam.x=-74.16+.34*slide;cam.z=-769.67+1.18*slide;
            cam.y=1.64f;cam.yaw=.09f*std::sin(6.2831853f*slide);
            cam.pitch=-.79f+.51f*slide;cam.lens=.535f;
            cam.hasBody=true;cam.bodyAnchor={float(cam.x),0,float(cam.z)};
        }else if(r.weather.waterDemo){
            // Drizzle builds into rain when the lens reaches the foreground.
            tour.choice=i<68?2:3;
            if(!stationary){
                cam.x=start.x-.54*t;cam.z=start.z+.23*t;
                cam.yaw=start.yaw+.09f*t;
                cam.pitch=start.pitch-.31f*t;
            }
        }else if(r.weather.mistDemo&&!stationary){
            // Approach the reference position from the shaded bank.
            cam.x=start.x-.62*(1-t);cam.z=start.z-1.82*(1-t);
            cam.yaw=start.yaw-.23f*(1-t);
            cam.pitch=start.pitch+.052f*(1-t);
        }else if(tour.enabled&&!r.weather.mistDemo){
            tour.choice=i<26?2:i<133?3:1;
            if(!stationary)cam.pitch=start.pitch-.37f*t;
        }
        const float time=6.f+float(i)/fps;
        if(underground&&(tour.showcase||waterTake))r.update(cam,true);
        if(i<0)r.render(cam,time);
        if(i<0)continue;
        std::vector<UINT> frame;
        if(waterTake||tour.showcase||tour.fastFront||r.weather.airDemo||r.weather.reedsDemo||r.weather.deckDemo){
            // Exactly one render per frame, just like the interactive walk.
            r.render(cam,time);
            if(waterTake)check(r.weather.focused&&r.weather.tracking,"missing live autofocus in vault capture");
            frame=r.pixels(true);
#ifdef GAMMA_MARSH_DEMO
            if(audio.offline){
                audio.update(cam,walker,r.weather.data,1.f/fps);
                audio.writeFrame(fps,i,count);
            }
#endif
        }else{
            // Four sub-samples share one simulation step for older takes.
            const float dx[]={-.125f,.375f,-.375f,.125f},dy[]={-.375f,-.125f,.125f,.375f};
            std::vector<unsigned short> sum(r.width*r.height*4,2);
            for(int j=0;j<4;++j){
                auto view=cam.view(time,float(r.width)/r.height,r.stream.centerX,r.stream.centerZ);
                view.forward=view.forward+view.right*(dx[j]*2*view.tx/r.width)+view.up*(dy[j]*2*view.ty/r.height);
                // Rotate the view axes by subpixel angles around a fixed eye.
                view.right=view.right+view.forward*(-dx[j]*2*view.tx/r.width);
                view.up=view.up+view.forward*(-dy[j]*2*view.ty/r.height);
                r.renderView(cam,view,false);
                frame=r.pixels(true);
                auto bytes=reinterpret_cast<unsigned char*>(frame.data());
                for(size_t k=0;k<sum.size();++k)sum[k]+=bytes[k];
                if(j==3)for(size_t k=0;k<sum.size();++k)bytes[k]=static_cast<unsigned char>(sum[k]>>2);
            }
        }
        const char* p=reinterpret_cast<const char*>(frame.data());
        DWORD left=DWORD(frame.size()*sizeof(UINT));
        while(left){
            DWORD n=0;
            check(WriteFile(out,p,left,&n,nullptr)&&n>0,"film pipe closed");
            left-=n;p+=n;
        }
    }
    if(GetEnvironmentVariableW(L"GAMMA_CAPTURE_DXR_REQUIRED",nullptr,0)){
#ifdef GAMMA_INLINE_DXR
        check(r.rays&&r.rays->topBuilds&&r.rays->bottomBuilds,"DXR capture fell back to raster");
#else
        check(false,"DXR capture unavailable");
#endif
    }
}
// Exercise the actual GPU collision and slope passes with two isolated
// drops: one over open water, the other over the landing.
static void inspectRipples(Renderer& r){
    auto& w=r.weather;
    auto ctx=r.context.Get();
    struct Drop {Vec p;float age;Vec v;float kind;};
    Drop drops[64]{};
    for(auto& s:drops)s={{-74,8,-780},0,{0,-16,0},0};
    // Find the nearest exposed water texel in the channel. Canopy leaves
    // and duckweed are valid occluders and may change with the asset set.
    ComPtr<ID3D11Resource> shelter;
    w.roof->GetResource(&shelter);
    D3D11_TEXTURE2D_DESC roofDesc{};
    roofDesc.Width=roofDesc.Height=512;roofDesc.MipLevels=roofDesc.ArraySize=roofDesc.SampleDesc.Count=1;
    roofDesc.Format=DXGI_FORMAT_R32_TYPELESS;roofDesc.Usage=D3D11_USAGE_STAGING;
    roofDesc.CPUAccessFlags=D3D11_CPU_ACCESS_READ;
    ComPtr<ID3D11Texture2D> roof;
    dx(r.device->CreateTexture2D(&roofDesc,nullptr,&roof));
    ctx->CopyResource(roof.Get(),shelter.Get());
    D3D11_MAPPED_SUBRESOURCE map{};
    dx(ctx->Map(roof.Get(),0,D3D11_MAP_READ,0,&map));
    float x0=0,z0=0,best=1.44f;
    for(int y=0;y<512;y++){
        auto row=reinterpret_cast<const float*>(static_cast<const char*>(map.pData)+y*map.RowPitch);
        for(int x=0;x<512;x++){
            const float u=w.data.cover.x+(x-255.5f)*.125f;
            const float v=w.data.cover.z-(y-255.5f)*.125f;
            const float d=(u+73.5f)*(u+73.5f)+(v+776)*(v+776);
            if(d<best&&w.data.cover.y+(row[x]-.5f)*512<=0){best=d;x0=u;z0=v;}
        }
    }
    ctx->Unmap(roof.Get(),0);
    check(z0<0,"no open water in channel");
    drops[0]={{x0,.4f,z0},0,{0,-16,0},0};
    drops[1]={{-74,.46f,-781},0,{0,-16,0},0};
    D3D11_BOX box{0,0,0,sizeof drops,1,1};
    ctx->UpdateSubresource(w.particles.Get(),0,&box,drops,0,0);
    const UINT clear[4]{};
    ctx->ClearUnorderedAccessViewUint(w.hits.output.Get(),clear);
    w.slots=64;w.data.rates={1,0,0,0};w.data.wind={};
    w.data.clock={.05f,0,0,2};w.reset=false;w.data.pulse={};w.bind(ctx);
    D3D11_TEXTURE2D_DESC desc{};
    desc.Width=desc.Height=Weather::rippleSide;
    desc.MipLevels=desc.ArraySize=desc.SampleDesc.Count=1;
    desc.Usage=D3D11_USAGE_STAGING;desc.Format=DXGI_FORMAT_R16G16_FLOAT;desc.CPUAccessFlags=D3D11_CPU_ACCESS_READ;
    ComPtr<ID3D11Texture2D> read;
    dx(r.device->CreateTexture2D(&desc,nullptr,&read));
    ComPtr<ID3D11Resource> resource;
    w.rippleField->GetResource(&resource);
    auto radius=[&](float time,float offset){
        auto v=cam.view(time,1.78f,0,0);
        v.camX+=offset;
        ctx->UpdateSubresource(r.constants.Get(),0,nullptr,&v,0,0);
        w.lastTime=time;
        w.simulateParticles(ctx,r.constants.Get());
        w.drawRipples(ctx);
        ID3D11ShaderResourceView* none=nullptr;
        ctx->PSSetShaderResources(22,1,&none);
        ctx->CopyResource(read.Get(),resource.Get());
        D3D11_MAPPED_SUBRESOURCE data{};
        dx(ctx->Map(read.Get(),0,D3D11_MAP_READ,0,&data));
        float reach=0;
        for(UINT y=0;y<desc.Height;y++){
            auto row=reinterpret_cast<const UINT*>(static_cast<const char*>(data.pData)+y*data.RowPitch);
            for(UINT x=0;x<desc.Width;x++)if(row[x]&0x7fff7fffu){
                constexpr float step=16.f/Weather::rippleSide;
                float dx=(x+.5f)*step-8+v.camX-x0,dz=(y+.5f)*step-8+v.camZ-z0;
                reach=std::max(reach,std::sqrt(dx*dx+dz*dz));
            }
        }
        ctx->Unmap(read.Get(),0);
        return reach;
    };
    const float first=radius(61,0);
    D3D11_BUFFER_DESC b{};
    b.ByteWidth=32;b.Usage=D3D11_USAGE_STAGING;b.CPUAccessFlags=D3D11_CPU_ACCESS_READ;
    ComPtr<ID3D11Buffer> hits;
    dx(r.device->CreateBuffer(&b,nullptr,&hits));
    box.right=32;
    ctx->CopySubresourceRegion(hits.Get(),0,0,0,0,w.hits.buffer.Get(),0,&box);
    D3D11_MAPPED_SUBRESOURCE data{};
    dx(ctx->Map(hits.Get(),0,D3D11_MAP_READ,0,&data));
    auto* p=static_cast<const Weather::Row*>(data.pData);
    char status[192];
    sprintf_s(status,"water and ground hit classification: %.3f %.3f %.4f %.3f / %.3f %.3f %.4f %.3f / radius %.4f",
        p[0].x,p[0].y,p[0].z,p[0].w,p[1].x,p[1].y,p[1].z,p[1].w,first);
    const bool paired=p[0].w>0&&p[1].w<0&&p[0].z>60.95f&&p[0].z<61;
    ctx->Unmap(hits.Get(),0);
    check(paired,status);
    w.data.clock.x=0;w.bind(ctx);
    const float later=radius(61.42f,1);
    check(first>.06f&&first<.15f&&later>first+.13f&&later<.34f,"world-space ripple propagation");
    check(radius(61.9f,1)==0,"expired ripple");
}
// Standalone diagnostic only. Freeze camera, wind and weather across A/B
// captures, then verify cache reuse and invalidation with a second lamp.
static void inspectLampShadows(Renderer& r,float t){
    auto& w=r.weather;
    auto ctx=r.context.Get();
    auto read=[&](ID3D11Query* q,void* out,UINT bytes){
        HRESULT hr;
        do{hr=ctx->GetData(q,out,bytes,0);if(hr==S_FALSE)Sleep(1);}while(hr==S_FALSE);
        dx(hr);
    };
    auto frame=[&](bool enabled,bool rebuild,double& shadowMs){
        LampShadows::enabled=enabled;
        if(rebuild)r.lamps.cache[0]={};
        r.render(cam,t,false);
        ctx->Flush();
        D3D11_QUERY_DATA_TIMESTAMP_DISJOINT clock{};
        read(w.disjoint.Get(),&clock,sizeof clock);
        UINT64 first,last,begin,end;
        read(w.timing[0].Get(),&first,sizeof first);
        read(w.timing[5].Get(),&last,sizeof last);
        read(w.lampStart.Get(),&begin,sizeof begin);
        read(w.lampEnd.Get(),&end,sizeof end);
        const bool valid=!clock.Disjoint&&clock.Frequency;
        shadowMs=valid?1000.*(end-begin)/clock.Frequency:-1.;
        return valid?1000.*(last-first)/clock.Frequency:-1.;
    };
    double cost=0;
    frame(false,false,cost);
    r.snapshot("walk-unshadowed.bmp",false);
    const auto bright=r.pixels(true);
    const UINT before=r.lamps.builds;
    frame(true,true,cost);
    check(r.lamps.builds==before+1&&w.data.localShadow[0]==1,"lamp depth cube");
    r.snapshot("walk-shadowed.bmp",false);
    const auto dark=r.pixels(true);
    UINT affected=0;
    auto sum=[](UINT rgb){return (rgb&255)+((rgb>>8)&255)+((rgb>>16)&255);};
    for(size_t i=0;i<bright.size();++i)if(sum(bright[i])>sum(dark[i])+12)++affected;
    check(affected>250,"no local shadows");
    double with[5],without[5],cached=0;
    for(int j=0;j<5;j++){
        without[j]=frame(false,false,cached);
        with[j]=frame(true,false,cached);
    }
    check(r.lamps.builds==before+1&&dark==r.pixels(true),"unstable cached shadows");
    const auto original=w.values[Weather::LampPower];
    w.values[Weather::LampPower]=original/2;
    Camera turn=cam;turn.yaw+=1.3f;
    r.render(turn,t);
    check(r.lamps.builds==before+1,"turn or brightness invalidated cube");
    w.values[Weather::LampPower]=original;
    const int second=Weather::Lamp2X;
    std::array<int,8> previous{};
    std::copy_n(&w.values[second],8,previous.begin());
    std::copy_n(&w.values[Weather::LampX],8,&w.values[second]);
    w.values[second]+=18;
    r.render(cam,t);
    check(r.lamps.builds==before+2&&w.data.localShadow[1]==1,"second lamp cache");
    w.values[second]+=2;
    r.render(cam,t);
    check(r.lamps.builds==before+3,"moving lamp invalidation");
    std::copy_n(previous.begin(),8,&w.values[second]);
    std::sort(with,with+5);std::sort(without,without+5);
    FILE* report=nullptr;
    check(!fopen_s(&report,"local-light.json","wb"),"lamp report");
    fprintf(report,"{\"cubeBuildMs\":%.4f,\"cachedFrameMs\":%.4f,\"unshadowedFrameMs\":%.4f,"
        "\"darkenedPixels\":%u,\"videoBytes\":%llu}\n",cost,with[2],without[2],affected,LampShadows::cost.video);
    check(!fclose(report),"lamp report flush");
}
// Fixed camera and simulation time. Check the half-resolution transport
// buffer itself, before exposure, bloom, water and transparent particles.
static void inspectMist(Renderer& r,float time){
    auto& w=r.weather;
    auto ctx=r.context.Get();
    ComPtr<ID3D11Resource> source;
    w.volume->GetResource(&source);
    D3D11_TEXTURE2D_DESC desc{};
    desc.Width=r.width/2;desc.Height=r.height/2;
    desc.MipLevels=desc.ArraySize=desc.SampleDesc.Count=1;
    desc.Usage=D3D11_USAGE_STAGING;desc.Format=DXGI_FORMAT_R16G16B16A16_FLOAT;
    desc.CPUAccessFlags=D3D11_CPU_ACCESS_READ;
    ComPtr<ID3D11Texture2D> copy;
    dx(r.device->CreateTexture2D(&desc,nullptr,&copy));
    auto capture=[&](){
        r.render(cam,time,false);
        ctx->CopyResource(copy.Get(),source.Get());
        D3D11_MAPPED_SUBRESOURCE data{};
        dx(ctx->Map(copy.Get(),0,D3D11_MAP_READ,0,&data));
        std::vector<unsigned short> values(desc.Width*desc.Height*4);
        for(UINT y=0;y<desc.Height;y++)
            memcpy(values.data()+y*desc.Width*4,static_cast<const char*>(data.pData)+y*data.RowPitch,desc.Width*8);
        ctx->Unmap(copy.Get(),0);
        for(auto v:values)check((v&0x7fff)<0x7c00,"non-finite mist");
        return values;
    };
    const auto full=capture();
    const int bank=w.values[Weather::Bank];
    w.values[Weather::Bank]=0;
    const auto high=capture();
    UINT denser=0;
    for(size_t i=3;i<full.size();i+=4){
        check(full[i]>=high[i],"low mist reduced optical depth");
        denser+=full[i]>high[i];
    }
    check(denser>1000,"no low mist layer");
    w.values[Weather::Bank]=bank;
    showMist=false;
    const auto clear=capture();
    for(auto v:clear)check(!v,"residual scattering without fog");
    r.snapshot("walk-no-mist.bmp",false);
    showMist=true;
    check(capture()==full,"fog changed without a clock step");
}
// Compare the final image at a fixed clock and verify that turning off
// the mirror clears the depth used for the reflected ray.
static void inspectMirror(Renderer& r,float time){
    auto ctx=r.context.Get();
    ComPtr<ID3D11Resource> source;
    r.weather.mirrorZ->GetResource(&source);
    D3D11_TEXTURE2D_DESC desc{};
    desc.Width=r.width/2;desc.Height=r.height/2;
    desc.MipLevels=desc.ArraySize=desc.SampleDesc.Count=1;
    desc.Usage=D3D11_USAGE_STAGING;desc.Format=DXGI_FORMAT_R32_TYPELESS;
    desc.CPUAccessFlags=D3D11_CPU_ACCESS_READ;
    ComPtr<ID3D11Texture2D> copy;
    dx(r.device->CreateTexture2D(&desc,nullptr,&copy));
    auto coverage=[&](){
        ctx->CopyResource(copy.Get(),source.Get());
        D3D11_MAPPED_SUBRESOURCE data{};
        dx(ctx->Map(copy.Get(),0,D3D11_MAP_READ,0,&data));
        UINT close=0,farther=0;
        for(UINT y=0;y<desc.Height;y++){
            auto z=reinterpret_cast<const float*>(static_cast<const char*>(data.pData)+y*data.RowPitch);
            for(UINT x=0;x<desc.Width;x++){
                close+=z[x]>.15f/12;
                farther+=z[x]>0&&z[x]<=.15f/12;
            }
        }
        ctx->Unmap(copy.Get(),0);
        return std::make_pair(close,farther);
    };
    const auto layers=coverage();
    check(layers.first>100&&layers.second>100,"missing reflected depth layers");
    const auto full=r.pixels(true);
    showMirror=false;
    r.render(cam,time,false);
    const auto empty=coverage();
    check(!empty.first&&!empty.second,"stale reflected depth");
    r.snapshot("walk-no-mirror.bmp",false);
    const auto sky=r.pixels(true);
    UINT changed=0;
    for(size_t i=0;i<full.size();i++)changed+=full[i]!=sky[i];
    check(changed>1000,"mirror absent from final image");
    showMirror=true;
    r.render(cam,time,false);
    check(full==r.pixels(true),"unstable reflection without clock step");
    r.render(cam,time,true);
    UINT drawn=0,total=0;
    for(const auto& set:r.scene.sets){
        drawn+=set.mirrorCount;
        total+=set.pass[StaticScene::Light].count;
    }
    check(drawn&&drawn<total,"no reflection frustum rejection");
    check(full==r.pixels(true),"mirror culling changed the marsh");
    hybridReflection=false;r.render(cam,time,true);
    const auto planar=r.pixels(true);
    UINT altered=0;
    for(size_t j=0;j<full.size();++j)altered+=planar[j]!=full[j];
    check(altered>100,"hybrid reflections inactive");
    hybridReflection=true;r.render(cam,time,true);
    check(full==r.pixels(true),"hybrid switch left stale output");
    r.render(cam,time,false);
}
// Freeze simulation while panning by a fraction of a pixel per frame.
// Measure second differences in the canopy and contrast across four pixels.
// A blur alone can suppress shimmer, so require both signals.
static void inspectTemporal(Renderer& r,float t){
    auto& w=r.weather;
    auto ctx=r.context.Get();
    auto read=[&](ID3D11Query* q,void* data,UINT bytes){
        HRESULT hr;
        do{hr=ctx->GetData(q,data,bytes,0);if(hr==S_FALSE)Sleep(1);}while(hr==S_FALSE);
        dx(hr);
    };
    struct Stats{double variation=0,contrast=0,cost=0;int samples=0;};
    auto pan=[&](bool enabled){
        w.temporalRequested=enabled;
        Stats result;
        std::vector<UINT> last,older;
        auto light=[](UINT c){return int((c&255)+2*((c>>8)&255)+((c>>16)&255));};
        for(int i=0;i<18;i++){
            Camera eye=cam;
            eye.yaw+=(i-17)*.00047f;
            r.render(eye,t);
            auto frame=r.pixels(true);
            if(i>=10){
                for(UINT y=20;y<330;y++)for(UINT x=210;x<1220;x++){
                    UINT k=y*r.width+x;
                    int c=light(frame[k]);
                    result.variation+=std::abs(c-2*light(last[k])+light(older[k]));
                    result.contrast+=std::abs(c-light(frame[k+4]))+std::abs(c-light(frame[k+4*r.width]));
                }
                D3D11_QUERY_DATA_TIMESTAMP_DISJOINT clock{};
                read(w.disjoint.Get(),&clock,sizeof clock);
                UINT64 start,end;
                read(w.temporalStart.Get(),&start,sizeof start);
                read(w.timing[3].Get(),&end,sizeof end);
                if(!clock.Disjoint&&clock.Frequency){
                    result.cost+=1000.*(end-start)/clock.Frequency;
                    ++result.samples;
                }
            }
            older.swap(last);last.swap(frame);
        }
        r.snapshot(enabled?"walk-taa.bmp":"walk-spatial.bmp",false);
        return result;
    };
    const auto baseline=w.owner.snapshot().live.video;
    auto spatial=pan(false),temporal=pan(true);
    check(w.owner.snapshot().live.video==baseline+w.historyBytes()+w.motionBytes(),"temporal memory accounting");
    check(w.temporalActive&&w.historyView.jitter[3]>.8f,"history failed to converge");
    check(spatial.variation>0&&spatial.contrast>0,"empty temporal probe");
    const double change=temporal.variation/spatial.variation,contrast=temporal.contrast/spatial.contrast;
    FILE* report=nullptr;
    check(!fopen_s(&report,"temporal.json","wb"),"temporal report");
    fprintf(report,"{\"variationRatio\":%.4f,\"contrastRatio\":%.4f,\"resolveMs\":%.4f,\"historyBytes\":%u}\n",
        change,contrast,temporal.samples?temporal.cost/temporal.samples:-1.,w.historyBytes());
    check(!fclose(report),"temporal report flush");
    check(change<.91&&contrast>.72,"temporal stability or contrast regression");
    Camera cut=cam;cut.yaw+=1.6f;
    r.render(cut,t);
    check(w.historyView.jitter[3]==0,"camera cut retained history");
    const auto fresh=r.pixels(true);
    w.historyValid=false;
    r.render(cut,t);
    check(fresh==r.pixels(true),"stale history after cut");
    w.temporalRequested=false;
    r.render(cam,t);
    check(!w.temporalActive&&!w.historyValid&&!w.history,"history still enabled");
    check(w.owner.snapshot().live.video==baseline,"temporal memory leak");
}
// Fixed eye, identical wind and contact sequence. Compare both TAA paths
// to a settled view of the last instant. Only score pixels with moving blades.
static void inspectPlantMotion(Renderer& r){
    auto& w=r.weather;
    auto ctx=r.context.Get();
    Camera eye=cam;
    eye.x=-72.54;eye.y=1.78f;eye.z=-779.1;eye.fly=true;
    eye.yaw=.6806784f;eye.pitch=-.0698132f;eye.lens=.3541186f;
    const auto saved=tour;
    const auto baseline=w.owner.snapshot().live.video;
    double gpuMs[2]{};
    auto read=[&](ID3D11Query* query,void* dst,UINT bytes){
        HRESULT hr;
        do{hr=ctx->GetData(query,dst,bytes,0);if(hr==S_FALSE)Sleep(1);}while(hr==S_FALSE);
        dx(hr);
    };
    auto take=[&](bool track){
        tour=MarshTour{};tour.enabled=true;
        w.trackPlants=track;w.temporalRequested=true;w.historyValid=false;
        w.contactDemo=true;w.grassTime=w.lastTime=-1;w.reset=true;
        double ms[8]{};
        int count=0;
        for(int i=0;i<=16;i++){
            r.render(eye,9.f+(i-16)/24.f);
            if(i<=8)continue;
            D3D11_QUERY_DATA_TIMESTAMP_DISJOINT clock{};
            read(w.disjoint.Get(),&clock,sizeof clock);
            UINT64 first,last;
            read(w.timing[0].Get(),&first,sizeof first);
            read(w.timing[5].Get(),&last,sizeof last);
            if(!clock.Disjoint&&clock.Frequency)
                ms[count++]=1000.*(last-first)/clock.Frequency;
        }
        std::sort(ms,ms+count);
        gpuMs[track]=count?.5*(ms[(count-1)/2]+ms[count/2]):-1.;
        return r.pixels(true);
    };
    auto cameraOnly=take(false);
    auto tracked=take(true);
    check(w.historyView.plantMotion>0&&w.motionTarget,"missing vegetation motion target");
    D3D11_TEXTURE2D_DESC d{};
    d.Width=r.width;d.Height=r.height;d.MipLevels=d.ArraySize=d.SampleDesc.Count=1;
    d.Usage=D3D11_USAGE_STAGING;d.Format=DXGI_FORMAT_R32_UINT;d.CPUAccessFlags=D3D11_CPU_ACCESS_READ;
    ComPtr<ID3D11Texture2D> copy;
    dx(r.device->CreateTexture2D(&d,nullptr,&copy));
    auto motion=[&](){
        ComPtr<ID3D11Resource> gpu;
        w.motionTarget->GetResource(&gpu);
        ctx->CopyResource(copy.Get(),gpu.Get());
        std::vector<UINT> values(r.width*r.height);
        D3D11_MAPPED_SUBRESOURCE data{};
        dx(ctx->Map(copy.Get(),0,D3D11_MAP_READ,0,&data));
        for(UINT y=0;y<r.height;y++)
            memcpy(values.data()+y*r.width,static_cast<const BYTE*>(data.pData)+y*data.RowPitch,r.width*4);
        ctx->Unmap(copy.Get(),0);
        return values;
    };
    const auto field=motion();
    r.snapshot("walk-motion.bmp",false);
    for(int i=0;i<16;i++)r.render(eye,9.f);
    auto settled=r.pixels(true);
    for(UINT code:motion())if(code){
        throw std::runtime_error("plant motion at frozen clock, packed sample "+std::to_string(code));
    }
    UINT blades=0,wood=0,changed=0;
    double oldError=0,newError=0;
    auto error=[](UINT a,UINT b){
        int sum=0;
        for(int c=0;c<24;c+=8)sum+=std::abs(int((a>>c)&255)-int((b>>c)&255));
        return sum;
    };
    for(size_t i=0;i<field.size();i++){
        UINT type=field[i]>>30;
        wood+=type==2;
        if(type!=1)continue;
        ++blades;
        changed+=cameraOnly[i]!=tracked[i];
        oldError+=error(cameraOnly[i],settled[i]);
        newError+=error(tracked[i],settled[i]);
    }
    check(blades>1000&&changed>100&&wood>50,"missing blade or crown velocity");
    FILE* report=nullptr;
    check(!fopen_s(&report,"motion.json","wb"),"motion report");
    fprintf(report,"{\"bladePixels\":%u,\"canopyPixels\":%u,\"changed\":%u,\"cameraMAE\":%.4f,\"trackedMAE\":%.4f,\"motionBytes\":%u,\"cameraGpuMs\":%.4f,\"trackedGpuMs\":%.4f}\n",
        blades,wood,changed,oldError/(3*blades),newError/(3*blades),w.motionBytes(),gpuMs[0],gpuMs[1]);
    check(!fclose(report),"motion report flush");
    check(newError<oldError,"motion reprojected in wrong direction");
    if(r.scene.detailMesh[4]){
        // Force a change in projected size without changing the simulation.
        // Main, shadow and mirror ranges all originate in the same selection.
        auto& scene=r.scene;
        Camera test=cam;test.yaw=-.42f;test.pitch=.24f;
        auto snap=[&](float lens){
            test.lens=lens;r.render(test,9.f,false);
            UINT result=0;
            for(size_t i=0;i<scene.placements.size();i++){
                const UINT selected=scene.chosenMesh[i];
                if(!selected)continue;
                const UINT source=scene.sets[scene.placements[i].mesh].detail;
                const auto& choice=scene.sets[selected-1];
                check((choice.detail>>2)==(source>>2)&&choice.keep,"LOD family");
                check(choice.mirrorCount<=choice.pass[StaticScene::Light].count,"LOD mirror range");
                result+=(choice.detail&3)==0;
            }
            return result;
        };
        UINT wide=snap(.94f),zoom=wide,rejected=0;
        float lens=.94f;
        for(int i=0;i<32;i++){
            const UINT before=scene.detailChanges;
            lens*=.97f;zoom=snap(lens);
            if(!rejected&&scene.detailChanges!=before&&w.historyView.jitter[3]>0)
                for(UINT code:motion())rejected+=code==0xc0000000u;
        }
        const UINT changes=scene.detailChanges;
        check(zoom>wide,"LOD failed to follow lens");
        check(rejected>0,"no LOD history reset on visible pixels");
        check(snap(lens)==zoom&&scene.detailChanges==changes,"LOD churn");
        for(UINT code:motion())check(code!=0xc0000000u,"stale LOD mask");
        snap(.66f);
        r.snapshot("walk-crown.bmp",false);
        FILE* lod=nullptr;check(!fopen_s(&lod,"detail.json","wb"),"detail report");
        fprintf(lod,"{\"wideNear\":%u,\"zoomNear\":%u,\"rejectedPixels\":%u}\n",wide,zoom,rejected);
        check(!fclose(lod),"detail report flush");
    }
    tour=saved;w.contactDemo=false;w.temporalRequested=false;
    w.grassTime=w.lastTime=-1;w.reset=true;
    r.render(cam,saved.last);
    check(!w.motionTarget&&!w.oldGrass&&w.owner.snapshot().live.video==baseline,"motion resources retained");
}
// Frozen-time comparison on the landing. Time the composite with and
// without the surface buffer, excluding volume integration and TAA.
static void inspectContacts(Renderer& r,float t){
    auto& w=r.weather;
    auto ctx=r.context.Get();
    const auto memory=w.owner.snapshot().live.video;
    auto read=[&](ID3D11Query* q,void* data,UINT bytes){
        HRESULT hr;
        do{hr=ctx->GetData(q,data,bytes,0);if(hr==S_FALSE)Sleep(1);}while(hr==S_FALSE);
        dx(hr);
    };
    Camera eye=cam;
    const auto original=r.pixels(true);
    const auto depths=r.pixels();
    auto draw=[&](int mode,const char* file){
        contactView=mode;r.render(eye,t,false);
        if(file)r.snapshot(file,false);
        return r.pixels(true);
    };
    const auto ao=draw(2,"walk-visibility.bmp");
    const auto bounce=draw(3,"walk-transfer.bmp");
    UINT sky=0,water=0,shade=0,lit=0;
    for(UINT i=0;i<ao.size();i++){
        float z;memcpy(&z,&depths[i],sizeof z);
        const float y=1-2*((i/r.width)+.5f)/r.height;
        const float dy=std::sin(eye.pitch)+y*eye.lens*std::cos(eye.pitch);
        if(!z||dy*.15f<-(eye.y+.01f)*z){
            if(!z)++sky;else ++water;
            check((ao[i]&0xffffff)==0xffffff&&!(bounce[i]&0xffffff),"contact light on sky or water");
        }
        shade+=(ao[i]&255)<220;
        lit+=(bounce[i]&0xffffff)!=0;
    }
    check(sky>1000&&water>1000&&shade>1000&&lit>500,"missing contact or indirect signal");
    const int gain=w.values[Weather::Bounce];
    w.values[Weather::Bounce]=0;
    for(UINT pixel:draw(3,nullptr))check(!(pixel&0xffffff),"screen transfer ignored zero gain");
    w.values[Weather::Bounce]=gain;
    check(draw(0,nullptr)==original,"contact debug altered lighting");
    eye.yaw=-.45f;eye.pitch=-.64f;eye.lens=.48f;
    auto time=[&](int mode){
        contactView=mode;
        double ms[5]{};
        int count=0;
        for(int i=0;i<6;i++){
            r.render(eye,t,false);
            if(!i)continue;
            D3D11_QUERY_DATA_TIMESTAMP_DISJOINT clock{};
            read(w.disjoint.Get(),&clock,sizeof clock);
            UINT64 first,last;
            read(w.volumeEnd.Get(),&first,sizeof first);
            read(w.temporalStart.Get(),&last,sizeof last);
            if(!clock.Disjoint&&clock.Frequency)ms[count++]=1000.*(last-first)/clock.Frequency;
        }
        std::sort(ms,ms+count);
        return count?ms[count/2]:-1.;
    };
    const double oldMs=time(1);
    const auto old=draw(1,"walk-deck-base.bmp");
    check(!w.surfaceTarget&&w.owner.snapshot().live.video+w.contactBytes()==memory,"contact surface release");
    const double newMs=time(0);
    const auto current=draw(0,"walk-deck.bmp");
    check(old!=current&&w.owner.snapshot().live.video==memory,"contact surface restore");
    draw(2,"walk-deck-ao.bmp");
    draw(3,"walk-deck-transfer.bmp");
    FILE* report=nullptr;
    check(!fopen_s(&report,"contact.json","wb"),"contact report");
    fprintf(report,"{\"sky\":%u,\"water\":%u,\"shaded\":%u,\"transfer\":%u,\"previousCompositeMs\":%.4f,\"gtaoCompositeMs\":%.4f,\"contactBytes\":%u}\n",
        sky,water,shade,lit,oldMs,newMs,w.contactBytes());
    check(!fclose(report),"contact report flush");
    contactView=0;r.render(cam,t,false);
}
// Compare both probe paths at a fixed camera, clock and exposure.
static void inspectPartitions(Renderer& r,float time){
    if(!r.probes.file||r.probes.stride!=Probes::brickBytes)return;
    Camera eye=cam;
    eye.yaw=-.43f;eye.pitch=-.24f;
    auto capture=[&](bool enabled,const char* path){
        Probes::visibility=enabled;
        r.render(eye,time,false);
        if(path)r.snapshot(path,false);
        return r.pixels(true);
    };
    const auto before=capture(false,"walk-open-probes.bmp");
    const auto after=capture(true,"walk-guarded-probes.bmp");
    UINT changed=0;
    for(size_t i=0;i<before.size();i++)changed+=before[i]!=after[i];
    check(changed>1000,"no GRI2 light response");
    check(before==capture(false,nullptr),"probe comparison changed the simulation");
    eye.materialMode=Camera::skyAccessMode;
    const auto sky=capture(true,"walk-sky-access.bmp");
    const auto gain=r.weather.values[Weather::Bounce];
    r.weather.values[Weather::Bounce]=0;
    check(sky==capture(true,nullptr),"sky access depends on bounce gain");
    r.weather.values[Weather::Bounce]=gain;
    r.render(cam,time,false);
}

// Readbacks only for --verify. Trace through the sky towards the sun and
// compare that opacity with the projected shadow at the observer's feet.
static void inspectClouds(Renderer& r,float time){
    auto& w=r.weather;
    auto ctx=r.context.Get();
    auto& clouds=w.clouds;
    check(w.data.optics.w==1&&clouds.shadow.read&&clouds.dome.read,"cloud resources");
    auto read=[&](CloudLayer::Field& field,bool dome){
        ComPtr<ID3D11Resource> src;
        field.read->GetResource(&src);
        ComPtr<ID3D11Texture2D> texture,staging;dx(src.As(&texture));
        D3D11_TEXTURE2D_DESC d{};texture->GetDesc(&d);
        d.Usage=D3D11_USAGE_STAGING;d.CPUAccessFlags=D3D11_CPU_ACCESS_READ;d.BindFlags=0;
        dx(r.device->CreateTexture2D(&d,nullptr,&staging));
        ctx->CopyResource(staging.Get(),texture.Get());
        D3D11_MAPPED_SUBRESOURCE m{};
        dx(ctx->Map(staging.Get(),0,D3D11_MAP_READ,0,&m));
        std::vector<float> samples(d.Width*d.Height);
        for(UINT j=0;j<d.Height;j++){
            auto row=static_cast<const BYTE*>(m.pData)+j*m.RowPitch;
            for(UINT i=0;i<d.Width;i++){
                float v;
                if(dome){
                    // B stores opacity as a nonnegative half float.
                    UINT h=reinterpret_cast<const unsigned short*>(row)[4*i+2];
                    v=h<1024?std::ldexp(float(h),-24):std::ldexp(float(1024+(h&1023)),int(h>>10)-25);
                }else v=1-reinterpret_cast<const float*>(row)[i];
                samples[j*d.Width+i]=v;
            }
        }
        ctx->Unmap(staging.Get(),0);
        for(float v:samples)check(v>=0&&v<=1,"invalid cloud opacity");
        return samples;
    };
    auto mean=[](const std::vector<float>& map){
        double sum=0;for(float v:map)sum+=v;return sum/map.size();
    };
    const auto bytes=w.owner.snapshot().live.video;
    const auto original=tour;
    const int cover=w.values[Weather::Cloud];
    Camera eye=cam;
    eye.pitch=.52f;eye.yaw=.36f;
    auto sample=[&](int amount){
        w.values[Weather::Cloud]=amount;
        r.render(eye,time,false);
        return read(clouds.shadow,false);
    };
    check(mean(sample(0))==0,"clouds in clear sky");
    auto mixed=sample(45);
    r.snapshot("walk-cloud-bank.bmp",false);
    auto sky=read(clouds.dome,true);
    const auto sun=w.data.sunDir;
    int x=int(256+256*sun.x/(1+sun.y)),y=int(256+256*sun.z/(1+sun.y));
    // Put the observer under a translucent part of the bank. Comparing
    // two clear texels could pass even with a misregistered projection.
    int pick=-1;
    float best=1;
    for(int i=257;i<256*255-1;i++){
        if((i&255)==0||(i&255)==255)continue;
        float error=std::abs(mixed[i]-.5f);
        for(int offset:{-256,-1,1,256})error+=.25f*std::abs(mixed[i]-mixed[i+offset]);
        if(error<best){best=error;pick=i;}
    }
    check(pick>=0&&mixed[pick]>.3f&&mixed[pick]<.7f,"no translucent cloud edge");
    const float distance=(840-eye.y)/std::max(.06f,sun.y);
    auto view=eye.view(time,1.78f,0,0);
    view.camX=((pick&255)+.5f)*16-sun.x*distance;
    view.camZ=((pick>>8)+.5f)*16-sun.z*distance;
    ctx->UpdateSubresource(r.constants.Get(),0,nullptr,&view,0,0);
    w.bind(ctx);
    check(clouds.prepare(ctx,w.owner,true),"cloud test allocation");
    clouds.update(ctx,r.constants.Get(),true);
    const float skyOpacity=read(clouds.dome,true)[x+y*512];
    const float projected=mixed[pick];
    check(std::abs(skyOpacity-projected)<.08f,"sky disagrees with cloud shadow");
    eye.yaw+=1.4f;
    check(sample(45)==mixed&&read(clouds.dome,true)==sky,"camera rotation moved clouds");
    tour.windDistance+=32;
    auto drift=sample(45);
    double travel=0;
    for(size_t i=0;i<mixed.size();i++)travel+=std::abs(mixed[i]-drift[i]);
    travel/=mixed.size();
    check(travel>.01&&sky!=read(clouds.dome,true),"static cloud layer");
    tour=original;
    const auto rain=sample(97);
    check(mean(mixed)>.05&&mean(rain)>mean(mixed)+.2,"cloud front response");
    CloudLayer::enabled=false;
    r.render(eye,time,false);
    check(!clouds.shadow.read&&!clouds.dome.read&&!clouds.seed.read&&
          w.owner.snapshot().live.video+CloudLayer::bytes==bytes,"cloud budget release");
    CloudLayer::enabled=true;
    check(sample(45)==mixed&&w.owner.snapshot().live.video==bytes,"cloud restore");
    w.values[Weather::Cloud]=cover;
    r.render(cam,time,false);
    // A full preview loop must start with cloud, progress to rain and
    // clear without a lightning event or advancing twice for sub-samples.
    MarshTour preview;
    preview.fastFront=true;preview.tick(0);
    for(int i=1;i<=36*24;i++){
        preview.tick(i/24.f);
        float t=preview.frontAge;preview.tick(i/24.f);
        check(t==preview.frontAge&&preview.flash()==0,"unstable cloud clock");
        if(i==9*24)check(preview.leadingCloud>.4f&&preview.mix[3]==0,"missing cloud lead");
        if(i==18*24)check(preview.mix[3]>.85f,"missing rain peak");
    }
    check(preview.mix[1]>.99f&&preview.leadingCloud<.01f,"weather did not clear");
    FILE* report=nullptr;check(!fopen_s(&report,"clouds.json","wb"),"cloud report");
    fprintf(report,"{\"mixedOpacity\":%.4f,\"rainOpacity\":%.4f,\"windChange\":%.4f,\"skySun\":%.4f,\"shadow\":%.4f,\"videoBytes\":%u}\n",
        mean(mixed),mean(rain),travel,skyOpacity,projected,CloudLayer::bytes);
    check(!fclose(report),"cloud report flush");
}

// Isolate one resident scan above the terrain. At the same focal length,
// both sides of each hysteresis interval are legal choices. Compare actual
// shaded pixels rather than vertex counts or the alpha texture alone.
static void inspectCrowns(Renderer& r){
    auto& scene=r.scene;
    if(!scene.detailMesh[4])return;
    const auto keep=scene.nearby;
    const auto placement=scene.placements[0];
    const auto old=scene.chosenMesh[0];
    // Measure the two pure endpoints, independently of transition coverage.
    const bool priorBlending=scene.blendDetail;
    scene.blendDetail=false;
    StaticScene::Region single{};
    single.current=0;single.index.count[0]=1;
    scene.nearby={&single};
    Camera eye;eye.y=58;eye.yaw=0;
    const bool mist=showMist;showMist=false;
    FILE* f=nullptr;check(!fopen_s(&f,"crowns.json","wb"),"crown report");
    fprintf(f,"[");
    bool stable=true;
    for(UINT base:{4u,8u})for(UINT level:{0u,1u}){
        const float range=level?43.f:20.f;
        eye.pitch=std::atan(5.f/range);
        scene.placements[0]={scene.detailMesh[base]-1,{-74,58,-780+range},1,0};
        struct Measure {unsigned count=0;double sum=0;std::vector<unsigned char> tiles;};
        Measure sample[2];
        const UINT stride=(r.width+7)/8;
        for(UINT j:{0u,1u}){
            const UINT id=scene.detailMesh[base+level+j];
            check(id&&scene.sets[id-1].keep,"non-resident reference tree");
            scene.chosenMesh[0]=static_cast<unsigned short>(id);++scene.sceneVersion;
            r.render(eye,9.f,false);
            check(scene.chosenMesh[0]==id,"reference LOD changed");
            auto depth=r.pixels(),colour=r.pixels(true);
            auto& m=sample[j];m.tiles.resize(stride*((r.height+7)/8));
            for(UINT i=0;i<depth.size();i++){
                float z;memcpy(&z,&depth[i],4);
                if(z<.15f/(range+10)||z>.15f/(range-10))continue;
                UINT c=colour[i];
                m.sum+=.2126*(c&255)+.7152*((c>>8)&255)+.0722*((c>>16)&255);
                ++m.count;m.tiles[(i/r.width/8)*stride+(i%r.width)/8]=1;
            }
            check(m.count>100,"empty crown");
            m.sum/=m.count;
        }
        auto& a=sample[0];auto& b=sample[1];
        UINT both=0,either=0;
        for(size_t k=0;k<a.tiles.size();k++){
            both+=a.tiles[k]&b.tiles[k];either+=a.tiles[k]|b.tiles[k];
        }
        const double overlap=double(both)/either;
        fprintf(f,"%s{\"family\":%u,\"tier\":%u,\"area\":[%u,%u],\"luma\":[%.1f,%.1f],\"overlap\":%.3f}",
            base==4&&!level?"":",",base/4,level,a.count,b.count,a.sum,b.sum,overlap);
        stable&=overlap>.78&&std::abs(a.sum-b.sum)<8&&std::abs(double(b.count)/a.count-1)<.15;
    }
    fprintf(f,"]\n");check(!fclose(f),"crown flush");
    scene.nearby=keep;scene.placements[0]=placement;scene.chosenMesh[0]=old;
    scene.blendDetail=priorBlending;
    ++scene.sceneVersion;showMist=mist;
    check(stable,"crown differs across LOD");
}
static void inspectMarsh(Renderer& r){
    auto& w=r.weather;
    float t=0;
    auto particles=[&](){
        struct Particle {Vec p;float age;Vec velocity;float kind;};
        D3D11_BUFFER_DESC d{};
        d.ByteWidth=Weather::capacity*sizeof(Particle);d.Usage=D3D11_USAGE_STAGING;d.CPUAccessFlags=D3D11_CPU_ACCESS_READ;
        ComPtr<ID3D11Buffer> staging;
        dx(r.device->CreateBuffer(&d,nullptr,&staging));
        r.context->CopyResource(staging.Get(),w.particles.Get());
        D3D11_MAPPED_SUBRESOURCE m{};
        dx(r.context->Map(staging.Get(),0,D3D11_MAP_READ,0,&m));
        auto* data=static_cast<Particle*>(m.pData);
        std::array<UINT,7> counts{};
        for(UINT i=0;i<w.slots;i++)if(data[i].kind>=0&&data[i].kind<=6&&StaticScene::finite(data[i].p))
            ++counts[int(data[i].kind)];
        r.context->Unmap(staging.Get(),0);
        return counts;
    };
    auto frame=[&](int mode,int clock,const char* path){
        tour.choice=mode;tour.clock=clock;
        for(int j=0;j<75;j++){
            t+=.05f;
            if(mode==3&&j>=62&&j<74)r.render(cam,t);
            else tour.tick(t);
        }
        r.render(cam,t);
        r.snapshot(path,false);
        check(w.data.marsh.x==1&&w.data.climate.w==3,"marsh profile");
    };
    check(MarshTour::inside(0,0)&&MarshTour::inside(-1.4,2)&&
        !MarshTour::inside(0,2)&&!MarshTour::inside(-1.4,2.6),"shoreline");
    frame(0,0,"walk-start.bmp");
    inspectClouds(r,t);
    inspectPartitions(r,t);
    inspectMist(r,t);
    inspectMirror(r,t);
    inspectContacts(r,t);
    inspectTemporal(r,t);
    frame(1,2,"walk-day.bmp");
    const auto dry=particles();
    check(dry[6]&&dry[2]&&!dry[0],"marsh swarm and falling leaves");
    check(w.data.marsh.z>.5f&&w.data.rates.x<.01f,"insect activity");
    frame(2,2,"walk-drizzle.bmp");
    check(particles()[1]>500&&w.data.rates.y>.85f,"drizzle");
    frame(3,2,"walk-rain.bmp");
    const auto wet=particles();
    check(wet[6]<dry[6]&&wet[0]>1000,"marsh rain suppresses insects");
    check(w.data.rates.x>.8f&&w.data.marsh.z<.1f,"rain");
    frame(4,2,"walk-fog.bmp");
    check(w.data.fog.x>.004f,"fog");
    frame(5,4,"walk-storm.bmp");
    check(w.data.marsh.y>.5f&&w.data.rates.x>.99f,"storm");
    const float soaked=w.data.climate.y;
    frame(1,4,"walk-night.bmp");
    const float drying=w.data.climate.y;
    check(drying<soaked&&drying>.8f,"wetness must persist after rain");
    r.render(cam,t);
    check(drying==w.data.climate.y,"wetness advanced twice");
    check(w.data.marsh.y==0&&w.data.cycle.z==1&&w.data.skyScale.w>0,"night");
    inspectLampShadows(r,t);
    // Same night, eye and weather. Check both the glass and the far reeds.
    Camera portrait=cam;
    MarshTour director;
    director.direct(portrait,132.f);
    auto lensFrame=[&](bool enabled,const char* file){
        tour.focusMix=enabled?1.f:0.f;tour.lampFocus=enabled;
        r.render(portrait,t,false);
        check(w.focused==enabled,"lens state");
        if(file)r.snapshot(file,false);
        return r.pixels(true);
    };
    auto sharp=lensFrame(false,"walk-lens-off.bmp");
    auto focus=lensFrame(true,"walk-lens-on.bmp");
    auto contrast=[&](const std::vector<UINT>& image,UINT x0,UINT x1){
        double sum=0;
        for(UINT y=130;y<680;y++)for(UINT x=x0;x<x1;x++){
            UINT i=y*r.width+x;
            for(int c=0;c<24;c+=8)
                sum+=std::abs(int((image[i]>>c)&255)-int((image[i+2]>>c)&255));
        }
        return sum;
    };
    const double farRatio=contrast(focus,960,1400)/std::max(1.,contrast(sharp,960,1400));
    const double nearRatio=contrast(focus,570,850)/std::max(1.,contrast(sharp,570,850));
    char lensInfo[144];
    sprintf_s(lensInfo,"focus contrast: background %.3f, lantern %.3f",farRatio,nearRatio);
    check(farRatio<.76&&nearRatio>farRatio+.12,lensInfo);
    check(lensFrame(false,nullptr)==sharp,"focus history leak");
    r.render(cam,t,false);
    auto step=[&](double u,double v){
        const double x=cam.x,z=cam.z;
        cam.x=-74+u*std::cos(.14)+v*std::sin(.14);
        cam.z=-780+v*std::cos(.14)-u*std::sin(.14);
        tour.walk(cam,x,z);
    };
    step(-1.4,0);step(-1.4,2);
    check(cam.y>1.82f,"jetty height");
    cam.pitch=-.29f;
    frame(0,1,"walk-jetty.bmp");
    step(-1.4,0);step(0,-1);
    cam.yaw+=3.14159265f;cam.pitch=-.12f;
    frame(0,2,"walk-back.bmp");
    step(0,-5.4);
    cam.yaw-=3.14159265f;
    frame(0,3,"walk-return.bmp");
    cam=Camera{};cam.y=1.78f;
    r.render(cam,t+.025f);
    inspectPlantMotion(r);
    inspectProbes(r);
    inspectRipples(r);
    inspectCrowns(r);
}
#ifdef GAMMA_MARSH_DEMO
static bool lightLab=false;
#include "GammaLightLab.inl"
#include "GammaMarshBench.inl"
#include "GammaDescent.inl"
#include "GammaDescentTiming.inl"
#include "GammaStudioView.inl"
#endif
static int run(bool probe,bool airTest,bool film){
    HWND wnd=nullptr;
    if(!probe)SetProcessDPIAware();
    int argc=0;
    auto args=CommandLineToArgvW(GetCommandLineW(),&argc);
    if(!args)throw std::runtime_error("arguments");
    std::unique_ptr<void,decltype(&LocalFree)> argvOwner(args,LocalFree);
    bool benchmark=false;
#ifdef GAMMA_MARSH_DEMO
    const bool viewport=(argc==5||argc==7)&&!wcscmp(args[1],L"--studio-view");
    const bool package=viewport&&argc==7;
    GammaView::Channel channel;
    if(viewport&&!channel.open(wcstoul(args[3],nullptr,10),wcstoul(args[4],nullptr,10),false))return 1;
    const bool shot=viewport||(argc==3&&!wcscmp(args[1],L"--studio-shot"));
    const bool studio=shot||(argc==3&&!wcscmp(args[1],L"--studio-play"));
    std::wstring studioDir;
    if(studio){
        studioDir=std::wstring(args[2])+L"/";
        argc=1;
    }
    if(argc==2&&!wcscmp(args[1],L"--sound-check")){verifyMarshSound();return 0;}
    benchmark=argc>=2&&!wcscmp(args[1],L"--benchmark");
#endif
    // Keep captures and the fixed-coordinate regression gallery at 810p.
    bool forcedResolution=false;
    UINT rows=!probe&&GetSystemMetrics(SM_CXSCREEN)>=1920&&GetSystemMetrics(SM_CYSCREEN)>=1080?1080:810;
    if((!probe||benchmark||film)&&argc>1){
        for(UINT height:GammaVideo::heights){
            auto option=L"--"+std::to_wstring(height)+L"p";
            if(option==args[argc-1]){rows=height;forcedResolution=true;--argc;break;}
        }
    }
    UINT reserve=rows;
    if(GetEnvironmentVariableW(L"GAMMA_VIDEO_MATRIX",nullptr,0))reserve=std::max(reserve,810u);
#ifdef GAMMA_MARSH_DEMO
    const bool interactive=!probe&&!film&&!GetEnvironmentVariableW(L"GAMMA_MARSH_SMOKE",nullptr,0);
    if(studio){
        using namespace GammaVideo;
        FILE* file=nullptr;
        _wfopen_s(&file,(studioDir+L"video.grv").c_str(),L"rb");
        check(file!=nullptr,"Missing studio video profile");
        unsigned magic=0;
        Settings s;
        bool valid=fread(&magic,4,1,file)==1&&magic==0x31565247&&
            fread(s.v,4,Count,file)==Count&&fgetc(file)==EOF&&!ferror(file);
        fclose(file);
        for(int i=0;i<Count;++i)valid=valid&&s.v[i]>=0&&s.v[i]<=maxima[i];
        check(valid,"Invalid GRV1 profile");
        s.normalizeScale();
        if(shot)s.v[Fullscreen]=0;
        if(viewport)s.rows(GammaView::height);
        menu.current=s;menu.path=studioDir+L"preview.ini";
        rows=reserve=s.height();
        if(!shot)reserve=1440;
    }else if(interactive){
        menu.current.rows(rows);
        menu.current.v[GammaVideo::Fullscreen]=int(rows)==GetSystemMetrics(SM_CYSCREEN)&&int(rows*16/9)==GetSystemMetrics(SM_CXSCREEN);
        menu.vault=underground;menu.connected=Passage::enabled;
        if(GetEnvironmentVariableW(L"GAMMA_DESCENT_TIMING",nullptr,0)){
            menu.current.maximum();
            menu.current.v[GammaVideo::Vsync]=0;
        }else menu.load();
        if(RayShadows::requested())menu.current.v[GammaVideo::Shadows]=2;
        if(Gamma12::Upscale::requested()){
            menu.current.v[GammaVideo::Dynamic]=Gamma12::Upscale::requested();
            menu.current.v[GammaVideo::Taa]=1;
        }
        if(forcedResolution)menu.current.rows(rows);
        rows=menu.current.height();
        reserve=1440;
    }
#endif
    Renderer r(rows,reserve);
#ifdef GAMMA_MARSH_DEMO
    if(studio){
        r.weather.editorProfile=true;
        r.rayRequested=menu.current.v[GammaVideo::Shadows]==2;
        r.prefer12=r.rayRequested||menu.current.provider()!=0;
    }
    if(interactive&&menu.current.v[GammaVideo::Shadows]==2)r.rayRequested=true;
    if(interactive&&(r.rayRequested||(menu.current.provider()&&Gamma12::Upscale::installed(menu.current.provider())))&&
        !GetEnvironmentVariableW(L"GAMMA_BACKEND",nullptr,0))r.prefer12=true;
#endif
    if(!probe){
        WNDCLASSW c{};
        c.lpfnWndProc=proc;c.hInstance=GetModuleHandleW(nullptr);
        c.hCursor=LoadCursor(nullptr,IDC_ARROW);c.lpszClassName=L"GammaRayHorizon";
        check(RegisterClassW(&c)!=0,"window class");
        int w=GetSystemMetrics(SM_CXSCREEN),h=GetSystemMetrics(SM_CYSCREEN);
        RECT rect{0,0,LONG(r.outputWidth),LONG(rows)};AdjustWindowRect(&rect,windowStyle,FALSE);
        borderless=w==int(r.outputWidth)&&h==int(rows);
        if(borderless)rect={0,0,w,h};
        else if(rect.right-rect.left>w||rect.bottom-rect.top>h){
            int scale=std::min(w*9/160,h*9/90);
            rect={0,0,16*scale,9*scale};AdjustWindowRect(&rect,windowStyle,FALSE);
        }
        int ww=rect.right-rect.left,hh=rect.bottom-rect.top;
        // When starting borderless, the first F11 also needs a 16:9
        // client rectangle, excluding the caption and borders.
        int units=std::min(w/20,h*4/45);
        windowBounds={0,0,16*units,9*units};
        AdjustWindowRect(&windowBounds,windowStyle,FALSE);
        OffsetRect(&windowBounds,(w-16*units)/2,(h-9*units)/2);
        wnd=CreateWindowW(c.lpszClassName,L"Gamma-Ray | Horizon",borderless?WS_POPUP:windowStyle,
            (w-ww)/2,(h-hh)/2,ww,hh,nullptr,nullptr,c.hInstance,nullptr);
        check(wnd!=nullptr,"window");
    }
    bool stationary=false,orbit=false;
    {
        check(args&&(argc>=2||(tour.enabled&&argc==1)),"expected Horizon arguments");
        if(film&&argc>2&&!wcscmp(args[argc-1],L"--front")){
            tour.enabled=tour.fastFront=true;
            tour.mix[0]=0;tour.mix[1]=1;tour.hour=10;
            cam.x=-74.97;cam.z=-778.26;cam.y=1.82f;cam.lens=.67f;
            --argc;
        }
        if(film&&argc>2&&(!wcscmp(args[argc-1],L"--showcase")||!wcscmp(args[argc-1],L"--scout"))){
            tour.enabled=tour.showcase=true;
            tour.scout=!wcscmp(args[argc-1],L"--scout");
            tour.direct(cam,0);--argc;
        }
        if(film&&argc>2){
            constexpr const wchar_t* deck[]={L"--deck",L"--deck-base",L"--deck-ao",L"--deck-transfer"};
            for(int mode=0;mode<4;mode++)if(!wcscmp(args[argc-1],deck[mode])){
                r.weather.deckDemo=tour.enabled=true;contactView=mode;
                --argc;break;
            }
        }
        if(film&&argc>2&&(!wcscmp(args[argc-1],L"--wind")||!wcscmp(args[argc-1],L"--wind-camera")||
                !wcscmp(args[argc-1],L"--wind-motion"))){
            showPlantMotion=!wcscmp(args[argc-1],L"--wind-motion");
            r.weather.trackPlants=showPlantMotion||!wcscmp(args[argc-1],L"--wind");
            r.weather.contactDemo=r.weather.reedsDemo=tour.enabled=stationary=true;--argc;
        }
        if(film&&argc>2&&(!wcscmp(args[argc-1],L"--reeds")||!wcscmp(args[argc-1],L"--reeds-raw"))){
            useTAA=!wcscmp(args[argc-1],L"--reeds");
            r.weather.reedsDemo=tour.enabled=true;--argc;
        }
        if(film&&argc>2&&wcscmp(args[argc-1],L"--air")==0){
            r.weather.airDemo=tour.enabled=tour.lampFocus=true;
            tour.choice=1;tour.hour=18.65f;--argc;
        }
        if(film&&argc>2&&(!wcscmp(args[argc-1],L"--water")||!wcscmp(args[argc-1],L"--neon"))){
            r.weather.neonTake=underground&&!wcscmp(args[argc-1],L"--neon");
            r.weather.waterDemo=tour.enabled=true;tour.choice=2;--argc;
        }
        if(film&&argc>2&&wcscmp(args[argc-1],L"--mist")==0){
            r.weather.mistDemo=tour.enabled=true;--argc;
        }
        if(film&&argc>2&&wcscmp(args[argc-1],L"--rain")==0){
            tour.enabled=true;tour.choice=2;tour.hour=17.5f;
            --argc;
        }
        if(film&&argc>2&&wcscmp(args[argc-1],L"--contact")==0){
            r.weather.contactDemo=stationary=true;--argc;
        }
        if(film&&argc>2&&wcscmp(args[argc-1],L"--lantern")==0){
            r.weather.lanternDemo=true;--argc;
        }
        r.weather.dayDemo=film&&argc>2&&wcscmp(args[argc-1],L"--cycle")==0;
        if(film&&argc>2&&wcscmp(args[argc-1],L"--orbit")==0){
            orbit=true;--argc;
        }
        if(r.weather.dayDemo||(film&&argc>2&&wcscmp(args[argc-1],L"--still")==0)){
            stationary=true;--argc;
        }
        // Optional capture pose, in metres and degrees. Validate before streaming.
        if(film&&argc>=9&&wcscmp(args[argc-7],L"--view")==0){
            auto value=[&](int index,double lo,double hi){
                wchar_t* end=nullptr;
                double n=wcstod(args[index],&end);
                check(end!=args[index]&&!*end&&n>=lo&&n<=hi,"invalid film pose");
                return float(n);
            };
            cam.x=value(argc-6,-8189,8189);cam.y=value(argc-5,0,12000);cam.z=value(argc-4,-8189,8189);
            cam.yaw=value(argc-3,-360,360)*.01745329252f;
            cam.pitch=value(argc-2,-84,84)*.01745329252f;
            cam.lens=std::tan(value(argc-1,15,105)*.00872664626f);
            cam.fly=true;argc-=7;
        }
        check(argc<=5,"expected optional GRH, GRM and GRW files");
        const wchar_t* terrain=nullptr;
        const wchar_t* objects=nullptr;
        if(tour.enabled&&(!film||argc==2)){
            terrain=L"terrain/basin.grh";objects=L"scenes/marsh.grm";r.weather.path=L"environment.grw";
        }
#ifdef GAMMA_MARSH_DEMO
        if(studio){
            r.weather.path=studioDir+L"environment.grw";
            const auto transforms=studioDir+L"placements.grx";
            if(package){
                objects=wcscmp(args[5],L"-")?args[5]:nullptr;
                if(!objects)cam.forest=false;
                terrain=args[6];
            }else if(GetFileAttributesW(transforms.c_str())!=INVALID_FILE_ATTRIBUTES)r.scene.studioOverlay=transforms;
        }
#endif
        for(int i=2;i<argc;++i){
            const wchar_t* ext=wcsrchr(args[i],L'.');
            if(ext&&!_wcsicmp(ext,L".grh")&&!terrain)terrain=args[i];
            else if(ext&&!_wcsicmp(ext,L".grm")&&!objects)objects=args[i];
            else if(ext&&!_wcsicmp(ext,L".grw")&&r.weather.path.empty())r.weather.path=args[i];
            else check(false,"expected optional GRH, GRM and GRW files");
        }
        r.weather.temporalRequested=(underground&&r.weather.waterDemo)||benchmark||(!probe&&!film)||tour.showcase||tour.fastFront||r.weather.airDemo||r.weather.reedsDemo||r.weather.deckDemo;
        r.weather.measure=airTest||(tour.enabled&&probe&&!film);
#ifdef GAMMA_MARSH_DEMO
        if(studio){r.weather.measure=false;r.weather.temporalRequested=true;}
#endif
        if(objects){
            r.probes.open(objects);
            r.weather.readLights(objects);
            r.weather.readAir(objects);
        }
        r.init(wnd,objects!=nullptr);
        if(terrain){r.stream.source.open(terrain,r.owner);r.openPaint();}
        if(objects)r.scene.open(objects,r.device.Get(),r.depth.Get());
        if(objects&&r.probes.file)r.weather.readCubes(r.device.Get(),r.context.Get(),objects,r.probes.h.hash);
    }
    argvOwner.reset();
    // Complete the first view before opening the small walkable exhibit.
    r.update(cam,true,!probe&&!tour.enabled);
    r.stream.support(cam);
#ifdef GAMMA_MARSH_DEMO
    if(underground&&!film)cam.y=1.88f;
    if(shot){
        applyVideo(r,nullptr,menu.current);
        if(viewport){
            if(studioViewLoop(r,*channel.data))return 1;
        }else{
            // Fixed pose, clock and history length for comparable captures. No HUD or audio.
            for(int i=0;i<28;++i)r.render(cam,6.f+i/60.f);
            r.snapshot(nullptr,false,(studioDir+L"frame.bmp").c_str());
        }
        FILE* report=nullptr;
        _wfopen_s(&report,(studioDir+L"render.json").c_str(),L"wb");
        check(report!=nullptr,"Cannot write studio results");
        auto* ray=r.rays.get();
        fprintf(report,R"({"backend":%u,"width":%u,"height":%u,"traced":%u,"reflections":%u,"gi":%u,"fog":%u,"weather":[)",
            r.native?12u:11u,r.outputWidth,r.outputHeight,ray?ray->traced:0u,ray?ray->reflections:0u,
            ray?ray->bounces:0u,ray?ray->fogBuilds:0u);
        for(int k=0;k<WeatherProfile::Count;++k)fprintf(report,"%s%d",k?",":"",r.weather.values[k]);
        fprintf(report,"],\"video\":[");
        for(int k=0;k<GammaVideo::Count;++k)fprintf(report,"%s%d",k?",":"",menu.current.v[k]);
        fprintf(report,"],\"paintUploads\":%u,\"layers\":%u,\"placements\":%u",r.paintUploads,r.stream.source.layers(),UINT(r.scene.placements.size()));
        const auto io=r.stream.source.ioCounts();
        fprintf(report,",\"transforms\":%u,\"terrainReads\":%u,\"terrainRequests\":%u}",r.scene.studioChanges,io[0],io[1]);
        check(fclose(report)==0,"Cannot close studio results");
        return 0;
    }
    if(benchmark){inspectMarshPerformance(r);return 0;}
    if(probe&&!film&&underground){
        check(!r.scene.regions.empty()&&r.weather.localAir.count==4&&r.weather.localAir.doorCount==2,"vault profile");
        r.render(cam,.95f);
        check(r.weather.lights.count>=20,"vault light grid");
        check(r.probes.ready,"vault probes");
        if(GetEnvironmentVariableW(L"GAMMA_AUTOFOCUS",nullptr,0)){inspectAutofocus(r);return 0;}
        if(GetEnvironmentVariableW(L"GAMMA_VAULT_WATER",nullptr,0)){
            inspectVaultWater(r);return 0;
        }
        // Same geometry, same clock, same direct lighting. Only the air
        // changes. Do not count particles, temporal history or lens blur.
        {
            Camera arch=cam;
            arch.x=-74.49;arch.z=-774.2;arch.y=1.55f;
            arch.yaw=.129f;arch.pitch=.044f;arch.lens=.51f;
            bool oldTaa=useTAA;
            useTAA=false;r.weather.isolateAir=true;
            r.update(arch,true);
            auto capture=[&](bool enabled){
                showMist=enabled;
                r.weather.historyValid=r.weather.mirrorValid=false;
                r.render(arch,.97f);
                r.snapshot(enabled?"vault-air.bmp":"vault-clear.bmp");
                return r.pixels(true);
            };
            const auto clear=capture(false),mist=capture(true);
            size_t warm=0,cool=0;
            for(size_t i=0;i<clear.size();i++){
                int red=int(mist[i]&255)-int(clear[i]&255);
                int blue=int((mist[i]>>16)&255)-int((clear[i]>>16)&255);
                warm+=red>blue+9&&red>12;
                cool+=blue>red+7&&blue>10;
            }
            check(warm>clear.size()/100&&cool>clear.size()/200,"vault warm/cool volumetric separation");
            useTAA=oldTaa;r.weather.isolateAir=false;
            r.weather.historyValid=r.weather.mirrorValid=false;
            r.update(cam,true);
        }
        for(double z:{9.93,28.98}){
            Camera edge=cam;edge.x=-75.81;edge.z=-780+z+.08;
            tour.walk(edge,-75.81,-780+z);
            check(edge.x==-75.81&&edge.z==-780+z,"vault collision slide");
        }
        Camera eye=cam;
        WalkController test;
        auto& air=r.weather.localAir;
        auto airMass=[](const LocalAir& field,LocalAir::Kind k){float n=0;for(auto& puff:field.clouds)if(puff.kind==k)n+=puff.mass;return n;};
        for(int i=0;i<260;i++){
            if(i==15)test.jump=true;
            WalkController::Input keys;keys.forward=1;
            eye=test.step(cam,tour,keys,1.f/30);
            if(i<74){
                vault.firing=i>=40&&i<61;
                r.update(eye,false);r.render(eye,1+i/30.f);
                if(i==33)check(airMass(air,LocalAir::Dust)>0,"vault landing");
                if(i==56)check(airMass(air,LocalAir::Smoke)>.5f,"smoke burst");
            }
        }
        check(eye.z> -767&&eye.y<1.81f,"vault passage");
        for(int i=0;i<6;i++){r.update(eye,true);r.render(eye,10+i/30.f);}
        check(r.weather.trail.wet,"vault water");
        r.snapshot("vault-water.bmp");
        return 0;
    }
    if(lightLab){inspectGallery(r);return 0;}
#endif
    if(tour.enabled&&probe&&!film){inspectMarsh(r);return 0;}
    if(film){filmTake(r,stationary,orbit);return 0;}
    if(airTest){inspectAir(r);return 0;}
    if(probe){inspect(r);return 0;}
    Renderer* current=&r;
#ifdef GAMMA_MARSH_DEMO
    std::unique_ptr<Renderer> lower;
    if(Passage::enabled){
        lower=loadVaultCell(r,wnd);
        if(GetEnvironmentVariableW(L"GAMMA_DESCENT_TIMING",nullptr,0)){
            timeDescent(r,wnd);DestroyWindow(wnd);return 0;
        }
        if(GetEnvironmentVariableW(L"GAMMA_DESCENT_TEST",nullptr,0)){
            applyVideo(r,wnd,menu.current);checkDescent(r,wnd);
            DestroyWindow(wnd);return 0;
        }
    }
#endif
    if(tour.enabled){
        if(Passage::enabled)cam=walker.step(cam,tour,{},0);
        walkAutoFocus=true;
#ifdef GAMMA_MARSH_DEMO
        if(interactive){applyVideo(r,wnd,menu.current);fitVideoWindow(wnd,r.outputHeight);}
#endif
        r.render(cam,0);
#ifdef GAMMA_MARSH_DEMO
        if(GetEnvironmentVariableW(L"GAMMA_VIDEO_MATRIX",nullptr,0)&&GetEnvironmentVariableW(L"GAMMA_MARSH_SMOKE",nullptr,0)){
            using namespace GammaVideo;
            const bool raster=GetEnvironmentVariableW(L"GAMMA_MATRIX_DX11",nullptr,0)!=0;
            check(raster?!r.native:r.native&&r.weather.output12,"requested matrix backend unavailable");
            auto drain=[&](){
                if(r.native){r.native->drain();return;}
                D3D11_QUERY_DESC desc{D3D11_QUERY_EVENT,0};
                ComPtr<ID3D11Query> done;
                dx(r.device->CreateQuery(&desc,&done));
                r.context->End(done.Get());
                HRESULT hr;
                while((hr=r.context->GetData(done.Get(),nullptr,0,0))==S_FALSE)Sleep(1);
                dx(hr);
            };
            FILE* raw=nullptr;
            check(!fopen_s(&raw,"video-matrix.txt","w"),"video matrix log");
            std::unique_ptr<FILE,decltype(&fclose)> log(raw,fclose);
            const bool timed=GetEnvironmentVariableW(L"GAMMA_MATRIX_TIMING",nullptr,0)!=0;
            const int samples=timed?120:16;
            Settings test;
            if(timed)test.v[Effects]=3;
            test.v[Fullscreen]=borderless;test.v[Vsync]=0;
            test.rows(rows);
            float seconds=.1f;
            for(int mode:{NativeSize,IntelXeSS,NvidiaDLSS,AmdFSR,AdaptiveSize,NativeSize}){
                if(mode>=IntelXeSS&&(raster||!Gamma12::Upscale::installed(mode)))continue;
                test.v[Dynamic]=mode;test.v[Shadows]=r.rays?2:1;
                applyVideo(r,wnd,test);
                if(mode==AdaptiveSize&&!timed)r.scale.percent=80;
                const auto before=r.native?r.native->submissions:0;
                int active=0;
                using Clock=std::chrono::steady_clock;
                Clock::time_point start;
                const int warmup=!timed?0:mode==AdaptiveSize?480:60;
                for(int i=-warmup;i<samples;i++){
                    if(!i){drain();start=Clock::now();}
                    Camera view=cam;
                    view.yaw+=timed?.21f*std::sin(i*.027f):i*.009f;
                    r.update(view,true);r.render(view,seconds+=1.f/60);
                    if(i>=0&&r.weather.upscaleFrame)++active;
                }
                drain();
                if(timed)fprintf(raw,"elapsed %d frames %.2f fps, effects %u\n",samples,
                    samples/std::chrono::duration<double>(Clock::now()-start).count(),r.weather.effectLevel);
                fprintf(raw,"mode %d input %u x %u, output %u x %u, SDK frames %d, submissions %u\n",
                    mode,r.weather.drawW,r.weather.drawH,r.outputWidth,r.outputHeight,active,r.native?r.native->submissions-before:0);
                fflush(raw);
                check(mode<2?active==0:active==samples,"failed to sustain temporal mode");
                check(mode==NativeSize?r.weather.drawH==rows:mode==AdaptiveSize&&timed?r.weather.drawH<=rows:r.weather.drawH<rows,"input resolution mismatch");
                const auto path="accept-"+std::to_string(mode)+".bmp";
                r.snapshot(path.c_str());
            }
            check(!r.weather.upscale&&r.weather.upscaleBudget.snapshot().total.empty(),"SDK remained after native restore");
            check(changeDisplay(r,rows==720?810:720)&&changeDisplay(r,rows),"resolution restore");
            if(raster){DestroyWindow(wnd);return 0;}
            check(r.weather.output12->draws>0,"no native DX12 passes");
            fprintf(raw,"DX12 output passes %u, VRS tile %u\n",r.weather.output12->draws,r.weather.output12->tile);
#ifdef GAMMA_INLINE_DXR
            if(RayShadows::requested()){
                check(r.rays&&r.rays->topBuilds&&r.rays->bottomBuilds,"DXR has no live instance data");
                fprintf(raw,"DXR BLAS %u, TLAS %u, peak %llu\n",r.rays->bottomBuilds,r.rays->topBuilds,r.rays->peak);
                test.v[Shadows]=1;applyVideo(r,wnd,test);
                check(!r.rays&&!r.scene.trackRays,"DXR still active");
            }
#endif
            DestroyWindow(wnd);return 0;
        }
        if(GetEnvironmentVariableW(L"GAMMA_MARSH_SMOKE",nullptr,0)){
            if(underground){
                verifyPolicy();
                SendMessageW(wnd,WM_KEYDOWN,VK_ESCAPE,0);
                check(menu.page==GammaVideo::Menu::Pause,"vault pause");
                menu.page=GammaVideo::Menu::Closed;
                SendMessageW(wnd,WM_KEYDOWN,'R',0);
                check(!cam.forest&&cam.z==-779&&cam.y>1.8f,"vault reset");
                check(walkAutoFocus&&r.weather.tracking,"vault autofocus startup");
                SendMessageW(wnd,WM_KEYDOWN,VK_F2,0);
                check(!walkAutoFocus,"vault autofocus toggle");
                SendMessageW(wnd,WM_KEYDOWN,VK_F2,0);
                check(walkAutoFocus,"vault autofocus restore");
                SendMessageW(wnd,WM_KEYDOWN,'U',0);
                r.render(walker.step(cam,tour,{},.02f),.02f);
                check(r.weather.data.airMin.w>=1,"vault smoke");
                DestroyWindow(wnd);return 0;
            }
            verifyWalk();verifyPolicy();
            check(walkAutoFocus&&r.weather.tracking,"autofocus startup");
            SendMessageW(wnd,WM_KEYDOWN,VK_F2,0);
            check(!walkAutoFocus&&!tour.lampFocus,"focus off");
            SendMessageW(wnd,WM_KEYDOWN,'F',0);
            check(tour.lampFocus,"lamp focus override");
            SendMessageW(wnd,WM_KEYDOWN,VK_F2,0);
            check(walkAutoFocus&&!tour.lampFocus,"autofocus restore");
            for(int index=1;index<=3;++index){
                SendMessageW(wnd,WM_KEYDOWN,VK_F5,0);
                auto pose=walker.step(cam,tour,{},.01f);
                check(tour.holdSun&&tour.sunset==index&&tour.hour>17&&tour.hour<18&&
                    pose.y>1.8f&&pose.z> -778,"sunset bookmark");
            }
            SendMessageW(wnd,WM_KEYDOWN,VK_F4,0);
            check(tour.rainView&&tour.hour==0&&tour.choice==3&&tour.mix[3]==1,"night rain bookmark");
            SendMessageW(wnd,WM_KEYDOWN,VK_F8,0);
            check(tour.holdSun&&tour.hour==11.5f&&cam.pitch==.83f,"backlight bookmark");
            SendMessageW(wnd,WM_KEYDOWN,VK_F9,0);
            check(cam.materialMode==9,"scattering channel");
            SendMessageW(wnd,WM_KEYDOWN,VK_F9,0);
            SendMessageW(wnd,WM_KEYDOWN,'T',0);
            check(!tour.holdSun&&!cam.materialMode&&!tour.clock,"return from backlight");
            SendMessageW(wnd,WM_KEYDOWN,'R',0);
            cam=walker.step(cam,tour,{},0);
            check(cam.y>=1.78f,"reset camera below eye level");
            cam.materialMode=Camera::wetMode;contactView=3;tour.fastFront=true;
            updateCaption(wnd,r,144.);
            check(GetWindowTextLengthW(wnd)>0&&GetWindowTextLengthW(wnd)<48,"unexpected demo title");
            cam.materialMode=0;contactView=0;tour.fastFront=false;
            for(int j=1;j<=24;j++)r.render(cam,j/60.f);
            check(r.effects.samples>0,"no asynchronous GPU samples");
            check(r.hud.shader&&r.hud.status.used>0&&r.hud.keys.used>0,"missing HUD");
            SendMessageW(wnd,WM_KEYDOWN,'2',0);
            SendMessageW(wnd,WM_KEYDOWN,'T',0);
            for(int k=25;k<=100&&!r.hud.fps;k++)r.render(cam,k/60.f);
            r.render(cam,1.7f);
            check(r.hud.lastChoice==2&&r.hud.lastClock==1,"HUD weather and clock");
            check(r.hud.cpu>=0&&r.hud.cpu<=100&&r.hud.fps>0,"HUD counters");
            SendMessageW(wnd,WM_KEYDOWN,VK_F8,0);
            r.update(cam,true);
            for(int j=0;j<12;++j)r.render(walker.step(cam,tour,{},.01f),1.8f+.01f*j);
            r.captureHud=GetEnvironmentVariableW(L"GAMMA_HUD_CAPTURE",nullptr,0)!=0;
            r.render(walker.step(cam,tour,{},.01f),1.92f);
            check(r.hud.lastSun&&r.weather.hour==11.5f,"sun preset not applied");
            SendMessageW(wnd,WM_KEYDOWN,VK_F9,0);
            r.render(cam,1.93f);
            check(r.hud.lastShafts&&!r.weather.temporalActive,"direct-only preview");
            for(unsigned i=1;i<=3;++i){
                SendMessageW(wnd,WM_KEYDOWN,VK_F1,0);
                check(MarshHud::mode==i%3,"HUD toggle");
            }
            D3D11_TEXTURE2D_DESC surface{};
            r.color->GetDesc(&surface);
            check(surface.Width==r.width&&surface.Height==r.height,"swap size");
            const bool full=borderless;
            toggleDisplay(wnd);
            RECT client{};GetClientRect(wnd,&client);
            check(!IsWindowVisible(wnd)&&borderless!=full&&client.right>0&&client.bottom>0,"window toggle");
            toggleDisplay(wnd);
            check(borderless==full&&!IsWindowVisible(wnd),"window restore");
            DestroyWindow(wnd);
            return 0;
        }
#endif
    }
#ifdef GAMMA_MARSH_DEMO
    MarshSound sound;
    soundReady=sound.start();
#endif
    ShowWindow(wnd,SW_SHOWNORMAL);
    mouseLook.capture(wnd);
    using Clock=std::chrono::steady_clock;
    GammaFramePacer limiter;
    unsigned frames=0;
    auto last=Clock::now(),title=last;
    double elapsed=0;
    for(;;){
        MSG msg;
        while(PeekMessageW(&msg,nullptr,0,0,PM_REMOVE)){
            if(msg.message==WM_QUIT)return 0;
            TranslateMessage(&msg);DispatchMessageW(&msg);
        }
#ifdef GAMMA_MARSH_DEMO
        if(menu.page!=GammaVideo::Menu::Closed){
            sound.pause(true);
            pauseFrame(*current,wnd);
            last=title=Clock::now();frames=0;current->hud.reset();
            continue;
        }
#endif
        if(IsIconic(wnd)||GetForegroundWindow()!=wnd){
#ifdef GAMMA_MARSH_DEMO
            sound.pause(true);
#endif
            Sleep(50);last=title=Clock::now();frames=0;current->hud.reset();continue;}
        limiter.wait(current->frameCap);
        const auto now=Clock::now();
        float dt=std::min(.05f,std::chrono::duration<float>(now-last).count());
        if(!tour.enabled)cam.move(dt);
        Camera eye=tour.enabled?walkFrame(wnd,dt):cam;
#ifdef GAMMA_MARSH_DEMO
        if(Passage::enabled)followPassage(current,eye,dt);
#endif
        auto& active=*current;
        last=now;
        active.motion.step(cam.x,cam.z,dt);
        active.scene.predict(active.motion);
        active.update(eye,false);
        // Stay inside the near grid even if a slow disk falls behind.
        cam.x=std::clamp(cam.x,active.stream.centerX-120.,active.stream.centerX+120.);
        cam.z=std::clamp(cam.z,active.stream.centerZ-120.,active.stream.centerZ+120.);
        if(!tour.enabled)active.stream.support(cam);
        elapsed+=dt;
        if(underground)vault.firing=mouseLook.active&&(GetAsyncKeyState(VK_LBUTTON)&0x8000);
        active.render(tour.enabled?eye:cam,float(elapsed));
#ifdef GAMMA_MARSH_DEMO
        sound.update(eye,walker,active.weather.data,dt);
#endif
        const auto presented=Clock::now();
        if(!frames)title=presented;
        ++frames;
        if(presented-title>std::chrono::milliseconds(500)){
            updateCaption(wnd,active,(frames-1)/std::chrono::duration<double>(presented-title).count());
            title=presented;frames=1;
        }
    }
}
}
int GammaHorizonRun(bool probe,bool forest,bool airTest,bool film){
    GammaHorizon::cam.forest=forest;
    try{return GammaHorizon::run(probe,airTest,film);}
    catch(const std::exception& e){
            FILE* f=nullptr;
        if(!fopen_s(&f,"horizon-error.log","w")){fprintf(f,"%s\n",e.what());fclose(f);}
        return 31;
    }
}
#ifdef GAMMA_MARSH_DEMO
int WINAPI wWinMain(HINSTANCE instance,HINSTANCE,LPWSTR args,int){
    wchar_t path[32768];
    DWORD n=GetModuleFileNameW(instance,path,32768);
    if(!n||n>=32768||!wcsrchr(path,L'\\'))return 1;
    *wcsrchr(path,L'\\')=0;
    if(!SetCurrentDirectoryW(path))return 2;
    GammaHorizon::lightLab=wcscmp(args,L"--verify-light")==0;
    const bool verify=!wcsncmp(args,L"--studio-view ",14)||!wcsncmp(args,L"--studio-shot ",14)||GammaHorizon::lightLab||wcscmp(args,L"--sound-check")==0||wcscmp(args,L"--verify")==0||
        wcscmp(args,L"--benchmark")==0||wcsncmp(args,L"--benchmark ",12)==0;
    GammaHorizon::tour.enabled=true;
    GammaHorizon::Passage::enabled=!verify&&wcsncmp(args,L"--record ",9)&&GetFileAttributesW(L"descent.flag")!=INVALID_FILE_ATTRIBUTES;
    GammaHorizon::underground=GetFileAttributesW(L"underground.flag")!=INVALID_FILE_ATTRIBUTES;
    const bool recording=!wcsncmp(args,L"--record ",9);
    if(GammaHorizon::underground){
        GammaHorizon::cam.z=-779;GammaHorizon::cam.y=1.88f;GammaHorizon::cam.yaw=0;
        GammaHorizon::cam.forest=false;
        GammaHorizon::CloudLayer::enabled=false;
    }
    int result=GammaHorizonRun(verify||recording,!GammaHorizon::underground,false,recording);
    if(recording)return result;
    if(result&&!verify&&!GetEnvironmentVariableW(L"GAMMA_DESCENT_TIMING",nullptr,0)&&!GetEnvironmentVariableW(L"GAMMA_DESCENT_TEST",nullptr,0)&&!GetEnvironmentVariableW(L"GAMMA_MARSH_SMOKE",nullptr,0))MessageBoxW(nullptr,L"Проверьте файлы сцены и поддержку DirectX 11. Подробности в horizon-error.log.",GammaHorizon::underground?L"Gamma-Ray / Подземелья":L"Gamma-Ray / Топь",MB_ICONERROR);
    return result;
}
#endif
