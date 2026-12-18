// Compiled in the light backend translation unit to share device selection,
// fenced command allocators and the local acceleration structure builder.
#include "GammaDetail12.h"
namespace GammaFrame12 {
namespace code=GammaLightR4::code;
using GammaLightR4::Resource;
using GammaLightR4::check;
using Microsoft::WRL::ComPtr;
struct Material {
    std::string name;
    unsigned kind=0,slot=0;
};
static std::vector<Mesh> meshes;
static std::vector<Material> library;
static std::mutex stateLock;
static Report state;
static unsigned lastFrame=~0u;
Report report(){std::lock_guard<std::mutex> lock(stateLock);return state;}
static void publish(Report s){std::lock_guard<std::mutex> lock(stateLock);state=s;}
bool submitted(unsigned frame){return lastFrame==frame;}
void material(unsigned id,const char* shader,const char* name){
    if(id>=65534)return;
    if(id>=library.size())library.resize(id+1);
    auto& m=library[id];
    m.name=name;m.name.resize(m.name.find(',')==std::string::npos?m.name.size():m.name.find(','));
    if(m.name.empty()||m.name[0]=='$'||m.name.find("..")!=std::string::npos||m.name.size()>220)m.name.clear();
    std::string key=std::string(shader)+" "+m.name;
    for(auto& c:key)if(c>='A'&&c<='Z')c+='a'-'A';
    auto has=[&](const char* token){return key.find(token)!=std::string::npos;};
    if(has("terrain"))m.kind=16;
    else if(has("glass")||has("blend")||has("translucent"))m.kind=2;
    else if(has("flora")||has("tree")||has("aref")||has("fence")||has("leaf")||has("grass"))m.kind=1;
}
void mesh(const Mesh& m){if(m.length&&m.count&&m.shader<library.size())meshes.push_back(m);}
unsigned materials(){return unsigned(library.size());}
struct Batch { const Mesh* mesh;float depth;unsigned slot,kind; };
struct FrameDriver final:GammaLightR4::Device12 {
    UINT w,h,detail;
    bool hdr;
    bool shared=false,displaySampled=false,sceneSampled=false;
    static void markSurface(const Resource& image){
        // The GRE D3D12 driver retains the texture and imports it shader-readable.
        static const GUID tag={0x8fc3e76c,0x3410,0x49ad,{0x91,0x48,0x37,0x86,0xad,0x47,0xc1,0xc4}};
        const UINT version=1;
        check(image->SetPrivateData(tag,sizeof(version),&version));
    }
    Resource sceneColor,zBuffer,display,opaqueImage,cubes[2];
    // Keep level, skin and history descriptor offsets fixed across scene edits.
    static constexpr unsigned bankSize=4096;
    unsigned levelEnd=0;
    unsigned extra()const{return levelEnd;}
    struct SkinMesh {
        Resource vb,ib;
        unsigned indices=0,vertices=0,slot=0;
        UINT64 used=0;
    };
    struct SceneBuffers {
        // Like the image descriptor bank, these buffers live until the
        // last submitted frame referencing this scene passes its fence.
        std::vector<SkinMesh> skins;
        unsigned revision=0,bank=0;
        size_t firstVB=0,firstIB=0;
        std::vector<Resource> geometry,images;
    };
    std::shared_ptr<SceneBuffers> activeSet;
    ComPtr<ID3D12PipelineState> solid[2],glass[2],skinned[2],coverPSO[2],skinCompute,dome,outputPSO[2];
    Resource coverVertices,coverIndices;
    struct Output {
        Resource pixels,z,parameters,pose,plants;
        Resource triangles,bottom,top,scratch,objects;
        std::weak_ptr<GammaLightR4::Accel> rigidScene;
        std::vector<Rigid> rigidPose;
        unsigned rigidTriangles=0;
        std::vector<Resource> transit;
        std::shared_ptr<SceneBuffers> submitted;
        Params camera{};
        bool paired=false;
        UINT64 order=0;
    } frames[3];
    void updateSubmission(const Scene* source,Output& out);
    D3D12_PLACED_SUBRESOURCE_FOOTPRINT colorRow{},depthRow{};
    void bindDisplay(){
        D3D12_RENDER_TARGET_VIEW_DESC target={};
        target.Format=hdr?DXGI_FORMAT_R16G16B16A16_FLOAT:DXGI_FORMAT_R8G8B8A8_UNORM;
        target.ViewDimension=D3D12_RTV_DIMENSION_TEXTURE2D;
        device->CreateRenderTargetView(display.Get(),&target,rtv(1));
    }
    UINT64 latest=0;
    std::vector<Resource> vbs,ibs,surfaces,staging;
    std::vector<D3D12_VERTEX_BUFFER_VIEW> vertexViews;
    std::vector<D3D12_INDEX_BUFFER_VIEW> indexViews;
    std::vector<Batch> opaque,alpha;
    std::unordered_map<std::string,unsigned> lookup;
    Report stats{};
    bool canTrace=false,drawing=false;
    std::string skyNames[2];
    void setSkyNames(const View& view){
        for(int i=0;i<2;i++)skyNames[i]=view.sky[i]?view.sky[i]:"";
    }
    void updateSky(const View& view){
        if(!view.reloadSky)return;
        if(skyNames[0]==(view.sky[0]?view.sky[0]:"")&&skyNames[1]==(view.sky[1]?view.sky[1]:""))return;
        drain();
        check(slots[0].alloc->Reset());check(cmd->Reset(slots[0].alloc.Get(),nullptr));
        view.reloadSky();flushUpload(true);setSkyNames(view);valid=false;
    }
    UINT64 textureBytes=0,uploadBytes=0;
    explicit FrameDriver(IDXGIAdapter* adapter,const View& view):
        Device12(adapter,view.present?static_cast<ID3D12CommandQueue*>(view.hostQueue):nullptr,D3D12_FENCE_FLAG_NONE),w(view.camera.w),h(view.camera.h),detail(view.mode.detail),hdr(view.mode.peak>1.f){
        if(sizeof(code::worldVS)<4)throw E_NOINTERFACE;
        if(view.hostQueue&&view.present){
            auto* host=static_cast<ID3D12CommandQueue*>(view.hostQueue);
            ComPtr<IUnknown> gre,local;
            if(SUCCEEDED(host->GetDevice(IID_PPV_ARGS(&gre)))&&SUCCEEDED(device.As(&local))&&
               gre.Get()==local.Get()&&host->GetDesc().Type==D3D12_COMMAND_LIST_TYPE_DIRECT){
                queue=host;
                shared=true;
            }
        }
        D3D12_DESCRIPTOR_RANGE srv={D3D12_DESCRIPTOR_RANGE_TYPE_SRV,1,0,0,0};
        D3D12_ROOT_PARAMETER params[12]={};
        for(unsigned i=8;i<=10;i++){
            params[i].ParameterType=D3D12_ROOT_PARAMETER_TYPE_SRV;params[i].Descriptor={i+1,0};
        }
        params[11].ParameterType=D3D12_ROOT_PARAMETER_TYPE_UAV;params[11].Descriptor={0,0};
        params[7].ParameterType=D3D12_ROOT_PARAMETER_TYPE_SRV;params[7].Descriptor={8,0};
        params[0].ParameterType=D3D12_ROOT_PARAMETER_TYPE_CBV;params[0].Descriptor={0,0};
        params[1].ParameterType=D3D12_ROOT_PARAMETER_TYPE_32BIT_CONSTANTS;params[1].Constants={1,0,16};
        params[2].ParameterType=D3D12_ROOT_PARAMETER_TYPE_DESCRIPTOR_TABLE;params[2].DescriptorTable={1,&srv};
        for(unsigned i=3;i<5;i++){params[i].ParameterType=D3D12_ROOT_PARAMETER_TYPE_SRV;params[i].Descriptor={i-2,0};}
        D3D12_DESCRIPTOR_RANGE sharedViews={D3D12_DESCRIPTOR_RANGE_TYPE_SRV,4,3,0,0};
        params[5].ParameterType=D3D12_ROOT_PARAMETER_TYPE_DESCRIPTOR_TABLE;params[5].DescriptorTable={1,&sharedViews};
        D3D12_DESCRIPTOR_RANGE prev={D3D12_DESCRIPTOR_RANGE_TYPE_SRV,1,7,0,0};
        params[6].ParameterType=D3D12_ROOT_PARAMETER_TYPE_DESCRIPTOR_TABLE;params[6].DescriptorTable={1,&prev};
        D3D12_STATIC_SAMPLER_DESC sampler={};
        sampler.AddressU=sampler.AddressV=sampler.AddressW=D3D12_TEXTURE_ADDRESS_MODE_WRAP;
        sampler.Filter=D3D12_FILTER_ANISOTROPIC;sampler.MaxAnisotropy=4;
        sampler.MaxLOD=D3D12_FLOAT32_MAX;sampler.ComparisonFunc=D3D12_COMPARISON_FUNC_ALWAYS;
        D3D12_ROOT_SIGNATURE_DESC sig={12,params,1,&sampler,D3D12_ROOT_SIGNATURE_FLAG_ALLOW_INPUT_ASSEMBLER_INPUT_LAYOUT};
        ComPtr<ID3DBlob> bytes;
        check(serialize(&sig,D3D_ROOT_SIGNATURE_VERSION_1,&bytes,nullptr));
        check(device->CreateRootSignature(0,bytes->GetBufferPointer(),bytes->GetBufferSize(),IID_PPV_ARGS(&root)));
        levelEnd=unsigned(library.size())-(view.authored?view.authored->imageCount:0u)+2+512;
        D3D12_DESCRIPTOR_HEAP_DESC dh={D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV,extra()+6+(shared?3*bankSize:0u),D3D12_DESCRIPTOR_HEAP_FLAG_SHADER_VISIBLE};
        check(device->CreateDescriptorHeap(&dh,IID_PPV_ARGS(&heap)));
        dh={D3D12_DESCRIPTOR_HEAP_TYPE_RTV,4};check(device->CreateDescriptorHeap(&dh,IID_PPV_ARGS(&rtvs)));
        dh={D3D12_DESCRIPTOR_HEAP_TYPE_DSV,1};check(device->CreateDescriptorHeap(&dh,IID_PPV_ARGS(&dsv)));
        D3D12_FEATURE_DATA_D3D12_OPTIONS5 opt{};
        canTrace=SUCCEEDED(device->CheckFeatureSupport(D3D12_FEATURE_D3D12_OPTIONS5,&opt,sizeof opt))&&opt.RaytracingTier>=D3D12_RAYTRACING_TIER_1_1;
        auto target=[&](Resource& resource,DXGI_FORMAT fmt,D3D12_RESOURCE_FLAGS usage,D3D12_RESOURCE_STATES initial){
            D3D12_RESOURCE_DESC d={};d.Dimension=D3D12_RESOURCE_DIMENSION_TEXTURE2D;d.Width=w;d.Height=h;
            d.Format=fmt;d.DepthOrArraySize=d.MipLevels=1;d.SampleDesc.Count=1;d.Flags=usage;
            resource=allocate(d,D3D12_HEAP_TYPE_DEFAULT,initial);
        };
        target(sceneColor,DXGI_FORMAT_R16G16B16A16_FLOAT,D3D12_RESOURCE_FLAG_ALLOW_RENDER_TARGET,D3D12_RESOURCE_STATE_RENDER_TARGET);
        target(display,hdr?DXGI_FORMAT_R16G16B16A16_FLOAT:(shared?DXGI_FORMAT_R8G8B8A8_TYPELESS:DXGI_FORMAT_R8G8B8A8_UNORM),D3D12_RESOURCE_FLAG_ALLOW_RENDER_TARGET,D3D12_RESOURCE_STATE_RENDER_TARGET);
        target(zBuffer,DXGI_FORMAT_D32_FLOAT,D3D12_RESOURCE_FLAG_ALLOW_DEPTH_STENCIL,D3D12_RESOURCE_STATE_DEPTH_WRITE);
        if(shared){markSurface(display);markSurface(sceneColor);}
        device->CreateRenderTargetView(sceneColor.Get(),nullptr,rtv(0));
        bindDisplay();
        makePipelines();
        device->CreateDepthStencilView(zBuffer.Get(),nullptr,dsv->GetCPUDescriptorHandleForHeapStart());
        device->CreateShaderResourceView(sceneColor.Get(),nullptr,descriptor(0));
        D3D12_SHADER_RESOURCE_VIEW_DESC empty={};
        empty.Format=DXGI_FORMAT_R8G8B8A8_UNORM;empty.ViewDimension=D3D12_SRV_DIMENSION_TEXTURE2D;
        empty.Shader4ComponentMapping=D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING;empty.Texture2D.MipLevels=1;
        device->CreateShaderResourceView(nullptr,&empty,descriptor(1));
        device->CreateShaderResourceView(nullptr,&empty,descriptor(extra()+2));
        target(opaqueImage,DXGI_FORMAT_R16G16B16A16_FLOAT,D3D12_RESOURCE_FLAG_NONE,D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE);
        device->CreateShaderResourceView(opaqueImage.Get(),nullptr,descriptor(extra()+3));
        empty.ViewDimension=D3D12_SRV_DIMENSION_TEXTURECUBE;empty.TextureCube.MipLevels=1;
        for(unsigned i=0;i<2;i++)device->CreateShaderResourceView(nullptr,&empty,descriptor(extra()+i));
        for(unsigned i=0;i<2;i++){
            target(history[i],DXGI_FORMAT_R16G16B16A16_FLOAT,D3D12_RESOURCE_FLAG_ALLOW_RENDER_TARGET,D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE);
            device->CreateShaderResourceView(history[i].Get(),nullptr,descriptor(extra()+4+i));
            device->CreateRenderTargetView(history[i].Get(),nullptr,rtv(2+i));
        }
        for(auto& f:frames){if(!shared)f.pixels=readback(display,colorRow);f.parameters=buffer(256,true);}
        check(cmd->Reset(slots[0].alloc.Get(),nullptr));
    }
    void drain(){
        if(!serial||fence->GetCompletedValue()>=serial)return;
        check(fence->SetEventOnCompletion(serial,nullptr));
        check(device->GetDeviceRemovedReason());
    }
    ~FrameDriver(){try{drain();}catch(...){}}
    D3D12_CPU_DESCRIPTOR_HANDLE descriptor(unsigned idx){
        auto h=heap->GetCPUDescriptorHandleForHeapStart();
        h.ptr+=idx*device->GetDescriptorHandleIncrementSize(D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV);return h;
    }
    Resource allocate(const D3D12_RESOURCE_DESC& desc,D3D12_HEAP_TYPE type,D3D12_RESOURCE_STATES initial){
        D3D12_HEAP_PROPERTIES props={};props.Type=type;props.CreationNodeMask=props.VisibleNodeMask=1;
        Resource r;check(device->CreateCommittedResource(&props,D3D12_HEAP_FLAG_NONE,&desc,initial,nullptr,IID_PPV_ARGS(&r)));
        return r;
    }
    Resource readback(const Resource& image,D3D12_PLACED_SUBRESOURCE_FOOTPRINT& row){
        auto d=image->GetDesc();UINT64 bytes;
        device->GetCopyableFootprints(&d,0,1,0,&row,nullptr,nullptr,&bytes);
        D3D12_RESOURCE_DESC b={};b.Dimension=D3D12_RESOURCE_DIMENSION_BUFFER;b.Width=bytes;b.Height=1;
        b.DepthOrArraySize=b.MipLevels=1;b.SampleDesc.Count=1;b.Layout=D3D12_TEXTURE_LAYOUT_ROW_MAJOR;
        return allocate(b,D3D12_HEAP_TYPE_READBACK,D3D12_RESOURCE_STATE_COPY_DEST);
    }
    void makePipelines(){
        if(canTrace){
            D3D12_COMPUTE_PIPELINE_STATE_DESC compute={};
            compute.pRootSignature=root.Get();compute.CS={code::skinCS,sizeof(code::skinCS)};
            check(device->CreateComputePipelineState(&compute,IID_PPV_ARGS(&skinCompute)));
        }
        D3D12_GRAPHICS_PIPELINE_STATE_DESC g={};
        g.pRootSignature=root.Get();g.SampleMask=UINT_MAX;g.SampleDesc.Count=1;
        g.RasterizerState.FillMode=D3D12_FILL_MODE_SOLID;g.RasterizerState.CullMode=D3D12_CULL_MODE_NONE;
        g.RasterizerState.DepthClipEnable=TRUE;g.PrimitiveTopologyType=D3D12_PRIMITIVE_TOPOLOGY_TYPE_TRIANGLE;
        auto& b=g.BlendState.RenderTarget[0];
        b.RenderTargetWriteMask=D3D12_COLOR_WRITE_ENABLE_ALL;
        g.VS={code::screenVS,sizeof(code::screenVS)};g.PS={code::outputPS,sizeof(code::outputPS)};
        g.NumRenderTargets=2;g.RTVFormats[1]=DXGI_FORMAT_R16G16B16A16_FLOAT;
        for(unsigned i=0;i<2;i++){
            g.RTVFormats[0]=i?DXGI_FORMAT_R16G16B16A16_FLOAT:DXGI_FORMAT_R8G8B8A8_UNORM;
            check(device->CreateGraphicsPipelineState(&g,IID_PPV_ARGS(&outputPSO[i])));
        }
        g.NumRenderTargets=1;g.RTVFormats[1]=DXGI_FORMAT_UNKNOWN;
        g.RTVFormats[0]=DXGI_FORMAT_R16G16B16A16_FLOAT;g.PS={code::skyPS,sizeof(code::skyPS)};
        check(device->CreateGraphicsPipelineState(&g,IID_PPV_ARGS(&dome)));
        D3D12_INPUT_ELEMENT_DESC layout[]={{"POSITION",0,DXGI_FORMAT_R32G32B32_FLOAT,0,0},
            {"NORMAL",0,DXGI_FORMAT_R32G32B32_FLOAT,0,12},{"TEXCOORD",0,DXGI_FORMAT_R32G32_FLOAT,0,24}};
        g.InputLayout={layout,3};
        g.VS={code::worldVS,sizeof(code::worldVS)};
        g.DSVFormat=DXGI_FORMAT_D32_FLOAT;g.DepthStencilState.DepthEnable=TRUE;
        g.DepthStencilState.DepthFunc=D3D12_COMPARISON_FUNC_LESS_EQUAL;
        for(unsigned i=0;i<=(canTrace?1u:0u);i++){
            if(i)g.PS={code::worldRayPS,sizeof(code::worldRayPS)};else g.PS={code::worldPS,sizeof(code::worldPS)};
            b.BlendEnable=FALSE;b.RenderTargetWriteMask=D3D12_COLOR_WRITE_ENABLE_ALL;
            g.DepthStencilState.DepthWriteMask=D3D12_DEPTH_WRITE_MASK_ALL;
            check(device->CreateGraphicsPipelineState(&g,IID_PPV_ARGS(&solid[i])));
            auto grass=g;grass.VS={code::coverVS,sizeof(code::coverVS)};
            check(device->CreateGraphicsPipelineState(&grass,IID_PPV_ARGS(&coverPSO[i])));
            static_assert(sizeof(SkinVertex)==56);
            D3D12_INPUT_ELEMENT_DESC skinLayout[]={layout[0],layout[1],layout[2],
                {"BLENDINDICES",0,DXGI_FORMAT_R16G16B16A16_UINT,0,32},
                {"BLENDWEIGHT",0,DXGI_FORMAT_R32G32B32A32_FLOAT,0,40}};
            auto skin=g;skin.InputLayout={skinLayout,5};skin.VS={code::skinVS,sizeof(code::skinVS)};
            check(device->CreateGraphicsPipelineState(&skin,IID_PPV_ARGS(&skinned[i])));
            b.BlendEnable=TRUE;b.SrcBlend=D3D12_BLEND_SRC_ALPHA;b.DestBlend=D3D12_BLEND_INV_SRC_ALPHA;
            b.SrcBlendAlpha=D3D12_BLEND_ONE;b.DestBlendAlpha=D3D12_BLEND_ZERO;
            b.BlendOp=b.BlendOpAlpha=D3D12_BLEND_OP_ADD;b.RenderTargetWriteMask=7;
            g.DepthStencilState.DepthWriteMask=D3D12_DEPTH_WRITE_MASK_ZERO;
            check(device->CreateGraphicsPipelineState(&g,IID_PPV_ARGS(&glass[i])));
        }
    }
    void flushUpload(bool lastBatch){
        check(cmd->Close());
        ID3D12CommandList* list[]={cmd.Get()};queue->ExecuteCommandLists(1,list);
        check(queue->Signal(fence.Get(),++serial));
        drain();staging.clear();uploadBytes=0;
        check(slots[0].alloc->Reset());
        if(!lastBatch)check(cmd->Reset(slots[0].alloc.Get(),nullptr));
    }
    Resource upload(const void* src,unsigned bytes,D3D12_RESOURCE_STATES finalState){
        auto u=buffer(bytes,true);
        void* p=nullptr;check(u->Map(0,nullptr,&p));memcpy(p,src,bytes);u->Unmap(0,nullptr);
        auto dst=allocate(u->GetDesc(),D3D12_HEAP_TYPE_DEFAULT,D3D12_RESOURCE_STATE_COPY_DEST);
        cmd->CopyBufferRegion(dst.Get(),0,u.Get(),0,bytes);
        transition(dst,D3D12_RESOURCE_STATE_COPY_DEST,finalState);
        staging.push_back(u);uploadBytes+=bytes;
        if(!drawing&&uploadBytes>48ull*1024*1024)flushUpload(false);
        return dst;
    }
    void cube(unsigned id,const unsigned char* data,unsigned count){
        if(id>1||count<128)return;
        unsigned header[32];memcpy(header,data,128);
        const unsigned n=header[4],levels=std::max(1u,header[7]),four=header[21];
        if(header[0]!=0x20534444||n!=header[3]||n<4||n>2048||n%4||levels>12||(header[28]&0xfe00)!=0xfe00)return;
        if(four!=0x31545844&&four!=0x35545844)return;
        unsigned block=four==0x31545844?8:16,faceBytes=0;
        for(unsigned mip=0;mip<levels;mip++){
            unsigned blocks=std::max(1u,((n>>mip)+3)/4);faceBytes+=blocks*blocks*block;
        }
        if(128+6ull*faceBytes>count)return;
        D3D12_RESOURCE_DESC d={};d.Dimension=D3D12_RESOURCE_DIMENSION_TEXTURE2D;d.Width=d.Height=n;
        d.Format=block==8?DXGI_FORMAT_BC1_UNORM_SRGB:DXGI_FORMAT_BC3_UNORM_SRGB;
        d.MipLevels=1;d.DepthOrArraySize=6;d.SampleDesc.Count=1;
        auto& cube=cubes[id];cube=allocate(d,D3D12_HEAP_TYPE_DEFAULT,D3D12_RESOURCE_STATE_COPY_DEST);
        D3D12_PLACED_SUBRESOURCE_FOOTPRINT rows[6];UINT64 bytes;
        device->GetCopyableFootprints(&d,0,6,0,rows,nullptr,nullptr,&bytes);
        auto tmp=buffer(bytes,true);unsigned char* ptr=nullptr;check(tmp->Map(0,nullptr,reinterpret_cast<void**>(&ptr)));
        for(unsigned f=0;f<6;f++)for(unsigned y=0;y<n/4;y++)
            memcpy(ptr+rows[f].Offset+y*rows[f].Footprint.RowPitch,data+128+f*faceBytes+y*(n/4)*block,n/4*block);
        tmp->Unmap(0,nullptr);
        for(unsigned f=0;f<6;f++){
            D3D12_TEXTURE_COPY_LOCATION from={},to={};
            from.pResource=tmp.Get();from.Type=D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT;from.PlacedFootprint=rows[f];
            to.pResource=cube.Get();to.SubresourceIndex=f;
            cmd->CopyTextureRegion(&to,0,0,0,&from,nullptr);
        }
        staging.push_back(tmp);
        transition(cube,D3D12_RESOURCE_STATE_COPY_DEST,D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE);
        D3D12_SHADER_RESOURCE_VIEW_DESC desc={};
        desc.Format=d.Format;desc.ViewDimension=D3D12_SRV_DIMENSION_TEXTURECUBE;
        desc.Shader4ComponentMapping=D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING;desc.TextureCube.MipLevels=1;
        device->CreateShaderResourceView(cube.Get(),&desc,descriptor(extra()+id));
    }
    void dds(Material& mat,const unsigned char* data,unsigned length,Resource* owned=nullptr,unsigned slot=0){
        if(!owned){
            const auto found=lookup.find(mat.name);
            if(found!=lookup.end()){mat.slot=found->second;return;}
        }
        if(length<128)return;
        auto field=[&](unsigned at){unsigned n;memcpy(&n,data+at,4);return n;};
        if(field(0)!=0x20534444||field(4)!=124||field(112)&0xfe00)return;
        unsigned width=field(16),height=field(12),levels=std::max(1u,field(28));
        if(!width||!height||width>16384||height>16384||levels>15)return;
        DXGI_FORMAT fmt=DXGI_FORMAT_UNKNOWN;
        unsigned block=16;
        switch(field(84)){
            case 0x31545844:fmt=DXGI_FORMAT_BC1_UNORM_SRGB;block=8;break;
            case 0x33545844:fmt=DXGI_FORMAT_BC2_UNORM_SRGB;break;
            case 0x35545844:fmt=DXGI_FORMAT_BC3_UNORM_SRGB;break;
            case 0:
                if(field(88)!=32)return;
                fmt=field(92)==255?DXGI_FORMAT_R8G8B8A8_UNORM_SRGB:DXGI_FORMAT_B8G8R8A8_UNORM_SRGB;
                block=0;break;
            default:return;
        }
        auto rowBytes=[&](unsigned x){return block?((x+3)/4)*block:x*4;};
        auto numRows=[&](unsigned y){return block?(y+3)/4:y;};
        size_t at=128;
        unsigned maxSize=256u<<std::min(detail,3u);
        while(levels>1&&std::max(width,height)>maxSize){
            at+=size_t(rowBytes(width))*numRows(height);--levels;
            width=std::max(1u,width/2);height=std::max(1u,height/2);
        }
        if(at>=length||(block&&((width|height)&3)))return;
        unsigned possible=1;
        for(unsigned m=std::max(width,height);m>1;m>>=1)++possible;
        levels=std::min(levels,possible);
        D3D12_RESOURCE_DESC d={};d.Dimension=D3D12_RESOURCE_DIMENSION_TEXTURE2D;d.Width=width;d.Height=height;
        d.Format=fmt;d.DepthOrArraySize=1;d.MipLevels=UINT16(levels);d.SampleDesc.Count=1;
        D3D12_PLACED_SUBRESOURCE_FOOTPRINT rows[16]={};UINT64 bytes=0;
        device->GetCopyableFootprints(&d,0,levels,0,rows,nullptr,nullptr,&bytes);
        if(!bytes||bytes>((owned?64ull:32ull)<<20)||(!owned&&(textureBytes+bytes>(512ull<<20)||surfaces.size()+2>=extra())))return;
        auto tmp=buffer(bytes,true);unsigned char* ptr=nullptr;
        check(tmp->Map(0,nullptr,reinterpret_cast<void**>(&ptr)));
        for(unsigned level=0;level<levels;level++){
            auto pitch=rowBytes(width),n=numRows(height);
            if(at+size_t(pitch)*n>length){tmp->Unmap(0,nullptr);return;}
            for(unsigned y=0;y<n;y++){
                memcpy(ptr+rows[level].Offset+y*rows[level].Footprint.RowPitch,data+at,pitch);
                at+=pitch;
            }
            width=std::max(1u,width/2);height=std::max(1u,height/2);
        }
        tmp->Unmap(0,nullptr);
        auto image=allocate(d,D3D12_HEAP_TYPE_DEFAULT,D3D12_RESOURCE_STATE_COPY_DEST);
        for(unsigned i=0;i<levels;i++){
            D3D12_TEXTURE_COPY_LOCATION from={},to={};
            from.pResource=tmp.Get();from.Type=D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT;from.PlacedFootprint=rows[i];
            to.pResource=image.Get();to.SubresourceIndex=i;
            cmd->CopyTextureRegion(&to,0,0,0,&from,nullptr);
        }
        transition(image,D3D12_RESOURCE_STATE_COPY_DEST,D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE);
        staging.push_back(tmp);uploadBytes+=bytes;
        if(owned){
            mat.slot=slot;
            device->CreateShaderResourceView(image.Get(),nullptr,descriptor(slot));
            *owned=image;
            return;
        }
        textureBytes+=bytes;
        mat.slot=unsigned(surfaces.size())+2;
        device->CreateShaderResourceView(image.Get(),nullptr,descriptor(mat.slot));
        if(mat.name.find("grnd_dry_gr_01")!=std::string::npos)
            device->CreateShaderResourceView(image.Get(),nullptr,descriptor(extra()+2));
        surfaces.push_back(image);lookup[mat.name]=mat.slot;
        if(!drawing&&uploadBytes>48ull*1024*1024)flushUpload(false);
    }
    struct Instance {
        SkinMesh* shape;
        Vec model[4];
        unsigned row;
        bool hands;
    };
    std::unordered_map<UINT64,SkinMesh> shapes;
    std::vector<Instance> instances;
    std::vector<Vec> matrices;
    void (*skinReader)(const char*)=nullptr;
    void skinPart(const SkinDraw& draw,SkinMesh* authored=nullptr){
        if(!draw.bones||draw.bones>256||draw.vertexCount>65536||draw.indexCount>2000000||instances.size()>=2048)return;
        auto& shape=authored?*authored:shapes[draw.key];
        if(!shape.vb){
            shape.indices=draw.indexCount;
            shape.vertices=draw.vertexCount;
            shape.vb=upload(draw.vertices,draw.vertexCount*sizeof(SkinVertex),D3D12_RESOURCE_STATE_VERTEX_AND_CONSTANT_BUFFER|D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE);
            // A raw DWORD fetch covers two 16-bit indices, including the last odd one.
            std::vector<unsigned short> indices(draw.indices,draw.indices+draw.indexCount);
            if(indices.size()&1)indices.push_back(0);
            shape.ib=upload(indices.data(),unsigned(indices.size()*2),D3D12_RESOURCE_STATE_INDEX_BUFFER|D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE);
        }
        shape.used=stats.frames;
        if(!shape.slot&&draw.texture&&*draw.texture){
            auto it=lookup.find(draw.texture);
            if(it==lookup.end()&&skinReader&&uploadBytes<16ull*1024*1024&&surfaces.size()+2<extra()){
                skinReader(draw.texture);
                it=lookup.find(draw.texture);
                if(it==lookup.end())it=lookup.emplace(draw.texture,1u).first;
            }
            if(it!=lookup.end())shape.slot=it->second;
        }
        Instance instance={&shape,{},unsigned(matrices.size()),draw.hands};
        memcpy(instance.model,draw.model,sizeof(instance.model));
        instance.model[3].w=float(32|(draw.hands?64:0)|(shape.slot>1?0:8));
        matrices.insert(matrices.end(),draw.palette,draw.palette+4*draw.bones);
        instances.push_back(instance);
        if(draw.hands)++stats.hands;else ++stats.bodies;
    }
    void prepareSkins(const View& view,Output& out){
        stats.hands=stats.bodies=stats.bones=0;
        instances.clear();matrices.clear();
        for(auto i=shapes.begin();i!=shapes.end();){
            if(stats.frames-i->second.used>240)i=shapes.erase(i);
            else ++i;
        }
        if(view.gather&&(view.mode.hands||view.mode.characters)){
            skinReader=view.readSkin;
            view.gather(view.mode,this,[](void* self,const SkinDraw& d){static_cast<FrameDriver*>(self)->skinPart(d);});
        }
        if(view.authored&&view.authored->skinCount&&view.mode.characters){
            const auto& source=*view.authored;
            if(!out.submitted||out.submitted->skins.size()!=source.skinCount)throw E_INVALIDARG;
            const auto& camera=view.camera;
            const auto range=std::min(view.mode.distance,view.mode.actorDistance);
            for(unsigned i=0;i<source.skinCount;++i){
                const auto& part=source.skins[i];
                const float r=part.bounds.w;
                if(r<0)continue;
                const auto dot=[&](Vec axis){
                    return (part.bounds.x-camera.eye.x)*axis.x+(part.bounds.y-camera.eye.y)*axis.y+
                           (part.bounds.z-camera.eye.z)*axis.z;
                };
                const float z=dot(camera.forward);
                if(z+r<.07f||z-r>range||
                   std::abs(dot(camera.right))>z*camera.right.w+r*(1+camera.right.w)||
                   std::abs(dot(camera.up))>z*camera.up.w+r*(1+camera.up.w))continue;
                skinPart(part.draw,&out.submitted->skins[i]);
            }
        }
        drawing=false;
        out.transit.swap(staging);uploadBytes=0;
        if(matrices.empty())return;
        stats.bones=unsigned(matrices.size()/4);
        const UINT64 bytes=matrices.size()*sizeof(Vec);
        if(!out.pose||out.pose->GetDesc().Width<bytes)out.pose=buffer((bytes+65535)&~65535ull,true);
        void* data=nullptr;check(out.pose->Map(0,nullptr,&data));
        memcpy(data,matrices.data(),size_t(bytes));out.pose->Unmap(0,nullptr);
    }
    std::vector<Rigid> nearby;
    void traceDynamic(const View& view,Output& out,GammaLightR4::Report& report){
        const auto& p=view.camera;
        constexpr unsigned maxVertices=65536*3;
        unsigned count=0;
        nearby.clear();
        unsigned requested=0;
        for(unsigned i=0;i<view.rigidCount;++i){
            const auto& part=view.rigid[i];
            const auto& m=meshes[part.mesh];
            const float range=24.f+m.bounds.w;
            if(m.bounds.w<0||(m.kind&2)||m.vb>=vbs.size()||distance2(m.bounds,p.eye)>range*range)continue;
            nearby.push_back(part);
            requested+=m.length;
        }
        if(requested>maxVertices){
            std::sort(nearby.begin(),nearby.end(),[&](const Rigid& a,const Rigid& b){
                const float da=distance2(a.bounds,p.eye),db=distance2(b.bounds,p.eye);
                return da==db?a.mesh<b.mesh:da<db;
            });
        }
        // Each buffered output owns its own BLAS and TLAS. Reuse it only after
        // its fence, with the same static scene and exactly the same rigid poses.
        const bool cacheable=(!view.mode.rayGeometry||!stats.bodies)&&!nearby.empty();
        if(cacheable&&out.rigidScene.lock()==scene&&out.rigidPose.size()==nearby.size()&&
           std::equal(nearby.begin(),nearby.end(),out.rigidPose.begin(),[](const Rigid& a,const Rigid& b){
               return a.mesh==b.mesh&&!memcmp(a.model,b.model,sizeof(a.model));
           })){
            stats.rayTriangles=out.rigidTriangles;
            return;
        }
        out.rigidScene.reset();
        cmd->SetComputeRootSignature(root.Get());
        cmd->SetPipelineState(skinCompute.Get());
        auto beginOutput=[&](){
            if(!count){
                if(!out.triangles)out.triangles=buffer(maxVertices*12,false);
                else transition(out.triangles,D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE,D3D12_RESOURCE_STATE_UNORDERED_ACCESS);
                cmd->SetComputeRootUnorderedAccessView(11,out.triangles->GetGPUVirtualAddress());
            }
        };
        for(const auto& instance:instances){
            const auto& m=*instance.shape;
            if(!view.mode.rayGeometry||instance.hands||distance2(instance.model[3],p.eye)>24.f*24.f||m.indices>maxVertices-count)continue;
            beginOutput();
            Vec args[4];memcpy(args,instance.model,sizeof(args));
            args[0].w=float(count);args[1].w=float(m.indices);args[2].w=0;
            cmd->SetComputeRoot32BitConstants(1,16,args,0);
            cmd->SetComputeRootShaderResourceView(7,out.pose->GetGPUVirtualAddress()+sizeof(Vec)*instance.row);
            cmd->SetComputeRootShaderResourceView(8,m.vb->GetGPUVirtualAddress());
            cmd->SetComputeRootShaderResourceView(9,m.ib->GetGPUVirtualAddress());
            cmd->Dispatch((m.indices+63)/64,1,1);
            count+=m.indices;++report.dispatches;
        }
        for(const auto& part:nearby){
            const auto& m=meshes[part.mesh];
            if(m.length>maxVertices-count)continue;
            beginOutput();
            Vec args[4];memcpy(args,m.model,sizeof(args));
            args[0].w=float(count);args[1].w=float(m.length);args[2].w=1;
            cmd->SetComputeRoot32BitConstants(1,16,args,0);
            const auto address=vbs[m.vb]->GetGPUVirtualAddress();
            // Bind valid descriptors even for the unused palette and indices.
            for(unsigned rootIndex:{7u,8u,9u})cmd->SetComputeRootShaderResourceView(rootIndex,address);
            cmd->Dispatch((m.length+63)/64,1,1);
            count+=m.length;++report.dispatches;
        }
        if(!count)return;
        stats.rayTriangles=count/3;
        transition(out.triangles,D3D12_RESOURCE_STATE_UNORDERED_ACCESS,D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE);
        D3D12_RAYTRACING_GEOMETRY_DESC part={};
        part.Type=D3D12_RAYTRACING_GEOMETRY_TYPE_TRIANGLES;
        part.Flags=D3D12_RAYTRACING_GEOMETRY_FLAG_OPAQUE;
        part.Triangles.VertexBuffer={out.triangles->GetGPUVirtualAddress(),12};
        part.Triangles.VertexCount=count;part.Triangles.VertexFormat=DXGI_FORMAT_R32G32B32_FLOAT;
        D3D12_BUILD_RAYTRACING_ACCELERATION_STRUCTURE_DESC bottom={},top={};
        bottom.Inputs.Type=D3D12_RAYTRACING_ACCELERATION_STRUCTURE_TYPE_BOTTOM_LEVEL;
        bottom.Inputs.Flags=D3D12_RAYTRACING_ACCELERATION_STRUCTURE_BUILD_FLAG_PREFER_FAST_BUILD;
        bottom.Inputs.NumDescs=1;bottom.Inputs.pGeometryDescs=&part;
        top.Inputs.Type=D3D12_RAYTRACING_ACCELERATION_STRUCTURE_TYPE_TOP_LEVEL;
        const unsigned first=scene->bottom?0:1;
        top.Inputs.NumDescs=2-first;
        D3D12_RAYTRACING_ACCELERATION_STRUCTURE_PREBUILD_INFO a={},b={};
        device->GetRaytracingAccelerationStructurePrebuildInfo(&bottom.Inputs,&a);
        device->GetRaytracingAccelerationStructurePrebuildInfo(&top.Inputs,&b);
        auto reserve=[&](Resource& target,UINT64 size,bool structure){
            if(!target||target->GetDesc().Width<size)target=buffer(size,false,structure);
        };
        reserve(out.bottom,a.ResultDataMaxSizeInBytes,true);
        reserve(out.top,b.ResultDataMaxSizeInBytes,true);
        reserve(out.scratch,std::max(a.ScratchDataSizeInBytes,b.ScratchDataSizeInBytes),false);
        D3D12_RAYTRACING_INSTANCE_DESC desc[2]={};
        for(unsigned k=first;k<2;k++){
            for(int j=0;j<3;j++)desc[k].Transform[j][j]=1;
            desc[k].InstanceID=k;desc[k].InstanceMask=255;
            desc[k].AccelerationStructure=(k?out.bottom:scene->bottom)->GetGPUVirtualAddress();
        }
        if(!out.objects)out.objects=buffer(sizeof(desc),true);
        void* mapped=nullptr;check(out.objects->Map(0,nullptr,&mapped));
        memcpy(mapped,desc+first,sizeof(desc[0])*(2-first));out.objects->Unmap(0,nullptr);
        bottom.DestAccelerationStructureData=desc[1].AccelerationStructure;
        top.DestAccelerationStructureData=out.top->GetGPUVirtualAddress();
        top.Inputs.InstanceDescs=out.objects->GetGPUVirtualAddress();
        bottom.ScratchAccelerationStructureData=top.ScratchAccelerationStructureData=out.scratch->GetGPUVirtualAddress();
        D3D12_RESOURCE_BARRIER barrier={};barrier.Type=D3D12_RESOURCE_BARRIER_TYPE_UAV;
        cmd->BuildRaytracingAccelerationStructure(&bottom,0,nullptr);cmd->ResourceBarrier(1,&barrier);
        cmd->BuildRaytracingAccelerationStructure(&top,0,nullptr);cmd->ResourceBarrier(1,&barrier);
        ++report.builds;
        if(cacheable){
            out.rigidScene=scene;
            out.rigidPose=nearby;
            out.rigidTriangles=stats.rayTriangles;
        }
    }
    void submitSkins(Output& out,bool hands,bool trace){
        if(!(hands?stats.hands:stats.bodies))return;
        cmd->SetPipelineState(skinned[trace].Get());
        for(const auto& item:instances){
            if(item.hands!=hands)continue;
            const auto& m=*item.shape;
            D3D12_VERTEX_BUFFER_VIEW vb={m.vb->GetGPUVirtualAddress(),UINT(m.vertices*sizeof(SkinVertex)),sizeof(SkinVertex)};
            D3D12_INDEX_BUFFER_VIEW ib={m.ib->GetGPUVirtualAddress(),m.indices*2,DXGI_FORMAT_R16_UINT};
            cmd->IASetVertexBuffers(0,1,&vb);cmd->IASetIndexBuffer(&ib);
            cmd->SetGraphicsRootShaderResourceView(7,out.pose->GetGPUVirtualAddress()+sizeof(Vec)*item.row);
            cmd->SetGraphicsRootDescriptorTable(2,gpuAt(m.slot?m.slot:1));
            cmd->SetGraphicsRoot32BitConstants(1,16,item.model,0);
            cmd->DrawIndexedInstanced(m.indices,1,0,0,0);
            stats.triangles+=m.indices/3;
        }
    }
    void uploadCover(const View& view){
        if(!view.cover)return;
        auto& c=*view.cover;
        coverVertices=upload(c.vertices.data(),UINT(c.vertices.size()*sizeof(Vertex)),D3D12_RESOURCE_STATE_VERTEX_AND_CONSTANT_BUFFER);
        coverIndices=upload(c.indices.data(),UINT(c.indices.size()*2),D3D12_RESOURCE_STATE_INDEX_BUFFER);
    }
    void submitCover(const View& view,Output& out,bool trace){
        stats.coverInstances=stats.coverDraws=0;
        if(!view.cover||!view.coverDistance||!coverVertices||!coverIndices)return;
        auto& c=*view.cover;
        const auto n=c.gather(view.camera,std::min(view.coverDistance,view.mode.distance));
        if(!n)return;
        const UINT64 bytes=UINT64(n)*2*sizeof(Vec);
        if(!out.plants||out.plants->GetDesc().Width<bytes)out.plants=buffer((bytes+65535)&~65535ull,true);
        void* mapped=nullptr;check(out.plants->Map(0,nullptr,&mapped));
        auto* data=static_cast<Vec*>(mapped);
        for(const auto& s:c.species)if(!s.instances.empty()){
            memcpy(data,s.instances.data(),s.instances.size()*sizeof(Vec));data+=s.instances.size();
        }
        out.plants->Unmap(0,nullptr);
        const D3D12_VERTEX_BUFFER_VIEW vb={coverVertices->GetGPUVirtualAddress(),UINT(c.vertices.size()*sizeof(Vertex)),sizeof(Vertex)};
        const D3D12_INDEX_BUFFER_VIEW ib={coverIndices->GetGPUVirtualAddress(),UINT(c.indices.size()*2),DXGI_FORMAT_R16_UINT};
        cmd->IASetVertexBuffers(0,1,&vb);cmd->IASetIndexBuffer(&ib);
        cmd->SetPipelineState(coverPSO[trace].Get());
        Vec model[4];memcpy(model,c.axes,sizeof model);model[3].w=129.f;
        cmd->SetGraphicsRoot32BitConstants(1,16,model,0);
        UINT64 address=out.plants->GetGPUVirtualAddress();
        for(const auto& s:c.species){
            const auto count=UINT(s.instances.size()/2);
            if(count&&s.material<library.size()&&library[s.material].slot){
                cmd->SetGraphicsRootDescriptorTable(2,gpuAt(library[s.material].slot));
                cmd->SetGraphicsRootShaderResourceView(7,address);
                cmd->DrawIndexedInstanced(s.count,count,s.start,s.base,0);
                stats.coverInstances+=count;stats.triangles+=s.count/3*count;++stats.coverDraws;
            }
            address+=s.instances.size()*sizeof(Vec);
        }
        stats.opaque+=stats.coverDraws;
    }
    void list(const View& view){
        const Params& p=view.camera;
        opaque.clear();alpha.clear();
        auto dot=[](Vec a,Vec b){return a.x*b.x+a.y*b.y+a.z*b.z;};
        for(unsigned i=0;i<view.rigidCount;++i){
            const auto& part=view.rigid[i];
            if(part.mesh>=meshes.size())throw E_INVALIDARG;
            auto& m=meshes[part.mesh];
            memcpy(m.model,part.model,sizeof(m.model));
            m.bounds=part.bounds;
        }
        for(auto& m:meshes){
            if(m.bounds.w<0||m.vb>=vertexViews.size()||m.ib>=indexViews.size())continue;
            auto vc=vertexViews[m.vb].SizeInBytes/sizeof(Vertex),ic=size_t(indexViews[m.ib].SizeInBytes/2);
            if(m.start>ic||m.length>ic-m.start||m.base>vc||m.count>vc-m.base)continue;
            auto& mat=library[m.shader];
            unsigned type=m.kind|mat.kind;
            if((type&2)&&!view.mode.transparency)continue;
            Vec v={m.bounds.x-p.eye.x,m.bounds.y-p.eye.y,m.bounds.z-p.eye.z,0};
            float z=dot(v,p.forward),r=m.bounds.w;
            if(z+r<.07f||z-r>view.mode.distance||std::abs(dot(v,p.right))>z*p.right.w+r*(1+p.right.w)||
                std::abs(dot(v,p.up))>z*p.up.w+r*(1+p.up.w))continue;
            (type&2?alpha:opaque).push_back({&m,z,mat.slot?mat.slot:1,type|(mat.slot?0u:8u)});
        }
        std::sort(opaque.begin(),opaque.end(),[](const Batch& a,const Batch& b){
            return a.slot==b.slot?a.depth<b.depth:a.slot<b.slot;
        });
        std::sort(alpha.begin(),alpha.end(),[](const Batch& a,const Batch& b){return a.depth>b.depth;});
    }
    void submit(const std::vector<Batch>& batches,ID3D12PipelineState* pso){
        cmd->SetPipelineState(pso);
        unsigned vb=~0u,ib=~0u,slot=~0u;
        for(const Batch& b:batches){
            const Mesh& m=*b.mesh;
            if(vb!=m.vb){vb=m.vb;cmd->IASetVertexBuffers(0,1,&vertexViews[vb]);}
            if(ib!=m.ib){ib=m.ib;cmd->IASetIndexBuffer(&indexViews[ib]);}
            if(slot!=b.slot){slot=b.slot;cmd->SetGraphicsRootDescriptorTable(2,gpuAt(slot));}
            Vec object[4];memcpy(object,m.model,sizeof object);object[3].w=float(b.kind);
            cmd->SetGraphicsRoot32BitConstants(1,16,object,0);
            cmd->DrawIndexedInstanced(m.length,1,m.start,m.base,0);
            stats.triangles+=m.length/3;
        }
    }
    void copy(Resource& dst,const D3D12_PLACED_SUBRESOURCE_FOOTPRINT& row,Resource& src){
        D3D12_TEXTURE_COPY_LOCATION from={},to={};
        from.pResource=src.Get();
        to.pResource=dst.Get();to.Type=D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT;to.PlacedFootprint=row;
        cmd->CopyTextureRegion(&to,0,0,0,&from,nullptr);
    }
    void deliver(const View& view){
        const auto done=fence->GetCompletedValue();
        if(done==UINT64_MAX)throw DXGI_ERROR_DEVICE_REMOVED;
        Output* best=nullptr;
        for(auto& f:frames)if(f.order>latest&&f.order<=done&&(!best||best->order<f.order))best=&f;
        if(!best)return;
        void* rgba=nullptr;void* z=nullptr;
        check(best->pixels->Map(0,nullptr,&rgba));
        if(best->paired&&FAILED(best->z->Map(0,nullptr,&z)))z=nullptr;
        // Alpha in the FP16 opaque buffer is linear view Z. Host expects Z
        // in lane two of each half4, so offset by one half.
        const bool sent=view.send(best->camera,hdr,rgba,colorRow.Footprint.RowPitch,z?static_cast<const char*>(z)+2:nullptr,depthRow.Footprint.RowPitch);
        D3D12_RANGE none={};
        if(z)best->z->Unmap(0,&none);
        best->pixels->Unmap(0,&none);
        latest=best->order;if(sent)stats.returned++;
    }
    void drawFrame(const View& view,GammaLightR4::Geometry geo){
        // Do not map or rasterize redundant frames when the host has not
        // consumed the last image. Simulation and command processing continue.
        if(view.ready&&!view.ready())return;
        const bool requestedHDR=view.mode.peak>1.f;
        if(hdr!=requestedHDR){
            drain();
            hdr=requestedHDR;
            valid=false;
            auto desc=display->GetDesc();
            desc.Format=hdr?DXGI_FORMAT_R16G16B16A16_FLOAT:(shared?DXGI_FORMAT_R8G8B8A8_TYPELESS:DXGI_FORMAT_R8G8B8A8_UNORM);
            display=allocate(desc,D3D12_HEAP_TYPE_DEFAULT,D3D12_RESOURCE_STATE_RENDER_TARGET);
            if(shared)markSurface(display);
            displaySampled=false;
            bindDisplay();
            for(auto& output:frames){
                output.order=0;
                if(!shared)output.pixels=readback(display,colorRow);
            }
        }
        if(!shared)deliver(view);
        auto& slot=slots[cursor];auto& out=frames[cursor];
        if(fence->GetCompletedValue()<slot.serial)return;
        check(slot.alloc->Reset());check(cmd->Reset(slot.alloc.Get(),nullptr));
        out.transit.clear();drawing=true;
        updateSubmission(view.authored,out);
        list(view);
        if(displaySampled)transition(display,D3D12_RESOURCE_STATE_ALL_SHADER_RESOURCE,D3D12_RESOURCE_STATE_RENDER_TARGET);
        if(sceneSampled)transition(sceneColor,D3D12_RESOURCE_STATE_ALL_SHADER_RESOURCE,D3D12_RESOURCE_STATE_RENDER_TARGET);
        const Params& p=view.camera;
        bool trace=canTrace&&(p.flags&GammaLightR4::Rays)&&geo.owner;
        GammaLightR4::Report lightReport=GammaLightR4::status();
        if(trace)build(geo,p.eye,true,lightReport);
        else scene.reset();
        slot.scene=scene;
        trace=trace&&scene&&(scene->top||view.rigidCount);
        prepareSkins(view,out);
        stats.rayTriangles=0;
        // Trace Characters only controls skins. GRE surfaces have their own visibility.
        if(trace&&((view.mode.rayGeometry&&stats.bodies)||view.rigidCount))traceDynamic(view,out,lightReport);
        trace=trace&&(scene->top||stats.rayTriangles);
        stats.opaque=unsigned(opaque.size())+stats.hands+stats.bodies;stats.transparent=unsigned(alpha.size());
        stats.triangles=0;stats.textures=unsigned(surfaces.size())+(view.authored?view.authored->imageCount:0);
        cmd->SetDescriptorHeaps(1,heap.GetAddressOf());
        cmd->SetGraphicsRootSignature(root.Get());
        cmd->SetGraphicsRootDescriptorTable(5,gpuAt(extra()));
        const bool retain=valid&&(p.flags&16)&&last.flags==p.flags&&distance2(last.eye,p.eye)<4&&
            distance2(last.forward,p.forward)<.15f&&std::abs(p.right.w-last.right.w)<.06f&&
            lastMode==unsigned(view.mode.transparency);
        struct Constants{Params p;Vec haze,grade,oldRight,oldUp,oldForward,delta,lens,weather;};
        static_assert(sizeof(Constants)<=256);
        Constants constants={p,view.haze,view.curve,last.right,last.up,last.forward,
            {p.eye.x-last.eye.x,p.eye.y-last.eye.y,p.eye.z-last.eye.z,retain?.01f*((p.flags>>23)&127):0.f},
            {view.mode.focus,view.mode.aperture,view.mode.peak,view.hudScale},view.weather};
        constants.p.sky.w=float(view.mode.distance);
        void* mapped=nullptr;check(out.parameters->Map(0,nullptr,&mapped));
        memcpy(mapped,&constants,sizeof(constants));out.parameters->Unmap(0,nullptr);
        cmd->SetGraphicsRootConstantBufferView(0,out.parameters->GetGPUVirtualAddress());
        cmd->SetGraphicsRootDescriptorTable(6,gpuAt(extra()+4+(write^1)));
        if(trace){
            cmd->SetGraphicsRootShaderResourceView(3,(stats.rayTriangles?out.top:scene->top)->GetGPUVirtualAddress());
            cmd->SetGraphicsRootShaderResourceView(10,(stats.rayTriangles?out.triangles:scene->vertices)->GetGPUVirtualAddress());
            cmd->SetGraphicsRootShaderResourceView(4,(scene->vertices?scene->vertices:out.triangles)->GetGPUVirtualAddress());
        }
        viewport(0,0,w,h);
        cmd->IASetPrimitiveTopology(D3D_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
        auto hdrRT=rtv(0),finalRT=rtv(1),ds=dsv->GetCPUDescriptorHandleForHeapStart();
        cmd->OMSetRenderTargets(1,&hdrRT,FALSE,nullptr);
        cmd->SetPipelineState(dome.Get());cmd->DrawInstanced(3,1,0,0);
        cmd->ClearDepthStencilView(ds,D3D12_CLEAR_FLAG_DEPTH,1,0,0,nullptr);
        cmd->OMSetRenderTargets(1,&hdrRT,FALSE,&ds);
        D3D12_VIEWPORT worldDepth={0,0,float(w),float(h),.02f,1};
        cmd->RSSetViewports(1,&worldDepth);
        submit(opaque,solid[trace].Get());
        submitCover(view,out,trace);
        submitSkins(out,false,trace);
        if(!alpha.empty()){
            cmd->OMSetRenderTargets(0,nullptr,FALSE,nullptr);
            transition(sceneColor,D3D12_RESOURCE_STATE_RENDER_TARGET,D3D12_RESOURCE_STATE_COPY_SOURCE);
            transition(opaqueImage,D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE,D3D12_RESOURCE_STATE_COPY_DEST);
            cmd->CopyResource(opaqueImage.Get(),sceneColor.Get());
            transition(opaqueImage,D3D12_RESOURCE_STATE_COPY_DEST,D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE);
            transition(sceneColor,D3D12_RESOURCE_STATE_COPY_SOURCE,D3D12_RESOURCE_STATE_RENDER_TARGET);
            cmd->OMSetRenderTargets(1,&hdrRT,FALSE,&ds);
            submit(alpha,glass[trace].Get());
        }
        if(stats.hands){
            D3D12_VIEWPORT handDepth={0,0,float(w),float(h),0,.02f};
            cmd->RSSetViewports(1,&handDepth);
            submitSkins(out,true,false);
        }
        viewport(0,0,w,h);
        transition(history[write],D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE,D3D12_RESOURCE_STATE_RENDER_TARGET);
        D3D12_CPU_DESCRIPTOR_HANDLE targets[]={finalRT,rtv(2+write)};
        cmd->OMSetRenderTargets(2,targets,FALSE,nullptr);
        transition(sceneColor,D3D12_RESOURCE_STATE_RENDER_TARGET,D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE);
        cmd->SetPipelineState(outputPSO[hdr].Get());cmd->SetGraphicsRootDescriptorTable(2,gpuAt(0));
        cmd->DrawInstanced(3,1,0,0);
        cmd->OMSetRenderTargets(0,nullptr,FALSE,nullptr);
        transition(history[write],D3D12_RESOURCE_STATE_RENDER_TARGET,D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE);
        if(shared){
            // Submission order on the GRE graphics queue protects both sides.
            transition(display,D3D12_RESOURCE_STATE_RENDER_TARGET,D3D12_RESOURCE_STATE_ALL_SHADER_RESOURCE);
            transition(sceneColor,D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE,D3D12_RESOURCE_STATE_ALL_SHADER_RESOURCE);
            displaySampled=sceneSampled=true;
        }else{
        transition(display,D3D12_RESOURCE_STATE_RENDER_TARGET,D3D12_RESOURCE_STATE_COPY_SOURCE);
        copy(out.pixels,colorRow,display);
        transition(display,D3D12_RESOURCE_STATE_COPY_SOURCE,D3D12_RESOURCE_STATE_RENDER_TARGET);
        out.paired=view.wantsDepth;
        if(out.paired){
            if(!out.z)out.z=readback(sceneColor,depthRow);
            transition(sceneColor,D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE,D3D12_RESOURCE_STATE_COPY_SOURCE);
            copy(out.z,depthRow,sceneColor);
            transition(sceneColor,D3D12_RESOURCE_STATE_COPY_SOURCE,D3D12_RESOURCE_STATE_RENDER_TARGET);
        }else transition(sceneColor,D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE,D3D12_RESOURCE_STATE_RENDER_TARGET);
        }
        check(cmd->Close());
        ID3D12CommandList* commands[]={cmd.Get()};queue->ExecuteCommandLists(1,commands);
        check(queue->Signal(fence.Get(),++serial));
        slot.serial=out.order=serial;out.camera=p;
        if(shared&&view.present&&view.present(p,hdr,display.Get(),view.wantsDepth?sceneColor.Get():nullptr))++stats.returned;
        ++stats.frames;cursor=(cursor+1)%3;
        lightReport.active=GammaLightR4::Direct12|(p.flags&(GammaLightR4::Hdr|GammaLightR4::Reflection));
        if(trace)lightReport.active|=p.flags&GammaLightR4::Rays;
        lightReport.triangles=trace?scene->count+stats.rayTriangles:0;
        lightReport.error=!trace&&(p.flags&GammaLightR4::Rays)?-2:0;
        lightReport.transport=trace&&(p.flags&GammaLightR4::Second)&&(p.flags&GammaLightR4::Bounce)?2:0;
        write^=1;valid=true;last=p;lastMode=unsigned(view.mode.transparency);
        if((p.flags&GammaLightR4::Water)&&std::any_of(alpha.begin(),alpha.end(),[](const Batch& b){return (b.kind&4)!=0;}))
            lightReport.transport|=4;
        ++lightReport.resolves;
        lightReport.history=retain&&((p.flags>>23)&127)>0;
        GammaLightR4::publish(lightReport);
    }
};
static std::unique_ptr<FrameDriver> native;
static bool failed=false;
static unsigned attachedRevision=0,baseMeshes=0,baseMaterials=0;
static std::vector<Rigid> attachedPoses;
static void detach(){
    if(!attachedRevision)return;
    meshes.resize(baseMeshes);library.resize(baseMaterials);
    attachedRevision=0;attachedPoses.clear();
}
static void attach(const Scene* source){
    if(attachedRevision==(source?source->revision:0u))return;
    detach();
    if(!source)return;
    if((!source->partCount&&!source->skinCount)||!source->imageCount||!source->images||
       (source->partCount&&(!source->parts||!source->poses))||(source->skinCount&&!source->skins)||
       source->skinCount>2048||source->imageCount>4096||source->partCount>8192||
       library.size()+source->imageCount>=65534)throw E_INVALIDARG;
    baseMeshes=unsigned(meshes.size());
    baseMaterials=unsigned(library.size());
    attachedRevision=source->revision;
    meshes.resize(baseMeshes+source->partCount);
    library.resize(baseMaterials+source->imageCount);
    attachedPoses.resize(source->partCount);
}
void endLevel(){
    detach();native.reset();meshes.clear();library.clear();lastFrame=~0u;failed=false;publish({});
}
void beginLevel(){endLevel();}
void vertices(unsigned id,const Vertex* data,unsigned count){
    if(!native||id!=native->vbs.size())return;
    unsigned bytes=count*sizeof(Vertex);
    auto r=native->upload(data,bytes,D3D12_RESOURCE_STATE_VERTEX_AND_CONSTANT_BUFFER|D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE);
    native->vertexViews.push_back({r->GetGPUVirtualAddress(),bytes,sizeof(Vertex)});
    native->vbs.push_back(r);
}
void indices(unsigned id,const unsigned short* data,unsigned count){
    if(!native||id!=native->ibs.size())return;
    auto r=native->upload(data,count*2,D3D12_RESOURCE_STATE_INDEX_BUFFER);
    native->indexViews.push_back({r->GetGPUVirtualAddress(),count*2,DXGI_FORMAT_R16_UINT});
    native->ibs.push_back(r);
}
const char* textureName(unsigned id){
    if(!native||id>=library.size()||(attachedRevision&&id>=baseMaterials))return nullptr;
    auto& m=library[id];
    auto it=native->lookup.find(m.name);
    if(it!=native->lookup.end()){m.slot=it->second;return nullptr;}
    return m.name.c_str();
}
void skyTexture(unsigned id,const unsigned char* data,unsigned bytes){if(native)native->cube(id,data,bytes);}
void texture(unsigned id,const unsigned char* data,unsigned bytes){if(native&&id<library.size())native->dds(library[id],data,bytes);}
void skinTexture(const char* name,const unsigned char* data,unsigned bytes){
    Material mat{name};
    if(native)native->dds(mat,data,bytes);
}
void FrameDriver::updateSubmission(const Scene* next,Output& out){
    // The caller checked this slot's fence. Other slots own copies of the
    // resources they reference, including immutable descriptor ranges.
    out.submitted.reset();
    if(activeSet&&next&&next->revision==activeSet->revision){
        out.submitted=activeSet;
        return;
    }
    if(!activeSet&&!next)return;
    if(activeSet){
        vertexViews.resize(activeSet->firstVB);vbs.resize(activeSet->firstVB);
        indexViews.resize(activeSet->firstIB);ibs.resize(activeSet->firstIB);
        activeSet.reset();
    }
    valid=false;
    unsigned busy=0;
    for(auto& frame:frames){
        // A new mesh may have the same transform and index as its predecessor.
        frame.rigidScene.reset();
        if(frame.submitted)busy|=1u<<frame.submitted->bank;
    }
    if(!next)return;
    if(!shared||next->imageCount>bankSize)throw E_INVALIDARG;
    const auto& source=*next;
    auto set=std::make_shared<SceneBuffers>();
    while(busy&(1u<<set->bank))++set->bank;
    if(set->bank>=3)throw E_FAIL;
    set->revision=source.revision;
    set->firstVB=vbs.size();set->firstIB=ibs.size();
    set->images.resize(source.imageCount);
    const unsigned firstSlot=extra()+6+bankSize*set->bank;
    unsigned maxCount=0;
    for(unsigned i=0;i<source.partCount;++i)maxCount=std::max(maxCount,source.parts[i].count);
    if((!maxCount&&source.partCount)||maxCount>65535)throw E_INVALIDARG;
    std::vector<unsigned short> sequential(maxCount);
    for(unsigned i=0;i<sequential.size();++i)sequential[i]=static_cast<unsigned short>(i);
    const unsigned ib=unsigned(ibs.size());
    if(maxCount)indices(ib,sequential.data(),unsigned(sequential.size()));
    for(unsigned i=0;i<source.imageCount;++i){
        auto& mat=library[baseMaterials+i];
        mat.slot=0;
        const auto& img=source.images[i];
        dds(mat,img.data,img.bytes,&set->images[i],firstSlot+i);
        if(!mat.slot)throw E_FAIL;
    }
    for(unsigned i=0;i<source.partCount;++i){
        const auto& part=source.parts[i];
        if(!part.vertices||!part.count||part.count>65535||part.count%3||part.texture>=source.imageCount)throw E_INVALIDARG;
        auto& m=meshes[baseMeshes+i];
        m.ib=ib;m.vb=unsigned(vbs.size());
        m.count=m.length=part.count;m.shader=baseMaterials+part.texture;m.kind=part.kind;
        vertices(m.vb,part.vertices,part.count);
    }
    set->geometry.assign(vbs.begin()+set->firstVB,vbs.end());
    if(maxCount)set->geometry.push_back(ibs[ib]);
    set->skins.resize(source.skinCount);
    for(unsigned i=0;i<source.skinCount;++i){
        const auto& part=source.skins[i];
        const auto& draw=part.draw;
        if(!draw.vertices||!draw.indices||!draw.palette||!draw.model||!draw.bones||draw.bones>256||
           !draw.vertexCount||draw.vertexCount>65536||!draw.indexCount||draw.indexCount%3||
           draw.indexCount>2000000||part.texture>=source.imageCount)throw E_INVALIDARG;
        set->skins[i].slot=library[baseMaterials+part.texture].slot;
    }
    out.submitted=activeSet=set;
}
bool render(IDXGIAdapter* adapter,const View& input,GammaLightR4::Geometry geo){
    auto view=input;
    if(!view.mode.distance){
        if(native||failed){native.reset();failed=false;publish({});}
        return false;
    }
    const bool skeletonOnly=view.hostQueue&&view.gather&&meshes.empty();
    if(failed||(meshes.empty()&&!skeletonOnly))return false;
    try{
        attach(view.authored);
        if(view.authored){
            if(attachedPoses.size()!=view.authored->partCount)throw E_INVALIDARG;
            for(unsigned i=0;i<view.authored->partCount;++i){
                auto& part=attachedPoses[i];
                part=view.authored->poses[i];
                part.mesh=baseMeshes+i;
            }
            view.rigid=attachedPoses.data();view.rigidCount=view.authored->partCount;
        }
        // HDR changes only the output surface. Keep level buffers and DXR data.
        const auto host=view.present?view.hostQueue:nullptr;
        if(native&&(native->w!=view.camera.w||native->h!=view.camera.h||native->detail!=view.mode.detail||
                   host!=(native->shared?native->queue.Get():nullptr)))native.reset();
        if(!native){
            GammaLightR4::release();
            native=std::make_unique<FrameDriver>(adapter,view);
            for(auto& m:library)m.slot=0;
            // Skinned surfaces upload their vertex buffers and materials on
            // first visibility in prepareSkins, after static level loading.
            if(!view.load()||native->ibs.empty()||(!skeletonOnly&&(native->vbs.empty()||native->surfaces.empty())))throw E_FAIL;
            native->uploadCover(view);
            native->flushUpload(true);native->setSkyNames(view);
        }else native->updateSky(view);
        native->drawFrame(view,geo);
        lastFrame=view.frame;
        publish(native->stats);
        return true;
    }catch(HRESULT hr){Report r{};r.error=hr;publish(r);}
    catch(...){Report r{};r.error=E_FAIL;publish(r);}
    failed=true;native.reset();return false;
}
}
