#pragma once
#include "GammaBackend12.h"
#include <memory>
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
    bool execute(float jx,float jy,bool reset){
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
    static std::wstring library(){
        wchar_t path[32768]{};
        auto n=GetModuleFileNameW(nullptr,path,32768);
        if(!n||n>=32768)return {};
        std::wstring file(path,n);
        file.resize(file.find_last_of(L"\\/")+1);
        return file+L"libxess.dll";
    }
    static bool installed(){
#ifdef GAMMA_XESS_SDK
        DWORD flags=GetFileAttributesW(library().c_str());
        return flags!=INVALID_FILE_ATTRIBUTES&&!(flags&FILE_ATTRIBUTE_DIRECTORY);
#else
        return false;
#endif
    }
    static bool requested(){
        wchar_t name[16]{};
        static const bool selected=GetEnvironmentVariableW(L"GAMMA_UPSCALER",name,16)==4&&!_wcsicmp(name,L"xess");
        return selected;
    }
    static std::unique_ptr<Upscale> open(Backend&,UINT,UINT);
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
inline std::unique_ptr<Upscale> Upscale::open(Backend& b,UINT w,UINT h){
#ifdef GAMMA_XESS_SDK
    auto sr=std::make_unique<XeSS>(b);
    sr->start(w,h);
    return sr;
#else
    throw std::runtime_error("Horizon built without XeSS headers");
#endif
}
}
