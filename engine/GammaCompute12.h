#pragma once
// Experimental Horizon compute path. Kept out of the DX11 executable.
// A dispatch is synchronous only at the explicit validation readback.
#include <windows.h>
#include <d3d12.h>
#include <dxgi1_6.h>
#include <wrl/client.h>
#include <cstdio>
#include <cstring>
#include <stdexcept>
namespace GammaCompute12 {
using Microsoft::WRL::ComPtr;
inline void require(HRESULT result){
    if(FAILED(result)){
        std::fprintf(stderr,"D3D12 HRESULT %08x\n",unsigned(result));
        throw std::runtime_error("D3D12 compute");
    }
}
class GridPass {
    ComPtr<ID3D12Device> dev;
    ComPtr<ID3D12CommandQueue> queue;
    ComPtr<ID3D12CommandAllocator> allocator;
    ComPtr<ID3D12GraphicsCommandList> list;
    ComPtr<ID3D12RootSignature> root;
    ComPtr<ID3D12PipelineState> pipeline;
    ComPtr<ID3D12Resource> upload,output,read;
    ComPtr<ID3D12Fence> fence;
    HANDLE event=nullptr;
    UINT64 serial=0;
    UINT inputSize,outputSize;
    ComPtr<ID3D12Resource> buffer(UINT size,D3D12_HEAP_TYPE type,D3D12_RESOURCE_STATES state,bool writable=false){
        D3D12_HEAP_PROPERTIES heap{};heap.Type=type;
        heap.CreationNodeMask=heap.VisibleNodeMask=1;
        D3D12_RESOURCE_DESC d{};d.Dimension=D3D12_RESOURCE_DIMENSION_BUFFER;
        d.Width=size;d.Height=d.DepthOrArraySize=d.MipLevels=d.SampleDesc.Count=1;
        d.Layout=D3D12_TEXTURE_LAYOUT_ROW_MAJOR;
        if(writable)d.Flags=D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS;
        ComPtr<ID3D12Resource> r;
        require(dev->CreateCommittedResource(&heap,D3D12_HEAP_FLAG_NONE,&d,state,nullptr,IID_PPV_ARGS(&r)));
        return r;
    }
    void transition(D3D12_RESOURCE_STATES from,D3D12_RESOURCE_STATES to){
        D3D12_RESOURCE_BARRIER b{};
        b.Type=D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;
        b.Transition={output.Get(),D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES,from,to};
        list->ResourceBarrier(1,&b);
    }
public:
    GridPass(const GridPass&)=delete;
    GridPass& operator=(const GridPass&)=delete;
    GridPass(IDXGIAdapter* adapter,const void* shader,SIZE_T length,UINT inBytes,UINT outBytes)
        :inputSize(inBytes),outputSize(outBytes){
        require(D3D12CreateDevice(adapter,D3D_FEATURE_LEVEL_11_0,IID_PPV_ARGS(&dev)));
        D3D12_FEATURE_DATA_D3D12_OPTIONS6 rates{};
        if(SUCCEEDED(dev->CheckFeatureSupport(D3D12_FEATURE_D3D12_OPTIONS6,&rates,sizeof rates)))
            std::printf("VRS tier %u, tile %u px, extra rates %d\n",unsigned(rates.VariableShadingRateTier),
                        rates.ShadingRateImageTileSize,rates.AdditionalShadingRatesSupported);
        else std::puts("VRS information unavailable");
        D3D12_COMMAND_QUEUE_DESC q{};q.Type=D3D12_COMMAND_LIST_TYPE_COMPUTE;
        require(dev->CreateCommandQueue(&q,IID_PPV_ARGS(&queue)));
        require(dev->CreateCommandAllocator(q.Type,IID_PPV_ARGS(&allocator)));
        D3D12_ROOT_PARAMETER params[2]{};
        params[0].ParameterType=D3D12_ROOT_PARAMETER_TYPE_CBV;
        params[1].ParameterType=D3D12_ROOT_PARAMETER_TYPE_UAV;
        for(auto& p:params){p.Descriptor={7,0};p.ShaderVisibility=D3D12_SHADER_VISIBILITY_ALL;}
        D3D12_ROOT_SIGNATURE_DESC desc{};desc.NumParameters=2;desc.pParameters=params;
        ComPtr<ID3DBlob> blob;
        require(D3D12SerializeRootSignature(&desc,D3D_ROOT_SIGNATURE_VERSION_1,&blob,nullptr));
        require(dev->CreateRootSignature(0,blob->GetBufferPointer(),blob->GetBufferSize(),IID_PPV_ARGS(&root)));
        D3D12_COMPUTE_PIPELINE_STATE_DESC pso{};pso.pRootSignature=root.Get();
        pso.CS={shader,length};
        require(dev->CreateComputePipelineState(&pso,IID_PPV_ARGS(&pipeline)));
        require(dev->CreateCommandList(0,q.Type,allocator.Get(),pipeline.Get(),IID_PPV_ARGS(&list)));
        require(list->Close());
        upload=buffer((inputSize+255u)&~255u,D3D12_HEAP_TYPE_UPLOAD,D3D12_RESOURCE_STATE_GENERIC_READ);
        output=buffer(outputSize,D3D12_HEAP_TYPE_DEFAULT,D3D12_RESOURCE_STATE_UNORDERED_ACCESS,true);
        read=buffer(outputSize,D3D12_HEAP_TYPE_READBACK,D3D12_RESOURCE_STATE_COPY_DEST);
        require(dev->CreateFence(0,D3D12_FENCE_FLAG_NONE,IID_PPV_ARGS(&fence)));
        event=CreateEventW(nullptr,FALSE,FALSE,nullptr);
        if(!event)throw std::runtime_error("DX12 event creation");
    }
    ID3D12Device* device()const{return dev.Get();}
    ~GridPass(){if(event)CloseHandle(event);}
    void dispatch(const void* input,void* result,UINT groups){
        void* data=nullptr;
        D3D12_RANGE empty{0,0};
        require(upload->Map(0,&empty,&data));
        std::memcpy(data,input,inputSize);upload->Unmap(0,nullptr);
        require(allocator->Reset());
        require(list->Reset(allocator.Get(),pipeline.Get()));
        list->SetComputeRootSignature(root.Get());
        list->SetComputeRootConstantBufferView(0,upload->GetGPUVirtualAddress());
        list->SetComputeRootUnorderedAccessView(1,output->GetGPUVirtualAddress());
        list->Dispatch(groups,1,1);
        transition(D3D12_RESOURCE_STATE_UNORDERED_ACCESS,D3D12_RESOURCE_STATE_COPY_SOURCE);
        list->CopyResource(read.Get(),output.Get());
        transition(D3D12_RESOURCE_STATE_COPY_SOURCE,D3D12_RESOURCE_STATE_UNORDERED_ACCESS);
        require(list->Close());
        ID3D12CommandList* work[]={list.Get()};
        queue->ExecuteCommandLists(1,work);
        require(queue->Signal(fence.Get(),++serial));
        require(fence->SetEventOnCompletion(serial,event));
        if(WaitForSingleObject(event,10000)!=WAIT_OBJECT_0)throw std::runtime_error("DX12 fence timeout");
        require(dev->GetDeviceRemovedReason());
        D3D12_RANGE range{0,outputSize};
        require(read->Map(0,&range,&data));
        std::memcpy(result,data,outputSize);read->Unmap(0,&empty);
    }
};
}
