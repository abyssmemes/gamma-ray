#pragma once
#include "GammaLtx.h"
#include "GammaLifeGraph.h"
#include "core/io/file_access.h"

// One settings tree can serve gameplay nodes, graphs and all inventories.
class GammaSettings : public RefCounted {
    GDCLASS(GammaSettings,RefCounted);
    GammaLtx::Settings ini;
    std::string error;
    static String decode(const std::string& bytes,bool legacy){
        if(!legacy)return String::utf8(bytes.data(),int(bytes.size()));
        static constexpr char32_t high[64]={
            0x402,0x403,0x201a,0x453,0x201e,0x2026,0x2020,0x2021,0x20ac,0x2030,0x409,0x2039,0x40a,0x40c,0x40b,0x40f,
            0x452,0x2018,0x2019,0x201c,0x201d,0x2022,0x2013,0x2014,0xfffd,0x2122,0x459,0x203a,0x45a,0x45c,0x45b,0x45f,
            0xa0,0x40e,0x45e,0x408,0xa4,0x490,0xa6,0xa7,0x401,0xa9,0x404,0xab,0xac,0xad,0xae,0x407,
            0xb0,0xb1,0x406,0x456,0x491,0xb5,0xb6,0xb7,0x451,0x2116,0x454,0xbb,0x458,0x405,0x455,0x457,
        };
        String text;
        for(unsigned char c:bytes)
            text+=char32_t(c<128?c:(c<192?high[c-128]:0x410+c-192));
        return text;
    }
    static bool unpack(const PackedByteArray& bytes,std::string& output,bool legacy){
        if(bytes.is_empty()||bytes.size()>16*1024*1024)return false;
        output.assign(reinterpret_cast<const char*>(bytes.ptr()),size_t(bytes.size()));
        if(output.find('\0')!=std::string::npos)return false;
        if(legacy&&output.compare(0,3,"\xef\xbb\xbf")!=0){
            auto data=decode(output,true).utf8();
            output.assign(data.get_data(),size_t(data.length()));
        }
        return true;
    }
protected:
    static void _bind_methods(){
        ClassDB::bind_method(D_METHOD("load_archive","database","entry","windows_1251"),&GammaSettings::load_archive,DEFVAL("system.ltx"),DEFVAL(true));
        ClassDB::bind_method(D_METHOD("load_directory","directory","entry","windows_1251"),&GammaSettings::load_directory,DEFVAL("system.ltx"),DEFVAL(false));
        ClassDB::bind_method(D_METHOD("last_error"),&GammaSettings::last_error);
        ClassDB::bind_method(D_METHOD("source_count"),&GammaSettings::source_count);
        ClassDB::bind_method(D_METHOD("sections"),&GammaSettings::sections);
        ClassDB::bind_method(D_METHOD("has_section","section"),&GammaSettings::has_section);
        ClassDB::bind_method(D_METHOD("get_fields","section"),&GammaSettings::get_fields);
        ClassDB::bind_method(D_METHOD("get_text","section","key","fallback"),&GammaSettings::get_text,DEFVAL(String()));
        ClassDB::bind_method(D_METHOD("spawn_item","graph","id"),&GammaSettings::spawn_item);
    }
public:
    bool load_archive(const Ref<RefCounted>& db,const String& entry,bool legacy){
        if(db.is_null()||!db->is_class("GammaXRayDatabase"))return false;
        return GammaLtx::load(ini,entry.utf8().get_data(),[&](const std::string& name,std::string& data){
            auto path=String("configs/")+String::utf8(name.c_str());
            PackedByteArray bytes=db->call("read_file",path,16<<20);
            return unpack(bytes,data,legacy);
        },error);
    }
    bool load_directory(const String& directory,const String& entry,bool legacy){
        if(!directory.is_absolute_path())return false;
        return GammaLtx::load(ini,entry.utf8().get_data(),[&](const std::string& name,std::string& data){
            auto path=directory.path_join(String::utf8(name.c_str()));
            Ref<FileAccess> f=FileAccess::open(path,FileAccess::READ);
            if(f.is_null()||f->get_length()>(16u<<20))return false;
            auto bytes=f->get_buffer(f->get_length());
            return uint64_t(bytes.size())==f->get_length()&&unpack(bytes,data,legacy);
        },error);
    }
    String last_error() const {return String::utf8(error.c_str());}
    int source_count() const {return int(ini.files.size());}
    PackedStringArray sections() const {
        PackedStringArray names;
        for(const auto& name:ini.names)names.push_back(String::utf8(name.c_str()));
        return names;
    }
    bool has_section(const String& section) const {return ini.find(section.utf8().get_data())!=nullptr;}
    Dictionary get_fields(const String& section) const {
        Dictionary fields;
        const auto* s=ini.find(section.utf8().get_data());
        if(s)for(const auto& key:s->order)fields[String::utf8(key.c_str())]=String::utf8(s->values.at(key).c_str());
        return fields;
    }
    String get_text(const String& section,const String& key,const String& fallback) const {
        auto* value=ini.lookup(section.utf8().get_data(),key.utf8().get_data());
        return value?String::utf8(value->c_str()):fallback;
    }
    Dictionary spawn_item(const Ref<GammaLifeGraph>& source,int id) const {
        if(source.is_null()||id<0||id>=source->get_spawn_count())return {};
        const auto& s=source->graph.spawns[id];
        const auto* c=ini.find(s.section);
        if(!c)return {};
        const auto& fields=c->values;
        for(auto k:{"class","slot","inv_weight","cost"})if(!fields.count(k))return {};
        bool weapon=fields.count("ammo_class")&&fields.count("ammo_mag_size");
        bool box=fields.count("box_size")&&!weapon;
        GammaSpawn::ItemState item;
        if(!item.read(s,weapon,box))return {};
        Dictionary out;
        out["id"]=id;
        out["section"]=String(s.section.c_str());
        out["visual"]=decode(item.visual,true);
        out["condition"]=item.condition;
        out["rounds"]=item.rounds;
        out["ammo_type"]=item.ammo;
        out["addons"]=item.addons;
        PackedStringArray upgrades;
        for(auto& name:item.upgrades)upgrades.push_back(String(name.c_str()));
        out["upgrades"]=upgrades;
        return out;
    }
};
