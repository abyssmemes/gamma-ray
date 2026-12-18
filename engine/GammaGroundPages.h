#pragma once
#include "GammaHorizon.h"
#include "GammaBatch.h"
#include <memory>
#include <limits>
#include <stdexcept>

namespace GammaHorizon {
// One CPU queue, no draw slot or GPU fence. Keep the last complete window
// as a fallback while replacing missing pages. A single worker reuses its
// local conversion buffer. Nothing on the render thread reads the file.
template<class Source> class GroundPages {
    struct Block { Tile tile{}; float y[side*side]; };
    using Window=std::array<Block,9>;
    struct Transfer {
        Source* source;
        Block* dest;
        static void read(void* ptr,const std::atomic<bool>& stop){
            auto& job=*static_cast<Transfer*>(ptr);
            if(stop.load())return;
            Page page;
            job.source->fill(job.dest->tile,page,false);
            for(unsigned i=0;i<side*side;++i)job.dest->y[i]=page.points[i].height;
        }
    };
    std::unique_ptr<Window> front,back;
    std::array<Transfer,9> reads;
    std::unique_ptr<GammaTasks::Batch> batch;
    GammaTasks::Pool worker;
    Tile center{},pending{};
    static const Block* find(const Window& window,Tile t){
        for(const auto& v:window)if(v.tile==t)return &v;
        return nullptr;
    }
    static Tile key(double x,double z){
        return {int(std::floor(x/leaf))*leaf,int(std::floor(z/leaf))*leaf,leaf};
    }
public:
    static constexpr size_t bytes=2*sizeof(Window)+sizeof(GammaTasks::Batch);
    void open(){
        if(!worker.open(1))throw std::runtime_error("ground reader");
    }
    void close(){worker.close();batch.reset();front.reset();back.reset();center={};}
    bool retire(){
        if(batch&&!worker.completed())return false;
        if(batch){worker.wait();batch.reset();}
        front.reset();back.reset();center={};return true;
    }
    // Publish only completed windows. Row order is Godot +Z (Horizon -Z).
    // The outermost vertex belongs to the last tile, not the next window.
    bool grid(Tile& seen,float* out)const{
        if(!front||center==seen)return false;
        constexpr unsigned width=3*cells+1;
        std::fill_n(out,width*width,std::numeric_limits<float>::quiet_NaN());
        for(const auto& b:*front){
            if(!b.tile.size)continue;
            const int x=(b.tile.x-center.x+leaf)/cell;
            const int z=(b.tile.z-center.z+leaf)/cell;
            for(int j=0;j<side;++j)
                std::copy_n(b.y+j*side,side,out+(width-1-z-j)*width+x);
        }
        seen=center;
        return true;
    }
    bool lookup(double x,double z,float& y)const{
        if(!front)return false;
        auto t=key(x,z);
        auto b=find(*front,t);
        if(!b)return false;
        y=surface([&](int a,int c){return b->y[((c-t.z)/cell)*side+(a-t.x)/cell];},x,z);
        return true;
    }
    void update(Source& source,double x,double z){
        auto goal=key(x,z);
        if(batch){
            if(!worker.completed())return;
            if(!worker.wait())throw std::runtime_error("collision page read");
            batch.reset();
            if(std::abs(pending.x-goal.x)<=leaf&&std::abs(pending.z-goal.z)<=leaf){
                front.swap(back);center=pending;
            }
        }
        if(goal==center)return;
        if(!back)back=std::make_unique<Window>();
        batch=std::make_unique<GammaTasks::Batch>();
        unsigned k=0;
        for(int j=-1;j<=1;++j)for(int i=-1;i<=1;++i){
            auto& b=(*back)[k++];
            Tile t{goal.x+i*leaf,goal.z+j*leaf,leaf};
            if(t.x< -halfExtent||t.z< -halfExtent||t.x>=halfExtent||t.z>=halfExtent){b.tile={};continue;}
            if(auto old=front?find(*front,t):nullptr){b=*old;continue;}
            b.tile=t;
            auto& job=reads[k-1];job={&source,&b};
            if(!batch->add(Transfer::read,&job))throw std::runtime_error("collision batch");
        }
        pending=goal;
        if(!worker.submit(*batch))throw std::runtime_error("collision submission");
    }
};
}
