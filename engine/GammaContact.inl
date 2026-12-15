#include "GammaContact.h"
#include <mutex>

namespace GammaContact {
static std::mutex guard;
static const CDB::MODEL* world=nullptr;
static Frame current;
static Hits contacts;
Hits publish(const CDB::MODEL* owner,const Frame& frame){
    std::lock_guard<std::mutex> lock(guard);
    Hits previous=world==owner?contacts:Hits{};
    current=frame;
    world=owner;
    contacts=Hits{};
    return previous;
}
void clear(const CDB::MODEL* owner){
    std::lock_guard<std::mutex> lock(guard);
    if(owner!=world)return;
    world=nullptr;current.count=0;contacts=Hits{};
}
bool snapshot(const CDB::MODEL* owner,Frame& out){
    std::lock_guard<std::mutex> lock(guard);
    if(owner!=world||!current.count)return false;
    out=current;
    return true;
}
void record(const CDB::MODEL* owner,u64 id,float depth){
    std::lock_guard<std::mutex> lock(guard);
    if(owner!=world)return;
    if(depth>contacts.deepest){contacts.id=id;contacts.deepest=depth;}
    ++contacts.count;
}
}
