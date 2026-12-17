#include "../engine/GammaHorizon.cpp"
#include <cassert>
using namespace GammaHorizon;

int wmain()try{
    constexpr UINT w=2560,h=1440;
    Gamma12::Backend backend;
    ComPtr<ID3D11Device> d;backend.open(nullptr,w,h,d);
    auto* context=backend.context.Get();
    RayShadows shadows(backend,d.Get(),w,h);
    std::string shader;for(auto section:shaderSections)shader+=section;
    ComPtr<ID3DBlob> code,err;
    const D3D_SHADER_MACRO flags[]={{"GAMMA_DXR_CONTACT","1"},{nullptr,nullptr}};
    auto hr=D3DCompile(shader.data(),shader.size(),"ray-contact",flags,nullptr,"mappedPS","ps_5_0",
        D3DCOMPILE_OPTIMIZATION_LEVEL3,0,&code,&err);
    if(FAILED(hr)&&err)throw std::runtime_error((char*)err->GetBufferPointer());
    dx(hr);
    D3D11_TEXTURE2D_DESC td{};td.Width=w;td.Height=h;
    td.MipLevels=td.ArraySize=td.SampleDesc.Count=1;
    td.Format=DXGI_FORMAT_R32_TYPELESS;td.BindFlags=D3D11_BIND_DEPTH_STENCIL|D3D11_BIND_SHADER_RESOURCE;
    ComPtr<ID3D11Texture2D> depth,read;
    ComPtr<ID3D11DepthStencilView> dsv;
    dx(d->CreateTexture2D(&td,nullptr,&depth));
    D3D11_DEPTH_STENCIL_VIEW_DESC ds{};ds.Format=DXGI_FORMAT_D32_FLOAT;ds.ViewDimension=D3D11_DSV_DIMENSION_TEXTURE2D;
    dx(d->CreateDepthStencilView(depth.Get(),&ds,&dsv));
    td.Format=DXGI_FORMAT_R32_FLOAT;td.BindFlags=0;td.CPUAccessFlags=D3D11_CPU_ACCESS_READ;td.Usage=D3D11_USAGE_STAGING;
    dx(d->CreateTexture2D(&td,nullptr,&read));
    context->ClearDepthStencilView(dsv.Get(),D3D11_CLEAR_DEPTH,.03f,0);
    View view{};view.right={1,0,0};view.up={0,1,0};view.forward={0,0,1};
    view.tx=.8f;view.ty=.5625f;view.viewport[0]=w;view.viewport[1]=h;
    GammaMemory::Ledger ledger({8<<20,16<<20});StaticScene scene(ledger);
    scene.regions.resize(1);scene.cells.resize(1);scene.sets.resize(1);scene.records.resize(2);
    scene.textures.all.resize(3);
    scene.textures.all[1].d.flags=64;scene.textures.all[2].d.flags=128;
    auto& cell=scene.cells[0];scene.selection.push_back(&cell);
    cell.index={0,{12,3},{0,-1,-.5f},{0,1,.5f}};
    cell.runs=std::make_unique<StaticScene::Run[]>(3);cell.runCount=3;
    cell.runs[0]={0,0,6};cell.runs[1]={1,6,3};cell.runs[2]={2,9,3};
    StaticScene::Mapped data[12]{};
    for(int i=0;i<6;i++)data[i].v.p={0,(i==0||i==3||i==5)?-1.f:1.f,(i==0||i==1||i==3)?-.5f:.5f};
    scene.captureCasters(cell,data);assert(!cell.rayCount);
    scene.trackRays=true;scene.uploads=1;scene.captureCasters(cell,data);assert(cell.rayCount==6);
    auto& span=scene.sets[0].pass[StaticScene::Light];span.count=1;
    scene.earlyCount=1;scene.records[0]=StaticScene::makeInstance(cell.index,{0,{7,0,5},1,0});
    assert(!view.sees(scene.records[0].center,scene.records[0].radius));
    auto trace=[&](){return shadows.trace(scene,view,{1,0,0,1},depth.Get(),nullptr,0,nullptr,0);};
    std::vector<float> bits;
    auto measure=[&](bool compare=false){
        if(compare)assert(bits.size()==size_t(w)*h);
        else bits.resize(size_t(w)*h);
        assert(trace());
        context->CopyResource(read.Get(),shadows.result.Get());
        D3D11_MAPPED_SUBRESOURCE m{};dx(context->Map(read.Get(),0,D3D11_MAP_READ,0,&m));
        UINT hits=0;
        for(UINT y=0;y<h;y++){
            auto* row=(const float*)((const char*)m.pData+y*m.RowPitch);
            auto* saved=bits.data()+size_t(y)*w;
            if(compare)assert(!memcmp(saved,row,w*sizeof(float)));
            else memcpy(saved,row,w*sizeof(float));
            for(UINT x=0;x<w;x++){assert(row[x]==0||row[x]==.03f);hits+=row[x]>0;}
        }
        context->Unmap(read.Get(),0);return hits;
    };
    UINT covered=measure();
    assert(covered==512*w&&measure(true)==covered);
    const std::string receiver=shader+R"(
        RWBuffer<float> contactResult:register(u0);
        [numthreads(1,1,1)]
        void receiverTest(){
            float3 p=float3(1280,720,.03);
            contactResult[0]=applyRayContact(1,p,float3(0,0,5));
            contactResult[1]=applyRayContact(1,p+float3(0,-700,0),float3(0,0,5));
            contactResult[2]=applyRayContact(1,p*float3(1,1,2),float3(0,0,2.5));
            contactResult[3]=applyRayContact(.01,p,float3(0,0,5));
            contactResult[4]=rayLampBlocker(p);
            contactResult[5]=rayLampBlocker(p*float3(1,1,2));
        })";
    code.Reset();err.Reset();
    hr=D3DCompile(receiver.data(),receiver.size(),"receive",flags,nullptr,"receiverTest","cs_5_0",
        D3DCOMPILE_OPTIMIZATION_LEVEL3,0,&code,&err);
    if(FAILED(hr)&&err)throw std::runtime_error((char*)err->GetBufferPointer());
    dx(hr);
    ComPtr<ID3D11ComputeShader> test;dx(d->CreateComputeShader(code->GetBufferPointer(),code->GetBufferSize(),nullptr,&test));
    ComPtr<ID3D11Buffer> out,outputRead;
    D3D11_BUFFER_DESC bd{};bd.ByteWidth=24;bd.BindFlags=D3D11_BIND_UNORDERED_ACCESS;
    dx(d->CreateBuffer(&bd,nullptr,&out));
    bd.BindFlags=0;bd.CPUAccessFlags=D3D11_CPU_ACCESS_READ;bd.Usage=D3D11_USAGE_STAGING;
    dx(d->CreateBuffer(&bd,nullptr,&outputRead));
    D3D11_UNORDERED_ACCESS_VIEW_DESC ud{};ud.ViewDimension=D3D11_UAV_DIMENSION_BUFFER;ud.Format=DXGI_FORMAT_R32_FLOAT;
    ud.Buffer.NumElements=6;
    ComPtr<ID3D11UnorderedAccessView> uav;dx(d->CreateUnorderedAccessView(out.Get(),&ud,&uav));
    context->CSSetShader(test.Get(),nullptr,0);context->CSSetShaderResources(46,1,shadows.read.GetAddressOf());
    context->CSSetUnorderedAccessViews(0,1,uav.GetAddressOf(),nullptr);
    context->Dispatch(1,1,1);context->ClearState();context->CopyResource(outputRead.Get(),out.Get());
    D3D11_MAPPED_SUBRESOURCE result{};
    dx(context->Map(outputRead.Get(),0,D3D11_MAP_READ,0,&result));
    auto* c=(float*)result.pData;
    assert(c[0]==.045f&&c[1]==1&&c[2]==1&&c[3]==.01f);
    context->Unmap(outputRead.Get(),0);
    // The blocker is at x=7. Only the light beyond it may be occluded.
    auto lamp=[&](float x){
        Weather::Row points[2]={{0,30,0,1},{x,0,5,11}};
        assert(shadows.trace(scene,view,{0,1,0,0},depth.Get(),points,2,points,0));
        context->CopyResource(read.Get(),shadows.result.Get());
        D3D11_MAPPED_SUBRESOURCE map{};
        dx(context->Map(read.Get(),0,D3D11_MAP_READ,0,&map));
        const auto hit=((float*)((char*)map.pData+h/2*map.RowPitch))[w/2];
        context->Unmap(read.Get(),0);
        return hit;
    };
    assert(fabsf(lamp(9)+2.015f)<.000001f);
    context->CSSetShader(test.Get(),nullptr,0);context->CSSetShaderResources(46,1,shadows.read.GetAddressOf());
    context->CSSetUnorderedAccessViews(0,1,uav.GetAddressOf(),nullptr);
    context->Dispatch(1,1,1);context->ClearState();context->CopyResource(outputRead.Get(),out.Get());
    dx(context->Map(outputRead.Get(),0,D3D11_MAP_READ,0,&result));
    c=(float*)result.pData;assert(c[0]==1&&c[4]==1&&c[5]==-1);
    context->Unmap(outputRead.Get(),0);
    assert(lamp(6)==0&&lamp(15)==0);
    assert(shadows.topBuilds==1&&shadows.bottomBuilds==1);
    scene.records[0].origin.y=5;assert(measure()==0);
    assert(shadows.topBuilds==2&&shadows.bottomBuilds==1);
    scene.records[0].origin.y=0;
    assert(measure()==covered);
    cell.rayVersion++;assert(measure()==covered&&shadows.bottomBuilds==2);
    auto* dev=backend.device.Get();
    D3D12_QUERY_HEAP_DESC hd{D3D12_QUERY_HEAP_TYPE_TIMESTAMP,2};
    ComPtr<ID3D12QueryHeap> timestamps;dx(dev->CreateQueryHeap(&hd,IID_PPV_ARGS(&timestamps)));
    D3D12_HEAP_PROPERTIES prop{};prop.Type=D3D12_HEAP_TYPE_READBACK;
    D3D12_RESOURCE_DESC buffer{};buffer.Dimension=D3D12_RESOURCE_DIMENSION_BUFFER;
    buffer.Width=16;buffer.Height=buffer.DepthOrArraySize=buffer.MipLevels=buffer.SampleDesc.Count=1;
    buffer.Layout=D3D12_TEXTURE_LAYOUT_ROW_MAJOR;
    ComPtr<ID3D12Resource> times;
    dx(dev->CreateCommittedResource(&prop,D3D12_HEAP_FLAG_NONE,&buffer,D3D12_RESOURCE_STATE_COPY_DEST,nullptr,IID_PPV_ARGS(&times)));
    UINT64 freq;dx(backend.queue->GetTimestampFrequency(&freq));
    backend.drain();
    auto index=backend.begin();
    backend.cmd->EndQuery(timestamps.Get(),D3D12_QUERY_TYPE_TIMESTAMP,0);
    backend.execute(index);
    for(UINT i=0;i<12;i++)assert(trace());
    index=backend.begin();backend.cmd->EndQuery(timestamps.Get(),D3D12_QUERY_TYPE_TIMESTAMP,1);
    backend.cmd->ResolveQueryData(timestamps.Get(),D3D12_QUERY_TYPE_TIMESTAMP,0,2,times.Get(),0);
    backend.execute(index);backend.drain();
    UINT64* values;dx(times->Map(0,nullptr,(void**)&values));
    const double us=(values[1]-values[0])*1e6/(12*freq);
    times->Unmap(0,nullptr);
    // Camera-independent fields survive panning. Power changes invalidate
    // radiance only. Moving a light invalidates both lighting caches.
    Weather::Row position{8,0,5,11},power{1,.5f,.2f,2};
    auto full=[&](){assert(shadows.trace(scene,view,{0,1,0,0},depth.Get(),&position,1,&power,7));};
    full();full();
    assert(shadows.bounces==1&&shadows.fogBuilds==1&&shadows.reflections==2);
    power.w=3;full();assert(shadows.bounces==2&&shadows.fogBuilds==1);
    position.x=9;full();assert(shadows.bounces==3&&shadows.fogBuilds==2);
    scene.records[0].runs=0x8000;assert(!trace());scene.records[0].runs=0;
    context->ClearDepthStencilView(dsv.Get(),D3D11_CLEAR_DEPTH,0,0);
    assert(measure()==0);
    assert(trace()); // no drain or present between dispatch and eviction
    const auto before=backend.serial;
    cell.rayCount=cell.rayVersion=0;assert(!trace()&&shadows.meshes.empty());
    assert(backend.serial>before&&!trace());
    printf("DXR off-screen hits %u, moved 0, fixed repeat exact, peak %llu, QHD 12 frame queue avg %.2f us\n",covered,shadows.peak,us);
    return 0;
}catch(const std::exception& e){fprintf(stderr,"%s\n",e.what());return 1;}
