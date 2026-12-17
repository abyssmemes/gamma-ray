// Native DXR subpass in the hybrid renderer. Reuse geometry across instances
// and across frames, including casters outside the camera frustum.
#if __has_include("GammaRayQuery.inc")
#include "GammaRayQuery.inc"
#endif
struct RayShadows {
    UINT features=7;
    bool hasTrace=false;
    UINT traced=0,reflections=0,bounces=0,fogBuilds=0;
    ComPtr<ID3D11ShaderResourceView> lighting[3];
    static bool requested(){
        wchar_t value[8]{};
        return GetEnvironmentVariableW(L"GAMMA_DXR",value,8)==1&&value[0]=='1';
    }
#ifdef GAMMA_INLINE_DXR
    using Backend=Gamma12::Backend;
    using Instance=D3D12_RAYTRACING_INSTANCE_DESC;
    static constexpr UINT maxInstances=8192;
    static constexpr UINT64 limit=128ull<<20;
    Backend& b;
    UINT64 live=0,peak=0;
    struct Buffer {
        UINT64& total;
        UINT64 bytes=0;
        ComPtr<ID3D12Resource> gpu;
        explicit Buffer(UINT64& t):total(t){}
        ~Buffer(){total-=bytes;}
        UINT64 address()const{return gpu->GetGPUVirtualAddress();}
    };
    using Ref=std::shared_ptr<Buffer>;
    struct Frame {
        Vec right;float tx;
        Vec up;float ty;
        Vec forward;float pad;
        Vec eye;float skipLayers;
        Weather::Row light;
        UINT w,h;float jx,jy;
        Weather::Row lamps[4],power[4];
    };
    static_assert(sizeof(Frame)==224);
    struct Slot {
        std::vector<Ref> held;
        Ref instances;
    } slots[Backend::buffered];
    ComPtr<ID3D12Device5> device;
    ComPtr<ID3D12GraphicsCommandList4> cmd;
    ComPtr<ID3D12RootSignature> root;
    ComPtr<ID3D12PipelineState> pipeline,reflectionPSO,giPSO,fogPSO;
    ComPtr<ID3D11Texture2D> images[3];
    static constexpr UINT stride=5;
    Ref records;
    UINT atlasVersion=0,gridVersion=0;
    Frame lastFrame{};
    bool repack=true,solarValid=false;
    ComPtr<ID3D12DescriptorHeap> heap;
    ComPtr<ID3D11Texture2D> result;
    ComPtr<ID3D11ShaderResourceView> read;
    UINT step=0,bottomBuilds=0,topBuilds=0;
    Ref top,scratch;
    struct Geometry {UINT version=0,offset=0;Ref blas;};
    std::unordered_map<UINT,Geometry> meshes;
    std::vector<Instance> instances,previous;
    RayShadows(Backend& api,ID3D11Device* d,UINT width,UINT height):b(api){
        using Gamma12::check;
        check(b.device.As(&device));check(b.cmd.As(&cmd));
        D3D12_FEATURE_DATA_D3D12_OPTIONS5 support{};
        check(device->CheckFeatureSupport(D3D12_FEATURE_D3D12_OPTIONS5,&support,sizeof support));
        if(support.RaytracingTier<D3D12_RAYTRACING_TIER_1_1)throw std::runtime_error("DXR 1.1 unavailable");
        D3D12_DESCRIPTOR_RANGE entries[]={{D3D12_DESCRIPTOR_RANGE_TYPE_SRV,1,1,0,0},{D3D12_DESCRIPTOR_RANGE_TYPE_UAV,4,0,0,1}};
        D3D12_ROOT_PARAMETER params[4]{};
        params[3].ParameterType=D3D12_ROOT_PARAMETER_TYPE_SRV;
        params[3].Descriptor.ShaderRegister=2;
        params[0].ParameterType=D3D12_ROOT_PARAMETER_TYPE_SRV;
        params[1].ParameterType=D3D12_ROOT_PARAMETER_TYPE_DESCRIPTOR_TABLE;
        params[1].DescriptorTable={2,entries};
        params[2].ParameterType=D3D12_ROOT_PARAMETER_TYPE_32BIT_CONSTANTS;
        params[2].Constants={0,0,sizeof(Frame)/4};
        D3D12_ROOT_SIGNATURE_DESC desc{4,params};
        ComPtr<ID3DBlob> data,error;
        check(D3D12SerializeRootSignature(&desc,D3D_ROOT_SIGNATURE_VERSION_1,&data,&error));
        check(device->CreateRootSignature(0,data->GetBufferPointer(),data->GetBufferSize(),IID_PPV_ARGS(&root)));
        D3D12_COMPUTE_PIPELINE_STATE_DESC cs{};
        cs.pRootSignature=root.Get();cs.CS={gammaShadowQuery,sizeof gammaShadowQuery};
        check(device->CreateComputePipelineState(&cs,IID_PPV_ARGS(&pipeline)));
        cs.CS={gamma_reflectScene,sizeof gamma_reflectScene};
        check(device->CreateComputePipelineState(&cs,IID_PPV_ARGS(&reflectionPSO)));
        cs.CS={gamma_bounceGrid,sizeof gamma_bounceGrid};
        check(device->CreateComputePipelineState(&cs,IID_PPV_ARGS(&giPSO)));
        cs.CS={gamma_lampDepth,sizeof gamma_lampDepth};
        check(device->CreateComputePipelineState(&cs,IID_PPV_ARGS(&fogPSO)));
        D3D12_DESCRIPTOR_HEAP_DESC hd{D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV,stride*Backend::buffered,D3D12_DESCRIPTOR_HEAP_FLAG_SHADER_VISIBLE};
        check(device->CreateDescriptorHeap(&hd,IID_PPV_ARGS(&heap)));
        step=device->GetDescriptorHandleIncrementSize(hd.Type);
        D3D11_TEXTURE2D_DESC td{};td.Width=width;td.Height=height;
        td.MipLevels=td.ArraySize=td.SampleDesc.Count=1;td.Format=DXGI_FORMAT_R32_FLOAT;
        td.BindFlags=D3D11_BIND_SHADER_RESOURCE|D3D11_BIND_UNORDERED_ACCESS;
        live=UINT64(width)*height*4;
        if(live>=limit)throw std::runtime_error("DXR target exceeds budget");
        check(d->CreateTexture2D(&td,nullptr,&result));
        check(d->CreateShaderResourceView(result.Get(),nullptr,&read));
        wchar_t mask[4]{};
        if(GetEnvironmentVariableW(L"GAMMA_RT_FEATURES",mask,4)==1&&mask[0]>='0'&&mask[0]<='7')features=mask[0]-'0';
        // Half-resolution reflection, 24x8x24 diffuse field and four lamp maps.
        for(UINT i=0;i<3;i++){
            td.Width=i==0?(width+1)/2:i==1?24:384;
            td.Height=i==0?(height+1)/2:i==1?24*8:384*5;
            td.Format=i==2?DXGI_FORMAT_R32_FLOAT:DXGI_FORMAT_R16G16B16A16_FLOAT;
            live+=UINT64(td.Width)*td.Height*(i==2?4:8);
            if(live>=limit)throw std::runtime_error("DXR lighting budget exceeded");
            check(d->CreateTexture2D(&td,nullptr,&images[i]));
            check(d->CreateShaderResourceView(images[i].Get(),nullptr,&lighting[i]));
        }
        instances.reserve(maxInstances);previous.reserve(maxInstances);
    }
    ~RayShadows(){
        try{b.drain();}catch(...){OutputDebugStringA("DXR shutdown failed");}
    }
    Ref buffer(UINT64 bytes,bool upload,bool acceleration=false){
        auto charge=(bytes+65535)&~65535ull;
        if(!bytes||charge>limit-live)throw std::runtime_error("DXR memory budget exceeded");
        auto out=std::make_shared<Buffer>(live);
        D3D12_HEAP_PROPERTIES props{};
        props.Type=upload?D3D12_HEAP_TYPE_UPLOAD:D3D12_HEAP_TYPE_DEFAULT;
        D3D12_RESOURCE_DESC desc{};
        desc.Dimension=D3D12_RESOURCE_DIMENSION_BUFFER;desc.Width=bytes;desc.Height=1;
        desc.DepthOrArraySize=desc.MipLevels=desc.SampleDesc.Count=1;
        desc.Layout=D3D12_TEXTURE_LAYOUT_ROW_MAJOR;
        if(!upload)desc.Flags=D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS;
        const auto state=upload?D3D12_RESOURCE_STATE_GENERIC_READ:
            acceleration?D3D12_RESOURCE_STATE_RAYTRACING_ACCELERATION_STRUCTURE:D3D12_RESOURCE_STATE_UNORDERED_ACCESS;
        Gamma12::check(device->CreateCommittedResource(&props,D3D12_HEAP_FLAG_NONE,&desc,state,nullptr,IID_PPV_ARGS(&out->gpu)));
        out->bytes=charge;peak=std::max(peak,live+=charge);
        return out;
    }
    void copy(const Ref& destination,const void* src,size_t n){
        void* mapped=nullptr;
        D3D12_RANGE empty{};
        Gamma12::check(destination->gpu->Map(0,&empty,&mapped));
        memcpy(mapped,src,n);destination->gpu->Unmap(0,nullptr);
    }
    void order(){
        D3D12_RESOURCE_BARRIER barrier{};barrier.Type=D3D12_RESOURCE_BARRIER_TYPE_UAV;
        cmd->ResourceBarrier(1,&barrier);
    }
    void build(Slot& slot,Ref& dest,D3D12_BUILD_RAYTRACING_ACCELERATION_STRUCTURE_INPUTS inputs){
        D3D12_RAYTRACING_ACCELERATION_STRUCTURE_PREBUILD_INFO info{};
        device->GetRaytracingAccelerationStructurePrebuildInfo(&inputs,&info);
        auto reserve=[&](Ref& resource,UINT64 bytes,bool acceleration){
            if(!bytes)throw std::runtime_error("Invalid acceleration structure size");
            if(resource&&resource->gpu->GetDesc().Width>=bytes)return;
            if(resource)slot.held.push_back(std::move(resource));
            resource=buffer((bytes+65535)&~65535ull,false,acceleration);
        };
        reserve(dest,info.ResultDataMaxSizeInBytes,true);
        reserve(scratch,info.ScratchDataSizeInBytes,false);
        D3D12_BUILD_RAYTRACING_ACCELERATION_STRUCTURE_DESC desc{};
        desc.Inputs=inputs;desc.DestAccelerationStructureData=dest->address();
        desc.ScratchAccelerationStructureData=scratch->address();
        order();cmd->BuildRaytracingAccelerationStructure(&desc,0,nullptr);
    }
    // Release the inactive scene's acceleration structures only after
    // the last direct-queue command that references them has retired.
    bool retire(){
        if(lastSubmission&&b.fence->GetCompletedValue()<lastSubmission)return false;
        for(auto& s:slots){s.held.clear();s.instances.reset();}
        meshes.clear();previous.clear();instances.clear();
        records.reset();scratch.reset();top.reset();
        repack=true;solarValid=false;atlasVersion=gridVersion=0;
        lastSubmission=0;hasTrace=false;
        return true;
    }
    UINT64 lastSubmission=0;
    void collect(StaticScene& scene,const View& view,Slot& slot){
        for(auto it=meshes.begin();it!=meshes.end();){
            if(it->first>=scene.cells.size()||scene.cells[it->first].rayVersion!=it->second.version){
                slot.held.push_back(std::move(it->second.blas));
                it=meshes.erase(it);repack=true;
            }else ++it;
        }
        // Keep records contiguous, even when the same cell has many placements.
        for(auto* cell:scene.selection)if(cell->rayCount){
            auto& mesh=meshes[cell->index.key];
            if(!mesh.version){mesh.version=cell->rayVersion;repack=true;}
        }
        if(meshes.empty()&&records)slot.held.push_back(std::move(records));
        if(repack&&!meshes.empty()){
            size_t count=0;
            for(auto& entry:meshes){
                entry.second.offset=UINT(count);
                count+=scene.cells[entry.first].rayCount/3;
            }
            if(records)slot.held.push_back(std::move(records));
            const auto bytes=count*sizeof(StaticScene::RaySurface);
            auto staging=buffer(bytes,true);
            records=buffer(bytes,false);
            void* map=nullptr;
            D3D12_RANGE empty{};
            Gamma12::check(staging->gpu->Map(0,&empty,&map));
            for(const auto& entry:meshes){
                const auto& c=scene.cells[entry.first];
                memcpy(static_cast<StaticScene::RaySurface*>(map)+entry.second.offset,
                    c.raySurfaces.get(),c.rayCount/3*sizeof(StaticScene::RaySurface));
            }
            staging->gpu->Unmap(0,nullptr);
            b.barrier(records->gpu.Get(),D3D12_RESOURCE_STATE_UNORDERED_ACCESS,D3D12_RESOURCE_STATE_COPY_DEST);
            cmd->CopyBufferRegion(records->gpu.Get(),0,staging->gpu.Get(),0,bytes);
            b.barrier(records->gpu.Get(),D3D12_RESOURCE_STATE_COPY_DEST,D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE);
            slot.held.push_back(staging);
            repack=false;
        }
        instances.clear();
        const Vec eye{view.camX,view.alt,view.camZ};
        for(auto* cell:scene.selection){
            if(!cell->rayCount)continue;
            const UINT key=cell->index.key;
            const auto span=scene.sets[key].pass[StaticScene::Light];
            Geometry* cached=nullptr;
            for(UINT j=0;j<span.count;j++){
                const auto& a=scene.records[span.first+j];
                if(a.runs&0x8000)continue; // skinned placement
                const unsigned weight=a.runs>>26;
                if((a.runs&GammaDetail::outgoing)&&weight>=32)continue;
                if((a.runs&GammaDetail::incoming)&&weight<32)continue;
                const Vec delta=a.center+eye*(-1);
                const float range=38+std::sqrt(a.radius.dot(a.radius));
                if(delta.dot(delta)>range*range)continue;
                if(instances.size()>=maxInstances)throw std::runtime_error("DXR instance budget exceeded");
                if(!cached){
                    cached=&meshes[key];
                    if(!cached->blas){
                        const auto n=sizeof(Vec)*cell->rayCount;
                        auto upload=buffer(n,true);
                        copy(upload,cell->rayVertices.get(),n);
                        slot.held.push_back(upload);
                        D3D12_RAYTRACING_GEOMETRY_DESC geometry{};
                        geometry.Type=D3D12_RAYTRACING_GEOMETRY_TYPE_TRIANGLES;
                        geometry.Flags=D3D12_RAYTRACING_GEOMETRY_FLAG_OPAQUE;
                        geometry.Triangles.VertexBuffer={upload->address(),sizeof(Vec)};
                        geometry.Triangles.VertexCount=cell->rayCount;
                        geometry.Triangles.VertexFormat=DXGI_FORMAT_R32G32B32_FLOAT;
                        D3D12_BUILD_RAYTRACING_ACCELERATION_STRUCTURE_INPUTS inputs{};
                        inputs.Type=D3D12_RAYTRACING_ACCELERATION_STRUCTURE_TYPE_BOTTOM_LEVEL;
                        inputs.Flags=D3D12_RAYTRACING_ACCELERATION_STRUCTURE_BUILD_FLAG_PREFER_FAST_TRACE;
                        inputs.NumDescs=1;inputs.pGeometryDescs=&geometry;
                        build(slot,cached->blas,inputs);
                        cached->version=cell->rayVersion;++bottomBuilds;
                    }
                }
                Instance item{};
                float transform[3][4]={{a.c,0,a.s,a.origin.x},{0,a.scale,0,a.origin.y},{-a.s,0,a.c,a.origin.z}};
                memcpy(item.Transform,transform,sizeof transform);
                item.InstanceID=cached->offset;
                item.InstanceMask=255;
                item.AccelerationStructure=cached->blas->address();
                instances.push_back(item);
            }
        }
        if(instances.empty()){previous.clear();return;}
        if(instances.size()==previous.size()&&!memcmp(instances.data(),previous.data(),instances.size()*sizeof(Instance)))return;
        if(!slot.instances)slot.instances=buffer(sizeof(Instance)*maxInstances,true);
        copy(slot.instances,instances.data(),instances.size()*sizeof(Instance));
        D3D12_BUILD_RAYTRACING_ACCELERATION_STRUCTURE_INPUTS inputs{};
        inputs.Type=D3D12_RAYTRACING_ACCELERATION_STRUCTURE_TYPE_TOP_LEVEL;
        inputs.Flags=D3D12_RAYTRACING_ACCELERATION_STRUCTURE_BUILD_FLAG_PREFER_FAST_BUILD;
        inputs.NumDescs=UINT(instances.size());inputs.InstanceDescs=slot.instances->address();
        build(slot,top,inputs);order();previous=instances;++topBuilds;
    }
    ID3D11ShaderResourceView* trace(StaticScene& scene,const View& view,Weather::Row light,ID3D11Texture2D* z,
        const Weather::Row* lamps,UINT count,const Weather::Row* power,UINT flags){
        if(!scene.earlyCount)return nullptr;
        if(light.w<=0){
            if(!count)return nullptr;
            light.w=-float(std::min(count,4u));
        }
        Backend::Loans loans(b);
        const UINT index=b.begin();
        Slot& slot=slots[index];slot.held.clear();
        try{
            collect(scene,view,slot);
            if(instances.empty()){
                // Retired BLAS may still be referenced by another slot. A fence
                // must cover their last use even in a headless frame with no draw.
                if(!slot.held.empty()){b.execute(index);lastSubmission=b.serial;}
                else Gamma12::check(cmd->Close());
                return nullptr;
            }
            auto depth=loans.borrow(z),target=loans.borrow(result.Get());
            ComPtr<ID3D12Resource> extra[3];
            for(int i=0;i<3;i++)extra[i]=loans.borrow(images[i].Get());
            b.context->Flush();
            auto cpu=heap->GetCPUDescriptorHandleForHeapStart();
            auto gpu=heap->GetGPUDescriptorHandleForHeapStart();
            cpu.ptr+=index*stride*step;gpu.ptr+=index*stride*step;
            D3D12_SHADER_RESOURCE_VIEW_DESC srv{};
            srv.ViewDimension=D3D12_SRV_DIMENSION_TEXTURE2D;srv.Format=DXGI_FORMAT_R32_FLOAT;
            srv.Shader4ComponentMapping=D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING;
            srv.Texture2D.MipLevels=1;
            device->CreateShaderResourceView(depth.Get(),&srv,cpu);
            cpu.ptr+=step;device->CreateUnorderedAccessView(target.Get(),nullptr,nullptr,cpu);
            for(auto& resource:extra){
                cpu.ptr+=step;
                device->CreateUnorderedAccessView(resource.Get(),nullptr,nullptr,cpu);
            }
            constexpr auto common=D3D12_RESOURCE_STATE_COMMON;
            constexpr auto input=D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE;
            constexpr auto output=D3D12_RESOURCE_STATE_UNORDERED_ACCESS;
            b.barrier(depth.Get(),common,input);b.barrier(target.Get(),common,output);
            for(auto& resource:extra)b.barrier(resource.Get(),common,output);
            cmd->SetPipelineState(pipeline.Get());cmd->SetComputeRootSignature(root.Get());
            cmd->SetDescriptorHeaps(1,heap.GetAddressOf());
            cmd->SetComputeRootShaderResourceView(0,top->address());
            cmd->SetComputeRootDescriptorTable(1,gpu);
            Frame frame{view.right,view.tx,view.up,view.ty,view.forward,0,
                {view.camX,view.alt,view.camZ},0,light,UINT(view.viewport[0]),UINT(view.viewport[1]),view.jitter[0],view.jitter[1],{}};
            count=std::min(count,4u);
            frame.pad=float(count);
            if(count){
                std::copy_n(lamps,count,frame.lamps);
                std::copy_n(power,count,frame.power);
            }
            cmd->SetComputeRootShaderResourceView(3,records->address());
            cmd->SetComputeRoot32BitConstants(2,sizeof(Frame)/4,&frame,0);
            cmd->Dispatch((frame.w+7)/8,(frame.h+7)/8,1);
            ++traced;
            // Only positions, extents and geometry affect radial visibility.
            const bool relight=atlasVersion!=topBuilds||frame.pad!=lastFrame.pad||
                memcmp(frame.lamps,lastFrame.lamps,sizeof frame.lamps)!=0;
            auto moved=[](float a,float b){return std::floor(a)!=std::floor(b);};
            const bool movedGrid=moved(frame.eye.x,lastFrame.eye.x)||moved(frame.eye.y,lastFrame.eye.y)||
                moved(frame.eye.z,lastFrame.eye.z);
            const bool changeKey=memcmp(&frame.light,&lastFrame.light,sizeof frame.light)!=0;
            const bool solar=(flags&4)&&light.w>0;
            if(flags&&((relight&&count)||(solar&&(relight||!solarValid||movedGrid||changeKey)))){
                // A moving sun does not invalidate four stationary lamp maps.
                // The GI grid still reads those maps even when RT fog is off.
                const bool sunDirty=solar&&(atlasVersion!=topBuilds||!solarValid||movedGrid||changeKey);
                UINT skip=0;
                if(atlasVersion==topBuilds){
                    for(UINT i=0;i<count&&i<UINT(lastFrame.pad);++i)
                        if(!memcmp(&frame.lamps[i],&lastFrame.lamps[i],sizeof(frame.lamps[i])))skip|=1u<<i;
                }
                frame.skipLayers=float(skip);
                cmd->SetComputeRoot32BitConstants(2,sizeof(Frame)/4,&frame,0);
                cmd->SetPipelineState(fogPSO.Get());
                cmd->Dispatch(48,48,sunDirty?5:count);order();
                atlasVersion=topBuilds;++fogBuilds;
            }
            solarValid=solar;
            if(flags&2){
                if(relight||gridVersion!=topBuilds||movedGrid||changeKey||
                    memcmp(frame.power,lastFrame.power,sizeof frame.power)){
                    cmd->SetPipelineState(giPSO.Get());
                    cmd->Dispatch(24,8,24);++bounces;gridVersion=topBuilds;
                }
            }else gridVersion=0;
            if(flags&1){
                cmd->SetPipelineState(reflectionPSO.Get());
                cmd->Dispatch((frame.w+15)/16,(frame.h+15)/16,1);++reflections;
            }
            lastFrame=frame;
            if(!flags)atlasVersion=0;
            for(auto& resource:extra)b.barrier(resource.Get(),output,common);
            b.barrier(depth.Get(),input,common);b.barrier(target.Get(),output,common);
        }catch(...){cmd->Close();throw;}
        b.execute(index);lastSubmission=b.serial;loans.finish();hasTrace=true;return read.Get();
    }
#else
    bool retire(){return true;}
    RayShadows(Gamma12::Backend&,ID3D11Device*,UINT,UINT){throw std::runtime_error("DXR shader not built");}
    ID3D11ShaderResourceView* trace(StaticScene&,const View&,Weather::Row,ID3D11Texture2D*,const Weather::Row*,UINT,const Weather::Row*,UINT){return nullptr;}
#endif
};
