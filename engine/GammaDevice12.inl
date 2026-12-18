// Pure D3D12 device and acceleration structures. Shared by Frame12 and
// the compatibility lighting pass. The owner retires in-flight slots.
#include "GammaFrame12.h"
#include <d3d12.h>
#include <dxgi.h>
#include <string>
#include <unordered_map>
#include <wrl/client.h>
#include <algorithm>
#include <cmath>
#include <memory>
#include <mutex>
#include <vector>

namespace GammaLightR4 {
using Microsoft::WRL::ComPtr;
static_assert(sizeof(Params)==128);
static Report latest;
static std::mutex reporting;
Report status(){std::lock_guard<std::mutex> lock(reporting);return latest;}
static void publish(Report s){std::lock_guard<std::mutex> lock(reporting);latest=s;}
static void check(HRESULT hr){if(FAILED(hr))throw hr;}

using Resource=ComPtr<ID3D12Resource>;
struct Accel {
    Resource vertices,instances,scratch,bottom,top;
    Vec centre{};
    unsigned count=0;
    void* owner=nullptr;
};
struct Device12 {
    ComPtr<ID3D12Device5> device;
    ComPtr<ID3D12CommandQueue> queue;
    ComPtr<ID3D12GraphicsCommandList4> cmd;
    ComPtr<ID3D12RootSignature> root;
    ComPtr<ID3D12DescriptorHeap> heap;
    ComPtr<ID3D12Fence> fence;
    struct Slot {
        ComPtr<ID3D12CommandAllocator> alloc;
        UINT64 serial=0;
        std::shared_ptr<Accel> scene;
    } slots[3];
    unsigned cursor=0;
    UINT64 serial=0;
    std::shared_ptr<Accel> scene;
    ComPtr<ID3D12DescriptorHeap> rtvs,dsv;
    Resource history[2];
    Params last{};
    UINT write=0;
    bool valid=false,hasProbe=false;
    unsigned lastMode=0;
    PFN_D3D12_SERIALIZE_ROOT_SIGNATURE serialize=nullptr;

