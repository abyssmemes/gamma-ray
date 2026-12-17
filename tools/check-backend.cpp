#include "../engine/GammaHorizon.cpp"
#include <cassert>
using namespace Gamma12;
static void exercise(Backend& b,ID3D11Device* d,UINT w,UINT h){
    auto src=b.colour(d,w,h),dst=b.colour(d,w,h);
    ComPtr<ID3D11RenderTargetView> rtv;
    check(d->CreateRenderTargetView(src.Get(),nullptr,&rtv));
    for(int i=0;i<9;i++){
        const float value[]={float(i+1)/255.f,float(i%3==0),1,1};
        b.context->ClearRenderTargetView(rtv.Get(),value);
        auto index=b.begin();
        auto a=b.take(src.Get()),out=b.take(dst.Get());
        b.context->Flush();
        b.barrier(a.Get(),D3D12_RESOURCE_STATE_COMMON,D3D12_RESOURCE_STATE_COPY_SOURCE);
        b.barrier(out.Get(),D3D12_RESOURCE_STATE_COMMON,D3D12_RESOURCE_STATE_COPY_DEST);
        b.cmd->CopyResource(out.Get(),a.Get());
        b.barrier(a.Get(),D3D12_RESOURCE_STATE_COPY_SOURCE,D3D12_RESOURCE_STATE_COMMON);
        b.barrier(out.Get(),D3D12_RESOURCE_STATE_COPY_DEST,D3D12_RESOURCE_STATE_COMMON);
        b.execute(index);b.give(src.Get());b.give(dst.Get());
        b.present(dst.Get(),0);
    }
    D3D11_TEXTURE2D_DESC desc{};dst->GetDesc(&desc);
    desc.BindFlags=0;desc.Usage=D3D11_USAGE_STAGING;desc.CPUAccessFlags=D3D11_CPU_ACCESS_READ;
    ComPtr<ID3D11Texture2D> download;
    check(d->CreateTexture2D(&desc,nullptr,&download));
    b.context->CopyResource(download.Get(),dst.Get());
    D3D11_MAPPED_SUBRESOURCE map{};
    check(b.context->Map(download.Get(),0,D3D11_MAP_READ,0,&map));
    for(UINT j=0;j<h;j++)for(UINT i=0;i<w;i++){
        auto row=(unsigned*)((char*)map.pData+j*map.RowPitch);
        assert(row[i]==0xffff0009u);
    }
    b.context->Unmap(download.Get(),0);
    b.drain();
    printf("%ux%u: 9 DX11 -> native DX12 -> DX11 round trips, present and readback OK\n",w,h);
}
static void renderPass(Backend& b,ID3D11Device* d){
    std::string shader;
    for(auto section:GammaHorizon::shaderSections)shader+=section;
    auto pipeline=std::make_unique<Develop>(b,shader);auto& pass=*pipeline;
    const UINT k=pass.tile?pass.tile:16;
    const UINT w=8*k,h=6*k;
    auto colour=Backend::colour(d,w,h);
    ComPtr<ID3D11RenderTargetView> target;
    check(d->CreateRenderTargetView(colour.Get(),nullptr,&target));
    auto input=[&](DXGI_FORMAT format,void* data,UINT stride){
        D3D11_TEXTURE2D_DESC desc{};
        desc.Width=w;desc.Height=h;desc.MipLevels=desc.ArraySize=desc.SampleDesc.Count=1;
        desc.Format=format;desc.BindFlags=D3D11_BIND_SHADER_RESOURCE;
        if(format==DXGI_FORMAT_R32_FLOAT){
            desc.Format=DXGI_FORMAT_R32_TYPELESS;
            desc.BindFlags|=D3D11_BIND_DEPTH_STENCIL;
        }
        D3D11_SUBRESOURCE_DATA initial{data,w*stride,0};
        ComPtr<ID3D11Texture2D> tex;
        check(d->CreateTexture2D(&desc,&initial,&tex));
        D3D11_SHADER_RESOURCE_VIEW_DESC s{};
        s.ViewDimension=D3D11_SRV_DIMENSION_TEXTURE2D;s.Texture2D.MipLevels=1;s.Format=format;
        ComPtr<ID3D11ShaderResourceView> view;
        check(d->CreateShaderResourceView(tex.Get(),&s,&view));
        return view;
    };
    std::vector<float> image(w*h*4,.25f),z(w*h,.003f);
    std::vector<UINT> velocity(w*h),surface(w*h);
    const UINT yTest=k+k/2;
    surface[yTest*w+yTest]=0x80000000u;
    velocity[yTest*w+yTest+k]=101;
    z[yTest*w+yTest+3*k]=.1f;
    for(UINT y=0;y<h;y++)for(UINT x=0;x<w;x++){
        image[4*(y*w+x)]+=(x&1)*.011f;
        image[4*(y*w+x)+1]+=(y&1)*.011f;
    }
    // Equal luminance, different hue.
    image[4*(yTest*w+yTest+4*k)]+=.1f;
    image[4*(yTest*w+yTest+4*k)+1]-=.1f*.2126f/.7152f;
    auto hdr=input(DXGI_FORMAT_R32G32B32A32_FLOAT,image.data(),16);
    auto depth=input(DXGI_FORMAT_R32_FLOAT,z.data(),4);
    auto motion=input(DXGI_FORMAT_R32_UINT,velocity.data(),4);
    auto thin=input(DXGI_FORMAT_R32_UINT,surface.data(),4);
    GammaHorizon::View view{};
    view.viewport[0]=view.frame[0]=view.frame[2]=w;
    view.viewport[1]=view.frame[1]=view.frame[3]=h;
    view.alt=10;view.forward={0,0,1};view.up={0,1,0};view.right={1,0,0};
    view.ty=view.tx=.01f;
    view.jitter[3]=.5f;view.oldForward=view.forward;view.oldRight=view.right;view.oldTy=view.ty;
    GammaHorizon::Weather::Data weather{};
    weather.grade={1,1,1,.25f};weather.climate.w=3;
    std::vector<UINT> reference(w*h);
    auto readColour=[&](){
        D3D11_TEXTURE2D_DESC desc{};colour->GetDesc(&desc);
        desc.BindFlags=0;desc.Usage=D3D11_USAGE_STAGING;desc.CPUAccessFlags=D3D11_CPU_ACCESS_READ;
        ComPtr<ID3D11Texture2D> pixels;
        check(d->CreateTexture2D(&desc,nullptr,&pixels));
        b.context->CopyResource(pixels.Get(),colour.Get());
        D3D11_MAPPED_SUBRESOURCE mapped{};
        check(b.context->Map(pixels.Get(),0,D3D11_MAP_READ,0,&mapped));
        auto values=reference;
        for(UINT y=0;y<h;y++)std::memcpy(values.data()+w*y,(char*)mapped.pData+y*mapped.RowPitch,w*4);
        b.context->Unmap(pixels.Get(),0);
        return values;
    };
    pass.enableRates=false;
    pass.draw(w,h,view,weather,target.Get(),hdr.Get(),depth.Get(),motion.Get(),thin.Get());
    reference=readColour();
    assert(reference[0]!=reference[1]&&reference[0]!=reference[w]);
    // Drive the production DX11 histogram then read the very same EV and
    // signed colour volume from the DX12 shader without a CPU exposure copy.
    GammaMemory::Ledger ledger({1<<20,1<<20});
    GammaHorizon::Weather meter(ledger);meter.initMeter(d);meter.radiance=hdr;
    ComPtr<ID3DBlob> code,errors;
    check(D3DCompile(shader.data(),shader.size(),"meter",nullptr,nullptr,"adaptCS","cs_5_0",
        D3DCOMPILE_OPTIMIZATION_LEVEL3,0,&code,&errors));
    check(d->CreateComputeShader(code->GetBufferPointer(),code->GetBufferSize(),nullptr,&meter.adapt));
    auto bind=[&](UINT slot,void* data,UINT bytes){
        D3D11_BUFFER_DESC cb{};cb.ByteWidth=bytes;cb.BindFlags=D3D11_BIND_CONSTANT_BUFFER;
        D3D11_SUBRESOURCE_DATA src{data,0,0};ComPtr<ID3D11Buffer> buffer;
        check(d->CreateBuffer(&cb,&src,&buffer));b.context->CSSetConstantBuffers(slot,1,buffer.GetAddressOf());
        return buffer;
    };
    weather.clock.x=.2f;
    auto camera=bind(0,&view,sizeof view);meter.constants=bind(3,&weather,sizeof weather);
    auto drawMeter=[&](bool enable){
        meter.meter(b.context.Get(),enable);
        pass.draw(w,h,view,weather,target.Get(),hdr.Get(),depth.Get(),motion.Get(),thin.Get(),
            meter.eyeRead.Get(),meter.lut.Get());
        return readColour();
    };
    auto darker=drawMeter(true),again=drawMeter(true);
    assert((darker[0]&255)<(reference[0]&255)&&(again[0]&255)<(darker[0]&255));
    assert(drawMeter(false)==reference);
    unsigned short table[32]{};
    for(UINT i=0;i<8;i++){
        table[i*4]=65535;table[i*4+1]=i&2?65535:0;table[i*4+2]=i&4?65535:0;
    }
    assert(meter.uploadLut(d,2,100,table));
    weather.simulation.z=2;weather.simulation.w=1;
    auto graded=drawMeter(true);
    assert((graded[0]&255)>=254&&(graded[0]>>8)==(darker[0]>>8));
    pass.enableRates=pass.tile!=0;
    auto coarseGraded=drawMeter(false);
    assert((coarseGraded[0]&255)>=254&&(coarseGraded[0]>>8)==(reference[0]>>8));
    auto combined=drawMeter(true); // Same first EV step as graded, VRS active.
    drawMeter(false);
    weather.simulation.z=weather.simulation.w=0;
    meter.clearLut();
    puts("Native histogram EV, manual reset, LUT and optional VRS OK");
    pass.draw(w,h,view,weather,target.Get(),hdr.Get(),depth.Get(),motion.Get(),nullptr);
    assert(readColour()==reference);
    pass.draw(w,h,view,weather,target.Get(),hdr.Get(),depth.Get(),nullptr,thin.Get());
    assert(readColour()==reference);
    view.eyeStep.x=.2f;
    pass.draw(w,h,view,weather,target.Get(),hdr.Get(),depth.Get(),motion.Get(),thin.Get());
    assert(readColour()==reference);
    view.eyeStep.x=0;
    view.oldForward.z=.95f;
    pass.draw(w,h,view,weather,target.Get(),hdr.Get(),depth.Get(),motion.Get(),thin.Get());
    assert(readColour()==reference);
    view.oldForward=view.forward;view.oldTy=.02f;
    pass.draw(w,h,view,weather,target.Get(),hdr.Get(),depth.Get(),motion.Get(),thin.Get());
    assert(readColour()==reference);view.oldTy=view.ty;
    for(int i=0;i<6;i++){
        pass.enableRates=pass.tile&&i>1;
        pass.draw(w,h,view,weather,target.Get(),hdr.Get(),depth.Get(),motion.Get(),thin.Get());
    }
    b.drain();
    D3D11_TEXTURE2D_DESC desc{};colour->GetDesc(&desc);
    desc.BindFlags=0;desc.Usage=D3D11_USAGE_STAGING;desc.CPUAccessFlags=D3D11_CPU_ACCESS_READ;
    ComPtr<ID3D11Texture2D> pixels;check(d->CreateTexture2D(&desc,nullptr,&pixels));
    b.context->CopyResource(pixels.Get(),colour.Get());
    D3D11_MAPPED_SUBRESOURCE mapped{};
    check(b.context->Map(pixels.Get(),0,D3D11_MAP_READ,0,&mapped));
    auto first=*static_cast<UINT*>(mapped.pData);
    assert((first&255)>1&&(first&255)<254);
    std::vector<UINT> shaded(w*h);
    for(UINT y=0;y<h;y++)std::memcpy(shaded.data()+w*y,(char*)mapped.pData+y*mapped.RowPitch,w*4);
    b.context->Unmap(pixels.Get(),0);
    printf("Native HDR draw: %u frames / RGB %08x / VRS tile %u\n",pass.draws,first,pass.tile);
    if(!pass.tile)return;
    auto native=b.device.Get();
    D3D12_HEAP_PROPERTIES heap{};heap.Type=D3D12_HEAP_TYPE_READBACK;heap.CreationNodeMask=heap.VisibleNodeMask=1;
    if(!pass.rates)throw std::runtime_error("VRS map unavailable on a tier 2 adapter");
    auto t=pass.rates->GetDesc();
    D3D12_RESOURCE_DESC r{};r.Dimension=D3D12_RESOURCE_DIMENSION_BUFFER;
    r.Width=256*t.Height;r.Height=r.DepthOrArraySize=r.MipLevels=r.SampleDesc.Count=1;r.Layout=D3D12_TEXTURE_LAYOUT_ROW_MAJOR;
    ComPtr<ID3D12Resource> read;
    check(native->CreateCommittedResource(&heap,D3D12_HEAP_FLAG_NONE,&r,D3D12_RESOURCE_STATE_COPY_DEST,nullptr,IID_PPV_ARGS(&read)));
    auto slot=b.begin();
    b.barrier(pass.rates.Get(),D3D12_RESOURCE_STATE_UNORDERED_ACCESS,D3D12_RESOURCE_STATE_COPY_SOURCE);
    D3D12_TEXTURE_COPY_LOCATION a{},dest{};
    a.pResource=pass.rates.Get();dest.pResource=read.Get();dest.Type=D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT;
    dest.PlacedFootprint.Footprint={DXGI_FORMAT_R8_UINT,UINT(t.Width),t.Height,1,256};
    b.cmd->CopyTextureRegion(&dest,0,0,0,&a,nullptr);
    b.barrier(pass.rates.Get(),D3D12_RESOURCE_STATE_COPY_SOURCE,D3D12_RESOURCE_STATE_UNORDERED_ACCESS);
    b.execute(slot);b.drain();
    void* ptr=nullptr;check(read->Map(0,nullptr,&ptr));
    const auto* data=static_cast<unsigned char*>(ptr);
    for(unsigned x:{1u,2u,4u,5u})assert(data[256+x]==0);
    unsigned coarse=0;
    for(UINT y=0;y<t.Height;y++)for(UINT x=0;x<t.Width;x++)coarse+=data[256*y+x]==5;
    assert(coarse>0);
    UINT changed=0,gradedChanges=0;
    for(UINT y=0;y<h;++y)for(UINT x=0;x<w;++x){
        const auto pixel=y*w+x;
        if(data[(y/pass.tile)*256+x/pass.tile]==5){
            assert(shaded[pixel]==shaded[(y&~1u)*w+(x&~1u)]);
            changed+=shaded[pixel]!=reference[pixel];
            assert(combined[pixel]==combined[(y&~1u)*w+(x&~1u)]);
            gradedChanges+=combined[pixel]!=graded[pixel];
        }else{
            assert(shaded[pixel]==reference[pixel]);
            assert(combined[pixel]==graded[pixel]);
        }
    }
    assert(changed>0&&gradedChanges>0);
    printf("Combined VRS, auto EV and LUT: %u changed, protected pixels exact\n",gradedChanges);
    printf("Actual VRS draw: %u changed, native protected and missing-input fallback exact\n",changed);
    printf("Native VRS map: %u coarse tiles; near, foliage and motion guarded\n",coarse);
    read->Unmap(0,nullptr);

    // A focused 1 m subject sets the automatic plane. Compare the resolve
    // against full rate using the same HDR pattern and a 50 m background.
    meter.temporalActive=true;meter.priorSurfaceRead=thin;
    assert(!meter.rateSurface());
    meter.surfaceRead=motion;assert(meter.rateSurface()==thin.Get());
    meter.temporalActive=false;assert(meter.rateSurface()==motion.Get());
    meter.surfaceRead.Reset();meter.priorSurfaceRead.Reset();
    meter.initLens(d);
    check(D3DCompile(shader.data(),shader.size(),"lens",nullptr,nullptr,"autofocusCS","cs_5_0",
        D3DCOMPILE_OPTIMIZATION_LEVEL3,0,code.ReleaseAndGetAddressOf(),errors.ReleaseAndGetAddressOf()));
    check(d->CreateComputeShader(code->GetBufferPointer(),code->GetBufferSize(),nullptr,&meter.focusMeter));
    std::vector<float> close(w*h,.15f);
    meter.depth=input(DXGI_FORMAT_R32_FLOAT,close.data(),4);
    meter.trackSubject(b.context.Get(),camera.Get());
    ID3D11ShaderResourceView* empty=nullptr;
    b.context->VSSetShaderResources(41,1,&empty);b.context->PSSetShaderResources(41,1,&empty);
    D3D11_TEXTURE2D_DESC out{};out.Width=w;out.Height=h;
    out.ArraySize=out.MipLevels=out.SampleDesc.Count=1;
    out.Format=DXGI_FORMAT_R11G11B10_FLOAT;out.BindFlags=D3D11_BIND_RENDER_TARGET;
    ComPtr<ID3D11Texture2D> sharp,download;check(d->CreateTexture2D(&out,nullptr,&sharp));
    ComPtr<ID3D11RenderTargetView> lens;check(d->CreateRenderTargetView(sharp.Get(),nullptr,&lens));
    out.BindFlags=0;out.Usage=D3D11_USAGE_STAGING;out.CPUAccessFlags=D3D11_CPU_ACCESS_READ;
    check(d->CreateTexture2D(&out,nullptr,&download));
    // A smooth ramp survives the real half-resolution aperture prefilter.
    for(UINT y=0;y<h;y++)for(UINT x=0;x<w;x++)
        image[4*(y*w+x)+2]=.26f+.008f*x/k;
    hdr=input(DXGI_FORMAT_R32G32B32A32_FLOAT,image.data(),16);
    meter.output12=std::move(pipeline);
    meter.cacheMirror=false;meter.temporalActive=true;meter.source=hdr;meter.lit=lens;
    meter.depth=depth;meter.surfaceRead=motion;meter.priorSurfaceRead=thin;meter.motionRead=motion;
    meter.drawW=w;meter.drawH=h;
    view.plantMotion=1;meter.outputView=view;
    b.context->UpdateSubresource(camera.Get(),0,nullptr,&view,0,0);
    auto make=[&](const char* entry,const char* profile){
        check(D3DCompile(shader.data(),shader.size(),"lens",nullptr,nullptr,entry,profile,
            D3DCOMPILE_OPTIMIZATION_LEVEL3,0,code.ReleaseAndGetAddressOf(),errors.ReleaseAndGetAddressOf()));
    };
    make("skyVS","vs_5_0");ComPtr<ID3D11VertexShader> vs;
    check(d->CreateVertexShader(code->GetBufferPointer(),code->GetBufferSize(),nullptr,&vs));
    make("lensPrefilterPS","ps_5_0");
    check(d->CreatePixelShader(code->GetBufferPointer(),code->GetBufferSize(),nullptr,&meter.lensPrefilter));
    make("lensPS","ps_5_0");
    check(d->CreatePixelShader(code->GetBufferPointer(),code->GetBufferSize(),nullptr,&meter.lens));
    out.Width=w/2;out.Height=h/2;out.Format=DXGI_FORMAT_R16G16B16A16_FLOAT;
    out.BindFlags=D3D11_BIND_SHADER_RESOURCE|D3D11_BIND_RENDER_TARGET;
    out.Usage=D3D11_USAGE_DEFAULT;out.CPUAccessFlags=0;
    ComPtr<ID3D11Texture2D> half;check(d->CreateTexture2D(&out,nullptr,&half));
    check(d->CreateRenderTargetView(half.Get(),nullptr,&meter.reflection));
    check(d->CreateShaderResourceView(half.Get(),nullptr,&meter.mirror));
    D3D11_RASTERIZER_DESC rs{};rs.FillMode=D3D11_FILL_SOLID;rs.CullMode=D3D11_CULL_NONE;
    ComPtr<ID3D11RasterizerState> raster;check(d->CreateRasterizerState(&rs,&raster));
    D3D11_SAMPLER_DESC sm{};sm.Filter=D3D11_FILTER_MIN_MAG_MIP_LINEAR;
    sm.AddressU=sm.AddressV=sm.AddressW=D3D11_TEXTURE_ADDRESS_CLAMP;sm.MaxLOD=1;
    sm.ComparisonFunc=D3D11_COMPARISON_NEVER;
    ComPtr<ID3D11SamplerState> sampler;check(d->CreateSamplerState(&sm,&sampler));
    b.context->RSSetState(raster.Get());
    b.context->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
    b.context->VSSetShader(vs.Get(),nullptr,0);
    b.context->VSSetConstantBuffers(0,1,camera.GetAddressOf());
    b.context->PSSetConstantBuffers(0,1,camera.GetAddressOf());
    b.context->PSSetConstantBuffers(3,1,meter.constants.GetAddressOf());
    b.context->PSSetSamplers(2,1,sampler.GetAddressOf());
    auto focus=[&](bool useRates,float plane,float aperture){
        pass.enableRates=useRates;weather.optics.x=plane;weather.optics.y=aperture;
        meter.data=weather;meter.tracking=aperture<0;
        b.context->UpdateSubresource(meter.constants.Get(),0,nullptr,&weather,0,0);
        b.context->PSSetShaderResources(2,1,depth.GetAddressOf());
        b.context->PSSetShaderResources(41,1,meter.lensStateRead.GetAddressOf());
        UINT before=pass.draws;
        meter.focusScene(b.context.Get());
        assert(pass.draws==before+unsigned(useRates));
        b.context->OMSetRenderTargets(0,nullptr,nullptr);
        b.context->CopyResource(download.Get(),sharp.Get());
        D3D11_MAPPED_SUBRESOURCE m{};check(b.context->Map(download.Get(),0,D3D11_MAP_READ,0,&m));
        std::vector<UINT> result(w*h);
        for(UINT y=0;y<h;++y)memcpy(result.data()+w*y,(char*)m.pData+y*m.RowPitch,w*4);
        b.context->Unmap(download.Get(),0);
        return result;
    };
    auto fixed=focus(false,50,8),inFocus=focus(true,50,8);
    assert(fixed==inFocus&&fixed[0]!=fixed[1]);
    auto normal=focus(false,0,-1),reduced=focus(true,0,-1);
    assert(normal!=fixed);assert(normal!=reduced);
    assert(pass.canShadeLens(view,w,h));
    view.eyeStep.x=.2f;assert(!pass.canShadeLens(view,w,h));view.eyeStep.x=0;
    view.frame[2]=w*2;assert(!pass.canShadeLens(view,w,h));view.frame[2]=w;
    UINT count=0;
    for(UINT y=0;y<h;y++)for(UINT x=0;x<w;x++){
        if(normal[y*w+x]==reduced[y*w+x])continue;
        assert(x>=k&&y>=k&&x<w-k&&y<h-k);
        assert(y/k!=1||(x/k!=1&&x/k!=2&&x/k!=4&&x/k!=5));
        assert(reduced[y*w+x]==reduced[(y&~1u)*w+(x&~1u)]);
        count++;
    }
    b.context->ClearState();
    printf("Automatic lens VRS: %u changed, in-focus and protected samples exact\n",count);
}
int main()try{
    auto wnd=CreateWindowW(L"STATIC",L"Gamma swap test",WS_POPUP,0,0,96,64,nullptr,nullptr,GetModuleHandleW(nullptr),nullptr);
    assert(wnd);
    {
        Backend backend;ComPtr<ID3D11Device> raster;
        backend.open(wnd,96,64,raster);
        exercise(backend,raster.Get(),96,64);
        check(backend.chain->ResizeBuffers(0,128,72,DXGI_FORMAT_UNKNOWN,0));
        exercise(backend,raster.Get(),128,72);
        renderPass(backend,raster.Get());
        check(backend.device->GetDeviceRemovedReason());
    }
    DestroyWindow(wnd);
    return 0;
}catch(const std::exception& e){fprintf(stderr,"%s\n",e.what());return 1;}
