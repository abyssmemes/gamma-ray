// The physics solver and offline objects can retain pointers to vertices and
// triangles. Give the three arrays one stable, reclaimable view per region.
// Only the backing pages change residency, never the addresses or face IDs.
#include "../xrEngine/GammaBatch.h"
#include "../xrEngine/GammaRegionPlan.h"
#include "../xrEngine/GammaHeadroom.h"
#include <psapi.h>
#pragma comment(lib,"psapi.lib")
namespace GammaPages {
using namespace GammaAtlas;
struct View {
    std::atomic<CDB::MODEL*> owner{nullptr};
    BYTE* data=nullptr;
    size_t bytes=0;
    unsigned lastNear=0;
    bool resident=true;
};
static View views[capacity];
static thread_local CDB::MODEL* nextModel=nullptr;
static thread_local unsigned nextZone=capacity;
static void expect(CDB::MODEL* m,unsigned zone){
    nextModel=m;nextZone=zone;
}
static size_t aligned(size_t n){return (n+63)&~size_t(63);}
static BYTE* temporary(unsigned id,size_t size){
    // A private, delete-on-close file in the launcher working directory.
    // A failed mapping leaves the original CDB allocation intact.
    ULARGE_INTEGER spaceLeft{};
    if(!GetDiskFreeSpaceExW(L".",&spaceLeft,nullptr,nullptr)||spaceLeft.QuadPart<size+(1ull<<30))return nullptr;
    wchar_t name[96];
    swprintf_s(name,L"gamma-collision-%lu-%u-%llu.tmp",GetCurrentProcessId(),id,GetTickCount64());
    HANDLE file=CreateFileW(name,GENERIC_READ|GENERIC_WRITE,0,nullptr,CREATE_NEW,
        FILE_ATTRIBUTE_TEMPORARY|FILE_FLAG_DELETE_ON_CLOSE,nullptr);
    if(file==INVALID_HANDLE_VALUE)return nullptr;
    HANDLE mapping=CreateFileMappingW(file,nullptr,PAGE_READWRITE,DWORD(size>>32),DWORD(size),nullptr);
    auto* base=mapping?static_cast<BYTE*>(MapViewOfFile(mapping,FILE_MAP_WRITE,0,0,size)):nullptr;
    if(mapping)CloseHandle(mapping);
    CloseHandle(file);
    return base;
}
static void adopt(CDB::MODEL* owner,Opcode::OPCODE_Model* tree,Fvector*& verts,CDB::TRI*& tris){
    if(!strstr(Core.Params,"-gamma_unified"))return;
    unsigned zone=capacity;
    if(owner==nextModel){
        zone=nextZone;expect(nullptr,capacity);
    }else if(owner==GammaPass::native[0])zone=Zaton;
    if(zone>=capacity||views[zone].owner||!tree||tree->HasLeafNodes()||tree->IsQuantized())return;
    auto* index=const_cast<Opcode::AABBOptimizedTree*>(tree->GetTree());
    const auto n=index->GetNbNodes();
    auto* old=static_cast<Opcode::AABBNoLeafNode*>(index->GetData());
    const size_t vb=owner->get_verts_count()*sizeof(*verts);
    const size_t ib=owner->get_tris_count()*sizeof(*tris);
    const size_t accel=n*sizeof(*old);
    if(!old||!n||accel!=index->GetUsedBytes()||!vb||!ib)return;
    const auto total=aligned(vb)+aligned(ib)+accel;
    auto* data=temporary(zone,total);
    if(!data){Msg("! Gamma CDB: kept %u in heap",zone);return;}
    auto* v=reinterpret_cast<Fvector*>(data);
    auto* t=reinterpret_cast<CDB::TRI*>(data+aligned(vb));
    auto* nodes=reinterpret_cast<Opcode::AABBNoLeafNode*>(data+aligned(vb)+aligned(ib));
    memcpy(v,verts,vb);memcpy(t,tris,ib);memcpy(nodes,old,accel);
    // Same leaf encoding as OPCODE_Model::Load. Rebase only child pointers.
    const auto delta=uintptr_t(nodes)-uintptr_t(old);
    for(unsigned i=0;i<n;++i){
        if(!nodes[i].HasLeaf())nodes[i].mData+=delta;
        if(!nodes[i].HasLeaf2())nodes[i].mData2+=delta;
    }
    index->SetData(nodes,n);
    CFREE(old);CFREE(verts);CFREE(tris);
    verts=v;tris=t;
    auto& vslot=views[zone];
    vslot.data=data;vslot.bytes=total;vslot.lastNear=0;vslot.resident=true;
    vslot.owner.store(owner);
    Msg("* Gamma CDB: mapped %u bytes %llu",zone,(unsigned long long)total);
}
static void detach(CDB::MODEL* owner,Opcode::OPCODE_Model* tree,Fvector*& verts,CDB::TRI*& tris){
    for(auto& v:views)if(v.owner==owner){
        const_cast<Opcode::AABBOptimizedTree*>(tree->GetTree())->SetData(nullptr,0);
        verts=nullptr;tris=nullptr;
        UnmapViewOfFile(v.data);v.data=nullptr;v.bytes=0;v.owner.store(nullptr);
        break;
    }
}
struct Service {
    struct Job {
        unsigned id=0;
        bool warm=false,ok=false;
        size_t before=0,after=0;
        static size_t measure(const View& v){
            PSAPI_WORKING_SET_EX_INFORMATION info[256]{};
            size_t sampled=0,samples=0;
            for(size_t i=0;i<v.bytes;i+=65536){
                info[sampled++].VirtualAddress=v.data+i;
                if(sampled==256||i+65536>=v.bytes){
                    if(!QueryWorkingSetEx(GetCurrentProcess(),info,DWORD(sampled*sizeof(info[0]))))return 0;
                    for(size_t k=0;k<sampled;++k)if(info[k].VirtualAttributes.Valid)++samples;
                    sampled=0;
                }
            }
            return samples;
        }
        static void run(void* input,const std::atomic<bool>& cancel){
            auto& job=*static_cast<Job*>(input);
            const auto& v=views[job.id];
            job.before=measure(v);
            if(!job.warm){
                // These are unlocked pages. ERROR_NOT_LOCKED is the documented
                // successful working-set trim for such a range.
                job.ok=VirtualUnlock(v.data,v.bytes)||GetLastError()==ERROR_NOT_LOCKED;
            }else{
                struct Range{void* address;SIZE_T bytes;};
                using Prefetch=BOOL(WINAPI*)(HANDLE,ULONG_PTR,Range*,ULONG);
                static auto prefetch=reinterpret_cast<Prefetch>(GetProcAddress(GetModuleHandleW(L"kernel32.dll"),"PrefetchVirtualMemory"));
                for(size_t begin=0;begin<v.bytes;begin+=4*1024*1024){
                    if(cancel.load())return;
                    Range range{v.data+begin,std::min(size_t(4*1024*1024),v.bytes-begin)};
                    if(prefetch)prefetch(GetCurrentProcess(),1,&range,0);
                    // A prefetch hint alone does not make the pages resident.
                    // Resolve faults on this worker before entering the region.
                    for(size_t j=0;j<range.bytes;j+=4096)(void)*(volatile const BYTE*)(v.data+begin+j);
                }
                job.ok=true;
            }
            job.after=measure(v);
        }
    } job;
    GammaTasks::Pool worker;
    std::unique_ptr<GammaTasks::Batch> batch;
    GammaStreaming::Motion motion;
    GammaHeadroom pressure;
    ULONGLONG next=0;
    ~Service(){worker.close();}
    void update(const World& w,const Fvector& p,float dt,unsigned now){
        if(batch&&worker.completed()){
            bool success=worker.wait()&&job.ok;
            batch.reset();
            if(success)views[job.id].resident=job.warm;
            Msg("* Gamma CDB: %s %u samples %llu -> %llu ok %d",job.warm?"warm":"cold",job.id,
                (unsigned long long)job.before,(unsigned long long)job.after,int(success));
        }
        motion.step(p.x,p.z,dt);
        if(batch)return;
        const auto timer=GetTickCount64();
        if(timer>=next){
            MEMORYSTATUSEX m{sizeof m};
            if(GlobalMemoryStatusEx(&m))pressure.sample(0,0,m.ullAvailPhys,m.ullAvailPageFile);
            next=timer+500;
        }
        Fvector ahead=p;
        ahead.x+=motion.vx*motion.lead();ahead.z+=motion.vz*motion.lead();
        const auto current=w.region(p);
        const auto nearLinks=w.approach(current,p,ahead,pressure.level?34.f:68.f);
        unsigned pick=capacity,priority=0;
        for(unsigned i=0;i<w.count;++i){
            auto& v=views[i];
            if(!v.owner)continue;
            const auto& box=w.zones[i].bounds;
            auto nearBox=[&](Fvector pos){
                pos.x-=std::clamp(pos.x,box.min.x,box.max.x);
                pos.z-=std::clamp(pos.z,box.min.z,box.max.z);
                float radius=(pressure.level?60.f:125.f)+(v.resident?32.f:0.f);
                return pos.x*pos.x+pos.z*pos.z<radius*radius;
            };
            const bool wanted=i==current||(nearLinks&(1u<<i))||
                (i<Underpass&&current<Underpass&&(nearBox(p)||nearBox(ahead)));
            if(wanted||!v.lastNear)v.lastNear=now;
            if(wanted==v.resident||(!wanted&&now-v.lastNear<(pressure.level?700u:2400u)))continue;
            unsigned rank=wanted?(i==current?3:2):1;
            if(rank>priority){pick=i;priority=rank;}
        }
        if(pick>=capacity)return;
        job=Job{};job.id=pick;job.warm=!views[pick].resident;
        batch=std::make_unique<GammaTasks::Batch>();
        if(!batch->add(Job::run,&job)||!worker.submit(*batch))batch.reset();
    }
};
static std::unique_ptr<Service> service;
static void close(){service.reset();}
}
namespace GammaAtlas {
void streamPhysics(const CDB::MODEL* owner,const Fvector& position,float dt,unsigned now){
    auto* w=current(owner);
    if(!w||w->count!=capacity)return;
    if(!GammaPages::service){
        auto s=std::make_unique<GammaPages::Service>();
        if(!s->worker.open(1))return;
        GammaPages::service=std::move(s);
    }
    GammaPages::service->update(*w,position,dt,now);
}
}
