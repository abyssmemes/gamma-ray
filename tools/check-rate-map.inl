#include "GammaRateMap.h"
// A small, offscreen two-rate draw. A coarse quad must return identical
// pixel centres; protected tiles must retain every independent sample.
static void checkRates(ID3D12Device* device){
    using namespace GammaCompute12;
    constexpr UINT cols=20,rows=10;
    static_assert(D3D12_SHADING_RATE_2X2==5);
    std::vector<Tile> tiles(cols*rows,Tile{80,81});
    tiles[2*cols+3].water=true;
    tiles[2*cols+7].hud=true;
    tiles[2*cols+12].foliage=true;
    tiles[2*cols+16].moving=true;
    tiles[7*cols+3].nearest=3;
    tiles[7*cols+7].farthest=150;
    tiles[7*cols+12]={130,131};
    auto map=rateMap(tiles,cols,rows);
    for(UINT i:{43,47,52,56,143,147,152})assert(!map[i]&&!map[i-1]&&!map[i+cols]);
    assert(map[5*cols+10]==5);
    D3D12_FEATURE_DATA_D3D12_OPTIONS6 caps{};
    if(FAILED(device->CheckFeatureSupport(D3D12_FEATURE_D3D12_OPTIONS6,&caps,sizeof caps))||
       caps.VariableShadingRateTier<D3D12_VARIABLE_SHADING_RATE_TIER_2){puts("VRS 2 unavailable, skipped draw");return;}
    UINT tile=caps.ShadingRateImageTileSize,w=cols*tile,h=rows*tile;
    assert(tile>0&&tile%2==0);
    ComPtr<ID3D12CommandQueue> queue;
    D3D12_COMMAND_QUEUE_DESC q{};
    ok(device->CreateCommandQueue(&q,IID_PPV_ARGS(&queue)));
    ComPtr<ID3D12CommandAllocator> allocator;
    ok(device->CreateCommandAllocator(q.Type,IID_PPV_ARGS(&allocator)));
    ComPtr<ID3D12GraphicsCommandList5> list;
    ok(device->CreateCommandList(0,q.Type,allocator.Get(),nullptr,IID_PPV_ARGS(&list)));
    auto resource=[&](UINT width,UINT height,DXGI_FORMAT fmt,D3D12_HEAP_TYPE heap,
                      D3D12_RESOURCE_STATES state,D3D12_RESOURCE_FLAGS flags=D3D12_RESOURCE_FLAG_NONE){
        D3D12_HEAP_PROPERTIES prop{};prop.Type=heap;prop.CreationNodeMask=prop.VisibleNodeMask=1;
        D3D12_RESOURCE_DESC d{};d.Width=width;d.Height=height;d.Format=fmt;
        d.DepthOrArraySize=d.MipLevels=d.SampleDesc.Count=1;d.Flags=flags;
        d.Dimension=fmt==DXGI_FORMAT_UNKNOWN?D3D12_RESOURCE_DIMENSION_BUFFER:D3D12_RESOURCE_DIMENSION_TEXTURE2D;
        if(fmt==DXGI_FORMAT_UNKNOWN)d.Layout=D3D12_TEXTURE_LAYOUT_ROW_MAJOR;
        ComPtr<ID3D12Resource> result;
        ok(device->CreateCommittedResource(&prop,D3D12_HEAP_FLAG_NONE,&d,state,nullptr,IID_PPV_ARGS(&result)));
        return result;
    };
    auto rates=resource(cols,rows,DXGI_FORMAT_R8_UINT,D3D12_HEAP_TYPE_DEFAULT,D3D12_RESOURCE_STATE_COPY_DEST);
    auto target=resource(w,h,DXGI_FORMAT_R32_UINT,D3D12_HEAP_TYPE_DEFAULT,D3D12_RESOURCE_STATE_RENDER_TARGET,
                         D3D12_RESOURCE_FLAG_ALLOW_RENDER_TARGET);
    UINT stride=(4*w+255)&~255u;
    auto input=resource(rows*256,1,DXGI_FORMAT_UNKNOWN,D3D12_HEAP_TYPE_UPLOAD,D3D12_RESOURCE_STATE_GENERIC_READ);
    auto output=resource(h*stride,1,DXGI_FORMAT_UNKNOWN,D3D12_HEAP_TYPE_READBACK,D3D12_RESOURCE_STATE_COPY_DEST);
    void* data=nullptr;
    D3D12_RANGE empty{};
    ok(input->Map(0,&empty,&data));
    for(UINT j=0;j<rows;j++)memcpy(static_cast<char*>(data)+j*256,map.data()+cols*j,cols);
    input->Unmap(0,nullptr);
    auto barrier=[&](ID3D12Resource* res,D3D12_RESOURCE_STATES before,D3D12_RESOURCE_STATES after){
        D3D12_RESOURCE_BARRIER b{};b.Transition={res,0,before,after};list->ResourceBarrier(1,&b);
    };
    D3D12_TEXTURE_COPY_LOCATION src{},dst{};
    src.pResource=input.Get();src.Type=D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT;
    src.PlacedFootprint.Footprint={DXGI_FORMAT_R8_UINT,cols,rows,1,256};
    dst.pResource=rates.Get();
    list->CopyTextureRegion(&dst,0,0,0,&src,nullptr);
    barrier(rates.Get(),D3D12_RESOURCE_STATE_COPY_DEST,D3D12_RESOURCE_STATE_SHADING_RATE_SOURCE);
    ComPtr<ID3D12DescriptorHeap> views;
    D3D12_DESCRIPTOR_HEAP_DESC heap{};heap.NumDescriptors=1;heap.Type=D3D12_DESCRIPTOR_HEAP_TYPE_RTV;
    ok(device->CreateDescriptorHeap(&heap,IID_PPV_ARGS(&views)));
    auto view=views->GetCPUDescriptorHandleForHeapStart();
    device->CreateRenderTargetView(target.Get(),nullptr,view);
    ComPtr<ID3DBlob> blob,vs,ps;
    ComPtr<ID3D12RootSignature> root;
    D3D12_ROOT_SIGNATURE_DESC layout{};
    ok(D3D12SerializeRootSignature(&layout,D3D_ROOT_SIGNATURE_VERSION_1,&blob,nullptr));
    ok(device->CreateRootSignature(0,blob->GetBufferPointer(),blob->GetBufferSize(),IID_PPV_ARGS(&root)));
    const char* code=R"(
        float4 vs(uint id:SV_VertexID):SV_Position{
            return float4(id==1?3:-1,id==2?3:-1,0,1);
        }
        uint ps(float4 p:SV_Position):SV_Target{return 1+uint(p.x)+4096*uint(p.y);}
    )";
    ok(D3DCompile(code,strlen(code),nullptr,nullptr,nullptr,"vs","vs_5_0",0,0,&vs,nullptr));
    ok(D3DCompile(code,strlen(code),nullptr,nullptr,nullptr,"ps","ps_5_0",0,0,&ps,nullptr));
    D3D12_GRAPHICS_PIPELINE_STATE_DESC p{};
    p.pRootSignature=root.Get();p.VS={vs->GetBufferPointer(),vs->GetBufferSize()};
    p.PS={ps->GetBufferPointer(),ps->GetBufferSize()};
    p.PrimitiveTopologyType=D3D12_PRIMITIVE_TOPOLOGY_TYPE_TRIANGLE;
    p.RasterizerState.FillMode=D3D12_FILL_MODE_SOLID;p.RasterizerState.CullMode=D3D12_CULL_MODE_NONE;
    p.RasterizerState.DepthClipEnable=TRUE;
    p.SampleMask=UINT_MAX;p.SampleDesc.Count=p.NumRenderTargets=1;p.RTVFormats[0]=DXGI_FORMAT_R32_UINT;
    p.BlendState.RenderTarget[0].RenderTargetWriteMask=D3D12_COLOR_WRITE_ENABLE_ALL;
    ComPtr<ID3D12PipelineState> state;
    ok(device->CreateGraphicsPipelineState(&p,IID_PPV_ARGS(&state)));
    list->SetGraphicsRootSignature(root.Get());list->SetPipelineState(state.Get());
    list->IASetPrimitiveTopology(D3D_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
    list->OMSetRenderTargets(1,&view,FALSE,nullptr);
    D3D12_VIEWPORT vp{0,0,float(w),float(h),0,1};D3D12_RECT sc{0,0,LONG(w),LONG(h)};
    list->RSSetViewports(1,&vp);list->RSSetScissorRects(1,&sc);
    const D3D12_SHADING_RATE_COMBINER combine[]={D3D12_SHADING_RATE_COMBINER_PASSTHROUGH,D3D12_SHADING_RATE_COMBINER_OVERRIDE};
    list->RSSetShadingRate(D3D12_SHADING_RATE_1X1,combine);
    list->RSSetShadingRateImage(rates.Get());
    list->DrawInstanced(3,1,0,0);
    list->RSSetShadingRateImage(nullptr);
    barrier(target.Get(),D3D12_RESOURCE_STATE_RENDER_TARGET,D3D12_RESOURCE_STATE_COPY_SOURCE);
    dst.pResource=target.Get();
    src.pResource=output.Get();src.PlacedFootprint.Footprint={DXGI_FORMAT_R32_UINT,w,h,1,stride};
    list->CopyTextureRegion(&src,0,0,0,&dst,nullptr);
    ok(list->Close());
    ComPtr<ID3D12Fence> fence;ok(device->CreateFence(0,D3D12_FENCE_FLAG_NONE,IID_PPV_ARGS(&fence)));
    ID3D12CommandList* commands[]={list.Get()};queue->ExecuteCommandLists(1,commands);
    ok(queue->Signal(fence.Get(),1));ok(fence->SetEventOnCompletion(1,nullptr));
    ok(device->GetDeviceRemovedReason());
    ok(output->Map(0,nullptr,&data));
    UINT coarse=0;
    for(UINT y=0;y<h;y++)for(UINT x=0;x<w;x++){
        auto pixel=[&](UINT u,UINT v){return static_cast<UINT*>(data)[v*(stride/4)+u];};
        if(map[y/tile*cols+x/tile]){
            assert(pixel(x,y)&&pixel(x,y)==pixel(x&~1u,y&~1u));coarse++;
        }else assert(pixel(x,y)==1+x+4096*y);
    }
    output->Unmap(0,&empty);
    printf("DX12 raster: %u native pixels / %u coarse pixels, protected edges OK\n",w*h-coarse,coarse);
}
