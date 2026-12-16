#include "GammaBudget.h"
#include <cstdlib>
#include <memory>
#include <vector>

// Boot-only fixture. Budgets cover the upload payload and immutable GPU
// buffer, excluding the readback instrument and driver bookkeeping.
namespace GammaResourceProbe {
using namespace GammaMemory;
constexpr unsigned size=64*1024;
struct Heap {
    static void* get(std::size_t bytes){return std::malloc(bytes);}
    static void drop(void* p){std::free(p);}
};
struct Version {
    Owner owner;
    ComPtr<ID3D11Buffer> data;
    explicit Version(Ledger& ledger,unsigned id):owner(ledger,id){}
    ~Version(){
        if(data){
            data.Reset();
            if(!owner.release({0,size}))std::terminate();
        }
    }
};
using Handle=std::shared_ptr<Version>;
static bool replace(ID3D11Device* device,Ledger& ledger,Handle& current,unsigned id,bool cancel=false){
    auto next=std::make_shared<Version>(ledger,id);
    if(!next->owner.ensure({size,size}))return false;
    std::vector<unsigned char,Allocator<unsigned char,Heap>> payload(size,static_cast<unsigned char>(id),
        Allocator<unsigned char,Heap>(next->owner));
    if(cancel)return false;
    D3D11_BUFFER_DESC desc{};
    desc.Usage=D3D11_USAGE_IMMUTABLE;
    desc.BindFlags=D3D11_BIND_VERTEX_BUFFER;
    desc.ByteWidth=size;
    D3D11_SUBRESOURCE_DATA input{payload.data(),0,0};
    ComPtr<ID3D11Buffer> buffer;
    if(FAILED(device->CreateBuffer(&desc,&input,&buffer))||!next->owner.commit({0,size}))return false;
    next->data=std::move(buffer);
    current=std::move(next);
    return true;
}
static bool verify(ID3D11Device* device,ID3D11DeviceContext* ctx,const Handle& item,unsigned id){
    if(!item||item->owner.id!=id)return false;
    D3D11_BUFFER_DESC desc{};
    desc.ByteWidth=size;
    desc.Usage=D3D11_USAGE_STAGING;
    desc.CPUAccessFlags=D3D11_CPU_ACCESS_READ;
    ComPtr<ID3D11Buffer> copy;
    if(FAILED(device->CreateBuffer(&desc,nullptr,&copy)))return false;
    ctx->CopyResource(copy.Get(),item->data.Get());
    D3D11_MAPPED_SUBRESOURCE mapped{};
    if(FAILED(ctx->Map(copy.Get(),0,D3D11_MAP_READ,0,&mapped)))return false;
    const auto* bytes=static_cast<const unsigned char*>(mapped.pData);
    bool valid=true;
    for(unsigned i=0;i<size;++i)if(bytes[i]!=id){valid=false;break;}
    ctx->Unmap(copy.Get(),0);
    return valid;
}
static int test(ID3D11Device* device,ID3D11DeviceContext* ctx){
    Ledger ledger({size,2*size});
    Handle current;
    if(!replace(device,ledger,current,1))return 21;
    Handle reader=current;
    ledger.resize({size-1,2*size});
    if(replace(device,ledger,current,2)||current!=reader)return 22;
    ledger.resize({size,2*size-1});
    if(replace(device,ledger,current,2)||current!=reader)return 23;
    auto before=ledger.snapshot();
    if(before.denied!=2||before.total.allocations!=2||before.total.held.ram||before.total.held.video)return 24;
    ledger.resize({size,2*size});
    if(replace(device,ledger,current,2,true)||!verify(device,ctx,current,1))return 25;
    if(!replace(device,ledger,current,2)||!verify(device,ctx,current,2)||!verify(device,ctx,reader,1))return 26;
    if(ledger.snapshot().total.live.video!=2*size)return 27;
    reader.reset();
    if(ledger.snapshot().total.live.video!=size)return 28;
    current.reset();
    const auto s=ledger.snapshot();
    if(!s.total.empty()||s.total.allocations!=s.total.frees||s.total.peak.ram!=size||s.total.peak.video!=2*size)return 29;
    return 0;
}
}
