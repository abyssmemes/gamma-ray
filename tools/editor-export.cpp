// Exercise the pinned Level Editor's own base-object LoadLTX/SaveLTX methods.
// In-memory property bag only. No window, asset library or game required.
#include <array>
#include <cmath>
#include <iostream>
#include <map>
#include <stdexcept>
#include <string>
using u32 = unsigned;
using Vec = std::array<float,3>;
struct Flags {
    u32 value = 0;
    void assign(u32 v) { value=v; }
    u32 get() const { return value; }
    bool is(u32 mask) const { return (value & mask)!=0; }
    void set(u32 mask,bool b) { if(b) value|=mask; else value&=~mask; }
};
bool _valid(const Vec& v) {
    return std::isfinite(v[0]) && std::isfinite(v[1]) && std::isfinite(v[2]);
}
#define VERIFY2(cond,reason) do { if (!(cond)) throw std::runtime_error(reason); } while (0)
struct CInifile {
    std::map<std::string,Vec> vectors;
    std::map<std::string,std::string> strings;
    std::map<std::string,u32> integers;
    bool line_exist(const char*, const char* k) {return integers.count(k)>0;}
    void w_u32(const char*,const char* k,u32 v){integers[k]=v;}
    void w_string(const char*,const char* k,const char* v){strings[k]=v;}
    void w_fvector3(const char*,const char* k,Vec v){vectors[k]=v;}
    u32 r_u32(const char*,const char* k){return integers.at(k);}
    const char* r_string(const char*,const char* k){return strings.at(k).c_str();}
    Vec r_fvector3(const char*,const char* k){return vectors.at(k);}
};
struct CCustomObject {
    enum {flMotion=1};
    Flags m_CO_Flags, m_RT_Flags;
    Vec FPosition{}, FRotation{}, FScale{};
    std::string FName;
    bool LoadLTX(CInifile&,const char*);
    void SaveLTX(CInifile&,const char*);
};
#include "ix-base-object.inl"

int main(){
    CInifile source;
    source.integers={{"co_flags",0},{"rt_flags",0}};
    source.strings={{"name","road_marker"},{"gamma_id","71913c8b-fdaa-4f65-bdab-4b764417fa16"}};
    source.vectors={{"position",{-10,2,16}},{"rotation",{0,0.5f,0}},{"scale",{-1,2,1}}};
    CInifile output;
    for(int pass=0;pass<2;++pass){
        CCustomObject object;
        if(!object.LoadLTX(pass ? output : source,"object_0")) return 2;
        if(!pass) object.FName="renamed_marker";
        output=CInifile{};
        object.SaveLTX(output,"object_1");
        if(output.vectors!=source.vectors || output.strings.at("name")!="renamed_marker") return 3;
    }
    const bool preserved=output.strings.count("gamma_id") &&
                         output.strings.at("gamma_id")==source.strings.at("gamma_id");
    std::cout<<"{\"passes\":2,\"transform\":true,\"rename\":true,\"customId\":"
             <<(preserved?"true":"false")<<"}\n";
    return 0;
}
