#include "../engine/GammaHorizon.cpp"
#include <array>
#include <cassert>
using namespace GammaHorizon;

// One synthetic GRI2 lobe per probe. No baked barriers: only the live
// room graph can block light between these probes during this test.
static void directory(){
    UINT dir[4]={0x334d5247};
    std::ofstream("unit.grm",std::ios::binary).write((char*)dir,sizeof dir);
    UINT hash=2166136261u;
    for(auto b:reinterpret_cast<unsigned char(&)[16]>(dir))hash=(hash^b)*16777619u;
    Probes::Header header{0x32495247,hash,{0,0,0},{4,4,4}};
    std::ofstream f("unit.grm.gri",std::ios::binary);f.write((char*)&header,sizeof header);
    const UINT hit[]={0,0,0xffffffff,0x008080ff,0,0,0,0,0,0,0,0,0,0};
    for(UINT i=0;i<32*32*32;i++)f.write((char*)hit,sizeof hit);
    assert(f);
}
int wmain()try{
    ComPtr<ID3D11Device> d;ComPtr<ID3D11DeviceContext> ctx;
    dx(D3D11CreateDevice(nullptr,D3D_DRIVER_TYPE_HARDWARE,nullptr,0,nullptr,0,D3D11_SDK_VERSION,&d,nullptr,&ctx));
    std::string shader;for(auto section:shaderSections)shader+=section;
    shader+=R"(
RWStructuredBuffer<float4> sampled:register(u3);
[numthreads(8,1,1)]
void checkCS(uint k:SV_GroupIndex){
    float3 position=float3(k==7?15.49:k==0?15.445:k==1?15.99:k==2?16.01:16.445,
        k==4?16.01:k==5?15.99:k==6?16.5:15.5,15.5);
    float access=1;
    float3 light=probeBounce(position-camera.xzy,float3(1,0,0),access);
    if(k==7)light.g=bounceLight(int2(15,15),float3(-.015625,.015625,1),float3(1,0,0),1).g;
    if(k==7)light.b=filterContacts(int2(15,15),.15,float3(-.015625,.015625,1),0).b;
    sampled[k]=float4(light,access);
})";
    auto compile=[&](const char* name,const char* profile){
        ComPtr<ID3DBlob> code,err;
        HRESULT hr=D3DCompile(shader.data(),shader.size(),"rooms",nullptr,nullptr,name,profile,
            D3DCOMPILE_OPTIMIZATION_LEVEL3|D3DCOMPILE_IEEE_STRICTNESS,0,&code,&err);
        if(FAILED(hr)&&err)throw std::runtime_error((char*)err->GetBufferPointer());
        dx(hr);return code;
    };
    compile("contactPS","ps_5_0");
    auto code=compile("checkCS","cs_5_0");ComPtr<ID3D11ComputeShader> cs;
    dx(d->CreateComputeShader(code->GetBufferPointer(),code->GetBufferSize(),nullptr,&cs));
    GammaMemory::Ledger ledger({8<<20,8<<20});Probes probe(ledger);Weather weather(ledger);Forest forest;
    directory();probe.open(L"unit.grm");probe.init(d.Get(),compile);
    View v{};v.camX=16;v.camZ=14.5;v.alt=15.5f;
    v.right={1,0,0};v.up={0,1,0};v.forward={0,0,1};v.tx=v.ty=.5f;
    v.viewport[0]=v.viewport[1]=32;
    auto fill=[&](UINT slot,DXGI_FORMAT format,UINT channels,float value){
        D3D11_TEXTURE2D_DESC desc{};desc.Width=desc.Height=32;desc.Format=format;
        desc.ArraySize=desc.SampleDesc.Count=desc.MipLevels=1;desc.BindFlags=D3D11_BIND_SHADER_RESOURCE;
        std::vector<float> pixels(32*32*channels,value);
        D3D11_SUBRESOURCE_DATA src{pixels.data(),32*channels*4,0};
        ComPtr<ID3D11Texture2D> image;ComPtr<ID3D11ShaderResourceView> srv;
        dx(d->CreateTexture2D(&desc,&src,&image));dx(d->CreateShaderResourceView(image.Get(),nullptr,&srv));
        ctx->CSSetShaderResources(slot,1,srv.GetAddressOf());
    };
    fill(2,DXGI_FORMAT_R32_FLOAT,1,.15f);
    fill(11,DXGI_FORMAT_R32G32B32A32_FLOAT,4,.25f);
    auto buffer=[&](UINT size,UINT bind,UINT stride=0){
        D3D11_BUFFER_DESC b{};b.ByteWidth=size;b.BindFlags=bind;
        if(stride){b.StructureByteStride=stride;b.MiscFlags=D3D11_RESOURCE_MISC_BUFFER_STRUCTURED;}
        if(!bind){b.Usage=D3D11_USAGE_STAGING;b.CPUAccessFlags=D3D11_CPU_ACCESS_READ;}
        ComPtr<ID3D11Buffer> out;dx(d->CreateBuffer(&b,nullptr,&out));return out;
    };
    auto camera=buffer(sizeof v,D3D11_BIND_CONSTANT_BUFFER);
    ctx->UpdateSubresource(camera.Get(),0,nullptr,&v,0,0);
    weather.constants=buffer(sizeof weather.data,D3D11_BIND_CONSTANT_BUFFER);
    weather.lightBuffer=buffer(sizeof(GammaLighting::Grid),D3D11_BIND_CONSTANT_BUFFER);
    D3D11_SAMPLER_DESC sm{};sm.Filter=D3D11_FILTER_MIN_MAG_MIP_LINEAR;
    sm.AddressU=sm.AddressV=sm.AddressW=D3D11_TEXTURE_ADDRESS_CLAMP;
    sm.ComparisonFunc=D3D11_COMPARISON_NEVER;sm.MaxLOD=1;
    ComPtr<ID3D11SamplerState> filter;dx(d->CreateSamplerState(&sm,&filter));
    ctx->CSSetSamplers(2,1,filter.GetAddressOf());
    auto& air=weather.localAir;
    air.lo={8,8,8};air.hi={16,16,24};
    air.addRoom({16,8,8},{24,16,24});air.addRoom({8,16,8},{24,24,24});
    air.connect(0,1,0,{16,14,14},{16,16,17},0,0);
    air.connect(1,2,1,{16,16,14},{21,16,17},0,0);
    auto& a=weather.data;
    a.climate.w=3;a.cycle.w=1;a.sunDir={.6f,.8f,0,0};
    a.lampRGB[0]={1,0,0,5};
    using Values=std::array<std::array<float,4>,8>;
    auto samples=buffer(sizeof(Values),D3D11_BIND_UNORDERED_ACCESS,16),staging=buffer(sizeof(Values),0);
    ComPtr<ID3D11UnorderedAccessView> output;dx(d->CreateUnorderedAccessView(samples.Get(),nullptr,&output));
    auto frame=[&](float door,float stair,bool clustered,float y=15.5f){
        air.doors[0].open=door;air.doors[1].open=stair;air.publish(a,v,true);
        a.cycle.z=clustered?0.f:1.f;a.lampPos[0]={18.5f,y,15.5f,9};
        GammaLighting::Grid grid{};
        if(clustered)assert(grid.add({18.5f,y,15.5f,9,1,0,0,5}));
        grid.rebuild(v.camX,v.alt,v.camZ,true);
        ctx->UpdateSubresource(weather.lightBuffer.Get(),0,nullptr,&grid,0,0);
        weather.bind(ctx.Get());probe.update(ctx.Get(),v,camera.Get(),forest,weather,true);
        assert(probe.ready&&probe.uploads==64);
        ctx->CSSetShaderResources(19,1,probe.transfer.view.GetAddressOf());
        ctx->CSSetShaderResources(20,1,probe.light.GetAddressOf());
        ctx->CSSetShader(cs.Get(),nullptr,0);ctx->CSSetUnorderedAccessViews(3,1,output.GetAddressOf(),nullptr);
        ctx->Dispatch(1,1,1);
        ID3D11ShaderResourceView* none[2]{};ID3D11UnorderedAccessView* empty=nullptr;
        ctx->CSSetShaderResources(19,2,none);ctx->CSSetUnorderedAccessViews(3,1,&empty,nullptr);
        ctx->CopyResource(staging.Get(),samples.Get());
        D3D11_MAPPED_SUBRESOURCE m{};dx(ctx->Map(staging.Get(),0,D3D11_MAP_READ,0,&m));
        Values result;memcpy(result.data(),m.pData,sizeof result);ctx->Unmap(staging.Get(),0);
        for(auto& row:result)for(float x:row)assert(std::isfinite(x)&&x>=0);
        return result;
    };
    for(bool clustered:{false,true}){
        auto shut=frame(0,0,clustered),half=frame(.5f,0,clustered),opened=frame(1,0,clustered);
        assert(shut[0][0]==0&&shut[1][0]==0&&shut[2][0]>0&&shut[3][0]>0);
        assert(shut[4][0]==0&&shut[5][0]>0&&shut[6][0]==0);
        assert(opened[0][0]>.01f&&std::abs(half[0][0]/opened[0][0]-.5f)<.002f);
        assert(shut[7][1]==0&&opened[7][1]>.001f&&std::abs(half[7][1]/opened[7][1]-.5f)<.001f);
        assert(shut[3]==opened[3]&&shut==frame(0,0,clustered));
        auto above=frame(0,0,clustered,17.5f),stairs=frame(0,1,clustered,17.5f);
        assert(above[3][0]==0&&above[4][0]>0&&stairs[3][0]>0);
        air.opaqueWalls[0]=false;
        auto exterior=frame(0,0,clustered);
        assert(exterior[7][0]==0&&exterior[2][0]>0);
        air.opaqueWalls[0]=true;
        printf("%s red bounce: closed %.6f, half %.6f, open %.6f. Floors and turn-off OK\n",
            clustered?"grid":"lamp",shut[0][0],half[0][0],opened[0][0]);
    }
    // Move just the hit for probe (15,15,15) into the room containing
    // the lamp. The return leg now crosses the doorway on its own.
    constexpr UINT index=(1+4+16)*512+7+8*7+64*7;
    UINT hit[]={0xffffffff,0x408080ff};
    D3D11_BOX box{(index*7+1)*8,0,0,(index*7+2)*8,1,1};
    ctx->UpdateSubresource(probe.transfer.buffer.Get(),0,&box,hit,0,0);
    auto shut=frame(0,0,false),half=frame(.5f,0,false),opened=frame(1,0,false);
    assert(shut[0][0]==0&&opened[0][0]>.01f&&std::abs(half[0][0]/opened[0][0]-.5f)<.002f);
    puts("GRI2 return leg and exterior normal bias guarded");
    for(int stride:{1,2}){
        a.shaft.w=float(stride);
        D3D11_TEXTURE2D_DESC desc{};desc.Width=desc.Height=32/stride;
        desc.Format=DXGI_FORMAT_R32G32B32A32_FLOAT;desc.BindFlags=D3D11_BIND_SHADER_RESOURCE;
        desc.MipLevels=desc.ArraySize=desc.SampleDesc.Count=1;
        std::vector<float> pixels(desc.Width*desc.Height*4,0.f);
        for(UINT y=0;y<desc.Height;y++)for(UINT x=desc.Width/2;x<desc.Width;x++)
            pixels[4*(x+desc.Width*y)+2]=1.f;
        D3D11_SUBRESOURCE_DATA src{pixels.data(),desc.Width*16,0};
        ComPtr<ID3D11Texture2D> image;ComPtr<ID3D11ShaderResourceView> field;
        dx(d->CreateTexture2D(&desc,&src,&image));dx(d->CreateShaderResourceView(image.Get(),nullptr,&field));
        ctx->CSSetShaderResources(29,1,field.GetAddressOf());
        assert(frame(0,0,false)[7][2]==0);
        std::fill_n(air.opaqueWalls,3,false);
        assert(frame(0,0,false)[7][2]>.01f);
        std::fill_n(air.opaqueWalls,3,true);
    }
    puts("Contact RGB across a coplanar boundary: full and half-resolution resolve guarded");
    // Observe the exact constant buffer, including removal of the last light.
    auto lightCopy=buffer(sizeof(GammaLighting::Grid),0);
    auto refresh=[&](float time,UINT expected){
        v.time=time;weather.updateLights(ctx.Get(),v);
        ctx->CopyResource(lightCopy.Get(),weather.lightBuffer.Get());
        D3D11_MAPPED_SUBRESOURCE info{};dx(ctx->Map(lightCopy.Get(),0,D3D11_MAP_READ,0,&info));
        auto* grid=static_cast<const GammaLighting::Grid*>(info.pData);
        assert(grid->count==expected);
        if(!expected)for(auto& mask:grid->cells)assert(!mask.bits[0]&&!mask.bits[1]);
        ctx->Unmap(lightCopy.Get(),0);
    };
    auto write=[](const char* text){
        std::ofstream f("reload.grm.lights",std::ios::trunc);
        f<<text;f.close();assert(f);
    };
    write("1 2 3 8 1 0 0 4\n");weather.readLights(L"reload.grm");refresh(0,1);
    write("1 2 3 8 1 0 0 4\n0 0 0 6 .1 .5 1 2\n");refresh(.1f,1);refresh(.6f,2);
    write("1 2 3 8 1 0 0 4\ninvalid\n");refresh(1.2f,2);
    write("");refresh(1.8f,0);
    write("0 4 0 2 0 0 1 3\n");refresh(2.4f,1);
    std::filesystem::remove(L"reload.grm.lights");refresh(3,0);
    puts("Live light grid: coalescing, reload, rejected partial update, empty list and removal OK");
    ctx->ClearState();return 0;
}catch(const std::exception& e){fprintf(stderr,"%s\n",e.what());return 1;}
