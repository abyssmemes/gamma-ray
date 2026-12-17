#include "../engine/GammaHorizon.cpp"
#include <array>
using namespace GammaHorizon;

// Midpoint integration of the production phase, independent numerical
// integration of the light path, and an explicit unit incident energy.
int wmain()try{
    ComPtr<ID3D11Device> d;ComPtr<ID3D11DeviceContext> ctx;
    dx(D3D11CreateDevice(nullptr,D3D_DRIVER_TYPE_HARDWARE,nullptr,0,nullptr,0,D3D11_SDK_VERSION,&d,nullptr,&ctx));
    std::string shader;for(auto section:shaderSections)shader+=section;
    shader+=R"(
RWStructuredBuffer<float4> samples:register(u4);
[numthreads(64,1,1)]
void atmosphereCS(uint3 id:SV_DispatchThreadID){
    float cosine=(id.x+.5)/2048.-1;
    float elevation=(id.y%9)*.125;
    uint profile=id.y/9;
    float height=profile%2==0?1.5:11.;
    float haze=profile<2?0:profile<4?.001:.002;
    float mist=profile<2?0:profile<4?.006:profile<6?0:.003;
    float clouds=(profile%2)==0?0:1;
    float datum=profile<8?1:profile==8?55:profile==9?21:profile==10?-8:-70;
    float4 layer=float4(haze,mist,datum,profile<8?12:5);
    float phase=airPhase(cosine,haze,mist,clouds);
    float radiance=singleAirSource(cosine,height,elevation,layer,clouds);
    float depth=airSunDepth(height,elevation,layer);
    float opacity=1-exp(-depth);
    float span=min(150.,24./max(.001,elevation));
    float drop=span*elevation/layer.w;
    float reverse=meanAirDensity((datum-height)/layer.w-drop,-drop);
    if(abs(span*(haze+mist*reverse)-depth)>.00001)depth=-1;
    samples[id.x+4096*id.y]=float4(phase,radiance,depth,phase*fogAlbedo*opacity);
})";
    auto compile=[&](const char* entry,const char* profile){
        ComPtr<ID3DBlob> code,errors;
        HRESULT hr=D3DCompile(shader.data(),shader.size(),"atmosphere",nullptr,nullptr,entry,profile,
            D3DCOMPILE_OPTIMIZATION_LEVEL3,0,&code,&errors);
        if(FAILED(hr)&&errors)throw std::runtime_error((const char*)errors->GetBufferPointer());
        dx(hr);return code;
    };
    auto code=compile("atmosphereCS","cs_5_0");ComPtr<ID3D11ComputeShader> cs;
    dx(d->CreateComputeShader(code->GetBufferPointer(),code->GetBufferSize(),nullptr,&cs));
    constexpr int samples=4096,profiles=12,angles=9,rows=profiles*angles;
    using Record=std::array<float,4>;
    D3D11_BUFFER_DESC desc{};desc.ByteWidth=samples*rows*sizeof(Record);
    desc.StructureByteStride=sizeof(Record);desc.MiscFlags=D3D11_RESOURCE_MISC_BUFFER_STRUCTURED;
    desc.BindFlags=D3D11_BIND_UNORDERED_ACCESS;
    ComPtr<ID3D11Buffer> buffer,staging;dx(d->CreateBuffer(&desc,nullptr,&buffer));
    D3D11_UNORDERED_ACCESS_VIEW_DESC u{};u.ViewDimension=D3D11_UAV_DIMENSION_BUFFER;
    u.Buffer.NumElements=samples*rows;
    ComPtr<ID3D11UnorderedAccessView> out;dx(d->CreateUnorderedAccessView(buffer.Get(),&u,&out));
    desc.BindFlags=desc.MiscFlags=desc.StructureByteStride=0;
    desc.CPUAccessFlags=D3D11_CPU_ACCESS_READ;desc.Usage=D3D11_USAGE_STAGING;
    dx(d->CreateBuffer(&desc,nullptr,&staging));
    ctx->CSSetShader(cs.Get(),nullptr,0);ctx->CSSetUnorderedAccessViews(4,1,out.GetAddressOf(),nullptr);
    ctx->Dispatch(samples/64,rows,1);ctx->ClearState();ctx->CopyResource(staging.Get(),buffer.Get());
    D3D11_MAPPED_SUBRESOURCE map{};dx(ctx->Map(staging.Get(),0,D3D11_MAP_READ,0,&map));
    const auto* result=static_cast<const Record*>(map.pData);
    double peakPhase=0,peakDepth=0,peakEnergy=0,peakRadiance=0;
    for(int p=0;p<profiles;p++){
        double previous=10;
        const double height=p%2==0?1.5:11.;
        const double haze=p<2?0:p<4?.001:.002,mist=p<2?0:p<4?.006:p<6?0:.003;
        const double datum=p<8?1:p==8?55:p==9?21:p==10?-8:-70;
        const double falloff=p<8?12:5;
        for(int i=0;i<angles;i++){
            const double mu=i*.125,span=std::min(150.,24./std::max(.001,mu));
            double tau=0;
            for(int j=0;j<8192;j++){
                const double y=height+span*mu*(j+.5)/8192;
                tau+=(haze+mist*std::exp(std::clamp((datum-y)/falloff,std::log(.025),1.)))*span/8192;
            }
            auto row=result+samples*(p*angles+i);
            double phase=0,radiance=0,scattered=0;
            for(int j=0;j<samples;j++){
                for(float v:row[j])check(std::isfinite(v)&&v>=0,"invalid scattering");
                phase+=row[j][0];radiance+=row[j][1];scattered+=row[j][3];
            }
            const double dw=4*std::acos(-1.)/samples,T=std::exp(-tau);
            peakPhase=std::max(peakPhase,std::abs(phase*dw-1));
            peakRadiance=std::max(peakRadiance,std::abs(radiance*dw-.90*T));
            peakDepth=std::max(peakDepth,std::abs(row[0][2]-tau));
            peakEnergy=std::max(peakEnergy,std::abs(scattered*dw+T+.1*(1-T)-1));
            check(row[0][2]<=previous+.00001,"non-monotone optical depth");
            previous=row[0][2];
        }
    }
    ctx->Unmap(staging.Get(),0);
    printf("%d profiles x %d angles x %d samples. Max errors phase %.8f / depth %.8f / source %.8f / energy %.8f\n",
        profiles,angles,samples,peakPhase,peakDepth,peakRadiance,peakEnergy);
    check(std::max({peakPhase,peakDepth,peakRadiance,peakEnergy})<.00001,"atmosphere integration tolerance");
    return 0;
}catch(const std::exception& e){fprintf(stderr,"%s\n",e.what());return 1;}
