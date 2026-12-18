// Part of Renderer. Fixed palette, page masks follow the existing terrain slots.
ComPtr<ID3D11Buffer> paintPages,paintScales;
ComPtr<ID3D11ShaderResourceView> paintView,scaleView,layerView;
ComPtr<ID3D11SamplerState> layerSampler;
std::array<bool,slots> slotPaint{};
UINT paintUploads=0,paintBytes=0;

void openPaint(){
    auto& source=stream.source;
    if(!source.hasPaint())return;
    constexpr UINT sidePx=HeightFile::layerSide;
    const UINT count=std::max(1u,source.layers());
    const UINT bytes=UINT(slots*sizeof(Page::paint)+32*sizeof(float)+count*(sizeof(HeightFile::Layer)*4/3+4));
    check(owner.ensure({0,bytes}),"terrain material budget");
    structured(paintPages,paintView,sizeof(Page::Paint),slots*side*side);
    structured(paintScales,scaleView,sizeof(float),32);
    D3D11_TEXTURE2D_DESC d{};
    d.Width=d.Height=sidePx;
    d.ArraySize=count;
    d.Format=DXGI_FORMAT_R8G8B8A8_UNORM_SRGB;
    d.BindFlags=D3D11_BIND_SHADER_RESOURCE|D3D11_BIND_RENDER_TARGET;
    d.MiscFlags=D3D11_RESOURCE_MISC_GENERATE_MIPS;
    d.SampleDesc.Count=1;
    ComPtr<ID3D11Texture2D> layers;
    dx(device->CreateTexture2D(&d,nullptr,&layers));
    layers->GetDesc(&d);
    D3D11_SHADER_RESOURCE_VIEW_DESC desc{};
    desc.Format=d.Format;
    desc.ViewDimension=D3D11_SRV_DIMENSION_TEXTURE2DARRAY;
    desc.Texture2DArray.ArraySize=count;
    desc.Texture2DArray.MipLevels=d.MipLevels;
    dx(device->CreateShaderResourceView(layers.Get(),&desc,&layerView));
    D3D11_SAMPLER_DESC sampler{};
    sampler.Filter=D3D11_FILTER_MIN_MAG_MIP_LINEAR;
    sampler.AddressU=sampler.AddressV=sampler.AddressW=D3D11_TEXTURE_ADDRESS_WRAP;
    sampler.MaxLOD=D3D11_FLOAT32_MAX;
    dx(device->CreateSamplerState(&sampler,&layerSampler));
    float scale[32]{};
    auto pixels=std::make_unique<HeightFile::Layer>();
    for(UINT i=0;i<count;++i){
        if(source.layers())scale[i]=source.readLayer(i,*pixels);
        context->UpdateSubresource(layers.Get(),i*d.MipLevels,nullptr,pixels->data(),sidePx*4,0);
    }
    context->GenerateMips(layerView.Get());
    context->UpdateSubresource(paintScales.Get(),0,nullptr,scale,0,0);
    check(owner.commit({0,bytes}),"terrain material reservation");
    paintBytes=bytes;
}
void bindPaint(bool active){
    ID3D11ShaderResourceView* srvs[3]={};
    if(active){srvs[0]=paintView.Get();srvs[1]=layerView.Get();srvs[2]=scaleView.Get();}
    auto sampler=active?layerSampler.Get():nullptr;
    context->PSSetShaderResources(51,3,srvs);
    context->PSSetSamplers(5,1,&sampler);
}
