#pragma once
#include <atomic>
#include <condition_variable>
#include <cstdint>
#include <mutex>
#include <thread>

// One owner controls a pool. A submitted batch and all its inputs must live
// until wait() or close() returns. Only cancel() may be called concurrently.
namespace GammaTasks {
class Batch {
    friend class Pool;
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

class Pool {
    std::thread threads[Batch::limit];
    std::mutex guard;
    std::condition_variable ready,finished;
    Batch* current=nullptr;
    unsigned workers=0,remaining=0;
    std::uint64_t generation=0;
    bool openWorld=false,stopping=false;

    void worker(){
        std::uint64_t seen=0;
        std::unique_lock<std::mutex> lock(guard);
        for(;;){
            ready.wait(lock,[&]{return stopping||seen!=generation;});
            if(stopping)return;
            seen=generation;
            auto& batch=*current;
            lock.unlock();
            batch.consume();
            lock.lock();
            if(!--remaining)finished.notify_one();
        }
    }
public:
    ~Pool(){close();}
    bool open(unsigned count){
        if(openWorld||count>Batch::limit)return false;
        openWorld=true;
        stopping=false;
        generation=0;
        try{
            for(;workers<count;++workers)threads[workers]=std::thread([this]{worker();});
        }catch(...){close();return false;}
        return true;
    }
    unsigned size()const{return workers;}
    bool submit(Batch& batch){
        std::unique_lock<std::mutex> lock(guard);
        if(!openWorld||current||batch.started)return false;
        batch.started=true;
        current=&batch;
        remaining=workers;
        ++generation;
        lock.unlock();
        if(workers)ready.notify_all();
        else batch.consume();
        return true;
    }
    // The submitting thread can continue rendering the last complete
    // cover while a new batch is running. wait() still consumes the batch.
    bool completed(){
        std::lock_guard<std::mutex> lock(guard);
        return current&&!remaining;
    }
    bool wait(){
        std::unique_lock<std::mutex> lock(guard);
        if(!current)return false;
        finished.wait(lock,[&]{return !remaining;});
        auto& batch=*current;
        current=nullptr;
        return !batch.cancelled.load()&&batch.done==batch.submitted;
    }
    bool run(Batch& batch){return submit(batch)&&wait();}
    void close(){
        if(!openWorld)return;
        if(current){
            current->cancel();
            wait();
        }
        {
            std::lock_guard<std::mutex> lock(guard);
            stopping=true;
        }
        ready.notify_all();
        while(workers)threads[--workers].join();
        openWorld=false;
    }
};
}
