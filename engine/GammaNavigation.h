#pragma once
#include "GammaSpawnGraph.h"
#include <unordered_map>
#include <unordered_set>

namespace GammaSpawn {
// View over immutable version-10 level.ai data. Nodes with the same packed
// XZ can belong to different floors. Never infer connectivity from XZ alone.
struct Navigation {
    static constexpr unsigned Missing=0x7fffff, Stride=23;
    Span cells;
    unsigned count=0, rows=0;
    float step=0,scale=0;
    Point origin{};
    unsigned xz(unsigned id) const {return cells.u32(id*Stride+18)&0xffffff;}
    unsigned link(unsigned id,unsigned side) const {
        const unsigned shift=23*side;
        return (cells.u32(id*Stride+shift/8)>>(shift%8))&Missing;
    }
    bool connected(unsigned from,unsigned to) const {
        if(from>=count||to>=count)return false;
        for(unsigned i=0;i<4;++i)if(link(from,i)==to)return true;
        return false;
    }
    Point center(unsigned id) const {
        const unsigned key=xz(id);
        return {origin[0]+step*(key/rows),origin[1]+scale*cells.u16(id*Stride+21),origin[2]+step*(key%rows)};
    }
    Point normal(unsigned id) const {
        unsigned code=cells.u16(id*Stride+16);
        int x=(code>>7)&63,y=code&127;
        if(x+y>=127){x=127-x;y=127-y;}
        int z=126-x-y;
        float k=1.f/std::sqrt(float(x*x+y*y+z*z));
        return {k*(code&0x8000?-x:x),k*(code&0x4000?-y:y),k*(code&0x2000?-z:z)};
    }
    bool load(Span src,const uint8_t* guid) {
        if(!src.p||src.n<56||src.u32(0)!=10||!guid||std::memcmp(src.p+40,guid,16))return false;
        Navigation test;
        test.count=src.u32(4);test.step=src.scalar(8);
        float height=src.scalar(12);
        Point hi;
        if(!test.count||test.count>Missing||src.n!=56ull+Stride*test.count||
           !(test.step>=.01f&&test.step<=100.f)||!(height>0&&height<=1e6f)||
           !src.point(16,test.origin)||!src.point(28,hi))return false;
        for(int i=0;i<3;++i)if(hi[i]<test.origin[i]||std::abs(hi[i])>1e7f||std::abs(test.origin[i])>1e7f)return false;
        test.scale=height/65535.f;
        test.rows=unsigned((hi[2]-test.origin[2])/test.step+.0001f+1.5f);
        const unsigned columns=unsigned((hi[0]-test.origin[0])/test.step+.0001f+1.5f);
        src.skip(56);
        test.cells=src;
        unsigned last=0;
        for(unsigned i=0;i<test.count;++i){
            const auto key=test.xz(i);
            if(key<last||key/test.rows>=columns)return false;
            last=key;
            for(unsigned side=0;side<4;++side){
                const unsigned to=test.link(i,side);
                if(to==Missing)continue;
                if(to>=test.count)return false;
                const auto dst=test.xz(to);
                if(std::abs(int(dst/test.rows)-int(key/test.rows))+
                   std::abs(int(dst%test.rows)-int(key%test.rows))!=1)return false;
            }
        }
        *this=test;
        return true;
    }
    int nearest(const Point& p,int radius,float maxHeight) const {
        if(!count||radius<0||radius>32||!(maxHeight>=0&&maxHeight<1e6f))return -1;
        for(float v:p)if(!(std::abs(v)<1e7f))return -1;
        const int cx=int(std::round((p[0]-origin[0])/step)),cz=int(std::round((p[2]-origin[2])/step));
        if(cx< -radius||cz< -radius||cz>=int(rows)+radius)return -1;
        float best=std::numeric_limits<float>::infinity();
        int result=-1;
        for(int x=std::max(0,cx-radius);x<=cx+radius;++x){
            const uint64_t base=uint64_t(x)*rows;
            const auto low=base+std::max(0,cz-radius), high=base+std::min(int(rows)-1,cz+radius);
            unsigned a=0,b=count;
            while(a<b){
                unsigned mid=(a+b)/2;
                if(xz(mid)<low)a=mid+1;else b=mid;
            }
            for(;a<count&&xz(a)<=high;++a){
                const Point c=center(a);
                const float dy=c[1]-p[1];
                if(std::abs(dy)>maxHeight)continue;
                const float dx=c[0]-p[0],dz=c[2]-p[2],d=dx*dx+dy*dy+dz*dz;
                if(d<best){best=d;result=int(a);}
            }
        }
        return result;
    }
    // Directed A*. Each legal edge advances exactly one horizontal cell.
    // The Euclidean cost includes height. Manhattan XZ is a lower bound.
    std::vector<unsigned> route(unsigned start,unsigned goal,const std::unordered_set<unsigned>& closed,
                                unsigned budget,unsigned& visited) const {
        visited=0;
        if(start>=count||goal>=count||closed.count(start)||closed.count(goal)||!budget||budget>262144)return {};
        const unsigned target=xz(goal);
        auto estimate=[&](unsigned id){
            const unsigned key=xz(id);
            return double(step)*(std::abs(int(target/rows)-int(key/rows))+std::abs(int(target%rows)-int(key%rows)));
        };
        struct Score { double cost; unsigned previous; };
        struct Visit {
            unsigned id; double distance,sum;
            bool operator<(const Visit& b)const{
                if(sum!=b.sum)return sum>b.sum;
                if(distance!=b.distance)return distance<b.distance;
                return id>b.id;
            }
        };
        std::unordered_map<unsigned,Score> best;
        best.reserve(std::min(1024u,budget));
        std::priority_queue<Visit> open;
        open.push({start,0,estimate(start)});
        best[start]={0,start};
        while(!open.empty()&&visited<budget){
            Visit v=open.top();open.pop();
            if(v.distance>best.at(v.id).cost)continue;
            ++visited;
            if(v.id==goal){
                std::vector<unsigned> path;
                for(unsigned k=goal;;k=best.at(k).previous){
                    path.push_back(k);
                    if(k==start)break;
                }
                std::reverse(path.begin(),path.end());
                return path;
            }
            const float height=center(v.id)[1];
            for(unsigned side=0;side<4;++side){
                const unsigned next=link(v.id,side);
                if(next==Missing||closed.count(next))continue;
                const double rise=double(center(next)[1])-height;
                const double d=v.distance+std::sqrt(double(step)*step+rise*rise);
                const auto it=best.find(next);
                if(it!=best.end()&&it->second.cost<=d)continue;
                best[next]={d,v.id};
                open.push({next,d,d+estimate(next)});
            }
        }
        return {};
    }
};
}
