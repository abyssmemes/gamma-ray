#pragma once
#include <atomic>
#include <condition_variable>
#include <cstdint>
#include <mutex>
#include <thread>

// A single fork/join batch. The submitting thread owns the jobs and their
// inputs until run() returns. Only cancel() is safe during run().
namespace GammaTasks {
class Batch {
public:
    using Mask=std::uint32_t;
    using Action=void (*)(void*,const std::atomic<bool>&);
    static constexpr unsigned capacity=32,limit=8;
    static unsigned automatic(){
        const unsigned n=std::thread::hardware_concurrency();
        return n<=2?0:(n-2>limit?limit:n-2);
    }
    Mask add(Action action,void* data,Mask needs=0,unsigned priority=0){
        if(!action||started||size==capacity||(needs&~submitted))return 0;
        const Mask bit=Mask(1)<<size;
        jobs[size++]={action,data,needs,priority};
        submitted|=bit;
        return bit;
    }
    void cancel(){
        std::lock_guard<std::mutex> lock(guard);
        cancelled.store(true);
        changed.notify_all();
    }
    bool run(unsigned workers){
        if(started||workers>limit)return false;
        started=true;
        if(!workers)consume();
        else{
            std::thread pool[limit];
            try{
                for(unsigned i=0;i<workers&&i<size;++i)pool[i]=std::thread([this]{consume();});
            }catch(...){cancel();}
            for(auto& t:pool)if(t.joinable())t.join();
        }
        return !cancelled.load()&&done==submitted;
    }
private:
    struct Job {Action action;void* data;Mask needs;unsigned priority;};
    Job jobs[capacity]{};
    unsigned size=0;
    Mask submitted=0,claimed=0,done=0;
    bool started=false;
    std::atomic<bool> cancelled{false};
    std::mutex guard;
    std::condition_variable changed;

    void consume(){
        std::unique_lock<std::mutex> lock(guard);
        while(!cancelled.load()&&done!=submitted){
            unsigned next=size;
            for(unsigned i=0;i<size;++i){
                if((claimed&(Mask(1)<<i))||(jobs[i].needs&~done))continue;
                if(next==size||jobs[i].priority>jobs[next].priority)next=i;
            }
            if(next==size){changed.wait(lock);continue;}
            const Mask bit=Mask(1)<<next;
            claimed|=bit;
            lock.unlock();
            try{jobs[next].action(jobs[next].data,cancelled);}
            catch(...){cancel();return;}
            lock.lock();
            done|=bit;
            changed.notify_all();
        }
    }
};
}
