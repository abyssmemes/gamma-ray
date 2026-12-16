#include "GammaCensus.h"
#include <intrin.h>

namespace GammaHeap {
static constexpr size_t capacity=1u<<21;
static Census<capacity> census;
static int compare(const void* x,const void* y){
    const auto& a=*static_cast<const Entry*>(x);
    const auto& b=*static_cast<const Entry*>(y);
    if(a.world!=b.world)return a.world<b.world?-1:1;
    if(a.site!=b.site)return reinterpret_cast<uintptr_t>(a.site)<reinterpret_cast<uintptr_t>(b.site)?-1:1;
    return a.bytes==b.bytes?0:(a.bytes<b.bytes?-1:1);
}
static bool report(Entry* rows,size_t expected){
    size_t count=0;
    for(size_t i=0;i<capacity;i++)if(rows[i].ptr)rows[count++]=rows[i];
    if(count!=expected||!count)return false;
    qsort(rows,count,sizeof(Entry),compare);
    auto* out=fopen("gamma-owners.csv","wb");
    if(!out)return false;
    fputs("world,module,offset,bytes,blocks\n",out);
    for(size_t i=0;i<count;){
        size_t end=i+1;
        while(end<count&&!compare(rows+i,rows+end))++end;
        const auto& e=rows[i];
        HMODULE module=nullptr;
        char path[MAX_PATH]{};
        const char* name="unknown";
        size_t offset=0;
        if(GetModuleHandleExA(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS|GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
            reinterpret_cast<LPCSTR>(e.site),&module)&&GetModuleFileNameA(module,path,MAX_PATH)<MAX_PATH){
            const char* last=strrchr(path,'\\');
            if(last&&last[1]&&!strpbrk(last+1,",\n\r")){
                name=last+1;
                offset=reinterpret_cast<uintptr_t>(e.site)-reinterpret_cast<uintptr_t>(module);
            }
        }
        fprintf(out,"%u,%s,%zu,%zu,%zu\n",e.world,name,offset,e.bytes,end-i);
        i=end;
    }
    const bool valid=!ferror(out);
    return fclose(out)==0&&valid;
}
}
