#include "../engine/GammaHorizon.cpp"
#include "../engine/GammaUpscale12.h"
#include <cassert>
#include <DirectXPackedVector.h>
using namespace Gamma12;
static int mode=GammaVideo::IntelXeSS;
static void vectors(Backend& b,ID3D11Device* d){
    using GammaHorizon::Weather;
    using GammaHorizon::View;
    GammaMemory::Ledger ledger({0,0});
    Weather weather(ledger);
    auto ctx=b.context.Get();
    weather.width=weather.displayW=1920;weather.height=weather.displayH=1080;
    weather.configureUpscale(b,d,mode);
    if(!weather.upscale)throw std::runtime_error("Temporal provider unavailable");
    auto& sr=*weather.upscale;
    weather.drawW=sr.w;weather.drawH=sr.h;
    std::string shader;for(auto section:GammaHorizon::shaderSections)shader+=section;
    auto compile=[&](const char* entry,const char* profile){
        ComPtr<ID3DBlob> code,err;
        auto result=D3DCompile(shader.data(),shader.size(),"upscale",nullptr,nullptr,entry,profile,
            D3DCOMPILE_OPTIMIZATION_LEVEL3,0,&code,&err);
        if(FAILED(result)&&err)throw std::runtime_error((char*)err->GetBufferPointer());
        check(result);return code;
    };
    compile("speckPS","ps_5_0");
    auto vs=compile("skyVS","vs_5_0"),ps=compile("upscalePS","ps_5_0");
    ComPtr<ID3D11VertexShader> sky;
    check(d->CreateVertexShader(vs->GetBufferPointer(),vs->GetBufferSize(),nullptr,&sky));
    check(d->CreatePixelShader(ps->GetBufferPointer(),ps->GetBufferSize(),nullptr,&weather.upscaleInputs));
    D3D11_RASTERIZER_DESC rs{};rs.FillMode=D3D11_FILL_SOLID;rs.CullMode=D3D11_CULL_NONE;rs.DepthClipEnable=TRUE;
    ComPtr<ID3D11RasterizerState> raster;check(d->CreateRasterizerState(&rs,&raster));
    ctx->RSSetState(raster.Get());
    ctx->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
    View& v=weather.outputView;
    v={};v.right=v.oldRight={1,0,0};v.up=v.oldUp={0,1,0};v.forward=v.oldForward={0,0,1};
    v.tx=v.ty=v.oldTx=v.oldTy=1;
    v.viewport[0]=float(sr.w);v.viewport[1]=float(sr.h);
    v.jitter[0]=.6f/sr.w;v.jitter[1]=-.5f/sr.h;
    v.jitter[3]=1;v.eyeStep={.1f,0,0};v.alt=1;v.plantMotion=1;
    weather.temporalActive=weather.upscaleFrame=true;assert(!weather.nativeTaa());
    D3D11_BUFFER_DESC cb{};cb.BindFlags=D3D11_BIND_CONSTANT_BUFFER;cb.ByteWidth=sizeof(View);
    ComPtr<ID3D11Buffer> buffer;check(d->CreateBuffer(&cb,nullptr,&buffer));
    ctx->VSSetConstantBuffers(0,1,buffer.GetAddressOf());ctx->PSSetConstantBuffers(0,1,buffer.GetAddressOf());
    D3D11_TEXTURE2D_DESC desc{};sr.images[2]->GetDesc(&desc);
    std::vector<float> z(sr.w*sr.h,.015f);
    std::vector<UINT> motion(z.size());
    z[0]=0;motion[1]=0xc0000000u;motion[2]=128;
    auto bind=[&](DXGI_FORMAT format,const void* data,ID3D11ShaderResourceView** srv){
        desc.Format=format;D3D11_SUBRESOURCE_DATA pixels{data,4*sr.w,0};
        ComPtr<ID3D11Texture2D> img;
        check(d->CreateTexture2D(&desc,&pixels,&img));
        check(d->CreateShaderResourceView(img.Get(),nullptr,srv));
    };
    bind(DXGI_FORMAT_R32_FLOAT,z.data(),&weather.depth);
    bind(DXGI_FORMAT_R32_UINT,motion.data(),&weather.motionRead);
    auto image=Backend::colour(d,sr.w,sr.h);
    ComPtr<ID3D11ShaderResourceView> input;check(d->CreateShaderResourceView(image.Get(),nullptr,&input));
    ComPtr<ID3D11RenderTargetView> rt;check(d->CreateRenderTargetView(image.Get(),nullptr,&rt));
    const float grey[]={.4f,.4f,.4f,1};ctx->ClearRenderTargetView(rt.Get(),grey);
    auto sample=[&](int n,UINT x,UINT y){
        D3D11_TEXTURE2D_DESC read{};sr.images[n]->GetDesc(&read);
        read.Width=read.Height=1;read.Usage=D3D11_USAGE_STAGING;read.BindFlags=0;read.CPUAccessFlags=D3D11_CPU_ACCESS_READ;
        ComPtr<ID3D11Texture2D> data;check(d->CreateTexture2D(&read,nullptr,&data));
        D3D11_BOX box{x,y,0,x+1,y+1,1};
        ctx->CopySubresourceRegion(data.Get(),0,0,0,0,sr.images[n].Get(),0,&box);
        D3D11_MAPPED_SUBRESOURCE map{};check(ctx->Map(data.Get(),0,D3D11_MAP_READ,0,&map));
        float value=n==4?*(unsigned char*)map.pData/255.f:n==2?*(float*)map.pData:DirectX::PackedVector::XMConvertHalfToFloat(((UINT16*)map.pData)[n==0?3:0]);
        ctx->Unmap(data.Get(),0);return value;
    };
    const float alpha[]={.35f,0,0,0};ctx->ClearRenderTargetView(sr.coverage.Get(),alpha);
    auto frame=[&](){
        ctx->UpdateSubresource(buffer.Get(),0,nullptr,&v,0,0);
        if(!weather.reconstruct(ctx,sky.Get(),input.Get()))throw std::runtime_error("Temporal frame");
    };
    frame();
    assert(sample(4,1,0)==1&&std::abs(sample(4,3,0)-.35f)<.01f);
    assert(*weather.previousDepth()==sr.previous.Get());
    assert(std::abs(sample(0,3,0)-.015f)<.0001f&&std::abs(sample(0,0,sr.h-1)+.15f)<.001f);
    const float dx=sample(1,3,0),water=sample(2,0,sr.h-1);
    printf("Motion %.4f px, pond Z %.4f\n",dx,water);
    if(std::abs(dx-.005f*sr.w)>.02f||std::abs(sample(1,0,0))>.01f||sample(1,1,0)!=0||
       sample(1,2,0)<dx*2||std::abs(water-.15f)>.001f||sample(1,0,sr.h-1)<9*dx)
        throw std::runtime_error("Motion convention");
    v.jitter[3]=0;frame();
    assert(sample(1,3,0)==0);
    ctx->ClearState();weather.releaseUpscale();
    assert(weather.upscaleBudget.snapshot().total.empty());
}
static void exercise(Backend& b,ID3D11Device* d,UINT w,UINT h){
    auto sr=Upscale::open(b,w,h,mode);
    sr->allocate(d,w,h);
    auto ctx=b.context.Get();
    for(int i=0;i<6;i++){
        float colour[]={i<3?.25f:1.f,.5f,.125f,1};
        float motion[]={i==2?-1.f:0,0,0,0};
        float depth[]={.2f,0,0,0};
        ctx->ClearRenderTargetView(sr->inputs[0].Get(),colour);
        ctx->ClearRenderTargetView(sr->inputs[1].Get(),motion);
        ctx->ClearRenderTargetView(sr->inputs[2].Get(),depth);
        ctx->ClearRenderTargetView(sr->inputs[3].Get(),depth);
        assert(sr->execute(i%2?.5f/sr->w:-.5f/sr->w,0,i==3));
        if(i!=2&&i!=3&&i!=5)continue;
        D3D11_TEXTURE2D_DESC desc{};
        sr->images[3]->GetDesc(&desc);
        assert(desc.Width==w&&desc.Height==h);
        desc.Usage=D3D11_USAGE_STAGING;desc.BindFlags=0;desc.CPUAccessFlags=D3D11_CPU_ACCESS_READ;
        ComPtr<ID3D11Texture2D> read;
        check(d->CreateTexture2D(&desc,nullptr,&read));
        ctx->CopyResource(read.Get(),sr->images[3].Get());
        D3D11_MAPPED_SUBRESOURCE map{};
        check(ctx->Map(read.Get(),0,D3D11_MAP_READ,0,&map));
        float worst=0;
        for(UINT y=8;y<h-8;y+=17)for(UINT x=8;x<w-8;x+=13){
            auto row=reinterpret_cast<const UINT16*>(static_cast<const char*>(map.pData)+y*map.RowPitch);
            for(int k=0;k<3;k++){
                float c=DirectX::PackedVector::XMConvertHalfToFloat(row[x*4+k]);
                assert(std::isfinite(c));
                worst=std::max(worst,std::abs(c-colour[k]));
            }
        }
        ctx->Unmap(read.Get(),0);
        printf("Mode %d %ux%u -> %ux%u, frame %d, worst %.5f, budget %llu\n",mode,sr->w,sr->h,w,h,i,worst,sr->bytes);
        if(worst>.05f)throw std::runtime_error("Unexpected HDR output");
    }
}
int wmain(int argc,wchar_t** argv)try{
    Backend b;ComPtr<ID3D11Device> dev;
    b.open(nullptr,1920,1080,dev);
    if(argc==2&&!wcscmp(argv[1],L"--missing")){
        for(int absent:{GammaVideo::IntelXeSS,GammaVideo::NvidiaDLSS,GammaVideo::AmdFSR}){
        assert(!Upscale::installed(absent));
        GammaMemory::Ledger ledger({0,0});GammaHorizon::Weather w(ledger);
        w.width=w.displayW=1920;w.height=w.displayH=1080;w.temporalActive=true;
        w.configureUpscale(b,dev.Get(),absent);w.configureUpscale(b,dev.Get(),absent);
        assert(w.upscaleFailed&&!w.upscale&&!w.upscaleFrame&&w.nativeTaa());
        assert(w.upscaleBudget.snapshot().total.empty());
        }
        puts("All three runtimes missing, native TAA and empty budget OK");
        return 0;
    }
    if(Upscale::requested())mode=Upscale::requested();
    assert(Upscale::installed(mode));
    vectors(b,dev.Get());
    for(UINT rows:GammaVideo::heights)exercise(b,dev.Get(),rows*16/9,rows);
    return 0;
}catch(const std::exception& e){fprintf(stderr,"%s\n",e.what());return 1;}
