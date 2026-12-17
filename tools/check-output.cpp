// Run the actual exposure and output path with a moving synthetic HDR input.
// No swap chain, level, assets, UI, video capture or frame-rate limiter.
#include "../engine/GammaHorizon.cpp"
#include <cassert>
#include <chrono>
using namespace GammaHorizon;
using Gamma12::Backend;
using Clock=std::chrono::steady_clock;
using Image=std::vector<UINT>;
static double us(Clock::time_point start){return std::chrono::duration<double,std::micro>(Clock::now()-start).count();}
static std::vector<Image> run(bool hybrid,LUID& adapterId){
    Backend backend;
    ComPtr<ID3D11Device> d;
    ComPtr<ID3D11DeviceContext> ctx;
    if(hybrid){backend.open(nullptr,0,0,d);ctx=backend.context;}
    else dx(D3D11CreateDevice(nullptr,D3D_DRIVER_TYPE_HARDWARE,nullptr,0,nullptr,0,D3D11_SDK_VERSION,&d,nullptr,&ctx));
    ComPtr<IDXGIDevice> dxgi;dx(d.As(&dxgi));
    ComPtr<IDXGIAdapter> a;dx(dxgi->GetAdapter(&a));
    DXGI_ADAPTER_DESC device{};dx(a->GetDesc(&device));
    if(hybrid)assert(!memcmp(&adapterId,&device.AdapterLuid,sizeof adapterId));
    else adapterId=device.AdapterLuid;
    ComPtr<IDXGIAdapter3> adapter;dx(a.As(&adapter));
    auto bytes=[&](){
        DXGI_QUERY_VIDEO_MEMORY_INFO info{};
        dx(adapter->QueryVideoMemoryInfo(0,DXGI_MEMORY_SEGMENT_GROUP_LOCAL,&info));
        return double(info.CurrentUsage)/1048576.;
    };
    double initial=bytes();
    constexpr UINT w=2560,h=1440;
    std::string shader;for(auto section:shaderSections)shader+=section;
    shader+=R"(
    float4 benchPS(float4 pos:SV_Position):SV_Target{
        float2 uv=pos.xy/viewport.xy;
        float2 v=uv-float2(.4+.22*sin(camera.w),.6+.2*cos(camera.w));
        return float4(float3(.14,.045,.27)+float3(1.7,1.1,.42)*exp2(-dot(v,v)*70)
            +.043*frac((uv.x+uv.y)*43+camera.w),1);
    })";
    auto compile=[&](const char* name,const char* profile){
        ComPtr<ID3DBlob> code,err;
        auto hr=D3DCompile(shader.data(),shader.size(),"backend",nullptr,nullptr,name,profile,
            D3DCOMPILE_OPTIMIZATION_LEVEL3,0,&code,&err);
        if(FAILED(hr)&&err)throw std::runtime_error((const char*)err->GetBufferPointer());
        dx(hr);return code;
    };
    GammaMemory::Ledger ledger({1<<20,1<<20});
    Weather weather(ledger);
    auto code=compile("skyVS","vs_5_0");
    ComPtr<ID3D11VertexShader> sky;
    dx(d->CreateVertexShader(code->GetBufferPointer(),code->GetBufferSize(),nullptr,&sky));
    code=compile("benchPS","ps_5_0");
    ComPtr<ID3D11PixelShader> input;
    dx(d->CreatePixelShader(code->GetBufferPointer(),code->GetBufferSize(),nullptr,&input));
    code=compile("adaptCS","cs_5_0");
    dx(d->CreateComputeShader(code->GetBufferPointer(),code->GetBufferSize(),nullptr,&weather.adapt));
    weather.initMeter(d.Get());autoExposure=true;
    if(hybrid)weather.output12=std::make_unique<Gamma12::Develop>(backend,shader);
    else{
        code=compile("developPS","ps_5_0");
        dx(d->CreatePixelShader(code->GetBufferPointer(),code->GetBufferSize(),nullptr,&weather.develop));
    }
    auto out=Backend::colour(d.Get(),w,h);
    dx(d->CreateRenderTargetView(out.Get(),nullptr,&weather.finalView));
    D3D11_TEXTURE2D_DESC desc{};out->GetDesc(&desc);
    desc.Format=DXGI_FORMAT_R11G11B10_FLOAT;
    ComPtr<ID3D11Texture2D> hdr;
    dx(d->CreateTexture2D(&desc,nullptr,&hdr));
    dx(d->CreateShaderResourceView(hdr.Get(),nullptr,&weather.radiance));
    ComPtr<ID3D11RenderTargetView> target;
    dx(d->CreateRenderTargetView(hdr.Get(),nullptr,&target));
    D3D11_SAMPLER_DESC linear{};linear.Filter=D3D11_FILTER_MIN_MAG_MIP_LINEAR;
    linear.AddressU=linear.AddressV=linear.AddressW=D3D11_TEXTURE_ADDRESS_CLAMP;
    linear.ComparisonFunc=D3D11_COMPARISON_NEVER;linear.MaxLOD=D3D11_FLOAT32_MAX;
    dx(d->CreateSamplerState(&linear,&weather.filter));
    auto& view=weather.outputView;
    view.viewport[0]=view.frame[0]=view.frame[2]=weather.displayW=w;
    view.viewport[1]=view.frame[1]=view.frame[3]=weather.displayH=h;
    view.forward.z=view.up.y=view.right.x=view.tx=1;view.ty=.66f;
    weather.data.grade={1,1,1,.25f};weather.data.climate.w=3;weather.data.clock.x=.016f;
    auto constants=[&](UINT slot,const void* data,UINT size){
        D3D11_BUFFER_DESC cb{};cb.ByteWidth=size;cb.BindFlags=D3D11_BIND_CONSTANT_BUFFER;
        D3D11_SUBRESOURCE_DATA src{data};ComPtr<ID3D11Buffer> buffer;
        dx(d->CreateBuffer(&cb,&src,&buffer));
        ctx->CSSetConstantBuffers(slot,1,buffer.GetAddressOf());
        ctx->VSSetConstantBuffers(slot,1,buffer.GetAddressOf());
        ctx->PSSetConstantBuffers(slot,1,buffer.GetAddressOf());
        return buffer;
    };
    auto camera=constants(0,&view,sizeof view);
    weather.constants=constants(3,&weather.data,sizeof weather.data);
    ctx->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
    ctx->PSSetSamplers(2,1,weather.filter.GetAddressOf());
    D3D11_RASTERIZER_DESC raster{};raster.FillMode=D3D11_FILL_SOLID;raster.CullMode=D3D11_CULL_NONE;raster.DepthClipEnable=TRUE;
    ComPtr<ID3D11RasterizerState> rs;dx(d->CreateRasterizerState(&raster,&rs));ctx->RSSetState(rs.Get());
    D3D11_VIEWPORT vp{0,0,float(w),float(h),0,1};ctx->RSSetViewports(1,&vp);
    out->GetDesc(&desc);
    desc.BindFlags=0;desc.Usage=D3D11_USAGE_STAGING;desc.CPUAccessFlags=D3D11_CPU_ACCESS_READ;
    ComPtr<ID3D11Texture2D> staging;dx(d->CreateTexture2D(&desc,nullptr,&staging));
    std::vector<Image> images;
    std::vector<double> submit;
    double endWait=0,peak=0,total=0;
    for(int group=0;group<5;group++){
        auto batchStart=Clock::now();
        for(int frame=0;frame<8;frame++){
            view.time=float(group*8+frame)*.17f;
            ctx->UpdateSubresource(camera.Get(),0,nullptr,&view,0,0);
            ctx->OMSetRenderTargets(1,target.GetAddressOf(),nullptr);
            ctx->VSSetShader(sky.Get(),nullptr,0);ctx->PSSetShader(input.Get(),nullptr,0);ctx->Draw(3,0);
            auto start=Clock::now();
            weather.output(ctx.Get(),sky.Get(),camera.Get());
            double elapsed=us(start);
            if(group)submit.push_back(elapsed);
        }
        ctx->OMSetRenderTargets(0,nullptr,nullptr);
        ctx->CopyResource(staging.Get(),out.Get());
        D3D11_MAPPED_SUBRESOURCE m{};
        auto start=Clock::now();
        dx(ctx->Map(staging.Get(),0,D3D11_MAP_READ,0,&m));
        if(group){endWait+=us(start);total+=us(batchStart);}
        Image image(w*h);
        for(UINT y=0;y<h;y++)memcpy(image.data()+w*y,(char*)m.pData+m.RowPitch*y,w*4);
        ctx->Unmap(staging.Get(),0);
        assert(image.front()!=image[w*h/2+w/2]);
        if(group)assert(images.back()!=image);
        images.push_back(std::move(image));
        peak=std::max(peak,bytes());
        if(!group)backend.resetTimings();
    }
    std::sort(submit.begin(),submit.end());
    if(hybrid)assert(backend.submissions==32&&weather.output12->draws==40);
    printf("%s QHD CPU meter+output median %.2f us p95 %.2f us, 8-frame sync+readback %.1f us, batch/frame %.1f us, "
           "DXGI local %.1f -> %.1f MiB, DX12 lists %u, allocator stalls %u (%.1f us total)\n",
        hybrid?"11on12+12":"DX11",(submit[15]+submit[16])*.5,submit[30],endWait/4,total/32,initial,peak,backend.submissions,backend.waits,backend.stallUs());
    ctx->ClearState();
    if(hybrid)backend.drain();
    return images;
}
int main()try{
    LUID a{};
    auto first=run(false,a),second=run(true,a);
    int worst=0;
    for(size_t i=0;i<first.size();i++)for(size_t j=0;j<first[i].size();j++){
        UINT x=first[i][j],y=second[i][j];
        for(int k=0;k<4;k++,x>>=8,y>>=8)worst=std::max(worst,std::abs(int(x&255)-int(y&255)));
    }
    printf("Five QHD samples, peak RGBA8 delta %d\n",worst);
    assert(worst<=1);
    return 0;
}catch(const std::exception& e){fprintf(stderr,"%s\n",e.what());return 1;}
