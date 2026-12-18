#include "../engine/GammaLevel12.h"
#include <fstream>
#include <filesystem>
#include <cstdio>
#include <cassert>

using namespace GammaLevel12;
static std::vector<uint8_t> readFile(const std::filesystem::path& path){
    std::ifstream stream(path,std::ios::binary|std::ios::ate);
    assert(stream&&stream.tellg()>0);
    std::vector<uint8_t> bytes(size_t(stream.tellg()));
    stream.seekg(0);
    stream.read(reinterpret_cast<char*>(bytes.data()),bytes.size());
    assert(stream);
    return bytes;
}
int wmain(int argc,wchar_t** argv){
    if(argc<2)return 1;
    for(int i=1;i<argc;++i){
        auto file=readFile(std::filesystem::path(argv[i])/"level");
        auto buffers=readFile(std::filesystem::path(argv[i])/"level.geom");
        Bytes data{file.data(),file.size()},geom{buffers.data(),buffers.size()};
        Layout layout;
        assert(layout.parse(geom));
        Level xr,gre;
        assert(xr.parse(data,layout,false)&&gre.parse(data,layout,true));
        assert(xr.meshes.size()==gre.meshes.size());
        unsigned water=0,trees=0;
        for(size_t j=0;j<xr.meshes.size();++j){
            auto& m=xr.meshes[j];
            assert(m.bounds.z==-gre.meshes[j].bounds.z);
            for(int a=0;a<4;++a)assert(m.model[a].z==-gre.meshes[j].model[a].z);
            trees+=m.kind&1;water+=(m.kind&4)!=0;
            for(unsigned k=0;k<m.length;++k){
                uint16_t vertex;
                std::memcpy(&vertex,layout.ib[m.ib].p+2*(m.start+k),2);
                assert(vertex<m.count);
            }
        }
        std::vector<F::Vertex> vertices;
        for(auto& stream:layout.vb)assert(Layout::unpack(stream,vertices)&&vertices.size()==stream.count);
        assert(!Layout{}.parse({geom.p,geom.n-1}));
        assert(!Level{}.parse({data.p,data.n-1},layout,false));
        printf("LEVEL %ls meshes %zu trees %u water %u materials %zu VB %zu IB %zu\n",argv[i],xr.meshes.size(),trees,water,xr.materials.size(),layout.vb.size(),layout.ib.size());
    }
}
