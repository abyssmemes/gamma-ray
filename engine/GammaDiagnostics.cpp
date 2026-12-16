// Compiled into the engine, without the AXR precompiled header.
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <d3d11.h>
#include <dxgi1_4.h>
#include <wrl/client.h>
#include <cstdio>
#include <cstring>
#include <share.h>
#pragma comment(lib, "d3d11.lib")
#pragma comment(lib, "dxgi.lib")

namespace {
using Microsoft::WRL::ComPtr;
LUID adapterId{};
bool haveAdapter=false;

struct Trace {
    FILE* out = nullptr;
    LARGE_INTEGER frequency{}, start{};
    unsigned rows = 0;
    explicit Trace(const char* path) {
        if (QueryPerformanceFrequency(&frequency) && (out = _fsopen(path, "wb", _SH_DENYWR)) != nullptr)
            fputs("tick,world,objects,frame_us,renderer,paused\n", out);
    }
    ~Trace() { if (out) fclose(out); }
    void begin() { if (out) QueryPerformanceCounter(&start); }
    void finish(unsigned tick, const char* world, unsigned objects, int renderer, bool paused) {
        if (!out) return;
        LARGE_INTEGER end;
        QueryPerformanceCounter(&end);
        auto us = (end.QuadPart - start.QuadPart) * 1000000LL / frequency.QuadPart;
        fprintf(out,"%u,\"",tick);
        for (; *world; ++world) {
            if (*world == '"') fputc('"',out);
            fputc((*world == '\r' || *world == '\n') ? '_' : *world,out);
        }
        fprintf(out,"\",%u,%lld,%d,%d\n",objects,us,renderer,int(paused));
        if ((rows++ % 60) == 0) fflush(out);
    }
};
Trace& frameTrace() {
    static Trace log("gamma-frames.csv");
    return log;
}
}

// Only called on the main thread when -gamma_trace is active.
void GammaBeginFrame() { frameTrace().begin(); }
void GammaEndFrame(unsigned tick, const char* world, unsigned objects, int renderer, bool paused) {
    frameTrace().finish(tick,world,objects,renderer,paused);
}

// Remember the adapter used by the R4 renderer, never a second test device.
// Do not retain any COM references across level teardown or device reset.
extern "C" __declspec(dllexport) void GammaIdentifyGpu(ID3D11Device* device) {
    ComPtr<IDXGIDevice> dx;
    ComPtr<IDXGIAdapter> adapter;
    DXGI_ADAPTER_DESC info{};
    haveAdapter=device && SUCCEEDED(device->QueryInterface(IID_PPV_ARGS(&dx))) &&
        SUCCEEDED(dx->GetAdapter(&adapter)) && SUCCEEDED(adapter->GetDesc(&info));
    if(haveAdapter)adapterId=info.AdapterLuid;
}
bool GammaVideoMemory(unsigned long long& used,unsigned long long& budget) {
    ComPtr<IDXGIFactory4> factory;
    ComPtr<IDXGIAdapter3> adapter;
    DXGI_QUERY_VIDEO_MEMORY_INFO info{};
    if(!haveAdapter || FAILED(CreateDXGIFactory1(IID_PPV_ARGS(&factory))) ||
        FAILED(factory->EnumAdapterByLuid(adapterId,IID_PPV_ARGS(&adapter))) ||
        FAILED(adapter->QueryVideoMemoryInfo(0,DXGI_MEMORY_SEGMENT_GROUP_LOCAL,&info)))return false;
    used=info.CurrentUsage;
    budget=info.Budget;
    return true;
}

namespace GammaNavSession {
bool optimizeProcessHeap(DWORD& error){
    HEAP_OPTIMIZE_RESOURCES_INFORMATION request{HEAP_OPTIMIZE_RESOURCES_CURRENT_VERSION,0};
    const BOOL ok=HeapSetInformation(GetProcessHeap(),HeapOptimizeResources,&request,sizeof request);
    error=ok?0:GetLastError();
    return !!ok;
}
}
#include "GammaResourceProbe.inl"
// Boot diagnostic, before the splash, game archives and engine console.
// Exercise a real hardware device and verify a GPU readback. No world is loaded.
int GammaProbe() {
    static_assert(sizeof(void*) == 8,"Gamma-Ray needs x64");
    Trace trace("gamma-probe.csv");
    if (!trace.out) return 10;
    ComPtr<ID3D11Device> dev;
    ComPtr<ID3D11DeviceContext> ctx;
    D3D_FEATURE_LEVEL level = D3D_FEATURE_LEVEL_11_0;
    if (FAILED(D3D11CreateDevice(nullptr,D3D_DRIVER_TYPE_HARDWARE,nullptr,0,&level,1,
              D3D11_SDK_VERSION,dev.GetAddressOf(),nullptr,ctx.GetAddressOf()))) return 11;
    D3D11_TEXTURE2D_DESC desc{};
    desc.Width=desc.Height=16;
    desc.MipLevels=desc.ArraySize=desc.SampleDesc.Count=1;
    desc.Format=DXGI_FORMAT_R8G8B8A8_UNORM;
    desc.BindFlags=D3D11_BIND_RENDER_TARGET;
    ComPtr<ID3D11Texture2D> target,staging;
    ComPtr<ID3D11RenderTargetView> view;
    if (FAILED(dev->CreateTexture2D(&desc,nullptr,target.GetAddressOf()))) return 12;
    if (FAILED(dev->CreateRenderTargetView(target.Get(),nullptr,view.GetAddressOf()))) return 13;
    desc.Usage=D3D11_USAGE_STAGING;
    desc.BindFlags=0;
    desc.CPUAccessFlags=D3D11_CPU_ACCESS_READ;
    if (FAILED(dev->CreateTexture2D(&desc,nullptr,staging.GetAddressOf()))) return 14;
    for (unsigned i=0;i<3;++i) {
        trace.begin();
        const float rgba[]={float(i==0),float(i==1),float(i==2),1.f};
        ctx->ClearRenderTargetView(view.Get(),rgba);
        ctx->CopyResource(staging.Get(),target.Get());
        D3D11_MAPPED_SUBRESOURCE mapped{};
        if (FAILED(ctx->Map(staging.Get(),0,D3D11_MAP_READ,0,&mapped))) return 15;
        const auto* pixel=static_cast<const unsigned char*>(mapped.pData);
        bool ok=true;
        for (unsigned c=0;c<4;++c) ok &= pixel[c]==(c==i || c==3 ? 255 : 0);
        ctx->Unmap(staging.Get(),0);
        if (!ok) return 16;
        trace.finish(i+1,"dx11-probe",0,0,false);
    }
    if(ferror(trace.out)||fflush(trace.out))return 17;
    return GammaResourceProbe::test(dev.Get(),ctx.Get());
}
