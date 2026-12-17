#pragma once
#include "GammaBackend12.h"
#include "GammaVideo.h"
#include <chrono>
#include <memory>
#ifdef GAMMA_DLSS_SDK
#include <nvsdk_ngx_helpers.h>
#include <nvsdk_ngx_helpers_d3d.h>
#endif
#ifdef GAMMA_FSR_SDK
#include <api/include/ffx_api_loader.h>
#include <api/include/dx12/ffx_api_dx12.h>
#include <upscalers/include/ffx_upscale.h>
#endif
#include <string>
#include <cmath>
#include <algorithm>
#if defined(GAMMA_NO_XESS)
// Explicit baseline build for systems without the optional runtime.
#elif __has_include(<xess/xess_d3d12.h>)
#include <xess/xess_d3d12.h>
#define GAMMA_XESS_SDK
#elif __has_include("../.build/vendor/XeSS/inc/xess/xess_d3d12.h")
#include "../.build/vendor/XeSS/inc/xess/xess_d3d12.h"
#define GAMMA_XESS_SDK
#endif

namespace Gamma12 {
// All temporal providers use the same unjittered current-to-old motion
// (input pixels), reversed depth, linear FP16 colour and pre-HUD output.
struct Upscale {
    Backend& b;
    UINT w=0,h=0,outW=0,outH=0;
    UINT64 bytes=0;
    ComPtr<ID3D11Texture2D> images[5];
    ComPtr<ID3D11RenderTargetView> inputs[4];
    ComPtr<ID3D11ShaderResourceView> output,previous,transparency;
    ComPtr<ID3D11RenderTargetView> coverage;
    bool pendingReset=true;
    explicit Upscale(Backend& backend):b(backend){}
    Upscale(const Upscale&)=delete;
    virtual bool record(ID3D12Resource* const* textures,float x,float y,bool reset)=0;
    virtual ~Upscale()=default;
    void allocate(ID3D11Device* dev,UINT capacityW,UINT capacityH){
        const DXGI_FORMAT formats[]={DXGI_FORMAT_R16G16B16A16_FLOAT,DXGI_FORMAT_R16G16_FLOAT,
            DXGI_FORMAT_R32_FLOAT,DXGI_FORMAT_R16G16B16A16_FLOAT,DXGI_FORMAT_R8_UNORM};
        for(int i=0;i<5;i++){
            D3D11_TEXTURE2D_DESC d{};
            d.Width=i==3?outW:w;d.Height=i==3?outH:h;
            d.ArraySize=d.MipLevels=d.SampleDesc.Count=1;
            d.Format=formats[i];d.BindFlags=D3D11_BIND_SHADER_RESOURCE|
                (i==3?D3D11_BIND_UNORDERED_ACCESS:D3D11_BIND_RENDER_TARGET);
            check(dev->CreateTexture2D(&d,nullptr,&images[i]));
            if(i!=3)check(dev->CreateRenderTargetView(images[i].Get(),nullptr,&inputs[i==4?3:i]));
            else check(dev->CreateShaderResourceView(images[i].Get(),nullptr,&output));
        }
        D3D11_TEXTURE2D_DESC mask{};images[4]->GetDesc(&mask);
        mask.Width=capacityW;mask.Height=capacityH;
        ComPtr<ID3D11Texture2D> texture;
        check(dev->CreateTexture2D(&mask,nullptr,&texture));
        check(dev->CreateRenderTargetView(texture.Get(),nullptr,&coverage));
        check(dev->CreateShaderResourceView(texture.Get(),nullptr,&transparency));
        // Read only before this frame writes its inputs. The alpha channel
        // retains the signed surface depth consumed by fog and GTAO.
        check(dev->CreateShaderResourceView(images[0].Get(),nullptr,&previous));
    }
    float frameMs=16.67f,fov=1.17f;
    std::chrono::steady_clock::time_point last{};
    void account(UINT64 memory){
        if(!memory||memory>(384ull<<20))throw std::runtime_error("Unexpected temporal SDK memory usage: "+std::to_string(memory));
        bytes=UINT64(w)*h*17+UINT64(outW)*outH*8+memory;
    }
    bool execute(float jx,float jy,bool reset){
        auto now=std::chrono::steady_clock::now();
        frameMs=reset||pendingReset?16.67f:std::clamp(std::chrono::duration<float,std::milli>(now-last).count(),1.f,100.f);
        last=now;
        Backend::Loans loans(b);
        ComPtr<ID3D12Resource> keep[5];ID3D12Resource* gpu[5]{};
        for(int i=0;i<5;i++){keep[i]=loans.borrow(images[i].Get());gpu[i]=keep[i].Get();}
        b.context->Flush();
        const UINT slot=b.begin();
        constexpr auto read=D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE;
        constexpr auto write=D3D12_RESOURCE_STATE_UNORDERED_ACCESS;
        for(int i=0;i<5;i++)b.barrier(gpu[i],D3D12_RESOURCE_STATE_COMMON,i==3?write:read);
        // Projection subtracts the sampling offset. Providers take the
        // displacement of the projected geometry in top-left pixel space.
        if(!record(gpu,-jx*w*.5f,jy*h*.5f,reset||pendingReset)){
            check(b.cmd->Close()); // discard unsubmitted barriers and SDK calls
            pendingReset=true;
            return false;
        }
        for(int i=0;i<5;i++)b.barrier(gpu[i],i==3?write:read,D3D12_RESOURCE_STATE_COMMON);
        b.execute(slot);loans.finish();
        pendingReset=false;
        return true;
    }
    static std::wstring library(int mode=GammaVideo::IntelXeSS){
        wchar_t path[32768]{};
        auto n=GetModuleFileNameW(nullptr,path,32768);
        if(!n||n>=32768)return {};
        std::wstring file(path,n);
        file.resize(file.find_last_of(L"\\/")+1);
        if(mode==GammaVideo::NvidiaDLSS)return file+L"nvngx_dlss.dll";
        if(mode==GammaVideo::AmdFSR)return file+L"amd_fidelityfx_loader_dx12.dll";
        return file+L"libxess.dll";
    }
    static bool installed(int mode=GammaVideo::IntelXeSS){
        auto exists=[](const std::wstring& path){
            DWORD flags=GetFileAttributesW(path.c_str());
            return flags!=INVALID_FILE_ATTRIBUTES&&!(flags&FILE_ATTRIBUTE_DIRECTORY);
        };
        switch(mode){
#ifdef GAMMA_XESS_SDK
            case GammaVideo::IntelXeSS:return exists(library(mode));
#endif
#ifdef GAMMA_DLSS_SDK
            case GammaVideo::NvidiaDLSS:return exists(library(mode));
#endif
#ifdef GAMMA_FSR_SDK
            case GammaVideo::AmdFSR:{
                auto path=library(mode);
                return exists(path)&&exists(path.substr(0,path.find_last_of(L"\\/")+1)+L"amd_fidelityfx_upscaler_dx12.dll");
            }
#endif
            default:return false;
        }
    }
    static int requested(){
        wchar_t name[16]{};
        DWORD size=GetEnvironmentVariableW(L"GAMMA_UPSCALER",name,16);
        if(size&&size<16){
            if(!_wcsicmp(name,L"xess"))return GammaVideo::IntelXeSS;
            if(!_wcsicmp(name,L"dlss"))return GammaVideo::NvidiaDLSS;
            if(!_wcsicmp(name,L"fsr"))return GammaVideo::AmdFSR;
        }
        return GammaVideo::NativeSize;
    }
    static std::unique_ptr<Upscale> open(Backend&,UINT,UINT,int mode=GammaVideo::IntelXeSS);
};
#ifdef GAMMA_XESS_SDK
struct XeSS final:Upscale {
    using Upscale::Upscale;
    HMODULE module=nullptr;
    xess_context_handle_t handle=nullptr;
    decltype(&xessDestroyContext) destroy=nullptr;
    decltype(&xessD3D12Execute) run=nullptr;
    template<class T> T symbol(const char* name){
        auto ptr=GetProcAddress(module,name);
        if(!ptr)throw std::runtime_error("XeSS ABI mismatch");
        return reinterpret_cast<T>(ptr);
    }
    static void require(xess_result_t hr){
        if(int(hr)<0)throw std::runtime_error("XeSS initialization error "+std::to_string(int(hr)));
    }
    void start(UINT width,UINT height){
        const auto file=library();
        if(file.empty())throw std::runtime_error("XeSS executable path");
        module=LoadLibraryExW(file.c_str(),nullptr,
            LOAD_LIBRARY_SEARCH_DLL_LOAD_DIR|LOAD_LIBRARY_SEARCH_SYSTEM32);
        if(!module)throw std::runtime_error("Missing XeSS runtime next to executable");
        destroy=symbol<decltype(destroy)>("xessDestroyContext");
        run=symbol<decltype(run)>("xessD3D12Execute");
        require(symbol<decltype(&xessD3D12CreateContext)>("xessD3D12CreateContext")(b.device.Get(),&handle));
        xess_d3d12_init_params_t init{};
        init.outputResolution={width,height};
        init.qualitySetting=XESS_QUALITY_SETTING_QUALITY;
        init.initFlags=XESS_INIT_FLAG_INVERTED_DEPTH|XESS_INIT_FLAG_ENABLE_AUTOEXPOSURE|XESS_INIT_FLAG_RESPONSIVE_PIXEL_MASK;
        xess_2d_t best{},lo{},hi{};
        require(symbol<decltype(&xessGetOptimalInputResolution)>("xessGetOptimalInputResolution")(
            handle,&init.outputResolution,init.qualitySetting,&best,&lo,&hi));
        // Half resolution passes require even dimensions. Keep the exact
        // display aspect ratio without exceeding the SDK's input range.
        const UINT low=std::max((lo.y+17)/18,(lo.x+31)/32),high=std::min(hi.y/18,hi.x/32);
        if(low>high)throw std::runtime_error("No aligned XeSS input size");
        const UINT steps=std::clamp(UINT(std::round(best.y/18.f)),low,high);
        w=steps*32;h=steps*18;outW=width;outH=height;
        if(!steps||w<lo.x||w>hi.x||h<lo.y||h>hi.y||w>width||h>height||w*height!=h*width)
            throw std::runtime_error("Unsupported XeSS input range");
        xess_properties_t info{};
        require(symbol<decltype(&xessGetProperties)>("xessGetProperties")(handle,&init.outputResolution,&info));
        bytes=UINT64(w)*h*17+UINT64(width)*height*8+info.tempBufferHeapSize+info.tempTextureHeapSize;
        if(bytes>384ull*1024*1024)throw std::runtime_error("XeSS scratch limit");
        require(symbol<decltype(&xessD3D12Init)>("xessD3D12Init")(handle,&init));
    }
    bool record(ID3D12Resource* const* tex,float x,float y,bool reset)override{
        xess_d3d12_execute_params_t args{};
        args.pColorTexture=tex[0];args.pVelocityTexture=tex[1];args.pDepthTexture=tex[2];
        args.pResponsivePixelMaskTexture=tex[4];
        args.pOutputTexture=tex[3];args.inputWidth=w;args.inputHeight=h;
        args.jitterOffsetX=x;args.jitterOffsetY=y;args.resetHistory=reset;args.exposureScale=1;
        return int(run(handle,b.cmd.Get(),&args))>=0;
    }
    ~XeSS(){
        if(handle){
            try{b.drain();}catch(...){OutputDebugStringA("XeSS device shutdown failure");}
            destroy(handle);
        }
        if(module)FreeLibrary(module);
    }
};
#endif
#ifdef GAMMA_FSR_SDK
struct FSR final:Upscale {
    using Upscale::Upscale;
    HMODULE module=nullptr;
    ffxFunctions api{};
    ffxContext handle=nullptr;
    ffxCreateBackendDX12Desc backend{};
    ffxCreateContextDescUpscale desc{};
    static void require(ffxReturnCode_t code){
        if(code!=FFX_API_RETURN_OK)throw std::runtime_error("FSR error "+std::to_string(code));
    }
    void start(UINT width,UINT height){
        const auto path=library(GammaVideo::AmdFSR);
        module=LoadLibraryExW(path.c_str(),nullptr,LOAD_LIBRARY_SEARCH_DLL_LOAD_DIR|LOAD_LIBRARY_SEARCH_SYSTEM32);
        if(!module)throw std::runtime_error("FSR loader unavailable");
        ffxLoadFunctions(&api,module);
        if(!api.CreateContext||!api.DestroyContext||!api.Dispatch||!api.Query)throw std::runtime_error("FSR ABI");
        outW=width;outH=height;
        // Quality, 1.5x. Half-resolution passes require an even, exact 16:9 input.
        const UINT steps=UINT(std::round(height/27.f));
        w=32*steps;h=18*steps;
        backend.header.type=FFX_API_CREATE_CONTEXT_DESC_TYPE_BACKEND_DX12;
        backend.device=b.device.Get();
        desc.header.type=FFX_API_CREATE_CONTEXT_DESC_TYPE_UPSCALE;
        desc.header.pNext=&backend.header;
        desc.flags=FFX_UPSCALE_ENABLE_HIGH_DYNAMIC_RANGE|FFX_UPSCALE_ENABLE_AUTO_EXPOSURE|
            FFX_UPSCALE_ENABLE_DEPTH_INVERTED|FFX_UPSCALE_ENABLE_DEPTH_INFINITE;
        desc.maxRenderSize={w,h};desc.maxUpscaleSize={outW,outH};
        require(api.CreateContext(&handle,&desc.header,nullptr));
        FfxApiEffectMemoryUsage memory{};
        ffxQueryDescUpscaleGetGPUMemoryUsage query{};
        query.header.type=FFX_API_QUERY_DESC_TYPE_UPSCALE_GPU_MEMORY_USAGE;
        query.gpuMemoryUsageUpscaler=&memory;
        require(api.Query(&handle,&query.header));
        account(memory.totalUsageInBytes);
    }
    bool record(ID3D12Resource* const* tex,float x,float y,bool reset)override{
        ffxDispatchDescUpscale args{};
        args.header.type=FFX_API_DISPATCH_DESC_TYPE_UPSCALE;
        args.commandList=b.cmd.Get();
        args.color=ffxApiGetResourceDX12(tex[0]);
        args.motionVectors=ffxApiGetResourceDX12(tex[1]);
        args.depth=ffxApiGetResourceDX12(tex[2]);
        args.reactive=ffxApiGetResourceDX12(tex[4]);
        args.output=ffxApiGetResourceDX12(tex[3],FFX_API_RESOURCE_STATE_UNORDERED_ACCESS);
        args.renderSize={w,h};args.upscaleSize={outW,outH};
        args.jitterOffset={x,y};args.motionVectorScale={1,1};
        args.reset=reset;args.preExposure=1;args.frameTimeDelta=frameMs;
        args.cameraFovAngleVertical=fov;
        args.cameraNear=FLT_MAX;args.cameraFar=.15f;args.viewSpaceToMetersFactor=1;
        return api.Dispatch(&handle,&args.header)==FFX_API_RETURN_OK;
    }
    ~FSR(){
        if(handle){
            try{b.drain();}catch(...){OutputDebugStringA("FSR device shutdown failure");}
            api.DestroyContext(&handle,nullptr);
        }
        if(module)FreeLibrary(module);
    }
};
#endif
#ifdef GAMMA_DLSS_SDK
struct DLSS final:Upscale {
    using Upscale::Upscale;
    NVSDK_NGX_Parameter* params=nullptr;
    NVSDK_NGX_Handle* handle=nullptr;
    bool initialized=false;
    std::wstring folder;
    const wchar_t* dir=nullptr;
    NVSDK_NGX_FeatureCommonInfo config{};
    static void require(NVSDK_NGX_Result code){
        if(NVSDK_NGX_FAILED(code))throw std::runtime_error("NGX error "+std::to_string(unsigned(code)));
    }
    void start(UINT width,UINT height){
        folder=library(GammaVideo::NvidiaDLSS);
        folder.resize(folder.find_last_of(L"\\/")+1);
        dir=folder.c_str();config.PathListInfo={&dir,1};
        require(NVSDK_NGX_D3D12_Init_with_ProjectID("915cccec-e1e7-4944-a065-58f58173628c",
            NVSDK_NGX_ENGINE_TYPE_CUSTOM,"Gamma-Ray 1.0",dir,b.device.Get(),&config));
        initialized=true;
        require(NVSDK_NGX_D3D12_GetCapabilityParameters(&params));
        int available=0;
        require(params->Get(NVSDK_NGX_Parameter_SuperSampling_Available,&available));
        if(!available)throw std::runtime_error("DLSS not supported by this device");
        constexpr auto quality=NVSDK_NGX_PerfQuality_Value_MaxQuality;
        UINT bestX=0,bestY=0,hiX=0,hiY=0,loX=0,loY=0;
        float sharp=0;
        require(NGX_DLSS_GET_OPTIMAL_SETTINGS(params,width,height,quality,&bestX,&bestY,&hiX,&hiY,&loX,&loY,&sharp));
        const UINT low=std::max((loY+17)/18,(loX+31)/32),high=std::min(hiY/18,hiX/32);
        if(low>high||!high||!bestY)throw std::runtime_error("DLSS input size");
        const UINT steps=std::clamp(UINT(std::round(bestY/18.f)),low,high);
        w=32*steps;h=18*steps;outW=width;outH=height;
        NVSDK_NGX_DLSS_Create_Params desc{};
        desc.Feature.InWidth=w;desc.Feature.InHeight=h;
        desc.Feature.InTargetWidth=width;desc.Feature.InTargetHeight=height;
        desc.Feature.InPerfQualityValue=quality;
        desc.InFeatureCreateFlags=NVSDK_NGX_DLSS_Feature_Flags_IsHDR|NVSDK_NGX_DLSS_Feature_Flags_MVLowRes|
            NVSDK_NGX_DLSS_Feature_Flags_DepthInverted|NVSDK_NGX_DLSS_Feature_Flags_AutoExposure;
        UINT slot=b.begin();
        const auto result=NGX_D3D12_CREATE_DLSS_EXT(b.cmd.Get(),1,1,&handle,params,&desc);
        if(NVSDK_NGX_FAILED(result)){check(b.cmd->Close());require(result);}
        b.execute(slot);b.drain();
        unsigned long long memory=0;
        require(NGX_DLSS_GET_STATS(params,&memory));
        account(memory);
    }
    bool record(ID3D12Resource* const* tex,float x,float y,bool reset)override{
        NVSDK_NGX_D3D12_DLSS_Eval_Params args{};
        args.Feature.pInColor=tex[0];args.Feature.pInOutput=tex[3];
        args.pInMotionVectors=tex[1];args.pInDepth=tex[2];args.pInBiasCurrentColorMask=tex[4];
        args.InRenderSubrectDimensions={w,h};
        args.InJitterOffsetX=x;args.InJitterOffsetY=y;args.InMVScaleX=args.InMVScaleY=1;
        args.InReset=reset;args.InPreExposure=args.InExposureScale=1;
        args.InFrameTimeDeltaInMsec=frameMs;
        return NVSDK_NGX_SUCCEED(NGX_D3D12_EVALUATE_DLSS_EXT(b.cmd.Get(),handle,params,&args));
    }
    ~DLSS(){
        if(initialized){
            try{b.drain();}catch(...){OutputDebugStringA("NGX device shutdown failure");}
            if(handle)NVSDK_NGX_D3D12_ReleaseFeature(handle);
            if(params)NVSDK_NGX_D3D12_DestroyParameters(params);
            NVSDK_NGX_D3D12_Shutdown1(b.device.Get());
        }
    }
};
#endif
inline std::unique_ptr<Upscale> Upscale::open(Backend& b,UINT w,UINT h,int mode){
    if(!installed(mode))throw std::runtime_error("Temporal runtime or SDK unavailable");
    switch(mode){
#ifdef GAMMA_DLSS_SDK
        case GammaVideo::NvidiaDLSS:{auto sr=std::make_unique<DLSS>(b);sr->start(w,h);return sr;}
#endif
#ifdef GAMMA_FSR_SDK
        case GammaVideo::AmdFSR:{auto sr=std::make_unique<FSR>(b);sr->start(w,h);return sr;}
#endif
#ifdef GAMMA_XESS_SDK
        case GammaVideo::IntelXeSS:{auto sr=std::make_unique<XeSS>(b);sr->start(w,h);return sr;}
#endif
        default:throw std::runtime_error("Unknown upscaler");
    }
}
}
