#include "../engine/GammaHorizon.cpp"
#include <cassert>
using namespace GammaHorizon;

static void probes(ID3D11Device* d,ID3D11DeviceContext* ctx,Weather& weather){
    // Two overlapping boxes, a tiny box and an uncovered direction.
    const wchar_t* name=L"unit.grs";
    std::ofstream out(name,std::ios::binary);
    UINT header[]={0x31535247,337,3,32};
    float boxes[][6]={{-1,1,0,2,2,2},{1,1,0,2,2,2},{6,1,0,.5f,.5f,.5f}};
    out.write((char*)header,sizeof header);out.write((char*)boxes,sizeof boxes);
    for(int i=0;i<3;i++)for(int face=0;face<6;face++){
        UINT pixels[1024];
        UINT colour=i==0?0xff0000ffu:i==1?0xff00ff00u:0xff00ffffu;
        std::fill_n(pixels,1024,face==5?0u:colour);
        out.write((char*)pixels,sizeof pixels);
    }
    out.close();assert(out);
    weather.readCubes(d,ctx,L"unit",337);
}
int wmain()try{
    ComPtr<ID3D11Device> d;ComPtr<ID3D11DeviceContext> ctx;
    dx(D3D11CreateDevice(nullptr,D3D_DRIVER_TYPE_HARDWARE,nullptr,0,nullptr,0,D3D11_SDK_VERSION,&d,nullptr,&ctx));
    GammaMemory::Ledger ledger({1<<20,1<<20});Weather weather(ledger);
    probes(d.Get(),ctx.Get(),weather);
    std::string shader;
    for(auto section:shaderSections)shader+=section;
    shader+=R"(
struct TestSample {float4 hit,box,film,tint;};
RWStructuredBuffer<TestSample> result:register(u5);
[numthreads(64,1,1)]
void testCS(uint id:SV_DispatchThreadID){
    float x=(int(id)-256)/64.;
    float3 receiver=float3(x,1,0)-camera.xzy;
    float3 dir=float3(0,0,1);
    if(id==510)dir.z=-1;
    if(id==511)receiver.x=6-camera.x;
    if(id==510)receiver.x=-1-camera.x;
    TestSample v;
    v.box=float4(localEnvironment(receiver,dir,float3(0,0,1),1.15),1);
    float3 start=float3((int(id)-256)*.002,0,1);
    v.hit=traceLocal(start,float3(.96,0,.28),.068);
    uint material;
    float4 src=surfaceData(float3(.5,.6,.7),float3(0,1,0),float3(0,-1,0),0,
        float3(.36,.25,.64),false,material);
    float load=(id%128)/127.;
    float range=(id/128)==1?18:(id/128)==2?30:3;
    float roughness=(id/128)==3?.8:.2;
    float4 marked=wetReceiver(src,load,roughness,range);
    float filmAmount=filmResponse(marked.a);
    float3 wet=reflectFilm(float3(0,0,1),float3(-1,1,0)-camera.xzy,
        float3(0,0,1),float3(0,0,-1),range,filmAmount);
    v.film=float4(wet,filmAmount);
    v.tint=float4(diffuseTint(marked.a),marked.a);
    result[id]=v;
}
)";
    ComPtr<ID3DBlob> code,error;
    auto hr=D3DCompile(shader.data(),shader.size(),"probes",nullptr,nullptr,"testCS","cs_5_0",
        D3DCOMPILE_OPTIMIZATION_LEVEL3,0,&code,&error);
    if(FAILED(hr)&&error)throw std::runtime_error((char*)error->GetBufferPointer());
    dx(hr);
    ComPtr<ID3D11ComputeShader> cs;
    dx(d->CreateComputeShader(code->GetBufferPointer(),code->GetBufferSize(),nullptr,&cs));
    ctx->CSSetShader(cs.Get(),nullptr,0);
    auto buffer=[&](UINT bytes){
        D3D11_BUFFER_DESC desc{};desc.ByteWidth=bytes;desc.BindFlags=D3D11_BIND_CONSTANT_BUFFER;
        ComPtr<ID3D11Buffer> out;dx(d->CreateBuffer(&desc,nullptr,&out));return out;
    };
    View v{};v.forward={0,0,1};v.right={1,0,0};v.up={0,1,0};v.tx=v.ty=1;v.alt=1;
    v.viewport[0]=192;v.viewport[1]=96;v.frame[0]=256;v.frame[1]=128;
    auto view=buffer(sizeof v);weather.constants=buffer(sizeof weather.data);
    weather.data.shaft.w=1;weather.data.reflectionControl.x=1;
    weather.data.skyScale={1,1,1,0};weather.data.solar.w=1.f/.48f;
    ctx->CSSetConstantBuffers(0,1,view.GetAddressOf());
    D3D11_SAMPLER_DESC sm{};sm.Filter=D3D11_FILTER_MIN_MAG_MIP_LINEAR;
    sm.AddressU=sm.AddressV=sm.AddressW=D3D11_TEXTURE_ADDRESS_CLAMP;
    sm.ComparisonFunc=D3D11_COMPARISON_NEVER;sm.MaxLOD=D3D11_FLOAT32_MAX;
    dx(d->CreateSamplerState(&sm,&weather.filter));ctx->CSSetSamplers(2,1,weather.filter.GetAddressOf());
    ctx->CSSetShaderResources(42,1,weather.reflectionBoxes.GetAddressOf());
    std::vector<float> z(256*128);
    std::vector<UINT> colour(256*128,0xff0000ffu);
    for(int y=0;y<96;y++)for(int x=0;x<192;x++){z[y*256+x]=.15f/1.28f;colour[y*256+x]=0xff00ff00u;}
    auto input=[&](DXGI_FORMAT format,const void* data,UINT slot){
        D3D11_TEXTURE2D_DESC desc{};desc.Width=256;desc.Height=128;
        desc.ArraySize=desc.MipLevels=desc.SampleDesc.Count=1;desc.Format=format;desc.BindFlags=D3D11_BIND_SHADER_RESOURCE;
        D3D11_SUBRESOURCE_DATA initial{data,256*4,0};
        ComPtr<ID3D11Texture2D> tex;ComPtr<ID3D11ShaderResourceView> read;
        dx(d->CreateTexture2D(&desc,&initial,&tex));dx(d->CreateShaderResourceView(tex.Get(),nullptr,&read));
        ctx->CSSetShaderResources(slot,1,read.GetAddressOf());
    };
    input(DXGI_FORMAT_R32_FLOAT,z.data(),2);input(DXGI_FORMAT_R8G8B8A8_UNORM,colour.data(),11);
    struct Sample {Weather::Row hit,box,film,tint;};constexpr UINT n=512;
    Forest::Storage output;output.init(d.Get(),sizeof(Sample),n,false,true);
    D3D11_BUFFER_DESC desc{};desc.ByteWidth=sizeof(Sample)*n;desc.Usage=D3D11_USAGE_STAGING;desc.CPUAccessFlags=D3D11_CPU_ACCESS_READ;
    ComPtr<ID3D11Buffer> download;dx(d->CreateBuffer(&desc,nullptr,&download));
    auto run=[&](){
        weather.bind(ctx.Get());ctx->UpdateSubresource(view.Get(),0,nullptr,&v,0,0);
        ctx->CSSetUnorderedAccessViews(5,1,output.output.GetAddressOf(),nullptr);
        ctx->Dispatch(n/64,1,1);
        ID3D11UnorderedAccessView* none=nullptr;ctx->CSSetUnorderedAccessViews(5,1,&none,nullptr);
        ctx->CopyResource(download.Get(),output.buffer.Get());
        D3D11_MAPPED_SUBRESOURCE mapped{};dx(ctx->Map(download.Get(),0,D3D11_MAP_READ,0,&mapped));
        std::vector<Sample> values(n);memcpy(values.data(),mapped.pData,desc.ByteWidth);
        ctx->Unmap(download.Get(),0);return values;
    };
    auto first=run();
    v.camX=5.125f;v.camZ=-2.25f;
    auto second=run();
    float jump=0,edge=0;
    for(UINT i=0;i<n;i++){
        auto p=first[i].box;
        check(std::abs(p.x+p.y+p.z-1)<.0001f||i==511,"probe energy");
        check(!memcmp(&p,&second[i].box,sizeof p),"camera-dependent probe");
        if(i>0&&i<510)jump=std::max(jump,std::abs(p.x-first[i-1].box.x));
        auto hit=first[i].hit;
        if(hit.w>0)check(hit.y>.999f&&hit.x<.001f,"SSR read outside view");
        if(i>256)edge=std::max(edge,std::abs(hit.w-first[i-1].hit.w));
    }
    printf("Probe step %.6f, screen edge step %.6f, centre %.5f\n",jump,edge,first[256].hit.w);
    check(jump<.03f&&first[256].box.x>.49f&&first[256].box.y>.49f,"transition");
    check(first[510].box.z==1&&first[511].box.x>.999f&&first[511].box.y>.999f,"sky or small probe");
    check(first[256].hit.w>.95f&&first.back().hit.w==0&&edge<.09f,"SSR transition");
    // Reflection on a vertical wet wall must survive a miss and turning
    // off GTAO. The far and rough controls must not opt into tracing.
    unsigned levels=0;
    for(UINT i=0;i<128;i++){
        auto f=first[i].film;
        check(std::isfinite(first[i].tint.w)&&f.w>=0&&f.w<=1,"half response range");
        if(i>0){
            check(f.w>=first[i-1].film.w&&f.x>=first[i-1].film.x,"drying monotonicity");
            levels+=f.w!=first[i-1].film.w;
        }
        check(first[i+256].film.w==0&&first[i+384].film.w==0,"rough and distant reflection rejection");
        auto tint=first[i].tint;
        check(std::abs(tint.x-.36f)<.07f&&std::abs(tint.y-.25f)<.07f&&std::abs(tint.z-.64f)<.1f,"diffuse tint packing");
    }
    check(levels==15&&first[127].film.x>.04f&&first[255].film.x>.03f,"wet wall probe response");
    v.camX=v.camZ=0;
    weather.data.shaft.w=0;
    auto noAo=run();
    check(noAo[127].film.x==first[127].film.x,"GTAO dependency");
    weather.data.reflectionControl.x=0;
    check(run()[127].film.w==0,"reflection setting");
    weather.data.reflectionControl.x=1;
    weather.data.simulation.y=2;
    for(auto& item:run())check(item.hit.w==0,"reduced range");
    weather.data.simulation.y=0;v.alt=-1;
    for(auto& item:run())check(item.hit.w==0,"submerged hit");
    ctx->ClearState();puts("Reflection fallback, 15 wet levels, GI tint, GTAO off, reduced budget and submerged rejection OK");
    for(const char* name:{"mappedPS","landPS","buildingPS","composePS"}){
        code.Reset();error.Reset();
        auto result=D3DCompile(shader.data(),shader.size(),"receivers",nullptr,nullptr,name,"ps_5_0",
            D3DCOMPILE_OPTIMIZATION_LEVEL3,0,&code,&error);
        if(FAILED(result)&&error)throw std::runtime_error((char*)error->GetBufferPointer());
        dx(result);printf("%s compiled\n",name);
    }
    return 0;
}catch(const std::exception& e){fprintf(stderr,"%s\n",e.what());return 1;}
