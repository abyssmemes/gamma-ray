// A world-aligned near field. Rebuild rather than reproject its lighting
// so a changing shadow cannot leave a second copy in the volume.
struct ScatterVolume {
    static constexpr UINT x=32,y=16,z=32,bytes=2*x*y*z*8;
    struct Field {
        ComPtr<ID3D11ShaderResourceView> read;
        ComPtr<ID3D11UnorderedAccessView> write;
    } grid[2];
    ComPtr<ID3D11ComputeShader> density,seed,step;
    template<class Compile>void init(ID3D11Device* dev,Compile compile){
        auto kernel=[&](const char* entry,ID3D11ComputeShader** out){
            auto blob=compile(entry,"cs_5_0");
            dx(dev->CreateComputeShader(blob->GetBufferPointer(),blob->GetBufferSize(),nullptr,out));
        };
        kernel("scatterDensityCS",&density);
        kernel("scatterSeedCS",&seed);kernel("scatterStepCS",&step);
        D3D11_TEXTURE3D_DESC d{};
        d.Width=x;d.Height=y;d.Depth=z;d.MipLevels=1;
        d.Format=DXGI_FORMAT_R16G16B16A16_FLOAT;
        d.BindFlags=D3D11_BIND_SHADER_RESOURCE|D3D11_BIND_UNORDERED_ACCESS;
        for(auto& f:grid){
            ComPtr<ID3D11Texture3D> tex;
            dx(dev->CreateTexture3D(&d,nullptr,&tex));
            dx(dev->CreateShaderResourceView(tex.Get(),nullptr,&f.read));
            dx(dev->CreateUnorderedAccessView(tex.Get(),nullptr,&f.write));
        }
    }
    void dispatch(ID3D11DeviceContext* ctx,ID3D11ComputeShader* cs,UINT target){
        ID3D11ShaderResourceView* none=nullptr;
        ID3D11UnorderedAccessView* empty=nullptr;
        ctx->CSSetShader(cs,nullptr,0);
        if(cs!=density.Get())ctx->CSSetShaderResources(45,1,grid[1-target].read.GetAddressOf());
        ctx->CSSetUnorderedAccessViews(0,1,grid[target].write.GetAddressOf(),nullptr);
        ctx->Dispatch(x/4,y/4,z/4);
        ctx->CSSetUnorderedAccessViews(0,1,&empty,nullptr);
        ctx->CSSetShaderResources(45,1,&none);
    }
    void update(ID3D11DeviceContext* ctx,ID3D11Buffer* view,UINT orders){
        ID3D11ShaderResourceView* none=nullptr;
        ctx->PSSetShaderResources(45,1,&none);
        if(!orders)return;
        ctx->CSSetConstantBuffers(0,1,&view);
        // The forest and cloud passes own these resources. Reuse the same
        // projection and filters including a previously cached sun cascade.
        for(UINT slot:{6u,14u,15u,31u}){
            ComPtr<ID3D11ShaderResourceView> srv;
            ctx->PSGetShaderResources(slot,1,&srv);
            ctx->CSSetShaderResources(slot,1,srv.GetAddressOf());
        }
        ComPtr<ID3D11SamplerState> saved[3];
        UINT index=0;
        for(UINT slot:{0u,2u,4u}){
            ctx->CSGetSamplers(slot,1,&saved[index++]);
            ComPtr<ID3D11SamplerState> sampler;
            ctx->PSGetSamplers(slot,1,&sampler);
            ctx->CSSetSamplers(slot,1,sampler.GetAddressOf());
        }
        dispatch(ctx,density.Get(),1);
        dispatch(ctx,seed.Get(),0);
        for(UINT slot:{6u,14u,15u,31u})ctx->CSSetShaderResources(slot,1,&none);
        index=0;
        for(UINT slot:{0u,2u,4u})ctx->CSSetSamplers(slot,1,saved[index++].GetAddressOf());
        for(UINT i=1;i<=orders;i++)dispatch(ctx,step.Get(),i&1);
        ctx->CSSetShader(nullptr,nullptr,0);
        ctx->PSSetShaderResources(45,1,grid[orders&1].read.GetAddressOf());
    }
};
