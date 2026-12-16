#pragma once
#include "xrScripts.h"

namespace GammaBindTrace {
SCRIPT_API bool beginBatch(unsigned tick);
SCRIPT_API void endBatch();
SCRIPT_API void enterBinder();
SCRIPT_API void leaveBinder();

struct Batch {
    bool owner;
    explicit Batch(unsigned tick):owner(beginBatch(tick)){}
    ~Batch(){if(owner)endBatch();}
};
struct Binder {
    Binder(){enterBinder();}
    ~Binder(){leaveBinder();}
};

#ifdef XR_SCRIPTS
struct Cost {
    const void* key=nullptr;
    char name[128]{};
    unsigned calls=0;
    long long total=0,selection=0,peak=0;
};
struct State {
    static constexpr unsigned capacity=512;
    Cost table[capacity]{};
    unsigned tick=0,binders=0,depth=0,calls=0,lost=0;
    bool inside=false;
    Cost* find(const void* key,const char* owner,const char* name){
        size_t i=(reinterpret_cast<size_t>(key)>>3)%capacity;
        for(unsigned n=0;n<capacity;++n,i=(i+1)%capacity){
            Cost& cost=table[i];
            if(cost.key==key)return &cost;
            if(cost.key)continue;
            cost.key=key;
            _snprintf_s(cost.name,sizeof(cost.name),_TRUNCATE,"%s.%s",owner,name);
            return &cost;
        }
        ++lost;
        return nullptr;
    }
};
extern thread_local State* active;
inline long long counter(){
    LARGE_INTEGER time;
    QueryPerformanceCounter(&time);
    return time.QuadPart;
}
// Own only the outer dispatch. A handler calling Lua recursively keeps
// the inner calls charged to itself, never to both rows.
struct Call {
    Cost* cost=nullptr;
    long long start=0,selected=0;
    Call(const void* key,const char* owner,const char* name){
        if(!active||!active->depth||active->inside)return;
        cost=active->find(key,owner,name);
        if(!cost)return;
        active->inside=true;
        start=counter();
    }
    void invoke(){if(cost)selected=counter();}
    ~Call(){
        if(!cost)return;
        const auto duration=counter()-start;
        ++cost->calls;
        ++active->calls;
        cost->total+=duration;
        if(selected)cost->selection+=selected-start;
        if(duration>cost->peak)cost->peak=duration;
        active->inside=false;
    }
};
#endif
}
