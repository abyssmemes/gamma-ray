// Compile the actual Horizon planner without the demo entry point. No
// filesystem scene or swap chain: only tiny synthetic placements and masks.
#include "../engine/GammaHorizon.cpp"
using namespace GammaHorizon;
static void transitions(ID3D11Device* dev,ID3D11DeviceContext* ctx){
    GammaMemory::Ledger ledger({4<<20,4<<20});
    StaticScene s(ledger);
    s.cells.resize(4);s.sets.resize(4);
    for(UINT i=0;i<4;++i){
        auto& c=s.cells[i];
        c.index={i,{3,1},{-.2f,-.2f,0},{.2f,.2f,1}};
        c.current=0;c.runCount=1;
        c.runs=std::make_unique<StaticScene::Run[]>(1);
        c.runs[0]={0,0,3};
        if(i<3){s.detailMesh[4+i]=i+1;s.sets[i].detail=4+i;}
    }
    s.textures.all.resize(2);
    s.placements={{0,{0,0,0},1,0}};
    s.poseSlot={0};s.chosenMesh={0};
    s.regions.resize(1);
    auto& group=s.regions[0];
    group.index={0,{1,3},{-.2f,0,0},{.2f,1,1}};
    group.current=0;
    s.records.resize(4);s.commands.resize(8);
    D3D11_TEXTURE2D_DESC d{};
    d.Width=d.Height=8;d.ArraySize=d.MipLevels=d.SampleDesc.Count=1;
    d.Format=DXGI_FORMAT_R32_TYPELESS;d.BindFlags=D3D11_BIND_SHADER_RESOURCE;
    ComPtr<ID3D11Texture2D> tex;
    dx(dev->CreateTexture2D(&d,nullptr,&tex));
    s.allocateGroups(dev,tex.Get(),2,8);
    View eye{};eye.ty=.66f;eye.tx=1;eye.forward.z=1;eye.up.y=1;eye.right.x=1;
    UINT revision=0;
    auto frame=[&](float distance){
        eye.camZ=-distance;s.prepareGroups(ctx,eye,++revision);
        s.finishMovement();
        return s.earlyCount+s.lateCount;
    };
    auto pair=[&](UINT total,UINT weight){
        assert(total==2);
        UINT a=s.records[0].runs,b=s.records[1].runs;
        assert((a>>26)==weight&&(b>>26)==weight);
        // Late/early bins may reorder the two representations.
        if((a&0x6000)==GammaDetail::incoming)std::swap(a,b);
        assert((a&0x6000)==GammaDetail::outgoing&&(b&0x6000)==GammaDetail::incoming);
        assert((a&8191)==1&&(b&8191)==1);
    };
    s.cells[3].current=-1;
    s.planGroups(0,0);
    assert(frame(10)==1);
    pair(frame(19.5f),32);assert(s.blendedModels==1&&!s.blendedRegions);
    assert(s.sets[0].pass[s.Light].fading&&s.sets[1].pass[s.Light].fading);
    const UINT stamp=s.detailChanges;
    pair(frame(19.5f),32);assert(stamp==s.detailChanges);
    assert(frame(21)==1&&s.chosenMesh[0]==2);
    pair(frame(43.5f),32);
    assert(frame(47)==1&&s.chosenMesh[0]==3);
    pair(frame(43.5f),32);
    assert(frame(41)==1&&s.chosenMesh[0]==2);
    pair(frame(19.5f),32);
    assert(frame(18)==1&&s.chosenMesh[0]==1);
    s.cells[1].runs[0].material=1;s.textures.all[1].d.flags=64;
    assert(frame(19.5f)==1&&s.cells[1].distance<1e9f);
    s.textures.all[1].live.top=4;++s.textures.loads;
    s.prepareGroups(ctx,eye,revision);
    pair(s.earlyCount+s.lateCount,32);
    s.cells[1].current=-1;
    assert(frame(19.5f)==1&&s.blendedModels==0);
    s.cells[1].current=0;
    // Simulate a streamed proxy arriving while the camera is in the band.
    s.cells[3].current=-1;s.selection.clear();s.planGroups(0,-416);
    assert(group.paired&&frame(416)==1);
    s.cells[3].current=0;s.trimGroups();++s.sceneVersion;
    pair(frame(416),32);assert(s.blendedRegions==1&&!s.blendedModels);
    assert(frame(448.1f)==1&&s.proxies==1);
    group.current=1;
    pair(frame(416),32);
    assert(frame(383.9f)==1&&s.proxies==0);
    s.blendDetail=false;
    assert(frame(416)==1&&s.proxies==1);
    unsigned spare=0;
    s.sets[3].keep=false;
    assert(!s.pin(group,1,spare)&&!s.sets[3].keep);
    assert(GammaDetail::spare(65536)==2048);
    for(UINT slot:{0u,1u,256u,65535u}){
        UINT packed=GammaDetail::parameters(4096,0,slot,GammaDetail::incoming,63);
        assert((packed&8191)==4096&&packed>>26==63);
        UINT history=(packed>>16)&1023;
        assert(history==(slot==65535?512:slot));
    }
    puts("GRM3 model and region transitions, missing pages, pose bits and cache OK");
}

