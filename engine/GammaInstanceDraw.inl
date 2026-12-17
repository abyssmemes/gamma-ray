// Included inside StaticScene. Depth comes from this frame's terrain and
// nearby opaque meshes. Only the probe maps the indirect commands on CPU.
template<class Compile>void initGroups(ID3D11Device* dev,Compile compile,const D3D11_INPUT_ELEMENT_DESC* base){
    auto code=compile("instanceVS","vs_5_0");
    dx(dev->CreateVertexShader(code->GetBufferPointer(),code->GetBufferSize(),nullptr,&gpu.vs));
    D3D11_INPUT_ELEMENT_DESC elems[7]{};
    std::copy_n(base,4,elems);
    elems[4]={"INSTANCE",0,DXGI_FORMAT_R32G32B32A32_FLOAT,1,0,D3D11_INPUT_PER_INSTANCE_DATA,1};
    elems[5]={"INSTANCE",1,DXGI_FORMAT_R32G32_FLOAT,1,16,D3D11_INPUT_PER_INSTANCE_DATA,1};
    elems[6]={"INSTANCE",2,DXGI_FORMAT_R32_UINT,1,28,D3D11_INPUT_PER_INSTANCE_DATA,1};
    dx(dev->CreateInputLayout(elems,7,code->GetBufferPointer(),code->GetBufferSize(),&gpu.layout));
    code=compile("instanceShadowVS","vs_5_0");
    dx(dev->CreateVertexShader(code->GetBufferPointer(),code->GetBufferSize(),nullptr,&gpu.shadow));
    code=compile("cutoutShadowPS","ps_5_0");
    dx(dev->CreatePixelShader(code->GetBufferPointer(),code->GetBufferSize(),nullptr,&gpu.mask));
    code=compile("instanceDepthVS","vs_5_0");
    dx(dev->CreateVertexShader(code->GetBufferPointer(),code->GetBufferSize(),nullptr,&gpu.depthVS));
    code=compile("cutoutDepthPS","ps_5_0");
    dx(dev->CreatePixelShader(code->GetBufferPointer(),code->GetBufferSize(),nullptr,&gpu.depthMask));
    code=compile("depthCS","cs_5_0");
    dx(dev->CreateComputeShader(code->GetBufferPointer(),code->GetBufferSize(),nullptr,&gpu.reduce));
    code=compile("instanceCS","cs_5_0");
    dx(dev->CreateComputeShader(code->GetBufferPointer(),code->GetBufferSize(),nullptr,&gpu.filter));
    code=compile("spreadCountsCS","cs_5_0");
    dx(dev->CreateComputeShader(code->GetBufferPointer(),code->GetBufferSize(),nullptr,&gpu.spread));
}
UINT imageWidth=0,imageHeight=0;
bool needsDispatch=true;
UINT lateCommands=0;
uint64_t extraAtomics[2]{};
void allocateGroups(ID3D11Device* dev,ID3D11Texture2D* depth,UINT n,UINT runs){
    D3D11_TEXTURE2D_DESC image{};depth->GetDesc(&image);
    imageWidth=image.Width;imageHeight=image.Height;
    const UINT bins=((imageWidth+7)/8)*((imageHeight+7)/8);
    const GammaMemory::Amount amount{n*sizeof(Instance),n*(2*sizeof(Instance)+32)+runs*sizeof(Command)+bins*4+16+sizeof(previousPose)};
    check(groupOwner.ensure(amount),"instance buffer budget");
    classified.resize(n);
    auto buffer=[&](ID3D11Buffer** out,UINT size,UINT flags,UINT misc,UINT stride=0){
        D3D11_BUFFER_DESC d{};
        d.ByteWidth=size;d.BindFlags=flags;d.MiscFlags=misc;d.StructureByteStride=stride;
        dx(dev->CreateBuffer(&d,nullptr,out));
    };
    constexpr UINT raw=D3D11_RESOURCE_MISC_BUFFER_ALLOW_RAW_VIEWS;
    constexpr UINT vb=D3D11_BIND_VERTEX_BUFFER,rw=D3D11_BIND_UNORDERED_ACCESS,srv=D3D11_BIND_SHADER_RESOURCE;
    buffer(&gpu.source,n*2*UINT(sizeof(Instance)),vb|srv,raw);
    buffer(&gpu.output,n*32,vb|rw,raw);
    buffer(&gpu.commands,runs*UINT(sizeof(Command)),rw,raw|D3D11_RESOURCE_MISC_DRAWINDIRECT_ARGS);
    buffer(&gpu.minima,bins*4,rw|srv,D3D11_RESOURCE_MISC_BUFFER_STRUCTURED,4);
    buffer(&gpu.poses,sizeof(previousPose),D3D11_BIND_CONSTANT_BUFFER,0);
    buffer(&gpu.params,16,D3D11_BIND_CONSTANT_BUFFER,0);
    D3D11_SHADER_RESOURCE_VIEW_DESC s{};
    s.ViewDimension=D3D11_SRV_DIMENSION_BUFFEREX;s.Format=DXGI_FORMAT_R32_TYPELESS;
    s.BufferEx.NumElements=n*32;s.BufferEx.Flags=D3D11_BUFFEREX_SRV_FLAG_RAW;
    dx(dev->CreateShaderResourceView(gpu.source.Get(),&s,&gpu.sourceView));
    s={};s.ViewDimension=D3D11_SRV_DIMENSION_BUFFER;s.Buffer.NumElements=bins;
    dx(dev->CreateShaderResourceView(gpu.minima.Get(),&s,&gpu.minView));
    s={};s.ViewDimension=D3D11_SRV_DIMENSION_TEXTURE2D;s.Format=DXGI_FORMAT_R32_FLOAT;
    s.Texture2D.MipLevels=1;
    dx(dev->CreateShaderResourceView(depth,&s,&gpu.depth));
    D3D11_UNORDERED_ACCESS_VIEW_DESC u{};
    u.ViewDimension=D3D11_UAV_DIMENSION_BUFFER;u.Buffer.NumElements=bins;
    dx(dev->CreateUnorderedAccessView(gpu.minima.Get(),&u,&gpu.minWrite));
    u.Format=DXGI_FORMAT_R32_TYPELESS;u.Buffer.Flags=D3D11_BUFFER_UAV_FLAG_RAW;
    u.Buffer.NumElements=n*8;
    dx(dev->CreateUnorderedAccessView(gpu.output.Get(),&u,&gpu.outWrite));
    u.Buffer.NumElements=runs*5;
    dx(dev->CreateUnorderedAccessView(gpu.commands.Get(),&u,&gpu.commandWrite));
    check(groupOwner.commit(amount),"instance buffers");
}
void prepareGroups(ID3D11DeviceContext* ctx,const View& view,UINT revision){
    if(skin.dirty){
        ctx->UpdateSubresource(skin.constants.Get(),0,nullptr,&skin.palette,0,0);
        skin.dirty=false;
    }
    const UINT residency=textures.loads+textures.evictions;
    if(plannedView==revision&&plannedVersion==sceneVersion&&plannedTextures==residency)return;
    plannedTextures=residency;
    plannedView=revision;plannedVersion=sceneVersion;needsDispatch=true;
    for(auto& set:sets){
        for(auto& span:set.pass)span={};
        set.mirrorCount=0;
    }
    for(auto* c:selection){
        c->distance=1e9f;
        auto& set=sets[c->index.key];
        set.missingCutout=false;
        for(UINT i=0;i<c->runCount;i++){
            const auto& m=textures.all[c->runs[i].material];
            if((m.d.flags&64)&&m.live.top==TextureBank::missing){set.missingCutout=true;break;}
        }
    }
    const Vec eye{view.camX,view.alt,view.camZ};
    const float lensScale=view.ty/.66f*std::clamp(1080.f/std::max(1.f,view.viewport[1]),1.f,1.4f);
    const Vec mirrorEye{view.camX,-view.alt,view.camZ};
    const View mirror=view.mirrorFrustum();
    const bool trimMirror=view.culling>0&&view.alt>0&&view.alt<=32;
    visible=triangles=proxies=commandCount=drawCount=0;expanded=0;
    // First count by mesh and pass. Prefix ranges avoid sorting placements.
    auto resident=[&](UINT mesh){
        auto& c=cells[mesh];
        if(!sets[mesh].keep||c.current<0)return false;
        // Keep requesting the alpha tail even if the other representation
        // currently covers all pixels. Opaque fallback colours need no wait.
        if(sets[mesh].missingCutout){
            c.distance=std::min(c.distance,400.f);
            return false;
        }
        return true;
    };
    // Classify each transform once, including its LOD and motion history.
    // start and arg temporarily hold the mesh key and pass mask.
    UINT classifiedCount=0;
    auto collect=[&](){
        UINT available=GammaDetail::spare(UINT(placements.size()));
        UINT signature=0;
        auto mark=[&](UINT key,UINT weight){
            signature=(signature^(key*64u+weight))*16777619u;
        };
        blendedRegions=blendedModels=0;
        for(auto* group:nearby){
            if(group->current<0)continue;
            bool inView=false;
            float regionRange=0;
            UINT groupWeight=0;
            int active=group->current;
            if(blendDetail&&group->paired&&available){
                regionRange=distanceTo(group->index,{eye.x,group->index.lo.y,eye.z});
                UINT w=GammaDetail::coverage(regionRange,384,448);
                // The streaming centre advances in 16 m steps. Pick the
                // visible endpoint with the real eye even between replans.
                bool nearReady=true;
                const bool farReady=resident(group->index.count[1]);
                visit(*group,0,[&](const Placement& p){nearReady&=resident(p.mesh);});
                if(nearReady&&(!farReady||w==0))active=0;
                else if(farReady&&(!nearReady||w==64))active=1;
                else if(nearReady&&farReady){
                    --available;groupWeight=w;
                    mark(group->first+65536,w);
                    ++blendedRegions;
                }
            }
            auto emit=[&](const Placement& p,UINT mesh,UINT flags,UINT pose,UINT side,UINT weight){
                auto& c=cells[mesh];
                auto a=makeInstance((flags&0x8000)?skin.posed:c.index,p);
                auto& ranges=sets[mesh];
                const float distance=distanceTo({0,{},a.center+a.radius*(-1),a.center+a.radius},eye);
                UINT mask=0;
                auto add=[&](unsigned pass){
                    mask|=1u<<pass;
                    auto& span=ranges.pass[pass];
                    span.fading|=side!=0;
                    ++span.count;
                };
                if((groupWeight?regionRange:distance)<=416)add(Light);
                expanded+=c.bytes(0);
                const bool inside=view.sees(a.center+eye*(-1),a.radius);
                if(view.culling<=0||inside){
                    inView=true;
                    if(inside)c.distance=std::min(distance,c.distance);
                    add(distance<56?Early:Late);
                    triangles+=c.index.count[0]/3;
                }
                if(!mask)return;
                a.start=mesh;a.arg=mask;
                a.runs=GammaDetail::parameters(c.runCount,flags,pose,side,weight);
                check(classifiedCount<classified.size(),"GRM3 classification capacity");
                classified[classifiedCount++]=a;
            };
            auto submit=[&](int representation,UINT side){
                visit(*group,representation,[&](const Placement& p){
                    if(representation!=0){emit(p,p.mesh,0,0,side,groupWeight);return;}
                    const UINT id=UINT(&p-placements.data());
                    UINT mesh=p.mesh,pose=poseSlot[id],flags=id==skin.placement?0x8000:0;
                    const UINT detail=sets[mesh].detail;
                    if(detail){
                        auto& prior=chosenMesh[id];
                        UINT level=prior?sets[prior-1].detail&3:detail&3;
                        Vec offset=p.origin+eye*(-1);
                        const float projected=offset.dot(offset)*lensScale*lensScale/(p.c*p.c+p.s*p.s);
                        if(level==0?projected<441:projected<=324)level=0;
                        else if(level==2?projected>1681:projected>=2116)level=2;
                        else level=1;
                        auto sibling=[&](UINT lod){return detailMesh[(detail&~3u)+lod];};
                        UINT other=sibling(level);
                        if(other&&resident(other-1))mesh=other-1;
                        auto remember=[&](){
                            if(prior&&prior!=mesh+1){
                                pose=65535;++modelSwitches;++detailChanges;detailDirty=true;
                            }
                            prior=static_cast<unsigned short>(mesh+1);
                        };
                        // Never nest a model transition inside a region transition.
                        if(blendDetail&&!side&&available){
                            const auto band=GammaDetail::modelBand(projected);
                            if(band.weight&&band.weight<64){
                                const UINT a=sibling(band.nearLevel),b=sibling(band.nearLevel+1);
                                const bool nearReady=a&&resident(a-1);
                                const bool farReady=b&&resident(b-1);
                                if(nearReady&&farReady){
                                    remember();--available;mark(id,band.weight);
                                    ++blendedModels;
                                    emit(p,a-1,flags,pose,GammaDetail::outgoing,band.weight);
                                    emit(p,b-1,flags,pose,GammaDetail::incoming,band.weight);
                                    return;
                                }
                                if(nearReady)mesh=a-1;
                                else if(farReady)mesh=b-1;
                            }
                        }
                        remember();
                    }
                    emit(p,mesh,flags,pose,side,groupWeight);
                });
            };
            if(groupWeight){
                submit(0,GammaDetail::outgoing);
                submit(1,GammaDetail::incoming);
            }else submit(active,0);
            if(inView){++visible;proxies+=active!=0;}
        }
        if(detailSignature!=signature){
            detailSignature=signature;++detailChanges;
        }
    };
    if(poseCount)ctx->UpdateSubresource(gpu.poses.Get(),0,nullptr,previousPose,0,0);
    collect();
    // Depth only. Opaque occluders first, then expensive two-sided cutouts.
    // Material and transparency ordering in the colour pass is unchanged.
    depthOrder.clear();
    for(bool alpha:{false,true})for(auto* c:selection)
        if(c->alpha==alpha&&sets[c->index.key].pass[Early].count)depthOrder.push_back(c);
    extraAtomics[Early]=extraAtomics[Late]=0;
    UINT cursor=0;
    for(int pass:{Late,Early,Light}){
        for(auto* c:selection){
            auto& span=sets[c->index.key].pass[pass];
            if(!span.count)continue;
            span.first=cursor;cursor+=span.count;
            if(pass!=Light)drawCount+=c->runCount;
            if(pass!=Light){
                const bool indexed=c->reuseBytes&&(!skin.count||placements[skin.placement].mesh!=c->index.key);
                extraAtomics[pass]+=uint64_t(span.count)*(c->runCount-1);
                span.arg=commandCount;
                for(UINT j=0;j<c->runCount;++j){
                    auto& r=c->runs[j];
                    commands[commandCount++]={r.count,0,r.first,indexed?0u:span.first,span.first};
                }
            }
            span.count=0;
        }
        if(pass==Late){lateCount=cursor;lateCommands=commandCount;}
        if(pass==Early)earlyCount=cursor-lateCount;
    }
    check(cursor<=records.size()&&lateCount+earlyCount<=records.size()/2,"LOD capacity");
    for(UINT i=0;i<classifiedCount;i++){
        const Instance& a=classified[i];
        auto& ranges=sets[a.start];
        auto store=[&](int pass)->Instance&{
            auto& span=ranges.pass[pass];
            auto& record=records[span.first+span.count++];
            record=a;record.start=span.first;record.arg=span.arg;
            return record;
        };
        if(a.arg&(1u<<Early))store(Early);
        if(a.arg&(1u<<Late))store(Late);
        if(a.arg&(1u<<Light)){
            auto& span=ranges.pass[Light];
            auto& record=store(Light);
            // Stable prefix for the mirrored view. Keep every caster
            // in the full range, without a second instance upload.
            Vec delta=a.center+mirrorEye*(-1.f);
            delta.y=-delta.y;
            // Mirrored geometry has no contribution beyond
            // the shader's depth fade. Test the nearest face.
            float nearZ=delta.dot(view.forward)-std::abs(view.forward.x)*a.radius.x-
                std::abs(view.forward.y)*a.radius.y-std::abs(view.forward.z)*a.radius.z;
            if(nearZ<92&&(!trimMirror||(a.center.y+a.radius.y>=0&&mirror.sees(delta,a.radius)))){
                if(ranges.mirrorCount!=span.count-1)
                    std::swap(record,records[span.first+ranges.mirrorCount]);
                ++ranges.mirrorCount;
            }
        }
    }
    if(cursor){
        D3D11_BOX box{0,0,0,cursor*UINT(sizeof(Instance)),1,1};
        ctx->UpdateSubresource(gpu.source.Get(),0,&box,records.data(),0,0);
    }
}
// Conservative cylinder around a shadow projection. The light list also
// contains offscreen objects, including those behind the current eye.
struct ShadowVolume {
    Vec origin,direction;
    float radius,start,end;
    bool local=false;
    bool intersects(const Instance& a)const{
        Vec delta=a.center+origin*(-1.f);
        const float z=delta.dot(direction);
        if(local){
            // Cubemap faces use signed unit axes. Compare the closest AABB
            // point to the light sphere and the four face planes.
            Vec gap{std::abs(delta.x)-a.radius.x,std::abs(delta.y)-a.radius.y,std::abs(delta.z)-a.radius.z};
            const float farZ=z+std::abs(a.radius.dot(direction));
            if(farZ<start||gap.x>farZ||gap.y>farZ||gap.z>farZ)return false;
            gap={std::max(0.f,gap.x),std::max(0.f,gap.y),std::max(0.f,gap.z)};
            return gap.dot(gap)<=end*end;
        }
        const float r=std::sqrt(a.radius.dot(a.radius));
        if(z+r<start||z-r>end)return false;
        return delta.dot(delta)-z*z<=(radius+r)*(radius+r);
    }
};
enum ShadowLayer { AllCasters, FixedCasters, MovingCasters };
void drawGroups(ID3D11DeviceContext* ctx,int pass,bool indirect=false,bool mirrored=false,
                const ShadowVolume* volume=nullptr,bool depthOnly=false,int materialFilter=0,
                ShadowLayer layer=AllCasters){
    const bool light=pass==Light&&!mirrored;
    ctx->VSSetConstantBuffers(5,1,gpu.poses.GetAddressOf());
    if(skin.count){
        ctx->VSSetConstantBuffers(6,1,skin.constants.GetAddressOf());
        ctx->VSSetShaderResources(35,1,skin.weights.GetAddressOf());
    }
    ctx->IASetInputLayout(gpu.layout.Get());
    ctx->VSSetShader(light?gpu.shadow.Get():depthOnly?gpu.depthVS.Get():gpu.vs.Get(),nullptr,0);
    ctx->PSSetShader(light?nullptr:mappedPS.Get(),nullptr,0);
    ctx->PSSetSamplers(1,1,textures.sampler.GetAddressOf());
    ctx->VSSetConstantBuffers(1,1,textures.constants.GetAddressOf());
    ctx->PSSetConstantBuffers(1,1,textures.constants.GetAddressOf());
    ComPtr<ID3D11Buffer> savedIB;
    UINT savedOffset=0;DXGI_FORMAT savedFormat=DXGI_FORMAT_UNKNOWN;
    bool changedIB=false;
    UINT strides[]={sizeof(Mapped),indirect?32u:64u},offsets[2]{},last=UINT_MAX;
    const bool ordered=depthOnly&&!mirrored&&pass==Early;
    for(auto* c:ordered?depthOrder:selection){
        const auto& set=sets[c->index.key];
        auto span=set.pass[pass];
        if(mirrored)span.count=set.mirrorCount;
        if(!span.count)continue;
        if(volume){
            shadowRanges.clear();
            const UINT end=span.first+span.count;
            for(UINT i=span.first;i<end;){
                if(!volume->intersects(records[i])){++i;continue;}
                const UINT begin=i++;
                while(i<end&&volume->intersects(records[i]))++i;
                shadowRanges.emplace_back(begin,i-begin);
            }
            if(shadowRanges.empty())continue;
        }
        const bool indexed=c->reuseBytes&&
            (!skin.count||placements[skin.placement].mesh!=c->index.key);
        if(indexed){
            if(!changedIB)ctx->IAGetIndexBuffer(&savedIB,&savedFormat,&savedOffset);
            changedIB=true;
            ctx->IASetIndexBuffer(c->reuse.Get(),c->index.count[0]<=65535?DXGI_FORMAT_R16_UINT:DXGI_FORMAT_R32_UINT,0);
        }
        auto draw=[&](UINT count,UINT first){
            auto emit=[&](UINT n,UINT start){
                if(indexed)ctx->DrawIndexedInstanced(count,n,first,0,start);
                else ctx->DrawInstanced(count,n,first,start);
            };
            if(!volume){emit(span.count,span.first);return;}
            for(const auto& range:shadowRanges)emit(range.second,range.first);
        };
        ID3D11Buffer* vb[]={c->mesh.Get(),indirect?gpu.output.Get():gpu.source.Get()};
        ctx->IASetVertexBuffers(0,2,vb,strides,offsets);
        const bool solidDepth=depthOnly&&!mirrored&&!indirect;
        if((light||solidDepth)&&!c->alpha&&!c->deforms&&!span.fading&&layer==AllCasters&&!materialFilter){
            // Reset wind constants even if the preceding mesh was a plant.
            if(textures.wind&&last!=c->runs[0].material)textures.bind(ctx,last=c->runs[0].material);
            ctx->PSSetShader(nullptr,nullptr,0);
            draw(c->index.count[0],0);
        }else for(UINT j=0;j<c->runCount;++j){
            const auto& r=c->runs[j];
            const auto flags=textures.all[r.material].d.flags;
            if(layer!=AllCasters){
                const bool moving=(flags&(128|256))||(skin.count&&placements[skin.placement].mesh==c->index.key);
                if(moving!=(layer==MovingCasters))continue;
            }
            // GRM3 grass takes precedence over cutout for exclusive counts.
            if(materialFilter&&materialFilter!=((flags&1024)?1:(flags&64)?2:3))continue;
            const bool alpha=(flags&64)!=0;
            if(light)ctx->PSSetShader((alpha||span.fading)?gpu.mask.Get():nullptr,nullptr,0);
            if(depthOnly)ctx->PSSetShader((mirrored||alpha||span.fading)?gpu.depthMask.Get():nullptr,nullptr,0);
            if(last!=r.material)textures.bind(ctx,last=r.material);
            if(indirect){
                const UINT offset=(span.arg+j)*UINT(sizeof(Command));
                if(indexed)ctx->DrawIndexedInstancedIndirect(gpu.commands.Get(),offset);
                else ctx->DrawInstancedIndirect(gpu.commands.Get(),offset);
            }
            else draw(r.count,r.first);
        }
    }
    if(changedIB)ctx->IASetIndexBuffer(savedIB.Get(),savedFormat,savedOffset);
    ID3D11ShaderResourceView* none[3]{};
    ID3D11Buffer* empty[2]{};
    if(skin.count){
        ctx->VSSetShaderResources(35,1,none);
        ctx->VSSetConstantBuffers(6,1,empty);
    }
    ctx->PSSetShaderResources(7,3,none);
    ctx->IASetVertexBuffers(0,2,empty,strides,offsets);ctx->IASetInputLayout(nullptr);
}
UINT dispatchedCandidates=0;
void filterGroups(ID3D11DeviceContext* ctx,ID3D11Buffer* view,ID3D11RenderTargetView* const* targets,
                  UINT targetCount,ID3D11DepthStencilView* depth,bool includeEarly,UINT drawW,UINT drawH){
    const UINT candidates=lateCount+(includeEarly?earlyCount:0);
    if(!candidates)return;
    if(needsDispatch||dispatchedCandidates!=candidates){
        dispatchedCandidates=candidates;
        ctx->OMSetRenderTargets(0,nullptr,nullptr);
        ctx->CSSetConstantBuffers(0,1,&view);
        ctx->CSSetShader(gpu.reduce.Get(),nullptr,0);
        ctx->CSSetShaderResources(2,1,gpu.depth.GetAddressOf());
        ctx->CSSetUnorderedAccessViews(0,1,gpu.minWrite.GetAddressOf(),nullptr);
        check(drawW<=imageWidth&&drawH<=imageHeight,"instance depth viewport");
        ctx->Dispatch((drawW+7)/8,(drawH+7)/8,1);
        ID3D11UnorderedAccessView* empty[2]{};
        ID3D11ShaderResourceView* none[2]{};
        ctx->CSSetUnorderedAccessViews(0,1,empty,nullptr);
        const UINT activeCommands=includeEarly?commandCount:lateCommands;
        D3D11_BOX box{0,0,0,UINT(sizeof(Command))*activeCommands,1,1};
        ctx->UpdateSubresource(gpu.commands.Get(),0,&box,commands.data(),0,0);
        // Small batches stay single-pass. Use a second dispatch only if
        // there is substantial fan-out relative to the number of commands.
        const auto extra=extraAtomics[Late]+(includeEarly?extraAtomics[Early]:0);
        const bool spread=extra>=1024&&extra>=2ull*activeCommands;
        UINT params[4]={candidates,spread?activeCommands:0u};
        ctx->UpdateSubresource(gpu.params.Get(),0,nullptr,params,0,0);
        ctx->CSSetConstantBuffers(2,1,gpu.params.GetAddressOf());
        ctx->CSSetShader(gpu.filter.Get(),nullptr,0);
        ctx->CSSetShaderResources(3,1,gpu.minView.GetAddressOf());
        ctx->CSSetShaderResources(10,1,gpu.sourceView.GetAddressOf());
        ID3D11UnorderedAccessView* out[]={gpu.outWrite.Get(),gpu.commandWrite.Get()};
        ctx->CSSetUnorderedAccessViews(4,2,out,nullptr);
        ctx->Dispatch((candidates+63)/64,1,1);
        if(spread){
            ctx->CSSetShader(gpu.spread.Get(),nullptr,0);
            ctx->Dispatch((activeCommands+63)/64,1,1);
        }
        ctx->CSSetUnorderedAccessViews(4,2,empty,nullptr);
        ctx->CSSetShaderResources(2,2,none);ctx->CSSetShaderResources(10,1,none);
        ctx->CSSetShader(nullptr,nullptr,0);
        ctx->OMSetRenderTargets(targetCount,targets,depth);
        needsDispatch=false;
    }
}
// Read only in diagnostic modes. Early and Late occupy disjoint instance
// and command ranges. The shadow list never uses camera occlusion.
UINT hiddenCount(ID3D11Device* dev,ID3D11DeviceContext* ctx,int pass=Late){
    if(!commandCount)return 0;
    D3D11_BUFFER_DESC d{};
    d.ByteWidth=commandCount*UINT(sizeof(Command));d.Usage=D3D11_USAGE_STAGING;d.CPUAccessFlags=D3D11_CPU_ACCESS_READ;
    ComPtr<ID3D11Buffer> temp;
    dx(dev->CreateBuffer(&d,nullptr,&temp));
    D3D11_BOX range{0,0,0,d.ByteWidth,1,1};
    ctx->CopySubresourceRegion(temp.Get(),0,0,0,0,gpu.commands.Get(),0,&range);
    D3D11_MAPPED_SUBRESOURCE data{};
    dx(ctx->Map(temp.Get(),0,D3D11_MAP_READ,0,&data));
    auto args=static_cast<const Command*>(data.pData);
    UINT kept=0;
    bool valid=true;
    for(auto* c:selection){
        const auto& span=sets[c->index.key].pass[pass];
        if(!span.count)continue;
        UINT n=args[span.arg].count;kept+=n;
        for(UINT j=0;j<c->runCount;++j)valid&=args[span.arg+j].count==n&&n<=span.count;
    }
    ctx->Unmap(temp.Get(),0);
    const UINT tested=pass==Late?lateCount:earlyCount;
    check(valid&&kept<=tested,"instance counter mismatch");
    return tested-kept;
}
