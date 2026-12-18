#pragma once
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <limits>
#include <functional>
#include <queue>
#include <string>
#include <vector>

namespace GammaSpawn {
using Point=std::array<float,3>;
struct Span {
    const uint8_t* p=nullptr;
    size_t n=0;
    unsigned u16(size_t i) const { return p[i]|(unsigned(p[i+1])<<8); }
    unsigned u32(size_t i) const { return u16(i)|(u16(i+2)<<16); }
    float scalar(size_t i) const { float x; std::memcpy(&x,p+i,4);return x; }
    bool point(size_t i,Point& v) const {
        v={scalar(i),scalar(i+4),scalar(i+8)};
        return std::isfinite(v[0])&&std::isfinite(v[1])&&std::isfinite(v[2]);
    }
    void skip(size_t k){p+=k;n-=k;}
    bool text(std::string& s) {
        const auto* end=static_cast<const uint8_t*>(std::memchr(p,0,std::min<size_t>(n,256)));
        if(!end)return false;
        s.assign(reinterpret_cast<const char*>(p),size_t(end-p));
        skip(s.size()+1);
        return true;
    }
    bool next(unsigned& id,Span& data) {
        if(n<8)return false;
        id=u32(0);
        unsigned size=u32(4);
        if(size>n-8)return false;
        data={p+8,size};skip(8+size);
        return true;
    }
    template<size_t N> bool split(Span (&parts)[N]) const {
        Span stream=*this,part;
        unsigned id;
        while(stream.n){
            if(!stream.next(id,part))return false;
            if(id<N){
                if(parts[id].p)return false;
                parts[id]=part;
            }
        }
        for(auto& item:parts)if(!item.p)return false;
        return true;
    }
};

struct Vertex {
    Point local,global;
    unsigned region,node,first,count,terrain;
};
struct Edge { unsigned target; float metres; };
struct Spawn {
    std::string section,name;
    Point position,angles;
    unsigned graph,node,flags,story;
    float distance;
    unsigned version;
    std::vector<uint8_t> specific;
};
struct ItemState {
    float condition=1.f;
    unsigned rounds=0,ammo=0,addons=0;
    std::string visual;
    std::vector<std::string> upgrades;

    // CSE_ALifeDynamicObjectVisual then CSE_ALifeInventoryItem. The
    // concrete packet layout is selected by the matching LTX definition.
    bool read(const Spawn& s,bool weapon,bool ammunition){
        Span data{s.specific.data(),s.specific.size()};
        if(!data.n||!data.text(visual)||data.n<5)return false;
        condition=data.scalar(1);
        if(!(condition>=0.f&&condition<=1.f))return false;
        data.skip(5);
        if(s.version>123){
            if(data.n<4)return false;
            unsigned count=data.u32(0);
            if(count>256)return false;
            data.skip(4);
            upgrades.resize(count);
            for(auto& entry:upgrades)if(!data.text(entry))return false;
        }
        if(weapon){
            if(data.n<7)return false;
            rounds=data.u16(2);
            addons=data.p[5];ammo=data.p[6];
        }else if(ammunition){
            if(data.n<2)return false;
            rounds=data.u16(0);
        }
        return true;
    }
};
struct Graph {
    std::array<std::string,256> regions{};
    std::array<std::array<uint8_t,16>,256> region_guids{};
    std::vector<Vertex> vertices;
    std::vector<Edge> edges;
    std::vector<Spawn> spawns;
    std::array<uint8_t,16> guid{};

