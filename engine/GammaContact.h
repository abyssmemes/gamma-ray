#pragma once
#include "xrCDB.h"

namespace GammaContact {
// One courier and up to 16 nearby humans. No server or renderer pointers.
constexpr unsigned limit=17;
constexpr float radius=.34f,height=1.75f;
struct Person {
    u64 id;
    Fvector feet;
};
struct Frame {
    unsigned count=0;
    Person people[limit]{};
    void add(u64 id,const Fvector& feet){
        if(count<limit)people[count++]={id,feet};
    }
};
struct Hits {
    u64 id=0;
    unsigned count=0;
    float deepest=0;
};
XRCDB_API Hits publish(const CDB::MODEL* owner,const Frame& frame);
XRCDB_API void clear(const CDB::MODEL* owner);
XRCDB_API bool snapshot(const CDB::MODEL* owner,Frame& out);
XRCDB_API void record(const CDB::MODEL* owner,u64 id,float depth);
}
