#define NOMINMAX
#include <windows.h>
#include <d3d11.h>
#include <d3d11shader.h>
#include <d3dcompiler.h>
#include <wrl/client.h>
#include <fstream>
#include <cstdio>
#include <cassert>
#include "../engine/GammaScatterR4.h"
using Microsoft::WRL::ComPtr;
using namespace GammaScatterR4;
static std::string bodyForInclude;
struct includer {
    HRESULT Open(D3D_INCLUDE_TYPE,LPCSTR name,LPCVOID,LPCVOID* bytes,UINT* size){
        if(strcmp(name,"combine_1.ps"))return E_FAIL;
        *bytes=bodyForInclude.data();*size=UINT(bodyForInclude.size());return S_OK;
    }
    void Close(LPCVOID){}
};
#include "../engine/GammaScatterR4.inl"
static ComPtr<ID3DBlob> compile(const std::string& source,const char* file,const char* target,bool msaa=false){
    ComPtr<ID3DBlob> code,error;
    const D3D_SHADER_MACRO macros[]={{"SM_5","1"},{"GBUFFER_OPTIMIZATION","1"},
        {"SSAO_QUALITY","1"},{"MSAA_SAMPLES","4"},{"ISAMPLE","0"},{msaa?"USE_MSAA":nullptr,"1"},{nullptr,nullptr}};
    auto hr=D3DCompile(source.data(),source.size(),file,macros,D3D_COMPILE_STANDARD_FILE_INCLUDE,"main",target,
        D3DCOMPILE_OPTIMIZATION_LEVEL3|D3DCOMPILE_PACK_MATRIX_ROW_MAJOR,0,&code,&error);
    if(FAILED(hr)){
        if(error)fprintf(stderr,"%s\n",(char*)error->GetBufferPointer());
        exit(1);
    }
    return code;
}
int main(int argc,char** argv){
    assert(argc==2);
    std::ifstream stream(argv[1],std::ios::binary);
    std::string body(std::istreambuf_iterator<char>(stream),{});
    bodyForInclude=body;
    ComPtr<ID3D11Device> dev;ComPtr<ID3D11DeviceContext> ctx;
    assert(SUCCEEDED(D3D11CreateDevice(nullptr,D3D_DRIVER_TYPE_HARDWARE,nullptr,0,nullptr,0,D3D11_SDK_VERSION,&dev,nullptr,&ctx)));
    std::string untouched="custom source",expanded;
    assert(!prepare((const DWORD*)untouched.data(),UINT(untouched.size()),expanded));
    for(bool msaa:{false,true}){
        std::string path=argv[1];
        path.resize(path.find_last_of("/\\")+1);
        std::ifstream wrapper(path+(msaa?"combine_1_msaa.ps":"combine_1_nomsaa.ps"),std::ios::binary);
        std::string original(std::istreambuf_iterator<char>(wrapper),{});
        assert(prepare((const DWORD*)original.data(),UINT(original.size()),expanded));
        assert(!inject(expanded));
        assert(expanded.find("float3 gammaExtra=")<expanded.find("tonemap(o.low"));
        auto code=compile(expanded,argv[1],"ps_5_0",msaa);
        ComPtr<ID3D11PixelShader> pixel;
        assert(SUCCEEDED(dev->CreatePixelShader(code->GetBufferPointer(),code->GetBufferSize(),nullptr,&pixel)));
        ComPtr<ID3D11ShaderReflection> reflect;
        assert(SUCCEEDED(D3DReflect(code->GetBufferPointer(),code->GetBufferSize(),IID_PPV_ARGS(&reflect))));
        printf("Actual R4 combine compiled, MSAA %d, %zu bytes\n",msaa,code->GetBufferSize());
    }
    auto kernel=compile(shader()+R"(
RWStructuredBuffer<float> results:register(u0);
[numthreads(64,1,1)]
void main(uint id:SV_DispatchThreadID){
    float fog=(id%32)/32.;
    float y=(id/32%8)/7.;
    float mu=(id/256)/7.;
    float3 p=float3(0,y,sqrt(max(0,1-y*y)));
    results[id]=gammaFogLight(p,fog,float3(0,1,0),mu,float3(1,.5,.25),float3(1,1,1)).r;
}
)","GammaFlux","cs_5_0");
    ComPtr<ID3D11ComputeShader> cs;
    assert(SUCCEEDED(dev->CreateComputeShader(kernel->GetBufferPointer(),kernel->GetBufferSize(),nullptr,&cs)));
    D3D11_BUFFER_DESC desc{};desc.ByteWidth=2048*4;desc.StructureByteStride=4;
    desc.MiscFlags=D3D11_RESOURCE_MISC_BUFFER_STRUCTURED;desc.BindFlags=D3D11_BIND_UNORDERED_ACCESS;
    ComPtr<ID3D11Buffer> output,read;ComPtr<ID3D11UnorderedAccessView> uav;
    assert(SUCCEEDED(dev->CreateBuffer(&desc,nullptr,&output)));
    assert(SUCCEEDED(dev->CreateUnorderedAccessView(output.Get(),nullptr,&uav)));
    desc.MiscFlags=desc.StructureByteStride=desc.BindFlags=0;
    desc.CPUAccessFlags=D3D11_CPU_ACCESS_READ;desc.Usage=D3D11_USAGE_STAGING;
    assert(SUCCEEDED(dev->CreateBuffer(&desc,nullptr,&read)));
    ctx->CSSetShader(cs.Get(),nullptr,0);ctx->CSSetUnorderedAccessViews(0,1,uav.GetAddressOf(),nullptr);
    ctx->Dispatch(32,1,1);
    ID3D11UnorderedAccessView* none=nullptr;ctx->CSSetUnorderedAccessViews(0,1,&none,nullptr);
    ctx->CopyResource(read.Get(),output.Get());
    D3D11_MAPPED_SUBRESOURCE map{};assert(SUCCEEDED(ctx->Map(read.Get(),0,D3D11_MAP_READ,0,&map)));
    double worst=0;unsigned lit=0;
    for(int i=0;i<2048;i++){
        double tau=-std::log(1-(i%32)/32.),y=(i/32%8)/7.,mu=(i/256)/7.;
        auto ref=GammaAtmosphere::solve(tau,std::max(mu,.04));
        double expected=y==1?0:mu/3.14159265*(ref.up+(.5+.5*y)*(ref.down-ref.up));
        float got=((float*)map.pData)[i];
        assert(std::isfinite(got)&&got>=0);
        if(!expected)assert(!got);
        worst=std::max(worst,std::abs(expected-got));
        lit+=got>0;
    }
    ctx->Unmap(read.Get(),0);
    printf("2048 GPU tests, lit %u, maximum absolute error %.7f\n",lit,worst);
    return worst<.001&&lit==1519?0:1;
}
