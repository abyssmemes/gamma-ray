#define NOMINMAX
#include "GammaLightR4.h"
#include "GammaFrame12.h"
#include <string>
#include <unordered_map>
#include <d3d11_4.h>
#include <d3d12.h>
#include <d3d11on12.h>
#include <wrl/client.h>
#include <algorithm>
#include <cmath>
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
    Resource textures[4];
    ComPtr<ID3D11Texture2D> imported[4];
    ComPtr<ID3D11ShaderResourceView> water;
    ComPtr<ID3D11ShaderResourceView> output;
    struct Slot {
        ComPtr<ID3D12CommandAllocator> alloc;
        UINT64 serial=0;
        std::shared_ptr<Accel> scene;
    } slots[3];
    unsigned cursor=0;
    UINT64 serial=0;
    std::shared_ptr<Accel> scene;
    // Native colour/depth targets. Only the resolved FP16 output crosses back to R4.
    ComPtr<ID3D12PipelineState> capturePSO,resolvePSO;
    ComPtr<ID3D12DescriptorHeap> rtvs,dsv;
    Resource atlas,depth,raw,history[2];
    Params last{};
    Vec centre{};
    UINT age=0,write=0;
    bool valid=false,hasProbe=false;
    unsigned lastMode=0;
    void* lastOwner=nullptr;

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
    void setupGraphics(const Params& p){
        D3D12_DESCRIPTOR_HEAP_DESC handles={D3D12_DESCRIPTOR_HEAP_TYPE_RTV,4};
        check(device->CreateDescriptorHeap(&handles,IID_PPV_ARGS(&rtvs)));
        handles.Type=D3D12_DESCRIPTOR_HEAP_TYPE_DSV;handles.NumDescriptors=1;
        check(device->CreateDescriptorHeap(&handles,IID_PPV_ARGS(&dsv)));
        auto make=[&](Resource& out,UINT w,UINT h,D3D12_RESOURCE_FLAGS usage,D3D12_RESOURCE_STATES initial){
            D3D12_HEAP_PROPERTIES hp={};hp.Type=D3D12_HEAP_TYPE_DEFAULT;hp.CreationNodeMask=hp.VisibleNodeMask=1;
            D3D12_RESOURCE_DESC d={};
            d.Dimension=D3D12_RESOURCE_DIMENSION_TEXTURE2D;d.MipLevels=d.DepthOrArraySize=1;
            d.SampleDesc.Count=1;d.Width=w;d.Height=h;d.Flags=usage;
            d.Format=usage==D3D12_RESOURCE_FLAG_ALLOW_DEPTH_STENCIL?DXGI_FORMAT_D32_FLOAT:DXGI_FORMAT_R16G16B16A16_FLOAT;
            check(device->CreateCommittedResource(&hp,D3D12_HEAP_FLAG_NONE,&d,initial,nullptr,IID_PPV_ARGS(&out)));
        };
        const UINT w=(p.w+1)/2,h=(p.h+1)/2;
        make(atlas,384,256,D3D12_RESOURCE_FLAG_ALLOW_RENDER_TARGET,D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE);
        make(depth,384,256,D3D12_RESOURCE_FLAG_ALLOW_DEPTH_STENCIL,D3D12_RESOURCE_STATE_DEPTH_WRITE);
        make(raw,w,h,D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS,D3D12_RESOURCE_STATE_UNORDERED_ACCESS);
        device->CreateDepthStencilView(depth.Get(),nullptr,dsv->GetCPUDescriptorHandleForHeapStart());
        device->CreateRenderTargetView(atlas.Get(),nullptr,rtv(0));
        device->CreateRenderTargetView(textures[2].Get(),nullptr,rtv(1));
        auto view=[&](unsigned i){
            auto h=heap->GetCPUDescriptorHandleForHeapStart();
            h.ptr+=i*device->GetDescriptorHandleIncrementSize(D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV);
            return h;
        };
        device->CreateUnorderedAccessView(raw.Get(),nullptr,nullptr,view(2));
        device->CreateShaderResourceView(atlas.Get(),nullptr,view(3));
        device->CreateShaderResourceView(raw.Get(),nullptr,view(4));
        for(unsigned i=0;i<2;i++){
            make(history[i],w,h,D3D12_RESOURCE_FLAG_ALLOW_RENDER_TARGET,D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE);
            device->CreateRenderTargetView(history[i].Get(),nullptr,rtv(2+i));
            device->CreateShaderResourceView(history[i].Get(),nullptr,view(5+i));
        }
        D3D12_GRAPHICS_PIPELINE_STATE_DESC pipelineDesc={};
        auto& g=pipelineDesc;
        g.pRootSignature=root.Get();g.SampleMask=UINT_MAX;g.SampleDesc.Count=1;
        g.RasterizerState.FillMode=D3D12_FILL_MODE_SOLID;
        g.RasterizerState.CullMode=D3D12_CULL_MODE_NONE;g.RasterizerState.DepthClipEnable=TRUE;
        g.PrimitiveTopologyType=D3D12_PRIMITIVE_TOPOLOGY_TYPE_TRIANGLE;
        g.BlendState.RenderTarget[0].RenderTargetWriteMask=D3D12_COLOR_WRITE_ENABLE_ALL;
        g.VS={code::probeVS,sizeof(code::probeVS)};g.PS={code::probePS,sizeof(code::probePS)};
        g.NumRenderTargets=1;g.RTVFormats[0]=DXGI_FORMAT_R16G16B16A16_FLOAT;
        g.DepthStencilState.DepthEnable=TRUE;g.DepthStencilState.DepthFunc=D3D12_COMPARISON_FUNC_LESS;
        g.DepthStencilState.DepthWriteMask=D3D12_DEPTH_WRITE_MASK_ALL;g.DSVFormat=DXGI_FORMAT_D32_FLOAT;
        check(device->CreateGraphicsPipelineState(&g,IID_PPV_ARGS(&capturePSO)));
        g.VS={code::resolveVS,sizeof(code::resolveVS)};g.PS={code::resolvePS,sizeof(code::resolvePS)};
        g.NumRenderTargets=2;g.RTVFormats[1]=g.RTVFormats[0];
        g.DepthStencilState.DepthEnable=FALSE;g.DepthStencilState.DepthWriteMask=D3D12_DEPTH_WRITE_MASK_ZERO;
        g.DSVFormat=DXGI_FORMAT_UNKNOWN;
        check(device->CreateGraphicsPipelineState(&g,IID_PPV_ARGS(&resolvePSO)));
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
    void capture(const Params& p,Report& report){
        transition(atlas,D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE,D3D12_RESOURCE_STATE_RENDER_TARGET);
        auto colour=rtv(0),z=dsv->GetCPUDescriptorHandleForHeapStart();
        const float empty[4]={};
        cmd->OMSetRenderTargets(1,&colour,FALSE,&z);
        cmd->ClearRenderTargetView(colour,empty,0,nullptr);
        cmd->ClearDepthStencilView(z,D3D12_CLEAR_FLAG_DEPTH,1,0,0,nullptr);
        cmd->SetPipelineState(capturePSO.Get());
        cmd->SetGraphicsRootShaderResourceView(3,scene->vertices->GetGPUVirtualAddress());
        centre=p.eye;centre.w=0;
        for(unsigned i=0;i<6;i++){
            Vec face=centre;face.w=float(i);
            cmd->SetGraphicsRoot32BitConstants(5,4,&face,0);
            viewport(128*(i%3),128*(i/3),128,128);
            cmd->DrawInstanced(scene->count*3,1,0,0);
        }
        cmd->OMSetRenderTargets(0,nullptr,FALSE,nullptr);
        transition(atlas,D3D12_RESOURCE_STATE_RENDER_TARGET,D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE);
        age=0;hasProbe=true;report.probeDraws+=6;
    }
    void resolve(const Params& p,void* owner,unsigned mode,Report& report){
        transition(raw,D3D12_RESOURCE_STATE_UNORDERED_ACCESS,D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE);
        transition(history[write],D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE,D3D12_RESOURCE_STATE_RENDER_TARGET);
        transition(textures[2],D3D12_RESOURCE_STATE_COMMON,D3D12_RESOURCE_STATE_RENDER_TARGET);
        auto f=p.forward,g=last.forward;
        bool reuse=valid&&owner==lastOwner&&last.flags==p.flags&&last.quality==p.quality&&mode==lastMode&&
            f.x*g.x+f.y*g.y+f.z*g.z>.86f&&distance2(last.eye,p.eye)<4&&
            std::abs(last.up.w-p.up.w)<.06f&&std::abs(last.right.w-p.right.w)<.08f&&
            distance2(last.light,p.light)<.04f&&distance2(last.sun,p.sun)<.01f&&std::abs(last.eye.w-p.eye.w)<.1f;
        Vec prior[]={last.right,last.up,last.forward,last.eye};
        prior[3].w=reuse?.01f*float((p.flags>>23)&127):0.f;
        cmd->SetPipelineState(resolvePSO.Get());
        cmd->SetGraphicsRoot32BitConstants(6,16,prior,0);
        cmd->SetGraphicsRootDescriptorTable(7,gpuAt(4));
        cmd->SetGraphicsRootDescriptorTable(8,gpuAt(5+(write^1)));
        D3D12_CPU_DESCRIPTOR_HANDLE targets[]={rtv(1),rtv(2+write)};
        cmd->OMSetRenderTargets(2,targets,FALSE,nullptr);
        viewport(0,0,(p.w+1)/2,(p.h+1)/2);
        cmd->DrawInstanced(3,1,0,0);
        cmd->OMSetRenderTargets(0,nullptr,FALSE,nullptr);
        transition(textures[2],D3D12_RESOURCE_STATE_RENDER_TARGET,D3D12_RESOURCE_STATE_COMMON);
        transition(history[write],D3D12_RESOURCE_STATE_RENDER_TARGET,D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE);
        transition(raw,D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE,D3D12_RESOURCE_STATE_UNORDERED_ACCESS);
        valid=true;last=p;lastMode=mode;lastOwner=owner;write^=1;
        report.history=prior[3].w>0;
        ++report.resolves;
    }
    PFN_D3D12_SERIALIZE_ROOT_SIGNATURE serialize=nullptr;
    Bridge(ID3D11Device* gpu,ID3D11DeviceContext* context,const Params& p,bool standalone=false,ID3D12CommandQueue* direct=nullptr){
        static HMODULE library=LoadLibraryExW(L"d3d12.dll",nullptr,LOAD_LIBRARY_SEARCH_SYSTEM32);
        if(!library||sizeof(code::lighting12)<4)throw E_NOINTERFACE;
        const auto create=reinterpret_cast<PFN_D3D12_CREATE_DEVICE>(GetProcAddress(library,"D3D12CreateDevice"));
        serialize=reinterpret_cast<PFN_D3D12_SERIALIZE_ROOT_SIGNATURE>(GetProcAddress(library,"D3D12SerializeRootSignature"));
        if(!create||!serialize)throw E_NOINTERFACE;
        D3D12_COMMAND_QUEUE_DESC q={};q.Type=D3D12_COMMAND_LIST_TYPE_DIRECT;
        if(standalone&&direct){
            if(direct->GetDesc().Type!=q.Type)throw E_INVALIDARG;
            check(direct->GetDevice(IID_PPV_ARGS(&device)));
            queue=direct;
        }else{
            if(!gpu||(!standalone&&!context))throw E_INVALIDARG;
            ComPtr<IDXGIDevice> dx;ComPtr<IDXGIAdapter> adapter;
            check(gpu->QueryInterface(IID_PPV_ARGS(&dx)));check(dx->GetAdapter(&adapter));
            if(!standalone){
                check(gpu->QueryInterface(IID_PPV_ARGS(&dev11)));check(context->QueryInterface(IID_PPV_ARGS(&ctx11)));
            }
            check(create(adapter.Get(),D3D_FEATURE_LEVEL_11_0,IID_PPV_ARGS(&device)));
            check(device->CreateCommandQueue(&q,IID_PPV_ARGS(&queue)));
        }
        for(auto& s:slots)check(device->CreateCommandAllocator(q.Type,IID_PPV_ARGS(&s.alloc)));
        check(device->CreateCommandList(0,q.Type,slots[0].alloc.Get(),nullptr,IID_PPV_ARGS(&cmd)));
        check(cmd->Close());
        check(device->CreateFence(0,standalone?D3D12_FENCE_FLAG_NONE:D3D12_FENCE_FLAG_SHARED,IID_PPV_ARGS(&fence)));
        if(standalone)return;
        Handle h;
        check(device->CreateSharedHandle(fence.Get(),nullptr,GENERIC_ALL,nullptr,&h.value));
        check(dev11->OpenSharedFence(h.value,IID_PPV_ARGS(&shared)));
        D3D12_DESCRIPTOR_RANGE ranges[]={{D3D12_DESCRIPTOR_RANGE_TYPE_SRV,2,0,0,0},{D3D12_DESCRIPTOR_RANGE_TYPE_UAV,1,0,0,2}};
        D3D12_ROOT_PARAMETER params[10]={};
        params[0].ParameterType=D3D12_ROOT_PARAMETER_TYPE_32BIT_CONSTANTS;params[0].Constants={0,0,sizeof(Params)/4};
        params[1].ParameterType=D3D12_ROOT_PARAMETER_TYPE_DESCRIPTOR_TABLE;params[1].DescriptorTable={2,ranges};
        params[2].ParameterType=D3D12_ROOT_PARAMETER_TYPE_SRV;params[2].Descriptor={2,0};
        params[3].ParameterType=D3D12_ROOT_PARAMETER_TYPE_SRV;params[3].Descriptor={3,0};
        D3D12_DESCRIPTOR_RANGE views[3]={};
        for(unsigned i=0;i<3;i++){
            unsigned index=i==0?4:6+i;
            views[i]={D3D12_DESCRIPTOR_RANGE_TYPE_SRV,1,4+i,0,0};
            params[index].ParameterType=D3D12_ROOT_PARAMETER_TYPE_DESCRIPTOR_TABLE;
            params[index].DescriptorTable={1,&views[i]};
        }
        params[5].ParameterType=D3D12_ROOT_PARAMETER_TYPE_32BIT_CONSTANTS;params[5].Constants={1,0,4};
        params[6].ParameterType=D3D12_ROOT_PARAMETER_TYPE_32BIT_CONSTANTS;params[6].Constants={2,0,16};
        D3D12_DESCRIPTOR_RANGE waves={D3D12_DESCRIPTOR_RANGE_TYPE_UAV,1,1,0,0};
        params[9].ParameterType=D3D12_ROOT_PARAMETER_TYPE_DESCRIPTOR_TABLE;params[9].DescriptorTable={1,&waves};
        D3D12_ROOT_SIGNATURE_DESC desc={};desc.NumParameters=10;desc.pParameters=params;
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
        D3D12_DESCRIPTOR_HEAP_DESC dh={D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV,9,D3D12_DESCRIPTOR_HEAP_FLAG_SHADER_VISIBLE,0};
        check(device->CreateDescriptorHeap(&dh,IID_PPV_ARGS(&heap)));
        auto cpu=heap->GetCPUDescriptorHandleForHeapStart();
        for(unsigned i=0;i<3;i++){
            D3D12_HEAP_PROPERTIES hp={};hp.Type=D3D12_HEAP_TYPE_DEFAULT;hp.CreationNodeMask=hp.VisibleNodeMask=1;
            D3D12_RESOURCE_DESC d={};d.Dimension=D3D12_RESOURCE_DIMENSION_TEXTURE2D;d.Format=DXGI_FORMAT_R16G16B16A16_FLOAT;
            d.Width=i==2?(p.w+1)/2:p.w;d.Height=i==2?(p.h+1)/2:p.h;d.DepthOrArraySize=d.MipLevels=1;d.SampleDesc.Count=1;
            d.Flags=D3D12_RESOURCE_FLAG_ALLOW_SIMULTANEOUS_ACCESS|D3D12_RESOURCE_FLAG_ALLOW_RENDER_TARGET;

            check(device->CreateCommittedResource(&hp,D3D12_HEAP_FLAG_SHARED,&d,D3D12_RESOURCE_STATE_COMMON,nullptr,IID_PPV_ARGS(&textures[i])));
            Handle handle;
            check(device->CreateSharedHandle(textures[i].Get(),nullptr,GENERIC_ALL,nullptr,&handle.value));
            ComPtr<ID3D11Resource> sharedResource;
            check(dev11->OpenSharedResource1(handle.value,IID_PPV_ARGS(&sharedResource)));
            check(sharedResource.As(&imported[i]));
            if(i<2)device->CreateShaderResourceView(textures[i].Get(),nullptr,cpu);
            cpu.ptr+=device->GetDescriptorHandleIncrementSize(dh.Type);
        }
        check(gpu->CreateShaderResourceView(imported[2].Get(),nullptr,&output));
        setupGraphics(p);
        // A null UAV keeps the optional water path allocation-free on dry levels.
        D3D12_UNORDERED_ACCESS_VIEW_DESC nullView={};
        nullView.Format=DXGI_FORMAT_R16G16B16A16_FLOAT;
        nullView.ViewDimension=D3D12_UAV_DIMENSION_TEXTURE2D;
        device->CreateUnorderedAccessView(nullptr,nullptr,&nullView,waterSlot(7));
    }
    D3D12_CPU_DESCRIPTOR_HANDLE waterSlot(unsigned index)const{
        auto h=heap->GetCPUDescriptorHandleForHeapStart();
        h.ptr+=index*device->GetDescriptorHandleIncrementSize(D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV);
        return h;
    }
    void prepareWater(){
        auto d=textures[2]->GetDesc();
        d.Flags|=D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS;
        D3D12_HEAP_PROPERTIES hp={};hp.Type=D3D12_HEAP_TYPE_DEFAULT;hp.CreationNodeMask=hp.VisibleNodeMask=1;
        check(device->CreateCommittedResource(&hp,D3D12_HEAP_FLAG_SHARED,&d,D3D12_RESOURCE_STATE_COMMON,nullptr,IID_PPV_ARGS(&textures[3])));
        Handle h;
        check(device->CreateSharedHandle(textures[3].Get(),nullptr,GENERIC_ALL,nullptr,&h.value));
        check(dev11->OpenSharedResource1(h.value,IID_PPV_ARGS(&imported[3])));
        check(dev11->CreateShaderResourceView(imported[3].Get(),nullptr,&water));
        device->CreateUnorderedAccessView(textures[3].Get(),nullptr,nullptr,waterSlot(8));
    }
    ~Bridge(){
        if(!serial||fence->GetCompletedValue()>=serial)return;
        if(ctx11)ctx11->Flush();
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
    ID3D11ShaderResourceView* draw(ID3D11Resource** source,const Params& p,Geometry geo,Report& report){
        auto& slot=slots[cursor];
        if(fence->GetCompletedValue()<slot.serial){valid=false;return nullptr;}
        check(slot.alloc->Reset());check(cmd->Reset(slot.alloc.Get(),nullptr));
        const bool rays=ray&&(p.flags&Rays);
        const bool probe=(p.flags&Probe)&&(p.flags&(Reflection|Bounce));
        if((rays||probe)&&geo.owner&&geo.read)build(geo,p.eye,rays,report);
        else {scene.reset();hasProbe=false;}
        slot.scene=scene;
        const bool trace=rays&&scene&&scene->count&&scene->top;
        const bool useProbe=probe&&scene&&scene->count;
        Params active=p;
        if(!useProbe)active.flags&=~Probe;
        const bool wetPlane=(p.flags&Water)&&(p.flags&Reflection)&&(useProbe||(trace&&(p.flags&Mirror)));
        if(!wetPlane)active.flags&=~Water;
        if(wetPlane&&!water)prepareWater();
        cmd->SetDescriptorHeaps(1,heap.GetAddressOf());
        cmd->SetGraphicsRootSignature(root.Get());
        cmd->SetGraphicsRoot32BitConstants(0,sizeof(Params)/4,&active,0);
        cmd->SetGraphicsRootDescriptorTable(1,gpuAt(0));
        cmd->IASetPrimitiveTopology(D3D_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
        if(useProbe&&(!hasProbe||++age>=30||distance2(centre,p.eye)>4||distance2(last.light,p.light)>.04f))
            capture(p,report);
        if(!useProbe)hasProbe=false;
        cmd->SetPipelineState(trace?ray.Get():pipeline.Get());
        cmd->SetComputeRootSignature(root.Get());
        cmd->SetComputeRoot32BitConstants(0,sizeof(Params)/4,&active,0);
        cmd->SetComputeRootDescriptorTable(1,gpuAt(0));
        cmd->SetComputeRootDescriptorTable(4,gpuAt(3));
        cmd->SetComputeRootDescriptorTable(9,gpuAt(water?8:7));
        cmd->SetComputeRoot32BitConstants(5,4,&centre,0);
        if(trace){
            cmd->SetComputeRootShaderResourceView(2,scene->top->GetGPUVirtualAddress());
            cmd->SetComputeRootShaderResourceView(3,scene->vertices->GetGPUVirtualAddress());
        }
        // Simultaneous-access resources promote from COMMON at dispatch and
        // decay at ExecuteCommandLists boundaries. Both queues share one fence.
        cmd->Dispatch((p.w+15)/16,(p.h+15)/16,1);
        const unsigned transport=(useProbe?1u:0u)|((trace&&(p.flags&Bounce)&&(p.flags&Second))?2u:0u);
        resolve(active,geo.owner,transport|(trace?4u:0u),report);
        check(cmd->Close());
        for(int i=0;i<2;i++)ctx11->CopyResource(imported[i].Get(),source[i]);
        check(ctx11->Signal(shared.Get(),serial+1));ctx11->Flush();
        check(queue->Wait(fence.Get(),serial+1));
        ID3D12CommandList* list[]={cmd.Get()};queue->ExecuteCommandLists(1,list);
        check(queue->Signal(fence.Get(),serial+2));serial+=2;slot.serial=serial;
        check(ctx11->Wait(shared.Get(),serial));
        cursor=(cursor+1)%3;
        report.triangles=scene?scene->count:0;
        report.transport=transport|(wetPlane?4u:0u);
        report.active=Direct12|(trace?(p.flags&Rays):0);
        if(!trace&&(p.flags&Rays))report.error=ray?-3:-2;
        return output.Get();
    }
};
static std::unique_ptr<Bridge> bridge;
ID3D11ShaderResourceView* waterView(){
    return bridge&&(status().transport&4)?bridge->water.Get():nullptr;
}
static std::unique_ptr<Raster> raster;
static unsigned width=0,height=0;
static HRESULT failed=S_OK;
void release(){
    bridge.reset();raster.reset();width=height=0;failed=S_OK;publish({});
}
ID3D11ShaderResourceView* compute(ID3D11Device* dev,ID3D11DeviceContext* ctx,ID3D11ShaderResourceView* pos,
    ID3D11ShaderResourceView* light,const Params& p,Geometry geometry){
    if(p.w!=width||p.h!=height){release();width=p.w;height=p.h;}
    Report report=status();report.transport=report.history=report.active=report.triangles=0;report.error=0;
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

#include "GammaFrame12.inl"

HRESULT GammaRasterOnHost(void* raw,ID3D11Device** device,ID3D11DeviceContext** context,D3D_FEATURE_LEVEL* level){
    static HMODULE module=LoadLibraryExW(L"d3d11.dll",nullptr,LOAD_LIBRARY_SEARCH_SYSTEM32);
    auto create=module?reinterpret_cast<decltype(&D3D11On12CreateDevice)>(GetProcAddress(module,"D3D11On12CreateDevice")):nullptr;
    if(!create||!raw)return E_NOINTERFACE;
    auto* queue=static_cast<ID3D12CommandQueue*>(raw);
    if(queue->GetDesc().Type!=D3D12_COMMAND_LIST_TYPE_DIRECT)return E_INVALIDARG;
    Microsoft::WRL::ComPtr<ID3D12Device> gpu;
    auto hr=queue->GetDevice(IID_PPV_ARGS(&gpu));
    if(FAILED(hr))return hr;
    IUnknown* queues[]={queue};
    D3D_FEATURE_LEVEL requested=D3D_FEATURE_LEVEL_11_0;
    Microsoft::WRL::ComPtr<ID3D11Device> raster;
    Microsoft::WRL::ComPtr<ID3D11DeviceContext> commands;
    hr=create(gpu.Get(),D3D11_CREATE_DEVICE_BGRA_SUPPORT,&requested,1,queues,1,0,&raster,&commands,level);
    if(FAILED(hr))return hr;
    *device=raster.Detach();*context=commands.Detach();
    return S_OK;
}
