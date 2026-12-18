#define NOMINMAX
#include "GammaLightR4.h"
#include <d3d11_4.h>
#include <d3d12.h>
#include <wrl/client.h>
#include <algorithm>
#include <array>
#include <memory>
#include <mutex>
#include <vector>

namespace GammaLightR4 {
using Microsoft::WRL::ComPtr;
namespace code {
#include "GammaLightR4.bytecode.h"
}
static_assert(sizeof(Params)==128);
static Report latest;
static std::mutex reporting;
Report status(){std::lock_guard<std::mutex> lock(reporting);return latest;}
static void publish(Report s){std::lock_guard<std::mutex> lock(reporting);latest=s;}
static void check(HRESULT hr){if(FAILED(hr))throw hr;}
struct Handle {
    HANDLE value=nullptr;
    ~Handle(){if(value)CloseHandle(value);}
};
struct Raster {
    ComPtr<ID3D11DeviceContext> ctx;
    ComPtr<ID3D11ComputeShader> cs;
    ComPtr<ID3D11Buffer> cb;
    ComPtr<ID3D11UnorderedAccessView> write;
    ComPtr<ID3D11ShaderResourceView> read;
    Raster(ID3D11Device* gpu,const Params& p){
        check(gpu->CreateDeferredContext(0,&ctx));
        check(gpu->CreateComputeShader(code::lighting11,sizeof(code::lighting11),nullptr,&cs));
        D3D11_BUFFER_DESC b={};b.ByteWidth=sizeof(Params);b.BindFlags=D3D11_BIND_CONSTANT_BUFFER;
        check(gpu->CreateBuffer(&b,nullptr,&cb));
        D3D11_TEXTURE2D_DESC d={};
        d.Width=(p.w+1)/2;d.Height=(p.h+1)/2;d.MipLevels=d.ArraySize=d.SampleDesc.Count=1;
        d.Format=DXGI_FORMAT_R16G16B16A16_FLOAT;d.BindFlags=D3D11_BIND_UNORDERED_ACCESS|D3D11_BIND_SHADER_RESOURCE;
        ComPtr<ID3D11Texture2D> out;
        check(gpu->CreateTexture2D(&d,nullptr,&out));
        check(gpu->CreateUnorderedAccessView(out.Get(),nullptr,&write));
        check(gpu->CreateShaderResourceView(out.Get(),nullptr,&read));
    }
    ID3D11ShaderResourceView* draw(ID3D11DeviceContext* main,ID3D11ShaderResourceView** inputs,const Params& p){
        ctx->UpdateSubresource(cb.Get(),0,nullptr,&p,0,0);
        ctx->CSSetConstantBuffers(0,1,cb.GetAddressOf());
        ctx->CSSetShaderResources(0,2,inputs);
        ctx->CSSetUnorderedAccessViews(0,1,write.GetAddressOf(),nullptr);
        ctx->CSSetShader(cs.Get(),nullptr,0);
        ctx->Dispatch((p.w+15)/16,(p.h+15)/16,1);
        ComPtr<ID3D11CommandList> commands;
        check(ctx->FinishCommandList(FALSE,&commands));
        main->ExecuteCommandList(commands.Get(),TRUE);
        return read.Get();
    }
};

using Resource=ComPtr<ID3D12Resource>;
struct Accel {
    Resource vertices,instances,scratch,bottom,top;
    Vec centre{};
    unsigned count=0;
    void* owner=nullptr;
};
struct Bridge {
    ComPtr<ID3D12Device5> device;
    ComPtr<ID3D12CommandQueue> queue;
    ComPtr<ID3D12GraphicsCommandList4> cmd;
    ComPtr<ID3D12RootSignature> root;
    ComPtr<ID3D12DescriptorHeap> heap;
    ComPtr<ID3D12PipelineState> pipeline,ray;
    ComPtr<ID3D11Device5> dev11;
    ComPtr<ID3D11DeviceContext4> ctx11;
    ComPtr<ID3D12Fence> fence;
    ComPtr<ID3D11Fence> shared;
    Resource textures[3];
    ComPtr<ID3D11Texture2D> imported[3];
    ComPtr<ID3D11ShaderResourceView> output;
    struct Slot {
        ComPtr<ID3D12CommandAllocator> alloc;
        UINT64 serial=0;
        std::shared_ptr<Accel> scene;
    } slots[3];
    unsigned cursor=0;
    UINT64 serial=0;
    std::shared_ptr<Accel> scene;
    Bridge(ID3D11Device* gpu,ID3D11DeviceContext* context,const Params& p){
        static HMODULE library=LoadLibraryExW(L"d3d12.dll",nullptr,LOAD_LIBRARY_SEARCH_SYSTEM32);
        if(!library||sizeof(code::lighting12)<4)throw E_NOINTERFACE;
        const auto create=reinterpret_cast<PFN_D3D12_CREATE_DEVICE>(GetProcAddress(library,"D3D12CreateDevice"));
        const auto serialize=reinterpret_cast<PFN_D3D12_SERIALIZE_ROOT_SIGNATURE>(GetProcAddress(library,"D3D12SerializeRootSignature"));
        if(!create||!serialize)throw E_NOINTERFACE;
        ComPtr<IDXGIDevice> dx;ComPtr<IDXGIAdapter> adapter;
        check(gpu->QueryInterface(IID_PPV_ARGS(&dx)));check(dx->GetAdapter(&adapter));
        check(gpu->QueryInterface(IID_PPV_ARGS(&dev11)));check(context->QueryInterface(IID_PPV_ARGS(&ctx11)));
        check(create(adapter.Get(),D3D_FEATURE_LEVEL_11_0,IID_PPV_ARGS(&device)));
        D3D12_COMMAND_QUEUE_DESC q={};q.Type=D3D12_COMMAND_LIST_TYPE_DIRECT;
        check(device->CreateCommandQueue(&q,IID_PPV_ARGS(&queue)));
        for(auto& s:slots)check(device->CreateCommandAllocator(q.Type,IID_PPV_ARGS(&s.alloc)));
        check(device->CreateCommandList(0,q.Type,slots[0].alloc.Get(),nullptr,IID_PPV_ARGS(&cmd)));
        check(cmd->Close());
        check(device->CreateFence(0,D3D12_FENCE_FLAG_SHARED,IID_PPV_ARGS(&fence)));
        Handle h;
        check(device->CreateSharedHandle(fence.Get(),nullptr,GENERIC_ALL,nullptr,&h.value));
        check(dev11->OpenSharedFence(h.value,IID_PPV_ARGS(&shared)));
        D3D12_DESCRIPTOR_RANGE ranges[]={{D3D12_DESCRIPTOR_RANGE_TYPE_SRV,2,0,0,0},{D3D12_DESCRIPTOR_RANGE_TYPE_UAV,1,0,0,2}};
        D3D12_ROOT_PARAMETER params[3]={};
        params[0].ParameterType=D3D12_ROOT_PARAMETER_TYPE_32BIT_CONSTANTS;params[0].Constants={0,0,sizeof(Params)/4};
        params[1].ParameterType=D3D12_ROOT_PARAMETER_TYPE_DESCRIPTOR_TABLE;params[1].DescriptorTable={2,ranges};
        params[2].ParameterType=D3D12_ROOT_PARAMETER_TYPE_SRV;params[2].Descriptor={2,0};
        D3D12_ROOT_SIGNATURE_DESC desc={};desc.NumParameters=3;desc.pParameters=params;
        ComPtr<ID3DBlob> bytes;
        check(serialize(&desc,D3D_ROOT_SIGNATURE_VERSION_1,&bytes,nullptr));
        check(device->CreateRootSignature(0,bytes->GetBufferPointer(),bytes->GetBufferSize(),IID_PPV_ARGS(&root)));
        D3D12_COMPUTE_PIPELINE_STATE_DESC ps={};ps.pRootSignature=root.Get();
        ps.CS={code::lighting12,sizeof(code::lighting12)};
        check(device->CreateComputePipelineState(&ps,IID_PPV_ARGS(&pipeline)));
        D3D12_FEATURE_DATA_D3D12_OPTIONS5 options{};
        if(SUCCEEDED(device->CheckFeatureSupport(D3D12_FEATURE_D3D12_OPTIONS5,&options,sizeof(options)))&&
           options.RaytracingTier>=D3D12_RAYTRACING_TIER_1_1&&sizeof(code::lightingDXR)>4){
            ps.CS={code::lightingDXR,sizeof(code::lightingDXR)};
            device->CreateComputePipelineState(&ps,IID_PPV_ARGS(&ray));
        }
        D3D12_DESCRIPTOR_HEAP_DESC dh={D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV,3,D3D12_DESCRIPTOR_HEAP_FLAG_SHADER_VISIBLE,0};
        check(device->CreateDescriptorHeap(&dh,IID_PPV_ARGS(&heap)));
        auto cpu=heap->GetCPUDescriptorHandleForHeapStart();
        for(unsigned i=0;i<3;i++){
            D3D12_HEAP_PROPERTIES hp={};hp.Type=D3D12_HEAP_TYPE_DEFAULT;hp.CreationNodeMask=hp.VisibleNodeMask=1;
            D3D12_RESOURCE_DESC d={};d.Dimension=D3D12_RESOURCE_DIMENSION_TEXTURE2D;d.Format=DXGI_FORMAT_R16G16B16A16_FLOAT;
            d.Width=i==2?(p.w+1)/2:p.w;d.Height=i==2?(p.h+1)/2:p.h;d.DepthOrArraySize=d.MipLevels=1;d.SampleDesc.Count=1;
            d.Flags=D3D12_RESOURCE_FLAG_ALLOW_SIMULTANEOUS_ACCESS|D3D12_RESOURCE_FLAG_ALLOW_RENDER_TARGET;
            if(i==2)d.Flags|=D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS;
            check(device->CreateCommittedResource(&hp,D3D12_HEAP_FLAG_SHARED,&d,D3D12_RESOURCE_STATE_COMMON,nullptr,IID_PPV_ARGS(&textures[i])));
            Handle handle;
            check(device->CreateSharedHandle(textures[i].Get(),nullptr,GENERIC_ALL,nullptr,&handle.value));
            ComPtr<ID3D11Resource> sharedResource;
            check(dev11->OpenSharedResource1(handle.value,IID_PPV_ARGS(&sharedResource)));
            check(sharedResource.As(&imported[i]));
            if(i==2)device->CreateUnorderedAccessView(textures[i].Get(),nullptr,nullptr,cpu);
            else device->CreateShaderResourceView(textures[i].Get(),nullptr,cpu);
            cpu.ptr+=device->GetDescriptorHandleIncrementSize(dh.Type);
        }
        check(gpu->CreateShaderResourceView(imported[2].Get(),nullptr,&output));
    }
    ~Bridge(){
        if(!serial||fence->GetCompletedValue()>=serial)return;
        ctx11->Flush();
        Handle done;done.value=CreateEventW(nullptr,FALSE,FALSE,nullptr);
        if(done.value&&SUCCEEDED(fence->SetEventOnCompletion(serial,done.value)))WaitForSingleObject(done.value,5000);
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
    void build(Geometry geometry,Vec eye,Report& report){
        const auto sq=[](float x){return x*x;};
        if(scene&&scene->owner==geometry.owner&&sq(eye.x-scene->centre.x)+sq(eye.y-scene->centre.y)+sq(eye.z-scene->centre.z)<64)return;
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
    ID3D11ShaderResourceView* draw(ID3D11Resource** source,const Params& p,Geometry geo,Report& report){
        auto& slot=slots[cursor];
        if(fence->GetCompletedValue()<slot.serial)return nullptr;
        check(slot.alloc->Reset());check(cmd->Reset(slot.alloc.Get(),nullptr));
        if(ray&&(p.flags&Rays)&&geo.owner)build(geo,p.eye,report);
        else scene.reset();
        slot.scene=scene;
        const bool trace=scene&&scene->count;
        cmd->SetPipelineState(trace?ray.Get():pipeline.Get());
        cmd->SetComputeRootSignature(root.Get());
        cmd->SetDescriptorHeaps(1,heap.GetAddressOf());
        cmd->SetComputeRoot32BitConstants(0,sizeof(Params)/4,&p,0);
        cmd->SetComputeRootDescriptorTable(1,heap->GetGPUDescriptorHandleForHeapStart());
        if(trace)cmd->SetComputeRootShaderResourceView(2,scene->top->GetGPUVirtualAddress());
        // Simultaneous-access resources promote from COMMON at dispatch and
        // decay at ExecuteCommandLists boundaries. Both queues share one fence.
        cmd->Dispatch((p.w+15)/16,(p.h+15)/16,1);
        check(cmd->Close());
        for(int i=0;i<2;i++)ctx11->CopyResource(imported[i].Get(),source[i]);
        check(ctx11->Signal(shared.Get(),serial+1));ctx11->Flush();
        check(queue->Wait(fence.Get(),serial+1));
        ID3D12CommandList* list[]={cmd.Get()};queue->ExecuteCommandLists(1,list);
        check(queue->Signal(fence.Get(),serial+2));serial+=2;slot.serial=serial;
        check(ctx11->Wait(shared.Get(),serial));
        cursor=(cursor+1)%3;
        report.triangles=trace?scene->count:0;
        report.active=Direct12|(trace?(p.flags&Rays):0);
        if(!trace&&(p.flags&Rays))report.error=ray?-3:-2;
        return output.Get();
    }
};
static std::unique_ptr<Bridge> bridge;
static std::unique_ptr<Raster> raster;
static unsigned width=0,height=0;
static HRESULT failed=S_OK;
void release(){
    bridge.reset();raster.reset();width=height=0;failed=S_OK;publish({});
}
ID3D11ShaderResourceView* compute(ID3D11Device* dev,ID3D11DeviceContext* ctx,ID3D11ShaderResourceView* pos,
    ID3D11ShaderResourceView* light,const Params& p,Geometry geometry){
    if(p.w!=width||p.h!=height){release();width=p.w;height=p.h;}
    Report report=status();report.active=report.triangles=0;report.error=0;
    ID3D11ShaderResourceView* output=nullptr;
    const bool lighting=(p.flags&(Reflection|Contact))||((p.flags&Direct12)&&(p.flags&Rays));
    if(!(p.flags&Direct12)||!lighting){bridge.reset();failed=S_OK;}
    if(!pos||!light||!lighting){raster.reset();report.active=p.flags&Hdr;publish(report);return nullptr;}
    ID3D11ShaderResourceView* inputs[]={pos,light};
    ComPtr<ID3D11Resource> resources[2];
    ID3D11Resource* src[2]={};
    for(unsigned i=0;i<2;i++){
        inputs[i]->GetResource(&resources[i]);
        ComPtr<ID3D11Texture2D> tex;
        D3D11_TEXTURE2D_DESC d={};
        if(SUCCEEDED(resources[i].As(&tex)))tex->GetDesc(&d);
        if(d.Width!=p.w||d.Height!=p.h||d.Format!=DXGI_FORMAT_R16G16B16A16_FLOAT||d.SampleDesc.Count!=1||d.MipLevels!=1){
            report.active=p.flags&Hdr;report.error=-4;publish(report);return nullptr;
        }
        src[i]=resources[i].Get();
    }
    if((p.flags&Direct12)&&SUCCEEDED(failed)){
        try{
            if(!bridge)bridge=std::make_unique<Bridge>(dev,ctx,p);
            output=bridge->draw(src,p,geometry,report);
        }catch(HRESULT error){failed=error;bridge.reset();}
        catch(...){failed=E_FAIL;bridge.reset();}
    }
    if(!output){
        if(p.flags&Direct12)report.error=FAILED(failed)?int(failed):-5;
        try{
            if(!(p.flags&(Reflection|Contact))){report.active=p.flags&Hdr;publish(report);return nullptr;}
            if(!raster)raster=std::make_unique<Raster>(dev,p);
            output=raster->draw(ctx,inputs,p);
        }catch(...){report.error=-6;}
    }
    if(output){report.active|=p.flags&Reflection;++report.dispatches;}
    report.active|=p.flags&Hdr;
    publish(report);
    return output;
}
}
