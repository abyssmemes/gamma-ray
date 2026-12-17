#include "../engine/GammaHorizon.cpp"
#include <cassert>
using namespace GammaHorizon;

// Run the production temporal resolve twice. Outside the active view
// alternate between matching background and fully occluding foreground.
static void checkEdges(ID3D11Device* d,ID3D11DeviceContext* ctx,const std::string& shader){
    const UINT w=64,h=48,W=48,H=30;
    auto compile=[&](const char* name,const char* target){
        ComPtr<ID3DBlob> blob,errors;
        auto hr=D3DCompile(shader.data(),shader.size(),"history",nullptr,nullptr,name,target,
            D3DCOMPILE_OPTIMIZATION_LEVEL3,0,&blob,&errors);
        if(FAILED(hr)&&errors)throw std::runtime_error((char*)errors->GetBufferPointer());
        dx(hr);return blob;
    };
    auto vs=compile("skyVS","vs_5_0"),ps=compile("temporalPS","ps_5_0");
    ComPtr<ID3D11VertexShader> sky;ComPtr<ID3D11PixelShader> taa;
    dx(d->CreateVertexShader(vs->GetBufferPointer(),vs->GetBufferSize(),nullptr,&sky));
    dx(d->CreatePixelShader(ps->GetBufferPointer(),ps->GetBufferSize(),nullptr,&taa));
    D3D11_TEXTURE2D_DESC desc{};
    desc.Width=w;desc.Height=h;desc.ArraySize=desc.MipLevels=desc.SampleDesc.Count=1;
    desc.Format=DXGI_FORMAT_R32G32B32A32_FLOAT;desc.BindFlags=D3D11_BIND_SHADER_RESOURCE;
    using Pixel=std::array<float,4>;
    std::vector<Pixel> history(w*h),source(w*h);
    for(UINT i=0;i<w*h;i++)source[i]={float((i+i/w)%2),.2f,.2f,1};
    ComPtr<ID3D11Texture2D> past,current,depth,result,download;
    ComPtr<ID3D11ShaderResourceView> old,image,z;
    D3D11_SUBRESOURCE_DATA init{source.data(),w*16,0};
    dx(d->CreateTexture2D(&desc,nullptr,&past));dx(d->CreateTexture2D(&desc,&init,&current));
    dx(d->CreateShaderResourceView(past.Get(),nullptr,&old));dx(d->CreateShaderResourceView(current.Get(),nullptr,&image));
    desc.BindFlags=D3D11_BIND_RENDER_TARGET;dx(d->CreateTexture2D(&desc,nullptr,&result));
    ComPtr<ID3D11RenderTargetView> rt;dx(d->CreateRenderTargetView(result.Get(),nullptr,&rt));
    desc.BindFlags=0;desc.Usage=D3D11_USAGE_STAGING;desc.CPUAccessFlags=D3D11_CPU_ACCESS_READ;
    dx(d->CreateTexture2D(&desc,nullptr,&download));
    desc.Usage=D3D11_USAGE_DEFAULT;desc.CPUAccessFlags=0;desc.BindFlags=D3D11_BIND_SHADER_RESOURCE;desc.Format=DXGI_FORMAT_R32_FLOAT;
    std::vector<float> values(w*h,.05f);init={values.data(),w*4,0};
    dx(d->CreateTexture2D(&desc,&init,&depth));dx(d->CreateShaderResourceView(depth.Get(),nullptr,&z));
    View view{};view.right=view.oldRight={1,0,0};view.up=view.oldUp={0,1,0};
    view.forward=view.oldForward={0,0,1};view.tx=view.ty=view.oldTx=view.oldTy=1;
    view.viewport[0]=W;view.viewport[1]=H;view.frame[0]=w;view.frame[1]=h;
    view.jitter[3]=.8f;
    D3D11_BUFFER_DESC cb{};cb.ByteWidth=sizeof(view);cb.BindFlags=D3D11_BIND_CONSTANT_BUFFER;
    ComPtr<ID3D11Buffer> constants;init={&view,0,0};dx(d->CreateBuffer(&cb,&init,&constants));
    D3D11_SAMPLER_DESC sm{};sm.Filter=D3D11_FILTER_MIN_MAG_MIP_LINEAR;
    sm.AddressU=sm.AddressV=sm.AddressW=D3D11_TEXTURE_ADDRESS_CLAMP;
    sm.ComparisonFunc=D3D11_COMPARISON_NEVER;sm.MaxLOD=1;
    ComPtr<ID3D11SamplerState> sampler;dx(d->CreateSamplerState(&sm,&sampler));
    D3D11_RASTERIZER_DESC rs{};rs.FillMode=D3D11_FILL_SOLID;rs.CullMode=D3D11_CULL_NONE;rs.DepthClipEnable=TRUE;
    ComPtr<ID3D11RasterizerState> raster;dx(d->CreateRasterizerState(&rs,&raster));
    ctx->RSSetState(raster.Get());
    D3D11_VIEWPORT vp{0,0,W,H,0,1};ctx->RSSetViewports(1,&vp);
    ctx->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
    ctx->VSSetShader(sky.Get(),nullptr,0);ctx->PSSetShader(taa.Get(),nullptr,0);
    ctx->VSSetConstantBuffers(0,1,constants.GetAddressOf());ctx->PSSetConstantBuffers(0,1,constants.GetAddressOf());
    ctx->PSSetSamplers(2,1,sampler.GetAddressOf());
    ctx->PSSetShaderResources(2,1,z.GetAddressOf());ctx->PSSetShaderResources(11,1,image.GetAddressOf());
    auto frame=[&](float inside,float outside){
        for(UINT i=0;i<w*h;i++){
            const bool active=i%w<W&&i/w<H;
            history[i]={active?.65f:outside*16,.2f,.2f,active?inside:outside};
        }
        ctx->UpdateSubresource(past.Get(),0,nullptr,history.data(),w*16,0);
        ctx->PSSetShaderResources(25,1,old.GetAddressOf());ctx->OMSetRenderTargets(1,rt.GetAddressOf(),nullptr);
        ctx->Draw(3,0);
        ctx->OMSetRenderTargets(0,nullptr,nullptr);ID3D11ShaderResourceView* none=nullptr;ctx->PSSetShaderResources(25,1,&none);
        ctx->CopyResource(download.Get(),result.Get());
        D3D11_MAPPED_SUBRESOURCE mapped{};dx(ctx->Map(download.Get(),0,D3D11_MAP_READ,0,&mapped));
        std::vector<Pixel> pixels(W*H);
        for(UINT y=0;y<H;++y)memcpy(pixels.data()+W*y,(char*)mapped.pData+mapped.RowPitch*y,16*W);
        ctx->Unmap(download.Get(),0);
        return pixels;
    };
    auto reference=frame(.25f,.25f),poison=frame(.25f,.05f),matched=frame(.05f,.05f);
    check(reference==poison&&reference!=matched&&reference.back()[3]==.05f,"inactive history changed resolve");
    ctx->ClearState();puts("TAA edge isolation and valid history response OK");
}
// Exercise the DX11 path with a quadrant pattern, a poison border and a
// native-pixel HUD. Use the same shaders and Weather::output as the runtime.
static void checkDisplay(const std::string& shader){
    ComPtr<ID3D11Device> d;ComPtr<ID3D11DeviceContext> ctx;
    dx(D3D11CreateDevice(nullptr,D3D_DRIVER_TYPE_HARDWARE,nullptr,0,nullptr,0,D3D11_SDK_VERSION,&d,nullptr,&ctx));
    auto compile=[&](const char* name,const char* profile){
        ComPtr<ID3DBlob> blob,err;
        auto hr=D3DCompile(shader.data(),shader.size(),"display",nullptr,nullptr,name,profile,D3DCOMPILE_OPTIMIZATION_LEVEL3,0,&blob,&err);
        if(FAILED(hr)&&err)throw std::runtime_error((char*)err->GetBufferPointer());
        dx(hr);return blob;
    };
    GammaMemory::Ledger ledger({0,0});Weather weather(ledger);
    ComPtr<ID3D11VertexShader> sky;ComPtr<ID3D11PixelShader> hud;
    auto vs=compile("skyVS","vs_5_0"),ps=compile("developPS","ps_5_0"),strip=compile("hudPS","ps_5_0");
    dx(d->CreateVertexShader(vs->GetBufferPointer(),vs->GetBufferSize(),nullptr,&sky));
    dx(d->CreatePixelShader(ps->GetBufferPointer(),ps->GetBufferSize(),nullptr,&weather.develop));
    dx(d->CreatePixelShader(strip->GetBufferPointer(),strip->GetBufferSize(),nullptr,&hud));
    auto constant=[&](UINT size){
        D3D11_BUFFER_DESC desc{};desc.ByteWidth=size;desc.BindFlags=D3D11_BIND_CONSTANT_BUFFER;
        ComPtr<ID3D11Buffer> buf;dx(d->CreateBuffer(&desc,nullptr,&buf));return buf;
    };
    auto viewBuffer=constant(sizeof(View));weather.constants=constant(sizeof(Weather::Data));
    weather.data.grade={1,1,1,0};weather.data.climate.w=3;
    weather.bind(ctx.Get());
    constexpr UINT W=2560,H=1440;
    auto input=Gamma12::Backend::colour(d.Get(),W,H);
    dx(d->CreateShaderResourceView(input.Get(),nullptr,&weather.radiance));
    weather.width=W;weather.height=H;
    auto mask=Gamma12::Backend::colour(d.Get(),32,8);
    ComPtr<ID3D11ShaderResourceView> pattern;
    dx(d->CreateShaderResourceView(mask.Get(),nullptr,&pattern));
    UINT dots[8*32];
    for(UINT i=0;i<256;i++)dots[i]=(i+i/32)%2?0xff010203u:0xfffdfcfbu;
    ctx->UpdateSubresource(mask.Get(),0,nullptr,dots,128,0);
    D3D11_SAMPLER_DESC sm{};sm.Filter=D3D11_FILTER_MIN_MAG_MIP_LINEAR;
    sm.AddressU=sm.AddressV=sm.AddressW=D3D11_TEXTURE_ADDRESS_CLAMP;
    sm.ComparisonFunc=D3D11_COMPARISON_NEVER;sm.MaxLOD=1;
    dx(d->CreateSamplerState(&sm,&weather.filter));
    ctx->PSSetSamplers(2,1,weather.filter.GetAddressOf());
    D3D11_RASTERIZER_DESC rs{};rs.FillMode=D3D11_FILL_SOLID;rs.CullMode=D3D11_CULL_NONE;rs.DepthClipEnable=TRUE;
    ComPtr<ID3D11RasterizerState> raster;dx(d->CreateRasterizerState(&rs,&raster));
    ctx->RSSetState(raster.Get());ctx->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
    ctx->VSSetConstantBuffers(0,1,viewBuffer.GetAddressOf());ctx->PSSetConstantBuffers(0,1,viewBuffer.GetAddressOf());
    std::vector<UINT> pixels(W*H);
    const UINT colours[]={0xff303030u,0xff202080u,0xff904020u,0xff208020u};
    UINT expected[4]{};
    for(UINT rows:GammaVideo::heights){
        const UINT cols=rows*16/9;
        const UINT margin=UINT(22*std::max(.9f,rows/1080.f)+.5f);
        auto target=Gamma12::Backend::colour(d.Get(),cols,rows);
        weather.displayW=cols;weather.displayH=rows;weather.finalView.Reset();
        dx(d->CreateRenderTargetView(target.Get(),nullptr,&weather.finalView));
        D3D11_TEXTURE2D_DESC desc{};target->GetDesc(&desc);
        desc.BindFlags=0;desc.Usage=D3D11_USAGE_STAGING;desc.CPUAccessFlags=D3D11_CPU_ACCESS_READ;
        ComPtr<ID3D11Texture2D> read;dx(d->CreateTexture2D(&desc,nullptr,&read));
        for(UINT percent:{100u,70u,95u}){
            GammaVideo::Scale controller;controller.percent=percent;
            weather.resizeView(controller.rows(rows));
            UINT w=weather.drawW,h=weather.drawH;
            std::fill(pixels.begin(),pixels.end(),0xffff00ffu);
            for(UINT y=0;y<h;++y)for(UINT x=0;x<w;++x)pixels[y*W+x]=colours[(x>=w/2)+2*(y>=h/2)];
            ctx->UpdateSubresource(input.Get(),0,nullptr,pixels.data(),W*4,0);
            View v{};v.viewport[0]=float(w);v.viewport[1]=float(h);v.frame[0]=W;v.frame[1]=H;
            v.frame[2]=float(cols);v.frame[3]=float(rows);
            ctx->UpdateSubresource(viewBuffer.Get(),0,nullptr,&v,0,0);
            weather.output(ctx.Get(),sky.Get(),viewBuffer.Get());
            ctx->PSSetShader(hud.Get(),nullptr,0);ctx->PSSetShaderResources(39,1,pattern.GetAddressOf());
            for(UINT top:{margin,rows-8-margin}){
                D3D11_VIEWPORT vp{float(margin),float(top),32,8,0,1};
                ctx->RSSetViewports(1,&vp);ctx->Draw(3,0);
            }
            ctx->OMSetRenderTargets(0,nullptr,nullptr);
            ctx->CopyResource(read.Get(),target.Get());
            D3D11_MAPPED_SUBRESOURCE map{};dx(ctx->Map(read.Get(),0,D3D11_MAP_READ,0,&map));
            auto at=[&](UINT x,UINT y){return ((const UINT*)((const char*)map.pData+y*map.RowPitch))[x];};
            for(UINT top:{margin,rows-8-margin})for(UINT i=0;i<256;i++)
                check(at(margin+i%32,top+i/32)==dots[i],"HUD was resampled");
            for(UINT j=0;j<4;j++){
                UINT corner=at((j&1)?cols-1:0,(j&2)?rows-1:0);
                if(!expected[j])expected[j]=corner;
                for(UINT k=0;k<j;k++)check(corner!=expected[k],"lost quadrant");
                check(corner==expected[j]&&at(cols/2+((j&1)?4:-4),rows/2+((j&2)?4:-4))==corner,
                      "scaled output wrong source coordinates");
            }
            ctx->Unmap(read.Get(),0);
        }
    }
    ctx->ClearState();puts("DX11 scaled colour and pixel-exact top/bottom HUD OK");
}
int wmain()try{
    Gamma12::Backend backend;
    ComPtr<ID3D11Device> d;
    constexpr UINT w=2560,h=1440,pitch=w/8,n=pitch*(h/8);
    backend.open(nullptr,w,h,d);
    auto ctx=backend.context.Get();
    std::string shader;for(auto section:shaderSections)shader+=section;
    checkEdges(d.Get(),ctx,shader);
    checkDisplay(shader);
    ComPtr<ID3DBlob> code,err;
    auto hr=D3DCompile(shader.data(),shader.size(),"depth",nullptr,nullptr,"depthCS","cs_5_0",
        D3DCOMPILE_OPTIMIZATION_LEVEL3,0,&code,&err);
    if(FAILED(hr)&&err)throw std::runtime_error((char*)err->GetBufferPointer());
    dx(hr);
    ComPtr<ID3D11ComputeShader> reduce;
    dx(d->CreateComputeShader(code->GetBufferPointer(),code->GetBufferSize(),nullptr,&reduce));
    auto texture=[&](DXGI_FORMAT format,ComPtr<ID3D11ShaderResourceView>& srv){
        D3D11_TEXTURE2D_DESC desc{};
        desc.Width=w;desc.Height=h;desc.MipLevels=desc.ArraySize=desc.SampleDesc.Count=1;
        desc.Format=format;desc.BindFlags=D3D11_BIND_SHADER_RESOURCE;
        ComPtr<ID3D11Texture2D> result;
        dx(d->CreateTexture2D(&desc,nullptr,&result));dx(d->CreateShaderResourceView(result.Get(),nullptr,&srv));
        return result;
    };
    ComPtr<ID3D11ShaderResourceView> zView,hdr;
    auto depth=texture(DXGI_FORMAT_R32_FLOAT,zView),input=texture(DXGI_FORMAT_R8G8B8A8_UNORM,hdr);
    Forest::Storage bins;
    bins.init(d.Get(),4,n,false,true);
    D3D11_BUFFER_DESC desc{};desc.ByteWidth=n*4;desc.CPUAccessFlags=D3D11_CPU_ACCESS_READ;desc.Usage=D3D11_USAGE_STAGING;
    ComPtr<ID3D11Buffer> read,constants;dx(d->CreateBuffer(&desc,nullptr,&read));
    desc={};desc.ByteWidth=sizeof(View);desc.BindFlags=D3D11_BIND_CONSTANT_BUFFER;
    dx(d->CreateBuffer(&desc,nullptr,&constants));
    std::vector<float> z(w*h),blank(n,-1);
    std::vector<UINT> pixels(w*h);
    GammaMemory::Ledger memory({0,0});
    Weather weather(memory);weather.width=w;weather.height=h;weather.drawW=w;weather.drawH=h;
    weather.data.grade={1,1,1,.32f};weather.data.climate.w=3;
    Gamma12::Develop pass(backend,shader);
    GpuBudget gpu;
    gpu.policy.level=1;gpu.policy.average=25;gpu.slot=2;gpu.recording=true;
    for(auto& t:gpu.ring)t.pending=true;
    gpu.discardPending();
    assert(gpu.policy.level==1&&!gpu.policy.average&&gpu.recording&&gpu.slot==2);
    for(auto& t:gpu.ring)assert(!t.pending);
    UINT frames=0;
    for(UINT output:GammaVideo::heights){
        const UINT cols=output*16/9;
        auto dest=backend.colour(d.Get(),cols,output);
        ComPtr<ID3D11RenderTargetView> rt;dx(d->CreateRenderTargetView(dest.Get(),nullptr,&rt));
        D3D11_TEXTURE2D_DESC info{};dest->GetDesc(&info);info.BindFlags=0;info.Usage=D3D11_USAGE_STAGING;
        info.CPUAccessFlags=D3D11_CPU_ACCESS_READ;
        ComPtr<ID3D11Texture2D> staging;dx(d->CreateTexture2D(&info,nullptr,&staging));
        UINT baseline=0;
        for(unsigned scale:{100u,85u,70u,100u}){
            GammaVideo::Scale policy;policy.percent=scale;
            const UINT activeH=policy.rows(output),activeW=activeH*16/9;
            weather.historyValid=weather.mirrorValid=true;weather.airScale=3;
            bool changed=weather.resizeView(activeH);
            assert(weather.historyValid==!changed&&weather.mirrorValid==!changed&&weather.airScale==(changed?0:3));
            assert(!weather.resizeView(activeH)&&weather.drawW==activeW);
            View view{};view.viewport[0]=float(activeW);view.viewport[1]=float(activeH);
            view.frame[0]=w;view.frame[1]=h;view.frame[2]=float(cols);view.frame[3]=float(output);
            std::fill(z.begin(),z.end(),0.f);std::fill(pixels.begin(),pixels.end(),0xff00ffffu);
            for(UINT y=0;y<activeH;y++){
                std::fill_n(z.data()+y*w,activeW,.125f);
                std::fill_n(pixels.data()+y*w,activeW,0xff404040u);
            }
            ctx->UpdateSubresource(constants.Get(),0,nullptr,&view,0,0);
            ctx->UpdateSubresource(input.Get(),0,nullptr,pixels.data(),w*4,0);
            ctx->UpdateSubresource(depth.Get(),0,nullptr,z.data(),w*4,0);
            ctx->UpdateSubresource(bins.buffer.Get(),0,nullptr,blank.data(),0,0);
            ctx->CSSetShader(reduce.Get(),nullptr,0);
            ctx->CSSetConstantBuffers(0,1,constants.GetAddressOf());
            ctx->CSSetShaderResources(2,1,zView.GetAddressOf());
            ctx->CSSetUnorderedAccessViews(0,1,bins.output.GetAddressOf(),nullptr);
            ctx->Dispatch((activeW+7)/8,(activeH+7)/8,1);
            ctx->ClearState();ctx->CopyResource(read.Get(),bins.buffer.Get());
            D3D11_MAPPED_SUBRESOURCE map{};
            dx(ctx->Map(read.Get(),0,D3D11_MAP_READ,0,&map));
            for(UINT i=0;i<n;i++){
                bool active=i%pitch*8<activeW&&i/pitch*8<activeH;
                check(((float*)map.pData)[i]==(active?.125f:-1.f),"depth tile edge or stride");
            }
            ctx->Unmap(read.Get(),0);
            pass.draw(cols,output,view,weather.data,rt.Get(),hdr.Get(),nullptr,nullptr,nullptr);
            ctx->CopyResource(staging.Get(),dest.Get());dx(ctx->Map(staging.Get(),0,D3D11_MAP_READ,0,&map));
            if(!baseline)baseline=*(UINT*)map.pData;
            check((baseline&0x00ffffff)!=0,"empty display");
            for(UINT y=0;y<output;y++){
                const auto row=(const UINT*)((const char*)map.pData+map.RowPitch*y);
                for(UINT x=0;x<cols;x++)check(row[x]==baseline,"inactive texels leaked into display");
            }
            ctx->Unmap(staging.Get(),0);
            ++frames;
        }
    }
    printf("%u resizes and stable frames, active depth tiles and every output pixel OK\n",frames);
    return 0;
}catch(const std::exception& e){fprintf(stderr,"%s\n",e.what());return 1;}
