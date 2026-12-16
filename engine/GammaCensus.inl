#include "GammaCensus.h"
#include <intrin.h>

namespace GammaHeap {
static constexpr size_t capacity=1u<<21;
static Census<capacity> census;
static constexpr unsigned pathCapacity=8192;
static Paths<pathCapacity> paths;
// The optional size is the actual block size reported by _msize, not the
// requested allocation size. Set once before counting starts.
static std::atomic<unsigned> extraSize{0};
static bool captureSize(size_t n){
    return n>=pathThreshold||(n&&n==extraSize.load(std::memory_order_relaxed));
}
static int compare(const void* x,const void* y){
    const auto& a=*static_cast<const Entry*>(x);
    const auto& b=*static_cast<const Entry*>(y);
    if(a.world!=b.world)return a.world<b.world?-1:1;
    if(a.site!=b.site)return reinterpret_cast<uintptr_t>(a.site)<reinterpret_cast<uintptr_t>(b.site)?-1:1;
    return a.bytes==b.bytes?0:(a.bytes<b.bytes?-1:1);
}
static int comparePaths(const void* x,const void* y){
    const int c=compare(x,y);
    if(c)return c;
    return int(static_cast<const Entry*>(x)->path)-int(static_cast<const Entry*>(y)->path);
}
struct Location {
    char path[MAX_PATH]{};
    const char* name="unknown";
    size_t offset=0;
    explicit Location(void* pc){
        HMODULE module=nullptr;
        if(!GetModuleHandleExA(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS|GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
            reinterpret_cast<LPCSTR>(pc),&module))return;
        const auto length=GetModuleFileNameA(module,path,MAX_PATH);
        if(!length||length>=MAX_PATH)return;
        const char* last=strrchr(path,'\\');
        if(last&&last[1]&&!strpbrk(last+1,",\n\r")){
            name=last+1;
            offset=reinterpret_cast<uintptr_t>(pc)-reinterpret_cast<uintptr_t>(module);
        }
    }
};
static bool report(Entry* rows,size_t expected,const Path* traces){
    size_t count=0;
    for(size_t i=0;i<capacity;i++)if(rows[i].ptr)rows[count++]=rows[i];
    if(count!=expected||!count)return false;
    qsort(rows,count,sizeof(Entry),comparePaths);
    auto* out=fopen("gamma-owners.csv","wb");
    if(!out)return false;
    auto* callers=fopen("gamma-callers.csv","wb");
    if(!callers){fclose(out);return false;}
    fputs("group,module,offset,frame,world,bytes,blocks\n",callers);
    size_t groupId=0;
    fputs("world,module,offset,bytes,blocks\n",out);
    for(size_t i=0;i<count;){
        size_t end=i+1;
        while(end<count&&!compare(rows+i,rows+end))++end;
        const auto& e=rows[i];
        const Location site(e.site);
        fprintf(out,"%u,%s,%zu,%zu,%zu\n",e.world,site.name,site.offset,e.bytes,end-i);
        if(captureSize(e.bytes))for(size_t j=i;j<end;){
            size_t stop=j+1;
            while(stop<end&&rows[stop].path==rows[j].path)++stop;
            const auto& path=traces[rows[j].path-1];
            ++groupId;
            for(unsigned k=0;k<Path::depth&&path.frames[k];++k){
                const Location frame(path.frames[k]);
                fprintf(callers,"%zu,%s,%zu,%u,%u,%zu,%zu\n",groupId,frame.name,frame.offset,k,e.world,e.bytes,stop-j);
            }
            j=stop;
        }
        i=end;
    }
    const bool valid=!ferror(out)&&!ferror(callers);
    const int closed=fclose(callers);
    return fclose(out)==0&&closed==0&&valid;
}
}
