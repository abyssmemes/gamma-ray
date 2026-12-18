#include "../engine/GammaDatabase.cpp"
#include "../engine/GammaLevel12.h"
#include "../engine/GammaNavigation.h"
#include "../engine/GammaLtx.h"
#include <cassert>
#include <iostream>
#include <set>

using namespace GammaCore;

static void test_codecs() {
    assert(crc32(reinterpret_cast<const Byte*>("123456789"),9)==0xcbf43926u);
    Bytes compressed{21,'a','b','c','d',76,0,17,0,0};
    Byte result[7];
    expand(compressed,result,sizeof(result));
    assert(!std::memcmp(result,"abcdabc",7));
    auto reject=[&](const Bytes& input,size_t size){
        try { expand(input,result,size); } catch(const std::runtime_error&) {return;}
        assert(false);
    };
    reject(compressed,6);
    compressed[6]=80;
    reject(compressed,7);
    compressed.resize(3);
    reject(compressed,7);
    try { DirectoryDecoder(Bytes{9,0,0,0,0}).decode(); assert(false); }
    catch(const std::runtime_error&) {}
    assert(!valid_key("../textures/a") && !valid_key("a/../../b") && !valid_key("a:/b"));
}

static void test_settings() {
    std::unordered_map<std::string,std::string> files{
        {"system.ltx","#include \"items\\food.ltx\"\n[med]:base,food\nprice=40\nflag\n"},
        {"items/food.ltx","#include \"../base.ltx\"\n[food]:base\nclass = FOOD ; ignore\ntext=\"keep ; //\n two\" // ignore\n"},
        {"base.ltx","[Base]\nclass=OBJECT\nweight=0.3\nprice=12\n"}
    };
    GammaLtx::Settings ini;
    std::string error;
    auto read=[&](const std::string& path,std::string& out){
        if(!files.count(path))return false;
        out=files.at(path);return true;
    };
    assert(GammaLtx::load(ini,"system.ltx",read,error));
    assert(ini.files.size()==3 && ini.names.size()==3);
    assert(*ini.lookup("MED","class")=="FOOD" && *ini.lookup("med","price")=="40");
    assert(*ini.lookup("med","text")=="\"keep ; //\r\n two\"" && ini.lookup("med","flag")->empty());
    for(auto malformed:{"#include \"system.ltx\"","#include \"../../bad.ltx\"","[x]:missing","[x]\na=\"bad","[x]\n[X]"}){
        files["system.ltx"]=malformed;
        assert(!GammaLtx::load(ini,"system.ltx",read,error));
        assert(!error.empty() && *ini.lookup("med","weight")=="0.3");
    }
}

