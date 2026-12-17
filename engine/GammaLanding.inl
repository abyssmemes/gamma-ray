// One display-size RGBA scratch surface for the shared part of the bend.
// The two projections coincide here, so depth and motion stay cell-local.
struct LandingBlend {
    ComPtr<ID3D11Texture2D> copy;
    ComPtr<ID3D11ShaderResourceView> read;
    ComPtr<ID3D11PixelShader> ps;
    ComPtr<ID3D11BlendState> mix;
    void init(ID3D11Device* device,UINT width,UINT height){
        D3D11_TEXTURE2D_DESC d{};
        d.Width=width;d.Height=height;d.MipLevels=d.ArraySize=d.SampleDesc.Count=1;
        d.Format=DXGI_FORMAT_R8G8B8A8_UNORM;d.BindFlags=D3D11_BIND_SHADER_RESOURCE;
        dx(device->CreateTexture2D(&d,nullptr,&copy));
        dx(device->CreateShaderResourceView(copy.Get(),nullptr,&read));
        constexpr char source[]="Texture2D<float4> cell:register(t0);"
            "float4 main(float4 pos:SV_Position):SV_Target{return cell.Load(int3(pos.xy,0));}";
        ComPtr<ID3DBlob> code;
        dx(D3DCompile(source,sizeof source-1,"Landing",nullptr,nullptr,"main","ps_5_0",0,0,&code,nullptr));
        dx(device->CreatePixelShader(code->GetBufferPointer(),code->GetBufferSize(),nullptr,&ps));
        D3D11_BLEND_DESC desc{};
        auto& t=desc.RenderTarget[0];
        t.BlendEnable=TRUE;t.RenderTargetWriteMask=D3D11_COLOR_WRITE_ENABLE_ALL;
        t.SrcBlend=D3D11_BLEND_BLEND_FACTOR;t.DestBlend=D3D11_BLEND_INV_BLEND_FACTOR;
        t.BlendOp=t.BlendOpAlpha=D3D11_BLEND_OP_ADD;
        t.SrcBlendAlpha=D3D11_BLEND_ONE;t.DestBlendAlpha=D3D11_BLEND_ZERO;
        dx(device->CreateBlendState(&desc,&mix));
    }
    void draw(ID3D11DeviceContext* ctx,Weather& w,ID3D11VertexShader* sky,float weight){
        const float factors[]={weight,weight,weight,weight};
        ctx->OMSetRenderTargets(1,w.finalView.GetAddressOf(),nullptr);
        ctx->OMSetBlendState(mix.Get(),factors,UINT_MAX);
        w.viewport(ctx,w.displayW,w.displayH);
        ctx->VSSetShader(sky,nullptr,0);ctx->PSSetShader(ps.Get(),nullptr,0);
        ctx->PSSetShaderResources(0,1,read.GetAddressOf());
        ctx->Draw(3,0);
        ID3D11ShaderResourceView* none=nullptr;
        ctx->PSSetShaderResources(0,1,&none);
        ctx->OMSetBlendState(nullptr,nullptr,UINT_MAX);
    }
};
