// Included in the Horizon translation unit. GPU appends into three
// independent lists. Only the offscreen diagnostic maps their counts.
struct Forest {
    static constexpr UINT sideCount=extent/leaf;
    static constexpr UINT capacity[3]={52*52,150*150,352*352};
    static constexpr UINT vertices[3]={20*6+11*20*3,5*6+6*5*3,6};
    static constexpr UINT lampCapacity=32*32;
    static constexpr UINT shadowSize=1280,nearSize=1024;
    static constexpr UINT cacheBytes=nearSize*nearSize*2;
    static constexpr UINT bytes(UINT w,UINT h){
        return cacheBytes+(capacity[0]+capacity[1]+capacity[2]+88*88+lampCapacity)*16+64+16+(shadowSize*shadowSize+nearSize*nearSize)*2+
            sideCount*sideCount*4+((w+7)/8)*((h+7)/8)*4;
    }
    struct Storage {
        ComPtr<ID3D11Buffer> buffer;
        ComPtr<ID3D11ShaderResourceView> view;
        ComPtr<ID3D11UnorderedAccessView> output;
        void init(ID3D11Device* device,UINT stride,UINT count,bool append,bool writable){
            D3D11_BUFFER_DESC d{};
            d.ByteWidth=stride*count;
            d.StructureByteStride=stride;
            d.BindFlags=D3D11_BIND_SHADER_RESOURCE|(writable?D3D11_BIND_UNORDERED_ACCESS:0);
            d.MiscFlags=D3D11_RESOURCE_MISC_BUFFER_STRUCTURED;
            dx(device->CreateBuffer(&d,nullptr,&buffer));
            D3D11_SHADER_RESOURCE_VIEW_DESC s{};
            s.ViewDimension=D3D11_SRV_DIMENSION_BUFFER;
            s.Buffer.NumElements=count;
            dx(device->CreateShaderResourceView(buffer.Get(),&s,&view));
            if(!writable)return;
            D3D11_UNORDERED_ACCESS_VIEW_DESC u{};
            u.ViewDimension=D3D11_UAV_DIMENSION_BUFFER;
            u.Buffer.NumElements=count;
            if(append)u.Buffer.Flags=D3D11_BUFFER_UAV_FLAG_APPEND;
            dx(device->CreateUnorderedAccessView(buffer.Get(),&u,&output));
        }
    };
    Storage map,blocks,instances[3],casters,lampTrees;
    ComPtr<ID3D11ShaderResourceView> lightDepth,nearDepth;
    ComPtr<ID3D11DepthStencilView> lightTarget,nearTarget;
    ComPtr<ID3D11SamplerState> lightFilter;
    ComPtr<ID3D11ComputeShader> lightSelect,lampSelect;
    ComPtr<ID3D11VertexShader> lightVS;
    ComPtr<ID3D11ShaderResourceView> depth;
    ComPtr<ID3D11Buffer> args,lampArgs;
    ComPtr<ID3D11ComputeShader> reduce,select;
    ComPtr<ID3D11VertexShader> geometry[3];
    ComPtr<ID3D11PixelShader> material;
    UINT published=0,prepared=0,dispatches=0,shadowRevision=0;
    // Reuse the distant cascade for at most 50 ms. Near-contact shadows
    // still follow every frame. The cache stores its own projection basis.
    Vec broadOrigin{},broadAxis{};
    float broadStamp=-1;
    UINT broadVersion=0,broadDetail=0,broadBuilds=0;
    UINT64 broadMaterials=0;
    ComPtr<ID3D11Resource> nearImage;
    ComPtr<ID3D11Texture2D> fixedDepth;
    struct ShadowKey {
        Vec eye,axis;
        UINT version,detail,materials;
        bool matches(const ShadowKey& k)const{
            auto same=[](Vec a,Vec b){return a.x==b.x&&a.y==b.y&&a.z==b.z;};
            return same(eye,k.eye)&&same(axis,k.axis)&&version==k.version&&detail==k.detail&&materials==k.materials;
        }
    } previousKey{},nearKey{};
    float nearStamp=-1;
    bool cacheEnabled=true,haveKey=false,haveDepth=false;
    UINT cacheHits=0,cacheWrites=0;
#ifdef GAMMA_MARSH_DEMO
    unsigned holdCascades=0;
#else
    static constexpr unsigned holdCascades=0;
#endif
    std::vector<UINT> owners;
    void release(){
        map={};blocks={};casters={};lampTrees={};lampArgs.Reset();
        for(auto& group:instances)group={};
        depth.Reset();args.Reset();lightDepth.Reset();lightTarget.Reset();lightFilter.Reset();
        nearDepth.Reset();nearTarget.Reset();nearImage.Reset();fixedDepth.Reset();
        haveKey=haveDepth=false;
        published=prepared=shadowRevision=0;broadStamp=-1;
        std::vector<UINT>().swap(owners);
    }
    void allocate(ID3D11Device* dev,ID3D11Texture2D* z,UINT w,UINT h){
        D3D11_SHADER_RESOURCE_VIEW_DESC srv{};
        srv.Format=DXGI_FORMAT_R32_FLOAT;srv.ViewDimension=D3D11_SRV_DIMENSION_TEXTURE2D;
        srv.Texture2D.MipLevels=1;
        dx(dev->CreateShaderResourceView(z,&srv,&depth));
        owners.resize(sideCount*sideCount);
        map.init(dev,4,UINT(owners.size()),false,false);
        blocks.init(dev,4,((w+7)/8)*((h+7)/8),false,true);
        UINT draws[16]{};
        draws[12]=vertices[1];
        casters.init(dev,16,88*88,true,true);
        D3D11_TEXTURE2D_DESC tex{};
        tex.Width=tex.Height=shadowSize;tex.MipLevels=tex.ArraySize=tex.SampleDesc.Count=1;
        tex.Format=DXGI_FORMAT_R16_TYPELESS;
        tex.BindFlags=D3D11_BIND_DEPTH_STENCIL|D3D11_BIND_SHADER_RESOURCE;
        ComPtr<ID3D11Texture2D> shadow;
        dx(dev->CreateTexture2D(&tex,nullptr,&shadow));
        srv.Format=DXGI_FORMAT_R16_UNORM;
        dx(dev->CreateShaderResourceView(shadow.Get(),&srv,&lightDepth));
        D3D11_DEPTH_STENCIL_VIEW_DESC target{};
        target.Format=DXGI_FORMAT_D16_UNORM;target.ViewDimension=D3D11_DSV_DIMENSION_TEXTURE2D;
        dx(dev->CreateDepthStencilView(shadow.Get(),&target,&lightTarget));
        auto extra=[&](UINT size,ID3D11ShaderResourceView** read,ID3D11DepthStencilView** write){
            tex.Width=tex.Height=size;
            ComPtr<ID3D11Texture2D> mapZ;
            dx(dev->CreateTexture2D(&tex,nullptr,&mapZ));
            dx(dev->CreateShaderResourceView(mapZ.Get(),&srv,read));
            dx(dev->CreateDepthStencilView(mapZ.Get(),&target,write));
        };
        extra(nearSize,&nearDepth,&nearTarget);
        nearTarget->GetResource(&nearImage);
        tex.BindFlags=0;
        dx(dev->CreateTexture2D(&tex,nullptr,&fixedDepth));
        D3D11_SAMPLER_DESC filter{};
        filter.Filter=D3D11_FILTER_COMPARISON_MIN_MAG_LINEAR_MIP_POINT;
        filter.AddressU=filter.AddressV=filter.AddressW=D3D11_TEXTURE_ADDRESS_CLAMP;
        filter.ComparisonFunc=D3D11_COMPARISON_GREATER_EQUAL;
        filter.MaxLOD=D3D11_FLOAT32_MAX;filter.MaxAnisotropy=1;
        dx(dev->CreateSamplerState(&filter,&lightFilter));
        for(unsigned i=0;i<3;++i){
            instances[i].init(dev,16,capacity[i],true,true);
            draws[4*i]=vertices[i];
        }
        D3D11_BUFFER_DESC desc{};
        desc.ByteWidth=sizeof draws;desc.MiscFlags=D3D11_RESOURCE_MISC_DRAWINDIRECT_ARGS;
        D3D11_SUBRESOURCE_DATA initial{draws,0,0};
        dx(dev->CreateBuffer(&desc,&initial,&args));
        lampTrees.init(dev,16,lampCapacity,true,true);
        desc.ByteWidth=16;initial.pSysMem=draws+12;
        dx(dev->CreateBuffer(&desc,&initial,&lampArgs));
    }
    template<class Compile> void init(ID3D11Device* dev,Compile compile){
        const char* names[]={"pineVS","spruceVS","distantVS"};
        for(unsigned i=0;i<3;++i){
            auto code=compile(names[i],"vs_5_0");
            dx(dev->CreateVertexShader(code->GetBufferPointer(),code->GetBufferSize(),nullptr,&geometry[i]));
        }
        auto cs=[&](const char* name,ID3D11ComputeShader** output){
            auto code=compile(name,"cs_5_0");
            dx(dev->CreateComputeShader(code->GetBufferPointer(),code->GetBufferSize(),nullptr,output));
        };
        cs("depthCS",&reduce);cs("forestCS",&select);
        cs("shadowCS",&lightSelect);cs("lampForestCS",&lampSelect);
        auto caster=compile("canopyVS","vs_5_0");
        dx(dev->CreateVertexShader(caster->GetBufferPointer(),caster->GetBufferSize(),nullptr,&lightVS));
        auto code=compile("pinePS","ps_5_0");
        dx(dev->CreatePixelShader(code->GetBufferPointer(),code->GetBufferSize(),nullptr,&material));
    }
    void selectLamp(ID3D11DeviceContext* ctx,ID3D11ShaderResourceView* pages,ID3D11Buffer* view){
        ID3D11ShaderResourceView* empty=nullptr;
        UINT reset=0;
        ctx->CSSetConstantBuffers(0,1,&view);
        ctx->CSSetShader(lampSelect.Get(),nullptr,0);
        ctx->CSSetShaderResources(0,1,&pages);ctx->CSSetShaderResources(4,1,map.view.GetAddressOf());
        ctx->CSSetUnorderedAccessViews(1,1,lampTrees.output.GetAddressOf(),&reset);
        ctx->Dispatch(4,4,1);
        ID3D11UnorderedAccessView* unbound=nullptr;
        ctx->CSSetUnorderedAccessViews(1,1,&unbound,nullptr);
        ctx->CSSetShaderResources(0,1,&empty);ctx->CSSetShaderResources(4,1,&empty);
        ctx->CSSetShader(nullptr,nullptr,0);
        ctx->CopyStructureCount(lampArgs.Get(),4,lampTrees.output.Get());
    }
    void drawLamp(ID3D11DeviceContext* ctx){
        ID3D11ShaderResourceView* empty=nullptr;
        ctx->VSSetShaderResources(5,1,lampTrees.view.GetAddressOf());
        ctx->VSSetShader(lightVS.Get(),nullptr,0);
        ctx->PSSetShader(nullptr,nullptr,0);
        ctx->DrawInstancedIndirect(lampArgs.Get(),0);
        ctx->VSSetShaderResources(5,1,&empty);
    }
    template<class WeatherPass>void shadowPass(ID3D11DeviceContext* ctx,const Stream& stream,ID3D11ShaderResourceView* pages,
                    ID3D11Buffer* constants,UINT revision,StaticScene& scene,const View& view,
                    WeatherPass& weather,UINT indices){
        ID3D11ShaderResourceView* empty[5]{};
        if(shadowRevision!=revision){
            upload(ctx,stream);
            ID3D11ShaderResourceView* input[]={pages,nullptr,nullptr,nullptr,map.view.Get()};
            UINT reset=0;
            ctx->CSSetConstantBuffers(0,1,&constants);
            ctx->CSSetShader(lightSelect.Get(),nullptr,0);
            ctx->CSSetShaderResources(0,5,input);
            ctx->CSSetUnorderedAccessViews(1,1,casters.output.GetAddressOf(),&reset);
            ctx->Dispatch(11,11,1);
            ID3D11UnorderedAccessView* unbound=nullptr;
            ctx->CSSetUnorderedAccessViews(1,1,&unbound,nullptr);
            ctx->CSSetShaderResources(0,5,empty);
            ctx->CSSetShader(nullptr,nullptr,0);
            ctx->CopyStructureCount(args.Get(),52,casters.output.Get());
            shadowRevision=revision;
        }
        ctx->PSSetShaderResources(6,1,empty);
        ctx->PSSetShaderResources(15,1,empty);
        auto& data=weather.data;
        // Build one offscreen terrain list for all shadow passes. The shelter
        // map is already finished and its patch buffer can now be reused.
        Patch list[maxTiles];UINT count=0;
        for(const auto& obj:stream.draw){
            const auto& t=obj.tile;
            float x=t.x-view.camX,z=t.z-view.camZ;
            if(x>450||z>450||x+t.size< -450||z+t.size< -450)continue;
            list[count++]={x,z,float(t.size),obj.slot|(obj.mask<<16)};
        }
        if(count){
            D3D11_BOX box{0,0,0,count*UINT(sizeof(Patch)),1,1};
            ctx->UpdateSubresource(weather.tiles.Get(),0,&box,list,0,0);
        }
        auto draw=[&](float mode,UINT size,ID3D11DepthStencilView* target,const StaticScene::ShadowVolume* clip,
                      StaticScene::ShadowLayer layer=StaticScene::AllCasters){
            data.clock.z=mode;
            weather.bind(ctx);
            ctx->OMSetRenderTargets(0,nullptr,target);
            if(layer!=StaticScene::MovingCasters)ctx->ClearDepthStencilView(target,D3D11_CLEAR_DEPTH,0,0);
            weather.viewport(ctx,size,size);
            ctx->PSSetShader(nullptr,nullptr,0);
            if(layer!=StaticScene::FixedCasters){
                ctx->VSSetShaderResources(5,1,casters.view.GetAddressOf());
                ctx->VSSetShader(lightVS.Get(),nullptr,0);
                ctx->DrawInstancedIndirect(args.Get(),48);
                ctx->VSSetShaderResources(5,1,empty);
            }
            if(count&&layer!=StaticScene::MovingCasters){
                ID3D11ShaderResourceView* input[]={pages,weather.patches.Get()};
                ctx->VSSetShaderResources(0,2,input);
                ctx->VSSetShader(weather.cast.Get(),nullptr,0);
                ctx->DrawIndexedInstanced(indices,count,0,0,0);
                ctx->VSSetShaderResources(0,2,empty);
            }
            if(clip&&!scene.regions.empty())scene.drawGroups(ctx,StaticScene::Light,false,false,clip,false,0,layer);
            else scene.draw(ctx,view,true);
            ctx->OMSetRenderTargets(0,nullptr,nullptr);
        };
        const bool detail=data.climate.w>=2;
        const Vec eye{view.camX,view.alt,view.camZ};
        const Vec axis{data.sunDir.x,data.sunDir.y,data.sunDir.z};
        Vec turn=axis+broadAxis*(-1),travel=eye+broadOrigin*(-1);
        const bool redraw=!detail||broadStamp<0||view.time<broadStamp||view.time-broadStamp>=(weather.effectLevel>=1?.096f:.05f)||
            turn.dot(turn)>1.5e-3f*1.5e-3f||travel.dot(travel)>.25f*.25f||
            data.clock.y>0||data.pulse.w>0||broadVersion!=weather.revision||
            broadDetail!=scene.modelSwitches||broadMaterials!=scene.textures.revision.silhouette;
        if(redraw&&!holdCascades){
            broadOrigin=eye;broadAxis=axis;broadStamp=view.time;
            broadVersion=weather.revision;broadDetail=scene.modelSwitches;
            broadMaterials=scene.textures.revision.silhouette;++broadBuilds;
        }
        data.broadLight={broadAxis.x,broadAxis.y,broadAxis.z,1};
        data.broadEye={broadOrigin.x,broadOrigin.y,broadOrigin.z,0};
        if(redraw&&!holdCascades)draw(0,shadowSize,lightTarget.Get(),nullptr);
        // Wind can move between depth updates. Keep projection and origin
        // paired and invalidate on cuts, sun motion, LOD or residency changes.
        const auto& tex=scene.textures;
        const ShadowKey key{eye,axis,weather.revision,scene.detailChanges,tex.revision.silhouette};
        const Vec nearShift=eye+nearKey.eye*(-1),nearTurn=axis+nearKey.axis*(-1);
        const bool carry=cacheEnabled&&detail&&weather.effectLevel>=1&&nearStamp>=0&&
            view.time>=nearStamp&&view.time-nearStamp<(weather.effectLevel>=2?.032f:.021f)&&
            key.version==nearKey.version&&key.detail==nearKey.detail&&key.materials==nearKey.materials&&
            nearShift.dot(nearShift)<.015625f&&nearTurn.dot(nearTurn)<1e-6f&&
            !data.clock.y&&!data.pulse.w&&!scene.poseCount&&!scene.skin.count;
        if(!carry){
            nearKey=key;
            nearStamp=detail&&holdCascades<2?view.time:-1;
        }
        data.nearEye={nearKey.eye.x,nearKey.eye.y,nearKey.eye.z,0};
        data.nearLight={nearKey.axis.x,nearKey.axis.y,nearKey.axis.z,1};
        if(detail&&holdCascades<2&&!carry){
            StaticScene::ShadowVolume close{eye,{data.sunDir.x,data.sunDir.y,data.sunDir.z},17.1f,-192,192};
            // Keep the normal single pass while travelling or advancing
            // solar time. Split only after two identical projections.
            const bool eligible=cacheEnabled&&!scene.regions.empty();
            if(eligible&&haveKey&&key.matches(previousKey)){
                if(haveDepth){
                    ctx->CopyResource(nearImage.Get(),fixedDepth.Get());
                    ++cacheHits;
                }else{
                    draw(2,nearSize,nearTarget.Get(),&close,StaticScene::FixedCasters);
                    ctx->CopyResource(fixedDepth.Get(),nearImage.Get());
                    ++cacheWrites;haveDepth=true;
                }
                draw(2,nearSize,nearTarget.Get(),&close,StaticScene::MovingCasters);
            }else{
                haveDepth=false;
                draw(2,nearSize,nearTarget.Get(),&close);
            }
            previousKey=key;haveKey=eligible;
        }else if(!carry)haveKey=haveDepth=false;
        data.clock.z=0;
        weather.bind(ctx);
        ID3D11ShaderResourceView* fine=detail?nearDepth.Get():nullptr;
        ctx->PSSetShaderResources(15,1,&fine);
        ctx->PSSetShaderResources(6,1,lightDepth.GetAddressOf());
        ctx->PSSetSamplers(0,1,lightFilter.GetAddressOf());
    }
    void upload(ID3D11DeviceContext* ctx,const Stream& stream){
        if(published==stream.changes)return;
        for(auto& item:stream.draw){
            const Tile t=item.tile;
            const UINT x=(t.x+halfExtent)/leaf,z=(t.z+halfExtent)/leaf,n=t.size/leaf;
            for(UINT j=0;j<n;++j)
                std::fill_n(owners.data()+(z+j)*sideCount+x,n,(UINT(t.size)<<16)|item.slot);
        }
        ctx->UpdateSubresource(map.buffer.Get(),0,nullptr,owners.data(),0,0);
        published=stream.changes;
    }
    void prepare(ID3D11DeviceContext* ctx,const Stream& stream,ID3D11ShaderResourceView* pages,
                 ID3D11Buffer* constants,UINT width,UINT height,UINT revision,bool cull){
        if(prepared==revision)return;
        upload(ctx,stream);
        ctx->OMSetRenderTargets(0,nullptr,nullptr);
        ID3D11ShaderResourceView* empty[5]{};
        ID3D11UnorderedAccessView* cleared[4]{};
        ctx->CSSetConstantBuffers(0,1,&constants);
        if(cull){
            ctx->CSSetShader(reduce.Get(),nullptr,0);
            ctx->CSSetShaderResources(2,1,depth.GetAddressOf());
            ctx->CSSetUnorderedAccessViews(0,1,blocks.output.GetAddressOf(),nullptr);
            ctx->Dispatch((width+7)/8,(height+7)/8,1);
            ctx->CSSetUnorderedAccessViews(0,1,cleared,nullptr);
        }
        ID3D11ShaderResourceView* inputs[]={pages,nullptr,cull?depth.Get():nullptr,blocks.view.Get(),map.view.Get()};
        ID3D11UnorderedAccessView* outputs[]={instances[0].output.Get(),instances[1].output.Get(),instances[2].output.Get()};
        UINT reset[3]{};
        ctx->CSSetShader(select.Get(),nullptr,0);
        ctx->CSSetShaderResources(0,5,inputs);
        ctx->CSSetUnorderedAccessViews(1,3,outputs,reset);
        ctx->Dispatch(44,44,1);
        ctx->CSSetUnorderedAccessViews(0,4,cleared,nullptr);
        ctx->CSSetShaderResources(0,5,empty);
        ctx->CSSetShader(nullptr,nullptr,0);
        for(UINT i=0;i<3;++i)ctx->CopyStructureCount(args.Get(),16*i+4,outputs[i]);
        ++dispatches;prepared=revision;
    }
    void draw(ID3D11DeviceContext* ctx){
        ctx->PSSetShader(material.Get(),nullptr,0);
        for(UINT i=0;i<3;++i){
            ctx->VSSetShader(geometry[i].Get(),nullptr,0);
            ctx->VSSetShaderResources(5,1,instances[i].view.GetAddressOf());
            ctx->DrawInstancedIndirect(args.Get(),i*16);
        }
        ID3D11ShaderResourceView* empty=nullptr;
        ctx->VSSetShaderResources(5,1,&empty);
    }
    std::array<unsigned,3> counts(ID3D11Device* device,ID3D11DeviceContext* ctx){
        ComPtr<ID3D11Buffer> readback;
        D3D11_BUFFER_DESC desc{};
        desc.ByteWidth=64;desc.Usage=D3D11_USAGE_STAGING;desc.CPUAccessFlags=D3D11_CPU_ACCESS_READ;
        dx(device->CreateBuffer(&desc,nullptr,&readback));
        ctx->CopyResource(readback.Get(),args.Get());
        D3D11_MAPPED_SUBRESOURCE data{};
        dx(ctx->Map(readback.Get(),0,D3D11_MAP_READ,0,&data));
        const auto* vals=static_cast<const UINT*>(data.pData);
        std::array<unsigned,3> result{vals[1],vals[5],vals[9]};
        ctx->Unmap(readback.Get(),0);
        for(unsigned i=0;i<3;++i)check(result[i]<=capacity[i],"forest buffer overflow");
        return result;
    }
};