static void coverage(ID3D11Device* dev,ID3D11DeviceContext* ctx){
    std::string code;
    for(auto section:shaderSections)code+=section;
    code+=R"(
        struct TestPixel {float4 pos:SV_Position;nointerpolation uint side:TEXCOORD;};
        TestPixel detailTestVS(uint vertex:SV_VertexID,uint instance:SV_InstanceID){
            TestPixel p;
            p.pos=float4(vertex==1?3:-1,vertex==2?3:-1,0,1);
            p.side=instance>0?0x4000u:0x2000u;
            return p;
        }
        float2 detailTestPS(TestPixel p):SV_Target{
            uint weight=1+uint(p.pos.x)/8;
            detailClip(p.pos.xy,p.side|(weight<<26));
            return float2(1,p.side==0x4000u?1:0);
        }
    )";
    auto compile=[&](const char* name,const char* target){
        ComPtr<ID3DBlob> blob,errors;
        HRESULT hr=D3DCompile(code.data(),code.size(),nullptr,nullptr,nullptr,name,target,0,0,&blob,&errors);
        if(FAILED(hr)&&errors)puts(static_cast<const char*>(errors->GetBufferPointer()));
        dx(hr);return blob;
    };
    auto vs=compile("detailTestVS","vs_5_0"),ps=compile("detailTestPS","ps_5_0");
    ComPtr<ID3D11VertexShader> v;
    ComPtr<ID3D11PixelShader> p;
    dx(dev->CreateVertexShader(vs->GetBufferPointer(),vs->GetBufferSize(),nullptr,&v));
    dx(dev->CreatePixelShader(ps->GetBufferPointer(),ps->GetBufferSize(),nullptr,&p));
    ctx->VSSetShader(v.Get(),nullptr,0);ctx->PSSetShader(p.Get(),nullptr,0);
    D3D11_TEXTURE2D_DESC d{};
    d.Width=8*63;d.Height=8;d.ArraySize=d.MipLevels=d.SampleDesc.Count=1;
    d.Format=DXGI_FORMAT_R32G32_FLOAT;d.BindFlags=D3D11_BIND_RENDER_TARGET;
    ComPtr<ID3D11Texture2D> texture,read;
    dx(dev->CreateTexture2D(&d,nullptr,&texture));
    ComPtr<ID3D11RenderTargetView> out;
    dx(dev->CreateRenderTargetView(texture.Get(),nullptr,&out));
    d.Usage=D3D11_USAGE_STAGING;d.CPUAccessFlags=D3D11_CPU_ACCESS_READ;d.BindFlags=0;
    dx(dev->CreateTexture2D(&d,nullptr,&read));
    D3D11_BLEND_DESC blend{};
    auto& b=blend.RenderTarget[0];b.BlendEnable=TRUE;
    b.SrcBlend=b.DestBlend=b.SrcBlendAlpha=b.DestBlendAlpha=D3D11_BLEND_ONE;
    b.BlendOp=b.BlendOpAlpha=D3D11_BLEND_OP_ADD;b.RenderTargetWriteMask=D3D11_COLOR_WRITE_ENABLE_ALL;
    ComPtr<ID3D11BlendState> state;dx(dev->CreateBlendState(&blend,&state));
    ctx->OMSetBlendState(state.Get(),nullptr,UINT_MAX);
    float black[4]{};ctx->ClearRenderTargetView(out.Get(),black);
    ctx->OMSetRenderTargets(1,out.GetAddressOf(),nullptr);
    D3D11_VIEWPORT vp{0,0,float(d.Width),8,0,1};ctx->RSSetViewports(1,&vp);
    D3D11_RASTERIZER_DESC rs{};rs.FillMode=D3D11_FILL_SOLID;rs.CullMode=D3D11_CULL_NONE;rs.DepthClipEnable=TRUE;
    ComPtr<ID3D11RasterizerState> raster;
    dx(dev->CreateRasterizerState(&rs,&raster));ctx->RSSetState(raster.Get());
    ctx->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
    ctx->DrawInstanced(3,2,0,0);ctx->OMSetRenderTargets(0,nullptr,nullptr);
    ctx->CopyResource(read.Get(),texture.Get());
    D3D11_MAPPED_SUBRESOURCE result{};dx(ctx->Map(read.Get(),0,D3D11_MAP_READ,0,&result));
    for(UINT w=1;w<64;w++){
        float covered=0;
        for(UINT y=0;y<8;y++){
            auto row=reinterpret_cast<const float*>(static_cast<const char*>(result.pData)+y*result.RowPitch);
            for(UINT x=(w-1)*8;x<w*8;x++){
                assert(row[2*x]==1);covered+=row[2*x+1];
            }
        }
        assert(covered==w);
    }
    ctx->Unmap(read.Get(),0);
    puts("DX11: all 63 masks, 4032 pixels exactly once, exact coverage");
    // Reuse the tiny target to exercise the actual R4 material function.
    code=
