// Save thumbnails are rare. Read the last submitted GRE image only on a save,
// without changing the render path, touching the swap chain or retaining a copy.
#include <DirectXPackedVector.h>
namespace GammaFrame12 {
namespace preview {
struct RGB {int r,g,b;};
static unsigned packed(RGB p){
    return ((p.r>>3)<<11)|((p.g>>2)<<5)|(p.b>>3);
}
static RGB expand(unsigned c){
    return {int((c>>11)*255/31),int(((c>>5)&63)*255/63),int((c&31)*255/31)};
}
static int distance(RGB a,RGB b){
    int r=a.r-b.r,g=a.g-b.g,v=a.b-b.b;
    return 2*r*r+4*g*g+v*v;
}
static void encode(const RGB* pixels,unsigned* dst){
    // Fit a four-colour BC1 palette to the longest colour axis in the tile.
    int longest=-1;
    unsigned a=0,b=0;
    for(int i=0;i<16;++i)for(int j=i+1;j<16;++j){
        int d=distance(pixels[i],pixels[j]);
        if(d>longest){longest=d;a=packed(pixels[i]);b=packed(pixels[j]);}
    }
    if(a<b)std::swap(a,b);
    dst[0]=a|(b<<16);dst[1]=0;
    if(a==b)return;
    RGB u=expand(a),v=expand(b);
    RGB table[]={u,v,{(2*u.r+v.r)/3,(2*u.g+v.g)/3,(2*u.b+v.b)/3},
        {(u.r+2*v.r)/3,(u.g+2*v.g)/3,(u.b+2*v.b)/3}};
    for(int i=0;i<16;++i){
        unsigned best=0;
        for(unsigned j=1;j<4;++j)
            if(distance(table[j],pixels[i])<distance(table[best],pixels[i]))best=j;
        dst[1]|=best<<(2*i);
    }
}
static RGB sample(const unsigned char* data,UINT pitch,UINT x,UINT y,bool hdr){
    const auto* row=data+size_t(pitch)*y;
    if(!hdr){
        const auto* c=row+4*x;
        return {c[0],c[1],c[2]};
    }
    const auto* c=reinterpret_cast<const unsigned short*>(row)+4*x;
    auto channel=[](unsigned short bits){
        float linear=DirectX::PackedVector::XMConvertHalfToFloat(bits);
        return int(255.f*std::pow(std::min(1.f,std::max(0.f,linear)),1.f/2.2f)+.5f);
    };
    return {channel(c[0]),channel(c[1]),channel(c[2])};
}
static void resize(const unsigned char* data,UINT pitch,UINT w,UINT h,bool hdr,UINT side,unsigned* dst){
    UINT count=(side+3)/4;
    for(UINT by=0;by<count;++by)for(UINT bx=0;bx<count;++bx){
        RGB tile[16];
        for(UINT i=0;i<16;++i){
            UINT x=std::min(side-1,4*bx+i%4),y=std::min(side-1,4*by+i/4);
            RGB sum={};
            // Stratified box filter, bounded cost even for a 4K source.
            for(UINT j=0;j<4;++j)for(UINT k=0;k<4;++k){
                auto p=sample(data,pitch,(8*x+2*k+1)*w/(8*side),(8*y+2*j+1)*h/(8*side),hdr);
                sum.r+=p.r;sum.g+=p.g;sum.b+=p.b;
            }
            tile[i]={(sum.r+8)/16,(sum.g+8)/16,(sum.b+8)/16};
        }
        encode(tile,dst+2*(by*count+bx));
    }
}
}

// The caller supplies a DDS buffer. All commands use the same queue as GRE.
// Restore the shader-readable state before returning ownership to the viewport.
bool savePreview(unsigned side,unsigned* dds){
    if(!native||!dds||!side||side>2048||!native->shared||!native->displaySampled)return false;
    auto& frame=*native;
    try{
        D3D12_PLACED_SUBRESOURCE_FOOTPRINT row{};
        auto staging=frame.readback(frame.display,row);
        ComPtr<ID3D12CommandAllocator> alloc;
        ComPtr<ID3D12GraphicsCommandList> list;
        check(frame.device->CreateCommandAllocator(D3D12_COMMAND_LIST_TYPE_DIRECT,IID_PPV_ARGS(&alloc)));
        check(frame.device->CreateCommandList(0,D3D12_COMMAND_LIST_TYPE_DIRECT,alloc.Get(),nullptr,IID_PPV_ARGS(&list)));
        D3D12_RESOURCE_BARRIER barrier={};
        barrier.Transition={frame.display.Get(),0,D3D12_RESOURCE_STATE_ALL_SHADER_RESOURCE,D3D12_RESOURCE_STATE_COPY_SOURCE};
        list->ResourceBarrier(1,&barrier);
        D3D12_TEXTURE_COPY_LOCATION src={},dst={};
        src.pResource=frame.display.Get();
        dst.pResource=staging.Get();dst.Type=D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT;dst.PlacedFootprint=row;
        list->CopyTextureRegion(&dst,0,0,0,&src,nullptr);
        std::swap(barrier.Transition.StateBefore,barrier.Transition.StateAfter);
        list->ResourceBarrier(1,&barrier);
        check(list->Close());
        ID3D12CommandList* commands[]={list.Get()};
        frame.queue->ExecuteCommandLists(1,commands);
        check(frame.queue->Signal(frame.fence.Get(),++frame.serial));
        frame.drain();
        check(frame.device->GetDeviceRemovedReason());
        void* bytes=nullptr;
        check(staging->Map(0,nullptr,&bytes));
        const unsigned blocks=(side+3)/4;
        std::fill_n(dds,32,0u);
        dds[0]=0x20534444;dds[1]=124;dds[2]=0x81007;
        dds[3]=dds[4]=side;dds[5]=blocks*blocks*8;
        dds[19]=32;dds[20]=4;dds[21]=0x31545844;dds[27]=0x1000;
        preview::resize(static_cast<const unsigned char*>(bytes),row.Footprint.RowPitch,
            frame.w,frame.h,frame.hdr,side,dds+32);
        D3D12_RANGE none={};
        staging->Unmap(0,&none);
        return true;
    }catch(...){return false;}
}
}
