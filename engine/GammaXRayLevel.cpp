// X-Ray hdrCFORM v4 + CDB::TRI_DEPRECATED, same layout as GammaAtlas.inl.
// Index the original file once. Keep triangle IDs stable across overlapping windows.
#define NOMINMAX
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include "GammaXRayLevel.h"
#include <algorithm>
#include <array>
#include <cmath>
#include <memory>
#include <unordered_map>
#include <vector>

namespace GammaCore {
namespace {
struct Vertex { float x,y,z; };
struct Header { uint32_t version,vertices,faces; Vertex lo,hi; };
struct Triangle { uint32_t indices[3],flags; };
static_assert(sizeof(Header)==36 && sizeof(Triangle)==16 && sizeof(Vertex)==12);
int cell(float x) { return int(std::floor(x/32.f)); }
uint64_t key(int x,int z) { return uint64_t(uint32_t(z))<<32 | uint32_t(x); }
struct Bounds {
    int x0,x1,z0,z1;
    Bounds(Vertex a,Vertex b,Vertex c):
        x0(cell(std::min({a.x,b.x,c.x}))),x1(cell(std::max({a.x,b.x,c.x}))),
        z0(cell(-std::max({a.z,b.z,c.z}))),z1(cell(-std::min({a.z,b.z,c.z}))){}
};
}
struct Level {
    HANDLE file=INVALID_HANDLE_VALUE,mapping=nullptr;
    const Header* header=nullptr;
    const Vertex* points=nullptr;
    const Triangle* faces=nullptr;
    std::unordered_map<uint64_t,std::vector<uint32_t>> cells;
    std::vector<std::pair<Bounds,uint32_t>> wide;
    std::vector<uint32_t> ids,tags;
    std::vector<float> xyz;

    ~Level(){
        if(header&&mapping)UnmapViewOfFile(header);
        if(mapping)CloseHandle(mapping);
        if(file!=INVALID_HANDLE_VALUE)CloseHandle(file);
    }
    bool index(const wchar_t* path){
        file=CreateFileW(path,GENERIC_READ,FILE_SHARE_READ,nullptr,OPEN_EXISTING,FILE_ATTRIBUTE_NORMAL,nullptr);
        LARGE_INTEGER length{};
        if(file==INVALID_HANDLE_VALUE||!GetFileSizeEx(file,&length)||length.QuadPart<36||length.QuadPart>512ll*1024*1024)return false;
        mapping=CreateFileMappingW(file,nullptr,PAGE_READONLY,0,0,nullptr);
        if(!mapping)return false;
        header=static_cast<const Header*>(MapViewOfFile(mapping,FILE_MAP_READ,0,0,0));
        return validate(length.QuadPart);
    }
    bool validate(uint64_t bytes){
        if(!header||bytes<36||bytes>512ull*1024*1024||header->version!=4||header->vertices<3||!header->faces||
           36ull+12ull*header->vertices+16ull*header->faces!=bytes)return false;
        points=reinterpret_cast<const Vertex*>(header+1);
        faces=reinterpret_cast<const Triangle*>(points+header->vertices);
        for(uint32_t i=0;i<header->vertices;++i){
            const auto& v=points[i];
            if(!(std::abs(v.x)<=50000 && std::abs(v.y)<=50000 && std::abs(v.z)<=50000))return false;
        }
        uint64_t stored=0;
        for(uint32_t i=0;i<header->faces;++i){
            const auto& tri=faces[i];
            for(auto v:tri.indices)if(v>=header->vertices)return false;
            Bounds b(points[tri.indices[0]],points[tri.indices[1]],points[tri.indices[2]]);
            if((b.x1-b.x0+1)*(b.z1-b.z0+1)>16){
                if(wide.size()>=65536)return false;
                wide.emplace_back(b,i);
                continue;
            }
            for(int z=b.z0;z<=b.z1;++z)for(int x=b.x0;x<=b.x1;++x){
                if(++stored>32000000||cells.size()>262144)return false;
                cells[key(x,z)].push_back(i);
            }
        }
        return true;
    }
    bool query(int x,int z,FaceWindow& output){
        if(x< -1600||x>1600||z< -1600||z>1600)return false;
        ids.clear();xyz.clear();tags.clear();
        for(int j=z-1;j<=z+1;++j)for(int i=x-1;i<=x+1;++i){
            auto bucket=cells.find(key(i,j));
            if(bucket==cells.end())continue;
            auto& src=bucket->second;
            if(ids.size()+src.size()>2000000)return false;
            ids.insert(ids.end(),src.begin(),src.end());
        }
        for(auto& item:wide){
            const auto& b=item.first;
            if(b.x1>=x-1&&b.x0<=x+1&&b.z1>=z-1&&b.z0<=z+1)ids.push_back(item.second);
        }
        std::sort(ids.begin(),ids.end());
        ids.erase(std::unique(ids.begin(),ids.end()),ids.end());
        xyz.reserve(ids.size()*9);tags.reserve(ids.size());
        for(auto i:ids){
            const auto& tri=faces[i];
            for(int k:{0,2,1}){
                const auto& v=points[tri.indices[k]];
                xyz.push_back(v.x);xyz.push_back(v.y);xyz.push_back(-v.z);
            }
            tags.push_back(tri.flags);
        }
        output={xyz.data(),tags.data(),uint32_t(tags.size())};
        return true;
    }
};
Level* open_level(const wchar_t* path) noexcept{
    try{
        auto level=std::make_unique<Level>();
        if(level->index(path))return level.release();
    }catch(...){}
    return nullptr;
}
Level* open_memory(const uint8_t* data,uint64_t length) noexcept{
    try{
        auto level=std::make_unique<Level>();
        level->header=reinterpret_cast<const Header*>(data);
        if(level->validate(length))return level.release();
    }catch(...){}
    return nullptr;
}
void close_level(Level* level) noexcept{delete level;}
uint32_t level_faces(const Level* level) noexcept{return level?level->header->faces:0;}
bool query_level(Level* level,int x,int z,FaceWindow& output) noexcept{
    try{return level&&level->query(x,z,output);}catch(...){return false;}
}
}
