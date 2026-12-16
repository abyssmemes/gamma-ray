// Resources belong to the weather budget. The density field survives camera
// motion. Only the two angular/ground integrals need updating each frame.
struct CloudLayer {
    static constexpr UINT bytes=128*32*128*4+512*512*8+256*256*4;
    static inline bool enabled=true;
    struct Field{
        ComPtr<ID3D11ShaderResourceView> read;
        ComPtr<ID3D11UnorderedAccessView> write;
        void views(ID3D11Device* dev,ID3D11Resource* texture){
            dx(dev->CreateShaderResourceView(texture,nullptr,&read));
            dx(dev->CreateUnorderedAccessView(texture,nullptr,&write));
        }
    } seed,dome,shadow;
    ComPtr<ID3D11SamplerState> wrap;
    ComPtr<ID3D11ComputeShader> shape,integrate,project;
    ComPtr<ID3D11Query> start,finish;
    bool initialized=false;

    template<class Compile> void init(ID3D11Device* dev,Compile& compile,bool measure){
        auto shader=[&](const char* name,ID3D11ComputeShader** result){
            auto code=compile(name,"cs_5_0");
            dx(dev->CreateComputeShader(code->GetBufferPointer(),code->GetBufferSize(),nullptr,result));
        };
        shader("cloudSeedCS",&shape);
        shader("cloudDomeCS",&integrate);
        shader("cloudShadowCS",&project);
        D3D11_SAMPLER_DESC sm{};
        sm.Filter=D3D11_FILTER_MIN_MAG_MIP_LINEAR;
        sm.AddressU=sm.AddressV=sm.AddressW=D3D11_TEXTURE_ADDRESS_WRAP;
        sm.ComparisonFunc=D3D11_COMPARISON_NEVER;sm.MaxLOD=D3D11_FLOAT32_MAX;
        dx(dev->CreateSamplerState(&sm,&wrap));
        if(measure){
            D3D11_QUERY_DESC q{D3D11_QUERY_TIMESTAMP,0};
            dx(dev->CreateQuery(&q,&start));dx(dev->CreateQuery(&q,&finish));
        }
    }
    void allocate(ID3D11Device* dev){
        D3D11_TEXTURE3D_DESC d{};
        d.Width=d.Depth=128;d.Height=32;d.MipLevels=1;
        d.Format=DXGI_FORMAT_R8G8B8A8_UNORM;
        d.BindFlags=D3D11_BIND_SHADER_RESOURCE|D3D11_BIND_UNORDERED_ACCESS;
        ComPtr<ID3D11Texture3D> volume;
        dx(dev->CreateTexture3D(&d,nullptr,&volume));
        seed.views(dev,volume.Get());
        auto map=[&](Field& target,UINT side,DXGI_FORMAT format){
            D3D11_TEXTURE2D_DESC tex{};
            tex.Width=tex.Height=side;tex.Format=format;tex.BindFlags=d.BindFlags;
            tex.MipLevels=tex.ArraySize=tex.SampleDesc.Count=1;
            ComPtr<ID3D11Texture2D> buf;
            dx(dev->CreateTexture2D(&tex,nullptr,&buf));
            target.views(dev,buf.Get());
        };
        map(dome,512,DXGI_FORMAT_R16G16B16A16_FLOAT);
        map(shadow,256,DXGI_FORMAT_R32_FLOAT);
    }
    bool prepare(ID3D11DeviceContext* ctx,GammaMemory::Owner& owner,bool requested){
        ID3D11ShaderResourceView* none[2]{};
        ctx->PSSetShaderResources(30,2,none);
        ctx->CSSetShaderResources(31,2,none);
        const GammaMemory::Amount cost{0,bytes};
        if(!requested){
            if(seed.read){
                seed={};dome={};shadow={};initialized=false;
                check(owner.release(cost),"cloud release");
            }
            return false;
        }
        if(!seed.read){
            if(!owner.ensure(cost))return false;
            ComPtr<ID3D11Device> dev;ctx->GetDevice(&dev);
            allocate(dev.Get());
            check(owner.commit(cost),"cloud allocation");
        }
        return true;
    }
    void update(ID3D11DeviceContext* ctx,ID3D11Buffer* view,bool active){
        if(start)ctx->End(start.Get());
        if(active){
            ctx->CSSetConstantBuffers(0,1,&view);
            ctx->CSSetSamplers(4,1,wrap.GetAddressOf());
            ctx->PSSetSamplers(4,1,wrap.GetAddressOf());
            auto dispatch=[&](ID3D11ComputeShader* shader,Field& field,UINT x,UINT y,UINT z){
                ctx->CSSetShader(shader,nullptr,0);
                ctx->CSSetUnorderedAccessViews(0,1,field.write.GetAddressOf(),nullptr);
                ctx->Dispatch(x,y,z);
                ID3D11UnorderedAccessView* clear=nullptr;
                ctx->CSSetUnorderedAccessViews(0,1,&clear,nullptr);
            };
            if(!initialized){
                dispatch(shape.Get(),seed,32,8,32);
                initialized=true;
            }
            ctx->CSSetShaderResources(32,1,seed.read.GetAddressOf());
            dispatch(project.Get(),shadow,32,32,1);
            dispatch(integrate.Get(),dome,64,64,1);
            ctx->CSSetShader(nullptr,nullptr,0);
            ID3D11ShaderResourceView* fields[]={dome.read.Get(),shadow.read.Get()};
            ctx->PSSetShaderResources(30,2,fields);
            ctx->CSSetShaderResources(31,1,shadow.read.GetAddressOf());
        }
        if(finish)ctx->End(finish.Get());
    }
};