    Device12(IDXGIAdapter* adapter,ID3D12CommandQueue* direct,D3D12_FENCE_FLAGS flags){
        static HMODULE library=LoadLibraryExW(L"d3d12.dll",nullptr,LOAD_LIBRARY_SEARCH_SYSTEM32);
        if(!library)throw E_NOINTERFACE;
        const auto create=reinterpret_cast<PFN_D3D12_CREATE_DEVICE>(GetProcAddress(library,"D3D12CreateDevice"));
        serialize=reinterpret_cast<PFN_D3D12_SERIALIZE_ROOT_SIGNATURE>(GetProcAddress(library,"D3D12SerializeRootSignature"));
        if(!create||!serialize)throw E_NOINTERFACE;
        D3D12_COMMAND_QUEUE_DESC q={};q.Type=D3D12_COMMAND_LIST_TYPE_DIRECT;
        if(direct){
            if(direct->GetDesc().Type!=q.Type)throw E_INVALIDARG;
            check(direct->GetDevice(IID_PPV_ARGS(&device)));
            queue=direct;
        }else{
            if(!adapter)throw E_INVALIDARG;
            check(create(adapter,D3D_FEATURE_LEVEL_11_0,IID_PPV_ARGS(&device)));
            check(device->CreateCommandQueue(&q,IID_PPV_ARGS(&queue)));
        }
        for(auto& s:slots)check(device->CreateCommandAllocator(q.Type,IID_PPV_ARGS(&s.alloc)));
        check(device->CreateCommandList(0,q.Type,slots[0].alloc.Get(),nullptr,IID_PPV_ARGS(&cmd)));
        check(cmd->Close());
        check(device->CreateFence(0,flags,IID_PPV_ARGS(&fence)));
    }
    D3D12_CPU_DESCRIPTOR_HANDLE rtv(unsigned i)const{
        auto h=rtvs->GetCPUDescriptorHandleForHeapStart();
        h.ptr+=i*device->GetDescriptorHandleIncrementSize(D3D12_DESCRIPTOR_HEAP_TYPE_RTV);
        return h;
    }
    D3D12_GPU_DESCRIPTOR_HANDLE gpuAt(unsigned i)const{
        auto h=heap->GetGPUDescriptorHandleForHeapStart();
        h.ptr+=i*device->GetDescriptorHandleIncrementSize(D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV);
        return h;
    }
    void transition(Resource& r,D3D12_RESOURCE_STATES before,D3D12_RESOURCE_STATES after){
        D3D12_RESOURCE_BARRIER bar={};bar.Type=D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;
        bar.Transition={r.Get(),D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES,before,after};
        cmd->ResourceBarrier(1,&bar);
    }
    void viewport(UINT x,UINT y,UINT w,UINT h){
        D3D12_VIEWPORT v={float(x),float(y),float(w),float(h),0,1};
        D3D12_RECT scissor={LONG(x),LONG(y),LONG(x+w),LONG(y+h)};
        cmd->RSSetViewports(1,&v);cmd->RSSetScissorRects(1,&scissor);
    }
    static float distance2(Vec a,Vec b){
        float x=a.x-b.x,y=a.y-b.y,z=a.z-b.z;
        return x*x+y*y+z*z;
    }
    Resource buffer(UINT64 bytes,bool upload,bool structure=false){
        if(!bytes||bytes>(64ull<<20))throw E_OUTOFMEMORY;
        D3D12_HEAP_PROPERTIES hp={};hp.Type=upload?D3D12_HEAP_TYPE_UPLOAD:D3D12_HEAP_TYPE_DEFAULT;hp.CreationNodeMask=hp.VisibleNodeMask=1;
        D3D12_RESOURCE_DESC b={};b.Dimension=D3D12_RESOURCE_DIMENSION_BUFFER;b.Width=bytes;
        b.Height=b.SampleDesc.Count=1;b.DepthOrArraySize=b.MipLevels=1;b.Layout=D3D12_TEXTURE_LAYOUT_ROW_MAJOR;
        if(!upload)b.Flags=D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS;
        Resource out;
        check(device->CreateCommittedResource(&hp,D3D12_HEAP_FLAG_NONE,&b,upload?D3D12_RESOURCE_STATE_GENERIC_READ:
            structure?D3D12_RESOURCE_STATE_RAYTRACING_ACCELERATION_STRUCTURE:D3D12_RESOURCE_STATE_UNORDERED_ACCESS,nullptr,IID_PPV_ARGS(&out)));
        return out;
    }
    void build(Geometry geometry,Vec eye,bool rays,Report& report){
        const auto sq=[](float x){return x*x;};
        if(scene&&(!rays||scene->top||!scene->count)&&scene->owner==geometry.owner&&sq(eye.x-scene->centre.x)+sq(eye.y-scene->centre.y)+sq(eye.z-scene->centre.z)<64)return;
        hasProbe=valid=false;
        auto next=std::make_shared<Accel>();
        constexpr unsigned maxTriangles=98304;
        std::vector<Vertex> points(maxTriangles*3);
        unsigned n=geometry.read(geometry.owner,eye,points.data(),maxTriangles);
        next->count=n;next->owner=geometry.owner;next->centre=eye;
        if(!n){scene=next;return;}
        auto put=[&](Resource& target,const void* data,size_t size){
            target=buffer(size,true);
            void* ptr=nullptr;check(target->Map(0,nullptr,&ptr));memcpy(ptr,data,size);target->Unmap(0,nullptr);
        };
        put(next->vertices,points.data(),size_t(n)*3*sizeof(Vertex));
        if(!rays){scene=next;return;}
        D3D12_RAYTRACING_GEOMETRY_DESC g={};
        g.Type=D3D12_RAYTRACING_GEOMETRY_TYPE_TRIANGLES;g.Flags=D3D12_RAYTRACING_GEOMETRY_FLAG_OPAQUE;
        g.Triangles.VertexBuffer={next->vertices->GetGPUVirtualAddress(),sizeof(Vertex)};
        g.Triangles.VertexFormat=DXGI_FORMAT_R32G32B32_FLOAT;g.Triangles.VertexCount=n*3;
        D3D12_BUILD_RAYTRACING_ACCELERATION_STRUCTURE_DESC bottom={},top={};
        bottom.Inputs.Type=D3D12_RAYTRACING_ACCELERATION_STRUCTURE_TYPE_BOTTOM_LEVEL;
        bottom.Inputs.Flags=D3D12_RAYTRACING_ACCELERATION_STRUCTURE_BUILD_FLAG_PREFER_FAST_BUILD;
        bottom.Inputs.NumDescs=1;bottom.Inputs.pGeometryDescs=&g;
        top.Inputs.Type=D3D12_RAYTRACING_ACCELERATION_STRUCTURE_TYPE_TOP_LEVEL;
        top.Inputs.NumDescs=1;
        D3D12_RAYTRACING_ACCELERATION_STRUCTURE_PREBUILD_INFO a={},b={};
        device->GetRaytracingAccelerationStructurePrebuildInfo(&bottom.Inputs,&a);
        device->GetRaytracingAccelerationStructurePrebuildInfo(&top.Inputs,&b);
        next->bottom=buffer(a.ResultDataMaxSizeInBytes,false,true);
        next->top=buffer(b.ResultDataMaxSizeInBytes,false,true);
        next->scratch=buffer(std::max(a.ScratchDataSizeInBytes,b.ScratchDataSizeInBytes),false);
        D3D12_RAYTRACING_INSTANCE_DESC instance={};
        for(int i=0;i<3;i++)instance.Transform[i][i]=1;
        instance.InstanceMask=255;instance.AccelerationStructure=next->bottom->GetGPUVirtualAddress();
        put(next->instances,&instance,sizeof(instance));
        bottom.DestAccelerationStructureData=instance.AccelerationStructure;
        top.DestAccelerationStructureData=next->top->GetGPUVirtualAddress();
        top.Inputs.InstanceDescs=next->instances->GetGPUVirtualAddress();
        bottom.ScratchAccelerationStructureData=top.ScratchAccelerationStructureData=next->scratch->GetGPUVirtualAddress();
        D3D12_RESOURCE_BARRIER barrier={};barrier.Type=D3D12_RESOURCE_BARRIER_TYPE_UAV;
        cmd->BuildRaytracingAccelerationStructure(&bottom,0,nullptr);cmd->ResourceBarrier(1,&barrier);
        cmd->BuildRaytracingAccelerationStructure(&top,0,nullptr);cmd->ResourceBarrier(1,&barrier);
        scene=next;++report.builds;
    }
};
}