    // Version 10 game graph. Offsets refer to the start of the packed vertex array.
    bool graph_data(Span in,Span header) {
        if(in.n<28||in.p[0]!=10||std::memcmp(in.p+11,header.p+20,16))return false;
        unsigned nv=in.u16(1),ne=in.u32(3),np=in.u32(7),nr=in.p[27];
        if(!nv||!nr||nr!=header.u32(40)||ne>nv*255)return false;
        in.skip(28);
        for(unsigned i=0;i<nr;++i){
            std::string name,section;
            Point offset;
            if(!in.text(name)||name.empty()||in.n<13||!in.point(0,offset))return false;
            unsigned id=in.p[12];
            if(!regions[id].empty())return false;
            regions[id]=name;
            in.skip(13);
            if(!in.text(section)||in.n<16)return false;
            std::memcpy(region_guids[id].data(),in.p,16);
            in.skip(16);
        }
        const size_t vbytes=42ull*nv,ebytes=6ull*ne;
        if(vbytes+ebytes+20ull*np>in.n)return false;
        vertices.resize(nv);
        for(unsigned i=0;i<nv;++i){
            auto& v=vertices[i];
            Span row{in.p+42*i,42};
            if(!row.point(0,v.local)||!row.point(12,v.global))return false;
            v.region=row.p[24];v.node=row.u32(24)>>8;v.terrain=row.u32(28);
            unsigned offset=row.u32(32);
            v.count=row.p[40];
            if(regions[v.region].empty()||offset<vbytes||(offset-vbytes)%6||
               offset+6ull*v.count>vbytes+ebytes)return false;
            v.first=unsigned((offset-vbytes)/6);
        }
        in.skip(vbytes);
        edges.resize(ne);
        for(auto& edge:edges){
            edge={in.u16(0),in.scalar(2)};
            if(edge.target>=nv||!std::isfinite(edge.metres)||edge.metres<0)return false;
            in.skip(6);
        }
        return true;
    }
    // Common CSE_Abstract and CSE_ALifeObject fields only. The class-specific
    // remainder, script data and update packet are not executed during import.
    bool spawn_data(Span in,unsigned count) {
        Span chunks[2];
        if(!count||count>65535||!in.split(chunks)||chunks[0].n!=4||chunks[0].u32(0)!=count)return false;
        spawns.resize(count);
        auto list=chunks[1];
        for(unsigned i=0;i<count;++i){
            unsigned index;
            Span row,fields[2],packets[1];
            if(!list.next(index,row)||!row.split(fields)||fields[0].n!=2||!fields[1].split(packets))return false;
            unsigned id=fields[0].u16(0);
            if(id>=count||!spawns[id].section.empty())return false;
            auto& s=spawns[id];
            auto packet=packets[0];
            if(packet.n<4||packet.u16(0)!=packet.n-2||packet.u16(2)!=1)return false;
            packet.skip(4);
            if(!packet.text(s.section)||s.section.empty()||!packet.text(s.name)||packet.n<44||
               !packet.point(2,s.position)||!packet.point(14,s.angles)||!(packet.u16(34)&32))return false;
            unsigned version=packet.u16(36),extra=packet.u16(42);
            if(version<121||version>130||packet.n<48+extra)return false;
            packet.skip(44+extra);
            if(packet.u16(0)!=id||packet.u16(2)!=packet.n-2||packet.n<31)return false;
            packet.skip(4);
            s.graph=packet.u16(0);s.distance=packet.scalar(2);
            s.node=packet.u32(10);s.flags=packet.u32(14);
            if(s.graph>=vertices.size()||!std::isfinite(s.distance))return false;
            packet.skip(18);
            auto* end=static_cast<const uint8_t*>(std::memchr(packet.p,0,packet.n-8));
            if(!end)return false;
            s.story=packet.u32(size_t(end-packet.p)+1);
            s.version=version;
            s.specific.assign(end+9,packet.p+packet.n);
        }
        return !list.n;
    }
    double cost(unsigned from,unsigned to) const {
        if(from>=vertices.size()||to>=vertices.size())return -1;
        const auto& v=vertices[from];
        double best=-1;
        for(unsigned k=v.first;k<v.first+v.count;++k)
            if(edges[k].target==to&&(best<0||edges[k].metres<best))best=edges[k].metres;
        return best;
    }
    // Cross-level edge costs are authored and can be smaller than the
    // Euclidean distance. Never infer a heuristic from the atlas offsets.
    std::vector<int> route(unsigned start,unsigned goal,const std::vector<bool>& blocked) const {
        if(start>=vertices.size()||goal>=vertices.size()||blocked.size()!=vertices.size()||
           blocked[start]||blocked[goal])return {};
        using Visit=std::pair<double,unsigned>;
        std::priority_queue<Visit,std::vector<Visit>,std::greater<Visit>> queue;
        std::vector<double> best(vertices.size(),std::numeric_limits<double>::infinity());
        std::vector<unsigned> previous(vertices.size());
        best[start]=0;
        queue.emplace(0,start);
        while(!queue.empty()){
            auto visit=queue.top();queue.pop();
            unsigned at=visit.second;
            if(visit.first>best[at])continue;
            if(at==goal){
                std::vector<int> path;
                for(;;){
                    path.push_back(at);
                    if(at==start)break;
                    at=previous[at];
                }
                std::reverse(path.begin(),path.end());
                return path;
            }
            const auto& v=vertices[at];
            for(unsigned i=v.first;i<v.first+v.count;++i){
                const auto& edge=edges[i];
                double cost=visit.first+edge.metres;
                if(blocked[edge.target]||cost>=best[edge.target])continue;
                best[edge.target]=cost;
                previous[edge.target]=at;
                queue.emplace(cost,edge.target);
            }
        }
        return {};
    }
    bool load(Span source) {
        Span chunks[5];
        if(!source.p||source.n>(256u<<20)||!source.split(chunks)||chunks[0].n!=44||chunks[0].u32(0)!=10)return false;
        Graph next;
        if(!next.graph_data(chunks[4],chunks[0])||!next.spawn_data(chunks[1],chunks[0].u32(36)))return false;
        std::memcpy(next.guid.data(),chunks[0].p+4,16);
        *this=std::move(next);
        return true;
    }
};
}