int wmain(int argc,wchar_t** argv) {
    test_codecs();
    test_settings();
    for (int i=1;i<argc;++i) {
        auto db=std::unique_ptr<Database,decltype(&close_database)>(open_database(argv[i]),close_database);
        assert(db && !file_size(db.get(),"../level"));
        auto read=[&](std::string key){
            Bytes bytes(file_size(db.get(),key.c_str()));
            assert(!bytes.empty() && !read_file(db.get(),key.c_str(),bytes.data(),unsigned(bytes.size()-1)));
            assert(read_file(db.get(),key.c_str(),bytes.data(),unsigned(bytes.size())));
            return bytes;
        };
        // A payload with an altered checksum must not be returned to the caller.
        auto& entry=db->records.at("levels/zaton/level");
        entry.crc^=1;
        Bytes bad(entry.size);
        assert(!read_file(db.get(),"levels/zaton/level",bad.data(),entry.size));
        entry.crc^=1;
        auto spawn=read("spawns/all.spawn");
        GammaSpawn::Graph graph;
        GammaSpawn::Span source{spawn.data(),spawn.size()},chunks[5];
        assert(source.split(chunks) && graph.load(source));
        const auto guid=graph.guid;
        assert(!graph.load({source.p,source.n-1}));
        auto corrupt=[&](const uint8_t* field){
            auto& byte=spawn[field-source.p];
            byte^=255;
            assert(!graph.load(source) && graph.guid==guid);
            byte^=255;
        };
        corrupt(chunks[4].p+11); // graph GUID differs from spawn header
        corrupt(chunks[1].p+8);  // count differs from spawn header
        const auto base=chunks[4].p;
        size_t offset=28;
        for(unsigned j=0;j<base[27];++j){
            while(base[offset])++offset;
            offset+=14;
            while(base[offset])++offset;
            offset+=17;
        }
        corrupt(base+offset+35); // first edge range outside packed table
        corrupt(base+offset+42*graph.vertices.size()+1); // edge target
        assert(graph.load(source));
        std::vector<bool> mask(graph.vertices.size());
        auto path=graph.route(292,868,mask);
        assert(!path.empty() && path.front()==292 && path.back()==868);
        mask[822]=true;
        assert(graph.route(292,868,mask).empty());
        std::cout<<"SPAWN "<<graph.spawns.size()<<" vertices "<<graph.vertices.size()
                 <<" edges "<<graph.edges.size()<<" route "<<path.size()<<std::endl;
        GammaLtx::Settings config;
        std::string error;
        assert(GammaLtx::load(config,"system.ltx",[&](const std::string& key,std::string& out){
            auto bytes=read("configs/"+key);
            out.assign(bytes.begin(),bytes.end());
            return true;
        },error));
        assert(config.files.size()==187 && config.names.size()==4109);
        assert(*config.lookup("medkit","class")=="S_FOOD");
        unsigned items=0;
        for(auto& s:graph.spawns){
            const auto* section=config.find(s.section);
            if(!section||!section->values.count("inv_weight"))continue;
            GammaSpawn::ItemState state;
            bool gun=section->values.count("ammo_mag_size")&&section->values.count("ammo_class");
            assert(state.read(s,gun,section->values.count("box_size")&&!gun));
            if(s.section=="ammo_5.45x39_fmj")assert(state.rounds<=60);
            ++items;
        }
        assert(items==1234);
        std::cout<<"SETTINGS "<<config.files.size()<<" files "<<config.names.size()<<" sections "<<items<<" individual items"<<std::endl;
        unsigned regions=0;
        for(unsigned id=0;id<graph.regions.size();++id){
            auto& region=graph.regions[id];
            if(region.empty())continue;
            auto bytes=read("levels/"+region+"/level.ai");
            auto* expected=graph.region_guids[id].data();
            GammaSpawn::Navigation grid;
            GammaSpawn::Span buffer{bytes.data(),bytes.size()};
            assert(!grid.load({bytes.data(),bytes.size()-1},expected));
            bytes[40]^=1;
            assert(!grid.load(buffer,expected));
            bytes[40]^=1;
            assert(grid.load(buffer,expected));
            auto saved=bytes[56];
            bytes[56]^=64;
            GammaSpawn::Navigation wrong;
            assert(!wrong.load(buffer,expected));
            bytes[56]=saved;
            unsigned searched=0,local=0,unreachable=0;
            for(unsigned j=0;j<graph.vertices.size();++j){
                auto& from=graph.vertices[j];
                if(from.region!=id)continue;
                assert(from.node<grid.count);
                auto point=grid.center(from.node);
                assert(grid.nearest(point,0,0)>=0);
                for(unsigned k=from.first;k<from.first+from.count;++k){
                    const auto& to=graph.vertices[graph.edges[k].target];
                    if(to.region!=id)continue;
                    ++local;
                    unsigned visited=0;
                    auto steps=grid.route(from.node,to.node,{},32768,visited);
                    if(steps.empty()){++unreachable;continue;}
                    assert(steps.front()==from.node&&steps.back()==to.node);
                    searched=std::max(searched,visited);
                    for(size_t q=1;q<steps.size();++q)assert(grid.connected(steps[q-1],steps[q]));
                    if(j==292&&graph.edges[k].target==6){
                        assert(!grid.route(from.node,to.node,{steps[12]},32768,visited).empty());
                        assert(grid.route(from.node,to.node,{to.node},32768,visited).empty());
                        assert(grid.route(from.node,to.node,{},1,visited).empty()&&visited==1);
                    }
                }
            }
            std::cout<<"NAV "<<region<<" cells "<<grid.count<<" local "<<local<<" missing "<<unreachable
                     <<" peak search "<<searched<<std::endl;
            assert(local && unreachable==0);
            ++regions;
        }
        assert(regions==5);
        auto data=read("LEVELS\\ZATON\\LEVEL"), geom=read("levels/zaton/level.geom");
        auto cform=read("levels/zaton/level.cform");
        GammaLevel12::Layout layout;
        GammaLevel12::Level level;
        assert(layout.parse({geom.data(),geom.size()}));
        assert(level.parse({data.data(),data.size()},layout,true));
        std::set<std::string> names;
        for (auto& m:level.materials) if (!m.texture.empty()) names.insert(normalize(m.texture));
        unsigned found=0;
        for (auto& name:names) {
            auto key="levels/zaton/"+name+".dds";
            if (!file_size(db.get(),key.c_str())) key="textures/"+name+".dds";
            if (!file_size(db.get(),key.c_str())) {std::cout<<"Missing "<<key<<std::endl;continue;}
            auto dds=read(key);
            assert(dds.size()>=128 && dword(dds.data())==0x20534444);
            ++found;
        }
        std::cout<<"DB entries "<<db->records.size()<<" meshes "<<level.meshes.size()
                 <<" DDS "<<found<<"/"<<names.size()<<" CFORM "<<cform.size()<<std::endl;
        assert(found==names.size() && found>=300 && level.meshes.size()>=13000);
    }
}
