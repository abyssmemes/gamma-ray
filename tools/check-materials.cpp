#include "../engine/GammaHorizon.cpp"
using namespace GammaHorizon;

int wmain()try{
    ComPtr<ID3D11Device> d;ComPtr<ID3D11DeviceContext> ctx;
    dx(D3D11CreateDevice(nullptr,D3D_DRIVER_TYPE_HARDWARE,nullptr,0,nullptr,0,D3D11_SDK_VERSION,&d,nullptr,&ctx));
    std::string shader;
    for(auto section:shaderSections)shader+=section;
    shader+=R"(
SurfacePixel stripVS(uint id:SV_VertexID){
    Sky s=skyVS(id);
    SurfacePixel p=(SurfacePixel)0;
    p.clip=s.clip;
    p.delta=float3(0,-.5,4+(s.clip.x+1)*22);
    p.normal=float3(0,.8,-.6);
    p.albedo=1;
    p.uv=.5+.48*s.clip.xy; // One continuous blade, no atlas seam.
    p.rest=float3(1,.5,1+focus.x*p.delta.z+focus.y);
    return p;
})";
    auto compile=[&](const char* entry,const char* target){
        ComPtr<ID3DBlob> b,err;
        HRESULT hr=D3DCompile(shader.data(),shader.size(),"strip",nullptr,nullptr,entry,target,
            D3DCOMPILE_OPTIMIZATION_LEVEL3,0,&b,&err);
        if(FAILED(hr)&&err)throw std::runtime_error((char*)err->GetBufferPointer());
        dx(hr);return b;
    };
    auto v=compile("stripVS","vs_5_0"),p=compile("mappedPS","ps_5_0");
    ComPtr<ID3D11VertexShader> vs;ComPtr<ID3D11PixelShader> ps;
    dx(d->CreateVertexShader(v->GetBufferPointer(),v->GetBufferSize(),nullptr,&vs));
    dx(d->CreatePixelShader(p->GetBufferPointer(),p->GetBufferSize(),nullptr,&ps));
    ctx->VSSetShader(vs.Get(),nullptr,0);ctx->PSSetShader(ps.Get(),nullptr,0);
    ctx->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
    constexpr UINT W=704;
    D3D11_VIEWPORT vp{0,0,W,2,0,1};ctx->RSSetViewports(1,&vp);
    D3D11_RASTERIZER_DESC rs{};rs.FillMode=D3D11_FILL_SOLID;rs.CullMode=D3D11_CULL_NONE;
    ComPtr<ID3D11RasterizerState> raster;dx(d->CreateRasterizerState(&rs,&raster));ctx->RSSetState(raster.Get());
    D3D11_TEXTURE2D_DESC desc{};desc.Width=W;desc.Height=2;
    desc.ArraySize=desc.MipLevels=desc.SampleDesc.Count=1;
    desc.Format=DXGI_FORMAT_R32G32B32A32_FLOAT;desc.BindFlags=D3D11_BIND_RENDER_TARGET;
    ComPtr<ID3D11Texture2D> rt,staging;dx(d->CreateTexture2D(&desc,nullptr,&rt));
    ComPtr<ID3D11RenderTargetView> target;dx(d->CreateRenderTargetView(rt.Get(),nullptr,&target));
    desc.Usage=D3D11_USAGE_STAGING;desc.CPUAccessFlags=D3D11_CPU_ACCESS_READ;desc.BindFlags=0;
    dx(d->CreateTexture2D(&desc,nullptr,&staging));
    View view{};view.forward={0,0,1};view.ty=.75f;view.alt=1;view.viewport[0]=2560;view.viewport[1]=1440;
    Weather::Data weather{};weather.sunDir={.6f,.8f,0,1};weather.solar={1,1,1,.7f};
    weather.skyScale={1,1,1,0};weather.climate.w=1;weather.cover.w=32;
    auto buffer=[&](UINT size){
        D3D11_BUFFER_DESC cb{};cb.ByteWidth=size;cb.BindFlags=D3D11_BIND_CONSTANT_BUFFER;
        ComPtr<ID3D11Buffer> b;dx(d->CreateBuffer(&cb,nullptr,&b));return b;
    };
    auto camera=buffer(sizeof view),light=buffer(sizeof weather);
    ctx->VSSetConstantBuffers(0,1,camera.GetAddressOf());ctx->PSSetConstantBuffers(0,1,camera.GetAddressOf());
    ctx->PSSetConstantBuffers(3,1,light.GetAddressOf());
    GammaMemory::Ledger ledger({1<<20,1<<20});TextureBank bank(ledger);
    bank.constants=buffer(sizeof(TextureBank::SurfaceConstants));bank.all.resize(1);
    ctx->PSSetConstantBuffers(1,1,bank.constants.GetAddressOf());
    D3D11_SAMPLER_DESC sd{};sd.Filter=D3D11_FILTER_MIN_MAG_MIP_LINEAR;
    sd.AddressU=sd.AddressV=sd.AddressW=D3D11_TEXTURE_ADDRESS_WRAP;sd.MaxLOD=1;
    sd.ComparisonFunc=D3D11_COMPARISON_NEVER;dx(d->CreateSamplerState(&sd,&bank.sampler));
    ctx->PSSetSamplers(1,1,bank.sampler.GetAddressOf());
    auto& m=bank.all.front();m.d.roughness=1;m.rough=.6f;
    using Pixel=std::array<float,4>;
    auto texture=[&](UINT slot,Pixel pixel){
        D3D11_TEXTURE2D_DESC info{};info.Width=info.Height=info.ArraySize=info.MipLevels=info.SampleDesc.Count=1;
        info.Format=DXGI_FORMAT_R32G32B32A32_FLOAT;info.BindFlags=D3D11_BIND_SHADER_RESOURCE;
        D3D11_SUBRESOURCE_DATA init{pixel.data(),16,0};
        dx(d->CreateTexture2D(&info,&init,m.live.image[slot].ReleaseAndGetAddressOf()));
        dx(d->CreateShaderResourceView(m.live.image[slot].Get(),nullptr,m.live.view[slot].ReleaseAndGetAddressOf()));
    };
    texture(1,{.5f,.5f,.6f,1});texture(2,{.5f,.5f,.5f,1});
    float maxStep=0;UINT runs=0;
    auto strip=[&](UINT flags,float metal,float ao,float wet,float glow=0,bool ready=true){
        m.d.flags=flags;m.live.top=ready?0:TextureBank::missing;
        m.d.metallic=metal;m.d.emission[0]=glow;m.glow[0]=.5f;
        Pixel base{.45f,.34f,.21f,ao};std::copy(base.begin(),base.end(),m.preview);
        texture(0,base);bank.bind(ctx.Get(),0);
        weather.climate.y=wet;
        ctx->UpdateSubresource(camera.Get(),0,nullptr,&view,0,0);
        ctx->UpdateSubresource(light.Get(),0,nullptr,&weather,0,0);
        const float clear[]={-1,-1,-1,-1};ctx->ClearRenderTargetView(target.Get(),clear);
        ctx->OMSetRenderTargets(1,target.GetAddressOf(),nullptr);ctx->Draw(3,0);
        ctx->OMSetRenderTargets(0,nullptr,nullptr);ctx->CopyResource(staging.Get(),rt.Get());
        D3D11_MAPPED_SUBRESOURCE mapped{};dx(ctx->Map(staging.Get(),0,D3D11_MAP_READ,0,&mapped));
        std::vector<Pixel> result(W);memcpy(result.data(),mapped.pData,W*sizeof(Pixel));ctx->Unmap(staging.Get(),0);
        bool clipped=(flags&64)&&(!ready||ao<.38f);
        for(UINT i=0;i<W;i++)for(UINT c=0;c<3;c++){
            float x=result[i][c];
            check(clipped?x==-1:(x>=0&&x<5),"invalid colour or coverage");
            if(i>64&&std::abs(x-result[i-1][c])>maxStep){
                maxStep=std::abs(x-result[i-1][c]);
                if(maxStep>.025f)printf("strip %u, flag %u, x %u, %.5f -> %.5f\n",runs,flags,i,result[i-1][c],x);
            }
        }
        ++runs;return result;
    };
    for(int mode=0;mode<6;mode++){
        weather.climate.w=mode<3?1.f:2.f;
        weather.cover.x=100; // Open air outside shelter map.
        if(mode==3)texture(1,{.65f,.4f,.6f,1});
        view.ty=mode%3==1?.35f:.75f;view.viewport[3]=mode%3==2?1.f:0.f;
        auto dry=strip(1,0,1,0),wet=strip(1,0,1,1),metal=strip(1,1,1,0),ao=strip(1,0,.25f,0);
        auto leaf=strip(65,0,.4f,0),opaqueLeaf=strip(65,0,1,0);
        strip(65,0,.34f,0);strip(65,0,1,0,0,false);
        strip(129,0,1,1);strip(257,0,1,0);strip(513,0,1,1);strip(1153,0,1,1);strip(1665,0,1,1);
        // Two sub-pixel translations of an unresolved pattern must agree.
        view.fx=2;
        auto grain=strip(1153,0,1,1);
        view.fz=.035f;
        auto shifted=strip(1153,0,1,1);
        float shimmer=0;
        for(UINT i=0;i<W;i++)for(UINT c=0;c<3;c++)
            shimmer=std::max(shimmer,std::abs(grain[i][c]-shifted[i][c]));
        printf("unresolved grain delta %.8f\n",shimmer);
        check(shimmer<1e-5f,"unresolved plant grain shimmer");
        view.fx=view.fz=0;
        auto lit=strip(33,0,1,0,1),preview=strip(33,0,1,0,1,false);
        check(wet.back()[0]<dry.back()[0]&&ao.back()[0]<dry.back()[0],"wetness / AO");
        check(metal.back()[0]<dry.back()[0]&&metal.back()[0]>0,"conductor response");
        check(leaf.back()[0]==opaqueLeaf.back()[0],"cutout used as AO");
        check(std::abs(lit.back()[0]-dry.back()[0]-.5f)<.001f&&lit.back()==preview.back(),"emission or preview");
    }
    printf("%u strips, peak channel step over 6.25 cm = %.6f\n",runs,maxStep);
    check(maxStep<.025f,"abrupt material transition");
    ctx->ClearState();return 0;
}catch(const std::exception& e){fprintf(stderr,"%s\n",e.what());return 1;}
