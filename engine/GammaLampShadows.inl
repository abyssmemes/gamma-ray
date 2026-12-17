// Cached point-light shadows. Each active slot owns six D16 slices. An
// entire cube becomes visible together, including after a GRM3 stream change.
struct LampShadows {
    static constexpr UINT side=256;
    static constexpr GammaMemory::Amount cost{0,side*side*2*6*4};
    GammaMemory::Owner owner;
    ComPtr<ID3D11ShaderResourceView> map;
    ComPtr<ID3D11DepthStencilView> faces[24];
    ComPtr<ID3D11SamplerState> filter;
    struct Cache {
        Weather::Row light{};
        UINT version=0;
        float time=-1;
        UINT detail=0,models=0;
        UINT64 materials=0;
        bool forest=false,wind=false;
        bool matches(Weather::Row p,UINT v)const{
            return version==v&&light.x==p.x&&light.y==p.y&&light.z==p.z&&light.w==p.w;
        }
    } cache[4];
    UINT builds=0;
    explicit LampShadows(GammaMemory::Ledger& ledger):owner(ledger,8){}
    ~LampShadows(){
        for(auto& face:faces)face.Reset();
        map.Reset();
        if(owner.snapshot().live.video)owner.release(cost);
    }
    bool allocate(ID3D11Device* dev){
        if(map)return true;
        if(!owner.ensure(cost))return false;
        D3D11_TEXTURE2D_DESC d{};
        d.Width=d.Height=side;d.ArraySize=24;d.MipLevels=d.SampleDesc.Count=1;
        d.Format=DXGI_FORMAT_R16_TYPELESS;
        d.BindFlags=D3D11_BIND_DEPTH_STENCIL|D3D11_BIND_SHADER_RESOURCE;
        d.MiscFlags=D3D11_RESOURCE_MISC_TEXTURECUBE;
        ComPtr<ID3D11Texture2D> texture;
        dx(dev->CreateTexture2D(&d,nullptr,&texture));
        D3D11_SHADER_RESOURCE_VIEW_DESC s{};
        s.ViewDimension=D3D11_SRV_DIMENSION_TEXTURECUBEARRAY;s.Format=DXGI_FORMAT_R16_UNORM;
        s.TextureCubeArray.NumCubes=4;s.TextureCubeArray.MipLevels=1;
        dx(dev->CreateShaderResourceView(texture.Get(),&s,&map));
        D3D11_DEPTH_STENCIL_VIEW_DESC z{};
        z.Format=DXGI_FORMAT_D16_UNORM;z.ViewDimension=D3D11_DSV_DIMENSION_TEXTURE2DARRAY;
        z.Texture2DArray.ArraySize=1;
        for(UINT i=0;i<24;++i){
            z.Texture2DArray.FirstArraySlice=i;
            dx(dev->CreateDepthStencilView(texture.Get(),&z,&faces[i]));
        }
        D3D11_SAMPLER_DESC sm{};
        sm.Filter=D3D11_FILTER_COMPARISON_MIN_MAG_LINEAR_MIP_POINT;
        sm.AddressU=sm.AddressV=sm.AddressW=D3D11_TEXTURE_ADDRESS_CLAMP;
        sm.ComparisonFunc=D3D11_COMPARISON_GREATER_EQUAL;
        sm.MaxLOD=D3D11_FLOAT32_MAX;sm.MaxAnisotropy=1;
        dx(dev->CreateSamplerState(&sm,&filter));
        check(owner.commit(cost),"local shadow memory");
        return true;
    }
    void update(ID3D11Device* dev,ID3D11DeviceContext* ctx,Weather& w,StaticScene& scene,
                const Stream& stream,ID3D11ShaderResourceView* heights,const View& view,UINT indices,
                Forest* forest,ID3D11Buffer* constants){
        auto& d=w.data;
        ID3D11ShaderResourceView* none[2]{};
        ctx->CSSetShaderResources(23,1,none);
        ctx->PSSetShaderResources(23,1,none);
        if(!enabled||d.climate.w<3||d.cycle.z<1){
            if(std::any_of(d.localShadow,d.localShadow+4,[](float weight){return weight!=0;})){
                std::fill_n(d.localShadow,4,0.f);
                w.bind(ctx);
            }
            return;
        }
        std::fill_n(d.localShadow,4,0.f);
        const Vec eye{view.camX,view.alt,view.camZ};
        const UINT version=scene.sceneVersion+scene.uploads+scene.drops+stream.changes;
        constexpr Vec axes[]={{1,0,0},{-1,0,0},{0,1,0},{0,-1,0},{0,0,1},{0,0,-1}};
        for(UINT i=0;i<UINT(d.cycle.z);i++){
            const auto p=d.lampPos[i];
            const Vec centre{p.x,p.y,p.z},offset=centre+eye*(-1);
            const float distance=std::sqrt(offset.dot(offset))-p.w;
            if(distance>=48||p.w<=.15f||!allocate(dev))continue;
            d.localShadow[i]=std::clamp((48-distance)/12,0.f,1.f);
            // Skinned and moving placements raise sceneVersion. Wind-driven
            // foliage has a separate cadence. Do not rebuild for a camera turn.
            const auto& slot=cache[i];
            const bool wind=forest&&d.wind.x*d.wind.x+d.wind.y*d.wind.y>=1e-6f;
            const bool moving=scene.textures.wind||wind;
            // Keep remote shadows responsive to changing wind without
            // refreshing all six faces at the near-light rate.
            const float interval=(w.effectLevel>0?.12f:.08f)*(1+3*std::clamp((distance-16)/24,0.f,1.f));
            if(slot.matches(p,version)&&slot.forest==bool(forest)&&slot.wind==wind&&
               slot.models==scene.modelSwitches&&slot.materials==scene.textures.revision.silhouette&&view.time>=slot.time&&
               ((!moving&&slot.detail==scene.detailChanges)||view.time-slot.time<interval))continue;
            Patch tiles[maxTiles];UINT count=0;
            for(const auto& obj:stream.draw){
                const auto& t=obj.tile;
                if(t.x>p.x+p.w||t.z>p.z+p.w||t.x+t.size<p.x-p.w||t.z+t.size<p.z-p.w)continue;
                tiles[count++]={t.x-view.camX,t.z-view.camZ,float(t.size),obj.slot|(obj.mask<<16)};
            }
            if(count){
                D3D11_BOX box{0,0,0,count*UINT(sizeof(Patch)),1,1};
                ctx->UpdateSubresource(w.tiles.Get(),0,&box,tiles,0,0);
            }
            w.viewport(ctx,side,side);
            for(UINT j=0;j<6;j++){
                const UINT slice=i*6+j;
                d.clock.z=float(3+slice);w.bind(ctx);
                if(forest&&!j)forest->selectLamp(ctx,heights,constants);
                ctx->OMSetRenderTargets(0,nullptr,faces[slice].Get());
                ctx->ClearDepthStencilView(faces[slice].Get(),D3D11_CLEAR_DEPTH,0,0);
                if(count){
                    ID3D11ShaderResourceView* input[]={heights,w.patches.Get()};
                    ctx->VSSetShaderResources(0,2,input);
                    ctx->VSSetShader(w.cast.Get(),nullptr,0);ctx->PSSetShader(nullptr,nullptr,0);
                    ctx->DrawIndexedInstanced(indices,count,0,0,0);
                    ctx->VSSetShaderResources(0,2,none);
                }
                if(forest)forest->drawLamp(ctx);
                StaticScene::ShadowVolume face{centre,axes[j],p.w,0,p.w,true};
                if(!scene.regions.empty())scene.drawGroups(ctx,StaticScene::Light,false,false,&face);
                else scene.draw(ctx,view,true);
            }
            ctx->OMSetRenderTargets(0,nullptr,nullptr);
            cache[i]={p,version,view.time,scene.detailChanges,scene.modelSwitches,scene.textures.revision.silhouette,bool(forest),wind};++builds;
        }
        d.clock.z=0;w.bind(ctx);
        ctx->PSSetShaderResources(23,1,map.GetAddressOf());
        ctx->CSSetShaderResources(23,1,map.GetAddressOf());
        ctx->PSSetSamplers(3,1,filter.GetAddressOf());
        ctx->CSSetSamplers(3,1,filter.GetAddressOf());
    }
    static inline bool enabled=true;
};