#include "GammaBridge.inc"
    ;
    code+=R"(
        float2 bridgeTestPS(float4 position:SV_Position):SV_Target{
            V sample=(V)0;
            sample.n=float3(0,1,0);
            sample.mat=3;
            float2 coord=position.xy*(position.y<4?.0005:1.);
            sample.world=float3(coord.x,0,coord.y);
            float first=PS(sample).albedo.x;
            sample.world.x+=.011;
            float second=PS(sample).albedo.x;
            return float2(abs(first-second),dashCoverage(position.x*.37,.45,4));
        }
    )";
    auto bridge=compile("bridgeTestPS","ps_5_0");
    ComPtr<ID3D11PixelShader> road;
    dx(dev->CreatePixelShader(bridge->GetBufferPointer(),bridge->GetBufferSize(),nullptr,&road));
    ctx->PSSetShader(road.Get(),nullptr,0);
    ctx->OMSetBlendState(nullptr,nullptr,UINT_MAX);
    ctx->OMSetRenderTargets(1,out.GetAddressOf(),nullptr);
    ctx->Draw(3,0);ctx->OMSetRenderTargets(0,nullptr,nullptr);
    ctx->CopyResource(read.Get(),texture.Get());
    dx(ctx->Map(read.Get(),0,D3D11_MAP_READ,0,&result));
    double nearDelta=0,farDelta=0;
    for(UINT y=0;y<8;y++){
        auto row=reinterpret_cast<const float*>(static_cast<const char*>(result.pData)+y*result.RowPitch);
        for(UINT x=0;x<d.Width;x++){
            assert(std::abs(row[2*x+1]-.45f)<.00001f);
            (y<4?nearDelta:farDelta)+=row[2*x];
        }
    }
    ctx->Unmap(read.Get(),0);
    assert(nearDelta>.01&&farDelta<.001);
    printf("R4: mean red delta for 11 mm offset, near %.6f, far %.6f, dash coverage OK\n",
        nearDelta/(4*d.Width),farDelta/(4*d.Width));
}
int main()try{
    ComPtr<ID3D11Device> dev;ComPtr<ID3D11DeviceContext> ctx;
    dx(D3D11CreateDevice(nullptr,D3D_DRIVER_TYPE_HARDWARE,nullptr,0,nullptr,0,D3D11_SDK_VERSION,&dev,nullptr,&ctx));
    transitions(dev.Get(),ctx.Get());coverage(dev.Get(),ctx.Get());
    return 0;
}catch(const std::exception& e){
    fprintf(stderr,"LOD failure: %s\n",e.what());
    return 1;
}
