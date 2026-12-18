#pragma once
#include <windows.h>
#include <d3d12.h>
#include <d3d11.h>
#include <d3d11on12.h>
#include <dxgi1_6.h>
#include <wrl/client.h>
#include <stdexcept>
#include <cstdio>
#include <memory>
#pragma comment(lib,"d3d12.lib")
#pragma comment(lib,"dxgi.lib")

// Horizon's hybrid backend. Raster passes run on the D3D11On12 device,
// native work uses its direct queue. Do not import this into AXR's DX11 HW.
namespace Gamma12 {
// Only the old Horizon rasterizer needs these entry points. Keep the
// native GRE executable loadable without a D3D11 import descriptor.
template<class T> inline T legacyRaster(const char* name){
    static HMODULE module=LoadLibraryExW(L"d3d11.dll",nullptr,LOAD_LIBRARY_SEARCH_SYSTEM32);
    auto address=module?GetProcAddress(module,name):nullptr;
    if(!address)throw std::runtime_error("Legacy Horizon preview requires Direct3D 11");
    return reinterpret_cast<T>(address);
}
using Microsoft::WRL::ComPtr;
inline void check(HRESULT hr){
    if(FAILED(hr)){
        char text[96];
        std::snprintf(text,sizeof text,"Gamma12 HRESULT 0x%08x",unsigned(hr));
        OutputDebugStringA(text);
        throw std::runtime_error(text);
    }
}
struct Backend {
    static constexpr UINT buffered=3;
    ComPtr<IDXGIFactory4> factory;
    ComPtr<ID3D12Device> device;
    ComPtr<ID3D12CommandQueue> queue;
    ComPtr<ID3D11On12Device2> interop;
    ComPtr<ID3D11DeviceContext> context;
    ComPtr<IDXGISwapChain3> chain;
    ComPtr<ID3D12Fence> fence;
    ComPtr<ID3D12GraphicsCommandList> cmd;
    struct Slot {
        ComPtr<ID3D12CommandAllocator> allocator;
        UINT64 last=0;
    } slots[buffered];
    HANDLE event=nullptr;
    UINT64 serial=0;
    UINT waits=0,submissions=0;
    LONGLONG stallTicks=0;
    void resetTimings(){waits=submissions=0;stallTicks=0;}
    double stallUs()const{
        LARGE_INTEGER frequency{};QueryPerformanceFrequency(&frequency);
        return double(stallTicks)*1e6/frequency.QuadPart;
    }
    Backend()=default;
    Backend(const Backend&)=delete;
    Backend& operator=(const Backend&)=delete;
    ~Backend(){
        if(event){
            try{drain();}catch(...){OutputDebugStringA("Gamma12 queue shutdown failure");}
            CloseHandle(event);
        }
    }
    void wait(UINT64 target){
        const auto done=fence->GetCompletedValue();
        if(done==UINT64_MAX){check(device->GetDeviceRemovedReason());throw std::runtime_error("DX12 fence lost");}
        if(done>=target)return;
        ++waits;
        LARGE_INTEGER start{},end{};QueryPerformanceCounter(&start);
        check(fence->SetEventOnCompletion(target,event));
        if(WaitForSingleObject(event,15000)!=WAIT_OBJECT_0)throw std::runtime_error("DX12 queue timeout");
        QueryPerformanceCounter(&end);stallTicks+=end.QuadPart-start.QuadPart;
        check(device->GetDeviceRemovedReason());
    }
    void drain(){
        context->Flush();
        check(queue->Signal(fence.Get(),++serial));wait(serial);
    }
    void open(HWND window,UINT w,UINT h,ComPtr<ID3D11Device>& raster){
        check(CreateDXGIFactory1(IID_PPV_ARGS(&factory)));
        check(D3D12CreateDevice(nullptr,D3D_FEATURE_LEVEL_11_0,IID_PPV_ARGS(&device)));
        D3D12_COMMAND_QUEUE_DESC q{};
        check(device->CreateCommandQueue(&q,IID_PPV_ARGS(&queue)));
        IUnknown* queues[]={queue.Get()};
        D3D_FEATURE_LEVEL level=D3D_FEATURE_LEVEL_11_0;
        check(legacyRaster<decltype(&D3D11On12CreateDevice)>("D3D11On12CreateDevice")(device.Get(),D3D11_CREATE_DEVICE_BGRA_SUPPORT,&level,1,
            queues,1,0,&raster,&context,nullptr));
        check(raster.As(&interop));
        check(device->CreateFence(0,D3D12_FENCE_FLAG_NONE,IID_PPV_ARGS(&fence)));
        event=CreateEventW(nullptr,FALSE,FALSE,nullptr);
        if(!event)throw std::runtime_error("DX12 fence event");
        for(auto& slot:slots)check(device->CreateCommandAllocator(q.Type,IID_PPV_ARGS(&slot.allocator)));
        check(device->CreateCommandList(0,q.Type,slots[0].allocator.Get(),nullptr,IID_PPV_ARGS(&cmd)));
        check(cmd->Close());
        if(window){
            DXGI_SWAP_CHAIN_DESC1 s{};
            s.Width=w;s.Height=h;s.Format=DXGI_FORMAT_R8G8B8A8_UNORM;
            s.SampleDesc.Count=1;s.BufferUsage=DXGI_USAGE_RENDER_TARGET_OUTPUT;
            s.SwapEffect=DXGI_SWAP_EFFECT_FLIP_DISCARD;s.BufferCount=buffered;
            ComPtr<IDXGISwapChain1> first;
            check(factory->CreateSwapChainForHwnd(queue.Get(),window,&s,nullptr,nullptr,&first));
            check(first.As(&chain));
            factory->MakeWindowAssociation(window,DXGI_MWA_NO_ALT_ENTER);
        }
    }
    static bool requested(){
        wchar_t value[16]{};
        return GetEnvironmentVariableW(L"GAMMA_BACKEND",value,16)==4&&!_wcsicmp(value,L"dx12");
    }
    static ComPtr<ID3D11Texture2D> colour(ID3D11Device* dev,UINT w,UINT h){
        D3D11_TEXTURE2D_DESC d{};
        d.Width=w;d.Height=h;d.ArraySize=d.MipLevels=d.SampleDesc.Count=1;
        d.Format=DXGI_FORMAT_R8G8B8A8_UNORM;d.BindFlags=D3D11_BIND_RENDER_TARGET|D3D11_BIND_SHADER_RESOURCE;
        ComPtr<ID3D11Texture2D> image;check(dev->CreateTexture2D(&d,nullptr,&image));
        return image;
    }
    UINT begin(){
        UINT index=UINT(serial%buffered);
        Slot& slot=slots[index];wait(slot.last);
        check(slot.allocator->Reset());
        check(cmd->Reset(slot.allocator.Get(),nullptr));
        return index;
    }
    void barrier(ID3D12Resource* image,D3D12_RESOURCE_STATES before,D3D12_RESOURCE_STATES after){
        D3D12_RESOURCE_BARRIER b{};
        b.Transition={image,D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES,before,after};
        cmd->ResourceBarrier(1,&b);
    }
    void execute(UINT index){
        check(cmd->Close());
        ID3D12CommandList* lists[]={cmd.Get()};
        queue->ExecuteCommandLists(1,lists);++submissions;
        slots[index].last=++serial;
        check(queue->Signal(fence.Get(),serial));
    }
    ComPtr<ID3D12Resource> take(ID3D11Resource* image){
        ComPtr<ID3D12Resource> result;
        check(interop->UnwrapUnderlyingResource(image,queue.Get(),IID_PPV_ARGS(&result)));
        return result;
    }
    void give(ID3D11Resource* image){
        ID3D12Fence* sync=fence.Get();
        check(interop->ReturnUnderlyingResource(image,1,&serial,&sync));
    }
    struct Loans {
        Backend& b;
        ID3D11Resource* held[8]{};
        UINT count=0;
        explicit Loans(Backend& backend):b(backend){}
        Loans(const Loans&)=delete;
        ComPtr<ID3D12Resource> borrow(ID3D11Resource* resource){
            if(count==8)throw std::runtime_error("DX12 resource loan overflow");
            auto ref=b.take(resource);held[count++]=resource;
            return ref;
        }
        void finish(){
            while(count){b.give(held[count-1]);--count;}
        }
        ~Loans(){
            if(!count)return;
            // An exception during command recording aborts this frame.
            // Return all successful borrows before the backend shuts down.
            ID3D12Fence* fence=b.fence.Get();
            const bool signalled=SUCCEEDED(b.queue->Signal(fence,++b.serial));
            while(count){
                HRESULT hr=b.interop->ReturnUnderlyingResource(held[--count],signalled?1:0,
                    signalled?&b.serial:nullptr,signalled?&fence:nullptr);
                if(FAILED(hr))OutputDebugStringA("Gamma12: failed to return resource during shutdown");
            }
        }
    };
    void present(ID3D11Texture2D* colour,UINT interval){
        context->OMSetRenderTargets(0,nullptr,nullptr);
        UINT index=begin();
        ComPtr<ID3D12Resource> back;
        check(chain->GetBuffer(chain->GetCurrentBackBufferIndex(),IID_PPV_ARGS(&back)));
        Loans loans(*this);
        auto source=loans.borrow(colour);context->Flush();
        barrier(source.Get(),D3D12_RESOURCE_STATE_COMMON,D3D12_RESOURCE_STATE_COPY_SOURCE);
        barrier(back.Get(),D3D12_RESOURCE_STATE_PRESENT,D3D12_RESOURCE_STATE_COPY_DEST);
        cmd->CopyResource(back.Get(),source.Get());
        barrier(back.Get(),D3D12_RESOURCE_STATE_COPY_DEST,D3D12_RESOURCE_STATE_PRESENT);
        barrier(source.Get(),D3D12_RESOURCE_STATE_COPY_SOURCE,D3D12_RESOURCE_STATE_COMMON);
        execute(index);loans.finish();
        check(chain->Present(interval,0));
    }
};
}
