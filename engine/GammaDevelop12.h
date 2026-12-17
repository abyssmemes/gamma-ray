#pragma once
#include "GammaBackend12.h"
#include <d3dcompiler.h>
#include <string>
#include <cstring>
#include <cmath>

namespace Gamma12 {
// Native final HDR -> LDR pass, using the same HLSL as the DX11 path.
// Eight input slots, one rate image and two constants per in-flight frame.
// The rate image itself stays on a single ordered queue.
struct Develop {
    static constexpr UINT inputsCount=8,descriptors=inputsCount+1,constantBytes=8192,weatherOffset=512;
    Backend& b;
    ComPtr<ID3D12RootSignature> root;
    ComPtr<ID3D12PipelineState> graphics,compute,lensPass,lensRates;
    ComPtr<ID3D12DescriptorHeap> resources,targets;
    ComPtr<ID3D12Resource> parameters,rates;
    ComPtr<ID3D12GraphicsCommandList5> list;
    UINT tile=0,width=0,height=0,draws=0;
    bool enableRates=false;
    Develop(Backend& backend,const std::string& shader):b(backend){
        auto dev=b.device.Get();
        D3D12_FEATURE_DATA_D3D12_OPTIONS6 support{};
        if(SUCCEEDED(dev->CheckFeatureSupport(D3D12_FEATURE_D3D12_OPTIONS6,&support,sizeof support))&&
           support.VariableShadingRateTier>=D3D12_VARIABLE_SHADING_RATE_TIER_2&&SUCCEEDED(b.cmd.As(&list)))
            tile=support.ShadingRateImageTileSize;
        wchar_t value[4]{};
        enableRates=tile&&GetEnvironmentVariableW(L"GAMMA_VRS",value,4)==1&&value[0]=='1';
        D3D12_DESCRIPTOR_RANGE ranges[descriptors]{};
        const UINT registers[descriptors]={11,2,27,28,17,38,13,41,6};
        for(UINT i=0;i<descriptors;i++)
            ranges[i]={i==inputsCount?D3D12_DESCRIPTOR_RANGE_TYPE_UAV:D3D12_DESCRIPTOR_RANGE_TYPE_SRV,1,registers[i],0,i};
        D3D12_ROOT_PARAMETER inputs[3]{};
        inputs[0].ParameterType=inputs[1].ParameterType=D3D12_ROOT_PARAMETER_TYPE_CBV;
        inputs[0].Descriptor={0,0};inputs[1].Descriptor={3,0};
        inputs[2].ParameterType=D3D12_ROOT_PARAMETER_TYPE_DESCRIPTOR_TABLE;
        inputs[2].DescriptorTable={descriptors,ranges};
        D3D12_STATIC_SAMPLER_DESC s{};
        s.Filter=D3D12_FILTER_MIN_MAG_MIP_LINEAR;s.MaxLOD=D3D12_FLOAT32_MAX;
        s.AddressU=s.AddressV=s.AddressW=D3D12_TEXTURE_ADDRESS_MODE_CLAMP;
        s.MaxAnisotropy=1;s.ComparisonFunc=D3D12_COMPARISON_FUNC_ALWAYS;s.ShaderRegister=2;
        D3D12_ROOT_SIGNATURE_DESC desc{3,inputs,1,&s,D3D12_ROOT_SIGNATURE_FLAG_NONE};
        ComPtr<ID3DBlob> signature;
        check(D3D12SerializeRootSignature(&desc,D3D_ROOT_SIGNATURE_VERSION_1,&signature,nullptr));
        check(dev->CreateRootSignature(0,signature->GetBufferPointer(),signature->GetBufferSize(),IID_PPV_ARGS(&root)));
        auto compile=[&](const char* name,const char* target,bool lens=false){
            std::string n=std::to_string(tile?tile:16);
            D3D_SHADER_MACRO macros[]={{"GAMMA_NATIVE_DEVELOP","1"},{"GAMMA_TILE",n.c_str()},
                {lens?"GAMMA_RATE_LENS":nullptr,lens?"1":nullptr},{nullptr,nullptr}};
            ComPtr<ID3DBlob> code,errors;
            HRESULT status=D3DCompile(shader.data(),shader.size(),"Develop12",macros,nullptr,name,target,
                D3DCOMPILE_OPTIMIZATION_LEVEL3,0,&code,&errors);
            if(FAILED(status)&&errors)throw std::runtime_error((const char*)errors->GetBufferPointer());
            check(status);return code;
        };
        auto vs=compile("skyVS","vs_5_0"),ps=compile("developPS","ps_5_0");
        D3D12_GRAPHICS_PIPELINE_STATE_DESC p{};
        p.pRootSignature=root.Get();p.VS={vs->GetBufferPointer(),vs->GetBufferSize()};
        p.PS={ps->GetBufferPointer(),ps->GetBufferSize()};
        p.RasterizerState.FillMode=D3D12_FILL_MODE_SOLID;p.RasterizerState.CullMode=D3D12_CULL_MODE_NONE;
        p.RasterizerState.DepthClipEnable=TRUE;
        p.BlendState.RenderTarget[0].RenderTargetWriteMask=D3D12_COLOR_WRITE_ENABLE_ALL;
        p.SampleMask=UINT_MAX;p.SampleDesc.Count=1;p.NumRenderTargets=1;
        p.RTVFormats[0]=DXGI_FORMAT_R8G8B8A8_UNORM;
        p.PrimitiveTopologyType=D3D12_PRIMITIVE_TOPOLOGY_TYPE_TRIANGLE;
        check(dev->CreateGraphicsPipelineState(&p,IID_PPV_ARGS(&graphics)));
        if(tile){
            auto cs=compile("rateCS","cs_5_0");
            D3D12_COMPUTE_PIPELINE_STATE_DESC c{};c.pRootSignature=root.Get();
            c.CS={cs->GetBufferPointer(),cs->GetBufferSize()};
            check(dev->CreateComputePipelineState(&c,IID_PPV_ARGS(&compute)));
            auto blur=compile("lensPS","ps_5_0");
            p.PS={blur->GetBufferPointer(),blur->GetBufferSize()};
            p.RTVFormats[0]=DXGI_FORMAT_R11G11B10_FLOAT;
            check(dev->CreateGraphicsPipelineState(&p,IID_PPV_ARGS(&lensPass)));
            auto ratesForLens=compile("rateCS","cs_5_0",true);
            c.CS={ratesForLens->GetBufferPointer(),ratesForLens->GetBufferSize()};
            check(dev->CreateComputePipelineState(&c,IID_PPV_ARGS(&lensRates)));
        }
        D3D12_DESCRIPTOR_HEAP_DESC heap{};
        heap.NumDescriptors=descriptors*b.buffered;heap.Flags=D3D12_DESCRIPTOR_HEAP_FLAG_SHADER_VISIBLE;
        check(dev->CreateDescriptorHeap(&heap,IID_PPV_ARGS(&resources)));
        heap.NumDescriptors=b.buffered;heap.Flags=D3D12_DESCRIPTOR_HEAP_FLAG_NONE;heap.Type=D3D12_DESCRIPTOR_HEAP_TYPE_RTV;
        check(dev->CreateDescriptorHeap(&heap,IID_PPV_ARGS(&targets)));
        D3D12_HEAP_PROPERTIES mem{};mem.Type=D3D12_HEAP_TYPE_UPLOAD;mem.CreationNodeMask=mem.VisibleNodeMask=1;
        D3D12_RESOURCE_DESC d{};d.Dimension=D3D12_RESOURCE_DIMENSION_BUFFER;
        d.Width=constantBytes*b.buffered;d.Height=d.DepthOrArraySize=d.MipLevels=d.SampleDesc.Count=1;
        d.Layout=D3D12_TEXTURE_LAYOUT_ROW_MAJOR;
        check(dev->CreateCommittedResource(&mem,D3D12_HEAP_FLAG_NONE,&d,D3D12_RESOURCE_STATE_GENERIC_READ,
            nullptr,IID_PPV_ARGS(&parameters)));
    }
    ~Develop(){try{b.drain();}catch(...){}}
    void resize(UINT w,UINT h){
        if(rates&&width==w&&height==h)return;
        ComPtr<ID3D12Resource> next;
        D3D12_HEAP_PROPERTIES mem{};mem.Type=D3D12_HEAP_TYPE_DEFAULT;mem.CreationNodeMask=mem.VisibleNodeMask=1;
        D3D12_RESOURCE_DESC d{};d.Dimension=D3D12_RESOURCE_DIMENSION_TEXTURE2D;
        d.Width=(w+tile-1)/tile;d.Height=(h+tile-1)/tile;
        d.DepthOrArraySize=d.MipLevels=d.SampleDesc.Count=1;
        d.Format=DXGI_FORMAT_R8_UINT;d.Flags=D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS;
        if(FAILED(b.device->CreateCommittedResource(&mem,D3D12_HEAP_FLAG_NONE,&d,D3D12_RESOURCE_STATE_UNORDERED_ACCESS,
            nullptr,IID_PPV_ARGS(&next)))){
            check(b.device->GetDeviceRemovedReason());
            enableRates=false;
            OutputDebugStringA("Gamma12: rate image unavailable, using full-rate shading");
            return;
        }
        if(rates)b.drain();
        rates=next;width=w;height=h;
    }
    template<class V>
    bool stableView(const V& view,UINT w,UINT h)const{
        return enableRates&&tile&&view.viewport[0]==w&&view.viewport[1]==h&&
            view.jitter[3]>0&&view.eyeStep.dot(view.eyeStep)<.0001f&&
            view.forward.dot(view.oldForward)>.999995f&&view.right.dot(view.oldRight)>.999995f&&
            std::abs(view.ty-view.oldTy)<.0001f;
    }
    template<class V>
    bool canShadeLens(const V& view,UINT w,UINT h)const{
        return stableView(view,w,h)&&view.frame[2]==w&&view.frame[3]==h;
    }
    template<class V,class W>
    void draw(UINT w,UINT h,const V& view,const W& weather,ID3D11RenderTargetView* destination,
              ID3D11ShaderResourceView* hdr,ID3D11ShaderResourceView* depth,
              ID3D11ShaderResourceView* motion,ID3D11ShaderResourceView* surface,
              ID3D11ShaderResourceView* exposure=nullptr,ID3D11ShaderResourceView* lut=nullptr,
              ID3D11ShaderResourceView* blur=nullptr,ID3D11ShaderResourceView* focus=nullptr){
        static_assert(sizeof(V)<=weatherOffset&&sizeof(W)+weatherOffset<=constantBytes,"native frame constants");
        // Protect camera cuts, rotation, lens changes and moving viewpoints.
        const bool lens=blur!=nullptr;
        if(lens&&(!lensPass||!depth||exposure||lut||(!focus&&weather.optics.y<0)))
            throw std::runtime_error("DX12 invalid lens inputs");
        bool vrs=stableView(view,w,h)&&depth&&motion&&surface;
        if(vrs){resize(w,h);vrs=enableRates;}
        b.context->OMSetRenderTargets(0,nullptr,nullptr);
        const UINT slot=b.begin();
        auto dev=b.device.Get();auto cmd=b.cmd.Get();
        D3D12_RANGE empty{};void* dst=nullptr;
        check(parameters->Map(0,&empty,&dst));
        auto start=(char*)dst+slot*constantBytes;
        std::memcpy(start,&view,sizeof view);std::memcpy(start+weatherOffset,&weather,sizeof weather);
        D3D12_RANGE changed{slot*constantBytes,slot*constantBytes+weatherOffset+sizeof(W)};
        parameters->Unmap(0,&changed);
        const auto address=parameters->GetGPUVirtualAddress()+slot*constantBytes;
        auto cpu=resources->GetCPUDescriptorHandleForHeapStart();
        auto gpu=resources->GetGPUDescriptorHandleForHeapStart();
        const UINT stride=dev->GetDescriptorHandleIncrementSize(D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV);
        cpu.ptr+=slot*descriptors*stride;gpu.ptr+=slot*descriptors*stride;
        ComPtr<ID3D11Resource> old[descriptors];ComPtr<ID3D12Resource> tex[descriptors];
        Backend::Loans loans(b);
        destination->GetResource(&old[inputsCount]);
        tex[inputsCount]=loans.borrow(old[inputsCount].Get());
        auto rt=targets->GetCPUDescriptorHandleForHeapStart();
        rt.ptr+=slot*dev->GetDescriptorHandleIncrementSize(D3D12_DESCRIPTOR_HEAP_TYPE_RTV);
        dev->CreateRenderTargetView(tex[inputsCount].Get(),nullptr,rt);
        ID3D11ShaderResourceView* inputs[]={hdr,depth,motion,surface,exposure,lut,blur,focus};
        for(UINT i=0;i<inputsCount;i++){
            D3D12_SHADER_RESOURCE_VIEW_DESC desc{};
            desc.ViewDimension=D3D12_SRV_DIMENSION_TEXTURE2D;
            desc.Shader4ComponentMapping=D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING;
            desc.Texture2D.MipLevels=1;desc.Format=i<2?DXGI_FORMAT_R32_FLOAT:DXGI_FORMAT_R32_UINT;
            if(i==4||i==7)desc.Format=DXGI_FORMAT_R32_FLOAT;
            if(i==6)desc.Format=DXGI_FORMAT_R16G16B16A16_FLOAT;
            if(i==5){
                desc.ViewDimension=D3D12_SRV_DIMENSION_TEXTURE3D;
                desc.Texture3D.MipLevels=1;desc.Format=DXGI_FORMAT_R16G16B16A16_SNORM;
            }
            if(i==0||(lens&&i==1)||(i<4?vrs:inputs[i]!=nullptr)){
                inputs[i]->GetResource(&old[i]);
                tex[i]=loans.borrow(old[i].Get());
                D3D11_SHADER_RESOURCE_VIEW_DESC srv{};inputs[i]->GetDesc(&srv);
                desc.Format=srv.Format;
            }
            dev->CreateShaderResourceView(tex[i].Get(),&desc,cpu);cpu.ptr+=stride;
        }
        D3D12_UNORDERED_ACCESS_VIEW_DESC u{};u.Format=DXGI_FORMAT_R8_UINT;u.ViewDimension=D3D12_UAV_DIMENSION_TEXTURE2D;
        dev->CreateUnorderedAccessView(vrs?rates.Get():nullptr,nullptr,&u,cpu);
        b.context->Flush();
        constexpr auto read=D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE|D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE;
        for(UINT i=0;i<inputsCount;i++)if(tex[i])b.barrier(tex[i].Get(),D3D12_RESOURCE_STATE_COMMON,read);
        b.barrier(tex[inputsCount].Get(),D3D12_RESOURCE_STATE_COMMON,D3D12_RESOURCE_STATE_RENDER_TARGET);
        ID3D12DescriptorHeap* heap=resources.Get();cmd->SetDescriptorHeaps(1,&heap);
        if(vrs){
            cmd->SetComputeRootSignature(root.Get());cmd->SetPipelineState(lens?lensRates.Get():compute.Get());
            cmd->SetComputeRootConstantBufferView(0,address);
            cmd->SetComputeRootConstantBufferView(1,address+weatherOffset);
            cmd->SetComputeRootDescriptorTable(2,gpu);
            cmd->Dispatch((w+tile-1)/tile,(h+tile-1)/tile,1);
            b.barrier(rates.Get(),D3D12_RESOURCE_STATE_UNORDERED_ACCESS,D3D12_RESOURCE_STATE_SHADING_RATE_SOURCE);
            D3D12_SHADING_RATE_COMBINER combine[]={D3D12_SHADING_RATE_COMBINER_PASSTHROUGH,D3D12_SHADING_RATE_COMBINER_OVERRIDE};
            list->RSSetShadingRate(D3D12_SHADING_RATE_1X1,combine);
            list->RSSetShadingRateImage(rates.Get());
        }
        cmd->SetGraphicsRootSignature(root.Get());cmd->SetPipelineState(lens?lensPass.Get():graphics.Get());
        cmd->SetGraphicsRootConstantBufferView(0,address);
        cmd->SetGraphicsRootConstantBufferView(1,address+weatherOffset);
        cmd->SetGraphicsRootDescriptorTable(2,gpu);
        cmd->IASetPrimitiveTopology(D3D_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
        cmd->OMSetRenderTargets(1,&rt,FALSE,nullptr);
        D3D12_VIEWPORT vp{0,0,float(w),float(h),0,1};
        D3D12_RECT sc{0,0,LONG(w),LONG(h)};
        cmd->RSSetViewports(1,&vp);cmd->RSSetScissorRects(1,&sc);
        cmd->DrawInstanced(3,1,0,0);
        if(vrs){
            list->RSSetShadingRateImage(nullptr);
            b.barrier(rates.Get(),D3D12_RESOURCE_STATE_SHADING_RATE_SOURCE,D3D12_RESOURCE_STATE_UNORDERED_ACCESS);
        }
        for(UINT i=0;i<inputsCount;i++)if(tex[i])b.barrier(tex[i].Get(),read,D3D12_RESOURCE_STATE_COMMON);
        b.barrier(tex[inputsCount].Get(),D3D12_RESOURCE_STATE_RENDER_TARGET,D3D12_RESOURCE_STATE_COMMON);
        b.execute(slot);
        loans.finish();
        ++draws;
    }
};
}
