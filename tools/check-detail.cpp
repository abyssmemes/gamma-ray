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
    // Rasterize the production procedural pine and its material. Project
    // a fixed size so only the change of representation affects the mask.
    code+=R"(
    [numthreads(64,1,1)]
    void binTestCS(uint id:SV_DispatchThreadID){
        float seed=(id%64+.5)/64;
        float2 t=pineThresholds(seed);
        uint row=id/64;
        float d=row<3?t.x+(int(row)-1)*8:t.y+(int(row)-4)*24;
        if(row==6)d=pineLimit(seed);
        appendPine(float4(0,0,d,seed),d);
    }
    TreePixel treeTestVS(uint vertex:SV_VertexID){
        uint level=uint(focus.x);
        TreePixel p=pine(vertex,0,level);
        float3 local=p.delta-trees[0].xyz;
        float h=8+14*trees[0].w;
        p.clip=float4(local.x*4/h,local.y*1.9/h-.95,.5,1);
        return p;
    }
    float4 treeTestPS(TreePixel p):SV_Target{
        uint motion,surface;
        float4 shaded=pinePS(p,motion,surface);
        return float4(1,p.level,shaded.x,shaded.w);
    }
    )";
    compile("forestCS","cs_5_0");
    compile("pinePS","ps_5_0");
    auto bins=compile("binTestCS","cs_5_0");
    ComPtr<ID3D11ComputeShader> binTest;
    dx(dev->CreateComputeShader(bins->GetBufferPointer(),bins->GetBufferSize(),nullptr,&binTest));
    Forest::Storage lists[3];
    ID3D11UnorderedAccessView* outputs[3]{};
    for(UINT i=0;i<3;i++){
        lists[i].init(dev,16,384,true,true);
        outputs[i]=lists[i].output.Get();
    }
    UINT initial[3]{};ctx->CSSetShader(binTest.Get(),nullptr,0);
    ctx->CSSetUnorderedAccessViews(1,3,outputs,initial);
    ctx->Dispatch(7,1,1);
    ID3D11UnorderedAccessView* empty[3]{};
    ctx->CSSetUnorderedAccessViews(1,3,empty,nullptr);
    D3D11_BUFFER_DESC counterDesc{};counterDesc.ByteWidth=12;
    ComPtr<ID3D11Buffer> counters,totals;dx(dev->CreateBuffer(&counterDesc,nullptr,&counters));
    counterDesc.Usage=D3D11_USAGE_STAGING;counterDesc.CPUAccessFlags=D3D11_CPU_ACCESS_READ;
    dx(dev->CreateBuffer(&counterDesc,nullptr,&totals));
    for(UINT i=0;i<3;i++)ctx->CopyStructureCount(counters.Get(),4*i,outputs[i]);
    ctx->CopyResource(totals.Get(),counters.Get());
    D3D11_MAPPED_SUBRESOURCE countsMap{};dx(ctx->Map(totals.Get(),0,D3D11_MAP_READ,0,&countsMap));
    constexpr UINT counts[]={128,320,192};
    assert(!memcmp(countsMap.pData,counts,sizeof counts));
    ctx->Unmap(totals.Get(),0);
    for(UINT i=0;i<3;i++){
        D3D11_BUFFER_DESC desc{};lists[i].buffer->GetDesc(&desc);
        desc.MiscFlags=desc.StructureByteStride=desc.BindFlags=0;
        desc.Usage=D3D11_USAGE_STAGING;desc.CPUAccessFlags=D3D11_CPU_ACCESS_READ;
        ComPtr<ID3D11Buffer> staging;dx(dev->CreateBuffer(&desc,nullptr,&staging));
        ctx->CopyResource(staging.Get(),lists[i].buffer.Get());
        D3D11_MAPPED_SUBRESOURCE m{};dx(ctx->Map(staging.Get(),0,D3D11_MAP_READ,0,&m));
        // Lower boundary and centre of the first band go to the near
        // bin. The middle bin spans five rows, the last spans all three
        // far rows. Verify every seed, including the exact endpoints.
        bool seen[6][64]{};
        for(UINT k=0;k<counts[i];k++){
            auto* record=static_cast<const float*>(m.pData)+4*k;
            float z=record[2],seed=record[3];int column=int(seed*64);
            int row=z<300?1+int(std::round((z-140-48*seed)/8)):4+int(std::round((z-455-105*seed)/24));
            assert(row>=0&&row<6&&column>=0&&column<64&&!seen[row][column]);
            seen[row][column]=true;
        }
        ctx->Unmap(staging.Get(),0);
        for(int row=0;row<6;row++)for(int col=0;col<64;col++)
            assert(seen[row][col]==(i==0?row<2:i==1?row<5:row>=3));
    }
    puts("Forest GPU bins: 448 inputs, both LOD bands and far cutoff OK");
    auto treeVS=compile("treeTestVS","vs_5_0"),treePS=compile("treeTestPS","ps_5_0");
    ComPtr<ID3D11VertexShader> treeVertex,shadow;
    ComPtr<ID3D11PixelShader> treePixel;
    dx(dev->CreateVertexShader(treeVS->GetBufferPointer(),treeVS->GetBufferSize(),nullptr,&treeVertex));
    auto canopy=compile("canopyVS","vs_5_0");
    dx(dev->CreateVertexShader(canopy->GetBufferPointer(),canopy->GetBufferSize(),nullptr,&shadow));
    dx(dev->CreatePixelShader(treePS->GetBufferPointer(),treePS->GetBufferSize(),nullptr,&treePixel));
    Forest::Storage pine;
    pine.init(dev,16,1,false,false);
    ctx->VSSetShaderResources(5,1,pine.view.GetAddressOf());
    View view{};view.right={1,0,0};view.up={0,1,0};view.forward={0,0,1};
    view.viewport[2]=8;view.tx=view.ty=1;
    Weather::Data atmosphere{};
    atmosphere.sunDir={0,0,1,1};atmosphere.clock.z=7;
    atmosphere.lampPos[0]={0,6,-16,60};
    auto uniform=[&](UINT slot,void* ptr,UINT size){
        D3D11_BUFFER_DESC b{};b.ByteWidth=size;b.BindFlags=D3D11_BIND_CONSTANT_BUFFER;
        D3D11_SUBRESOURCE_DATA src{ptr,0,0};ComPtr<ID3D11Buffer> buffer;
        dx(dev->CreateBuffer(&b,&src,&buffer));
        ctx->VSSetConstantBuffers(slot,1,buffer.GetAddressOf());
        ctx->PSSetConstantBuffers(slot,1,buffer.GetAddressOf());return buffer;
    };
    auto viewBuffer=uniform(0,&view,sizeof view);
    auto weather=uniform(3,&atmosphere,sizeof atmosphere);
    const UINT side=128;
    D3D11_TEXTURE2D_DESC td{};td.Width=td.Height=side;td.ArraySize=td.MipLevels=td.SampleDesc.Count=1;
    td.Format=DXGI_FORMAT_R8G8B8A8_UNORM;td.BindFlags=D3D11_BIND_RENDER_TARGET;
    ComPtr<ID3D11Texture2D> mask,download;
    dx(dev->CreateTexture2D(&td,nullptr,&mask));
    ComPtr<ID3D11RenderTargetView> rt;dx(dev->CreateRenderTargetView(mask.Get(),nullptr,&rt));
    td.Usage=D3D11_USAGE_STAGING;td.CPUAccessFlags=D3D11_CPU_ACCESS_READ;td.BindFlags=0;
    dx(dev->CreateTexture2D(&td,nullptr,&download));
    D3D11_VIEWPORT crop{0,0,side,side,0,1};ctx->RSSetViewports(1,&crop);
    ctx->OMSetBlendState(nullptr,nullptr,UINT_MAX);
    ctx->PSSetShader(treePixel.Get(),nullptr,0);
    auto projectTree=[&](float seed,float distance,int start,int end,bool cast=false){
        const float root[]={0,0,distance,seed},black[4]{};
        ctx->UpdateSubresource(pine.buffer.Get(),0,nullptr,root,0,0);
        view.camZ=-distance;view.alt=5;
        ctx->ClearRenderTargetView(rt.Get(),black);
        ctx->OMSetRenderTargets(1,rt.GetAddressOf(),nullptr);
        ctx->VSSetShader(cast?shadow.Get():treeVertex.Get(),nullptr,0);
        for(int level=start;level<=end;level++){
            view.fx=float(level);
            ctx->UpdateSubresource(viewBuffer.Get(),0,nullptr,&view,0,0);
            ctx->Draw(Forest::vertices[level],0);
        }
        ctx->OMSetRenderTargets(0,nullptr,nullptr);
        ctx->CopyResource(download.Get(),mask.Get());
        D3D11_MAPPED_SUBRESOURCE m{};dx(ctx->Map(download.Get(),0,D3D11_MAP_READ,0,&m));
        std::vector<unsigned char> pixels(side*side);
        for(UINT y=0;y<side;y++)for(UINT x=0;x<side;x++)
            pixels[y*side+x]=*((unsigned char*)m.pData+m.RowPitch*y+4*x);
        ctx->Unmap(download.Get(),0);
        return pixels;
    };
    int worstChange=0;
    for(float seed:{.125f,.5f,.875f}){
        UINT bits;memcpy(&bits,&seed,sizeof bits);
        bits^=bits>>16;bits*=0x7feb352du;bits^=bits>>15;
        float limit=float(1170u+(((bits&65535u)*207u)>>16));
        auto silhouette=projectTree(seed,limit-64,2,2);
        assert(std::count(silhouette.begin(),silhouette.end(),255)>400);
        for(int i=1;i<=64;i++){
            auto next=projectTree(seed,limit-64+i,2,2);
            for(UINT j=0;j<next.size();j++)assert(next[j]<=silhouette[j]);
            silhouette=std::move(next);
        }
        assert(std::count(silhouette.begin(),silhouette.end(),255)==0);
        auto fixed=projectTree(seed,130,1,1,true);
        assert(std::count(fixed.begin(),fixed.end(),255)>20);
        assert(projectTree(seed,200,1,1,true)==fixed);
        for(int band=0;band<2;band++){
            float mid=band==0?140+48*seed:455+105*seed;
            float radius=band==0?8:24;
            auto nearMask=projectTree(seed,mid-radius,band,band);
            auto farMask=projectTree(seed,mid+radius,band+1,band+1);
            assert(nearMask!=farMask);
            auto previous=nearMask;
            for(int step=0;step<=64;step++){
                auto next=projectTree(seed,mid+radius*(step/32.f-1),band,band+1);
                int changes=0,coverage=0;
                for(UINT i=0;i<side*side;i++){
                    if(nearMask[i]==farMask[i])assert(next[i]==nearMask[i]);
                    coverage+=next[i]!=0;changes+=next[i]!=previous[i];
                }
                assert(coverage>400&&changes<side*side/16);
                worstChange=std::max(worstChange,changes);
                previous=std::move(next);
            }
            assert(previous==farMask);
        }
    }
    printf("Procedural pine: 390 LOD silhouettes and 195 far masks, peak changed pixels %d / %u, stable shadow OK\n",
        worstChange,side*side);
    ctx->RSSetViewports(1,&vp);ctx->VSSetShader(v.Get(),nullptr,0);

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
