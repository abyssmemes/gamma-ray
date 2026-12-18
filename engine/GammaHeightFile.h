#pragma once
#include "GammaHorizon.h"
#include "GammaBudget.h"
#include <cstdio>
#include <cstring>
#include <mutex>
#include <memory>
#include <stdexcept>

// GRH1 stores a breadth-first pyramid, 32 cells per tile plus a two-sample
// halo. A worker reads one contiguous block; the draw thread never seeks.
namespace GammaHorizon {
class HeightFile {
    FILE* file=nullptr;
    unsigned count=0;
    float scale=0,base=0;
    std::mutex guard;
    static constexpr int width=side+4;
    using Block=std::array<std::uint16_t,width*width>;
    struct Entry {unsigned tag=0;Block block;};
    std::unique_ptr<Entry[]> cache;
    unsigned capacity=0;
    // GRH2 uses the same page IDs and halo as GRH1. Entry zero is flat ground,
    // positive entries are 1-based offsets of float pages, shared by render and physics.
    static constexpr unsigned divisions=extent/leaf;
    static constexpr unsigned entries=(4*divisions*divisions-1)/3;
    using Index=std::array<uint32_t,entries>;
    using Heights=std::array<float,width*width>;
    std::unique_ptr<Index> index;
    bool painted=false;
    unsigned layerCount=0;
    static constexpr long layerStart=16+sizeof(Index)+4;
    long firstPage=16+sizeof(Index);
    long strideBytes=sizeof(Heights);
    void openSparse(uint32_t samples,uint32_t stride,uint32_t used,GammaMemory::Owner& budget){
        if(painted){
            if(fseek(file,layerStart-4,SEEK_SET)||fread(&layerCount,4,1,file)!=1||layerCount>32)
                throw std::runtime_error("Invalid GRH3 palette");
            firstPage=layerStart+layerCount*(sizeof(Layer)+4);
            strideBytes+=32+sizeof(Page::paint);
        }
        const size_t bytes=firstPage+size_t(used)*strideBytes;
        if(samples!=extent/cell+1||stride!=width||used>entries||
           fseek(file,0,SEEK_END)||ftell(file)!=long(bytes)||fseek(file,16,SEEK_SET))
            throw std::runtime_error("Invalid GRH2 dimensions");
        const GammaMemory::Amount cost{sizeof(Index),0};
        if(!budget.ensure(cost))throw std::runtime_error("terrain index limit");
        auto data=std::make_unique<Index>();
        if(fread(data.get(),sizeof(Index),1,file)!=1)throw std::runtime_error("Invalid GRH2 index");
        unsigned seen=0;
        for(auto offset:*data)if(offset&&offset!=++seen)throw std::runtime_error("Invalid GRH2 page ID");
        if(seen!=used||!budget.commit(cost))throw std::runtime_error("Invalid GRH2 page count");
        index=std::move(data);
    }
    void sparse(Tile tile,Page& page,bool render){
        const unsigned n=extent/tile.size;
        const unsigned id=(n*n-1)/3+(tile.z+halfExtent)/tile.size*n+(tile.x+halfExtent)/tile.size;
        const auto entry=(*index)[id];
        Heights values;
        {
            std::lock_guard<std::mutex> lock(guard);
            if(render)++requests;
            if(entry){
                const long pos=firstPage+(entry-1)*strideBytes+(painted?32:0);
                if(fseek(file,pos,SEEK_SET)||fread(values.data(),sizeof(Heights),1,file)!=1)
                    throw std::runtime_error("Invalid terrain height page");
                if(painted&&render&&fread(page.paint.data(),sizeof(page.paint),1,file)!=1)
                    throw std::runtime_error("Invalid GRH3 paint page");
                if(render)++reads;
            }
        }
        if(!entry){page={};return;}
        const int step=tile.size/cells;
        page.fill(tile,[&](int x,int z){
            const float h=values[((z-tile.z)/step+2)*width+(x-tile.x)/step+2];
            if(!std::isfinite(h)||std::abs(h)>10000)throw std::runtime_error("Invalid GRH2 height");
            return h;
        });
    }
public:
    static constexpr unsigned layerSide=128;
    using Layer=std::array<uint32_t,layerSide*layerSide>;
    bool hasPaint()const{return painted;}
    unsigned layers()const{return layerCount;}
    float readLayer(unsigned i,Layer& pixels){
        float uv=0;
        if(i>=layerCount||fseek(file,layerStart+i*(sizeof(Layer)+4),SEEK_SET)||fread(&uv,4,1,file)!=1||
           !(uv>0&&uv<=1024)||fread(pixels.data(),sizeof(Layer),1,file)!=1)
            throw std::runtime_error("Invalid GRH3 layer");
        return uv;
    }
    static constexpr unsigned cacheLimit=128;
    unsigned reads=0,requests=0;
    std::array<unsigned,2> ioCounts(){std::lock_guard<std::mutex> lock(guard);return {reads,requests};}
    size_t cacheBytes()const{return capacity*sizeof(Entry)+(index?sizeof(Index):0);}
    ~HeightFile(){if(file)fclose(file);}
    void open(const wchar_t* path,GammaMemory::Owner& budget){
        if(!path)return;
        struct Header {char magic[4];unsigned samples;float scale,base;} h{};
        static_assert(sizeof(h)==16);
        if(_wfopen_s(&file,path,L"rb")||fread(&h,sizeof h,1,file)!=1)
            throw std::runtime_error("Missing terrain header");
        painted=!std::memcmp(h.magic,"GRH3",4);
        if(painted||!std::memcmp(h.magic,"GRH2",4)){
            uint32_t fields[4];
            std::memcpy(fields,&h,16);
            return openSparse(h.samples,fields[2],fields[3],budget);
        }
        if(std::memcmp(h.magic,"GRH1",4)||h.samples<33||h.samples>8193||(h.samples-1)%cells||
           !(h.scale>0&&h.base>=-10000&&h.base+65535.0*h.scale<=10000.01))
            throw std::runtime_error("Invalid GRH1 header");
        count=(h.samples-1)/cells;
        const size_t total=(4*count*count-1)/3;
        if((count&(count-1))||fseek(file,0,SEEK_END)||ftell(file)!=long(16+total*sizeof(Block)))
            throw std::runtime_error("Invalid GRH1 length");
        scale=h.scale;base=h.base;
        // A low-resolution source may feed many finer render tiles.
        // A native 8193-square source maps one-to-one and needs no cache.
        if(count<unsigned(extent/leaf)){
            capacity=std::min(unsigned(total),cacheLimit);
            const GammaMemory::Amount bytes{cacheBytes(),0};
            if(!budget.ensure(bytes))throw std::runtime_error("terrain cache limit");
            cache=std::make_unique<Entry[]>(capacity);
            if(!budget.commit(bytes))throw std::runtime_error("terrain cache reservation");
        }
    }
    void retire(GammaMemory::Owner& budget){
        if(index){budget.release({sizeof(Index),0});index.reset();}
        if(!cache)return;
        cache.reset();
        budget.release({cacheBytes(),0});
        capacity=0;
    }
    void fill(Tile tile,Page& page,bool render=true){
        if(index)return sparse(tile,page,render);
        if(!file){page.fill(tile,Range{});return;}
        const unsigned n=std::min(count,unsigned(extent/tile.size));
        const int size=extent/int(n),step=size/cells;
        const int tx=(tile.x+halfExtent)/size,tz=(tile.z+halfExtent)/size;
        const unsigned id=(n*n-1)/3+tz*n+tx;
        Block block;
        {
            std::lock_guard<std::mutex> lock(guard);
            if(render)++requests;
            Entry* entry=capacity?&cache[id%capacity]:nullptr;
            if(entry&&entry->tag==id+1)block=entry->block;
            else{
                if(fseek(file,long(16+id*sizeof(Block)),SEEK_SET)||fread(block.data(),sizeof(Block),1,file)!=1)
                    throw std::runtime_error("Invalid terrain page");
                if(render)++reads;
                if(entry){entry->tag=id+1;entry->block=block;}
            }
        }
        auto point=[&](int x,int z){
            const int i=(x+halfExtent-tx*size)/step+2,j=(z+halfExtent-tz*size)/step+2;
            return base+scale*block[j*width+i];
        };
        page.fill(tile,[&](int x,int z){
            return step==tile.size/cells?point(x,z):surface(point,x,z,step);
        });
    }
};
}
