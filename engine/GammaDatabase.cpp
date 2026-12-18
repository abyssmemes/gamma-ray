#include "GammaDatabase.h"
#include <algorithm>
#include <array>
#include <cstdint>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <memory>
#include <stdexcept>
#include <string>
#include <unordered_map>
#include <vector>

namespace GammaCore {
namespace fs = std::filesystem;
using Byte = unsigned char;
using Bytes = std::vector<Byte>;
namespace {
constexpr size_t MaxIndex = 16u << 20;
constexpr size_t MaxFile = 512u << 20;
void require(bool ok) {
    if (!ok) throw std::runtime_error("Invalid X-Ray archive");
}
unsigned word(const Byte* p) { return p[0] | (p[1] << 8); }
unsigned dword(const Byte* p) { return word(p) | (word(p+2) << 16); }
unsigned crc32(const Byte* src, size_t n) {
    static const auto table = [] {
        std::array<unsigned,256> t{};
        for (unsigned i=0;i<t.size();++i) {
            unsigned x=i;
            for (int j=0;j<8;++j) x=(x>>1)^((x&1)?0xedb88320u:0u);
            t[i]=x;
        }
        return t;
    }();
    unsigned crc=~0u;
    while (n--) crc=(crc>>8)^table[(crc^*src++)&255];
    return ~crc;
}

// X-Ray directory stream. The adaptive tree is local to each index, including
// the 0x4000 rescale used by xrCore. Match distances use a static prefix code.
class DirectoryDecoder {
    static constexpr unsigned Symbols=314, Nodes=Symbols*2-1, Root=Nodes-1;
    unsigned weight[Nodes+1]{}, child[Nodes]{}, parent[Nodes+Symbols]{};
    const Bytes& input;
    size_t bit=32;

    unsigned take(unsigned count) {
        require(bit+count<=input.size()*8);
        unsigned value=0;
        while (count--) {
            value=(value<<1)|((input[bit/8]>>(7-bit%8))&1);
            ++bit;
        }
        return value;
    }
    void link(unsigned i) {
        parent[child[i]]=i;
        if (child[i]<Nodes) parent[child[i]+1]=i;
    }
    void build() {
        for (unsigned i=Symbols;i<Nodes;++i) {
            unsigned pair=(i-Symbols)*2;
            unsigned sum=weight[pair]+weight[pair+1];
            unsigned to=i;
            while (to && weight[to-1]>sum) {
                weight[to]=weight[to-1];
                child[to]=child[to-1];
                --to;
            }
            weight[to]=sum;
            child[to]=pair;
        }
        for (unsigned i=0;i<Nodes;++i) link(i);
        weight[Nodes]=65535;
    }
    unsigned symbol() {
        unsigned leaf=child[Root];
        while (leaf<Nodes) leaf=child[leaf+take(1)];
        if (weight[Root]==0x4000) {
            unsigned out=0;
            for (unsigned i=0;i<Nodes;++i) if (child[i]>=Nodes) {
                weight[out]=(weight[i]+1)/2;
                child[out++]=child[i];
            }
            build();
        }
        unsigned node=parent[leaf];
        do {
            ++weight[node];
            unsigned last=node;
            while (weight[last+1]<weight[node]) ++last;
            if (last!=node) {
                std::swap(weight[node],weight[last]);
                std::swap(child[node],child[last]);
                link(node);
                link(last);
            }
            node=parent[last];
        } while (node);
        return leaf-Nodes;
    }
    unsigned distance() {
        unsigned code=take(3), base=0;
        for (unsigned count : {1u,3u,8u,12u,24u,16u}) {
            if (code<count) return 1+((base+code)<<6)+take(6);
            base+=count;
            code=((code-count)<<1)|take(1);
        }
        throw std::runtime_error("Invalid directory match");
    }
public:
    explicit DirectoryDecoder(const Bytes& src):input(src) {}
    Bytes decode() {
        require(input.size()>4);
        auto size=dword(input.data());
        require(size && size<=MaxIndex);
        for (unsigned i=0;i<Symbols;++i) {
            weight[i]=1;
            child[i]=Nodes+i;
        }
        build();
        Bytes out;
        out.reserve(size);
        while (out.size()<size) {
            unsigned c=symbol();
            if (c<256) out.push_back(Byte(c));
            else {
                unsigned count=c-253, back=distance();
                require(count<=size-out.size() && back<=out.size()+4036);
                while (count--) out.push_back(back>out.size()?Byte(' '):out[out.size()-back]);
            }
        }
        return out;
    }
};

// LZO1X resource payload. Short match codes depend on the preceding literal run.
void expand(const Bytes& src, Byte* dst, size_t size) {
    size_t p=0, written=0;
    auto next=[&]() -> unsigned { require(p<src.size()); return src[p++]; };
    auto pair=[&]() { unsigned low=next(); return low|(next()<<8); };
    auto literals=[&](size_t n) {
        require(n<=src.size()-p && n<=size-written);
        std::memcpy(dst+written,src.data()+p,n);
        p+=n;
        written+=n;
    };
    auto length=[&](unsigned field,unsigned mask) -> size_t {
        if (field) return field;
        size_t n=mask;
        unsigned b;
        while (!(b=next())) { n+=255; require(n<=size); }
        return n+b;
    };
    unsigned state=0;
    require(!src.empty());
    if (src[0]>17) {
        unsigned n=next()-17;
        literals(n);
        state=std::min(n,4u);
    }
    for (;;) {
        unsigned c=next(), back;
        size_t count;
        if (c<16 && !state) {
            literals(length(c,15)+3);
            state=4;
            continue;
        }
        if (c>=64) {
            count=(c>>5)+1;
            back=1+((c>>2)&7)+(next()<<3);
        } else if (c>=32) {
            count=length(c&31,31)+2;
            back=1+(pair()>>2);
        } else if (c>=16) {
            count=length(c&7,7)+2;
            back=((c&8)<<11)+(pair()>>2);
            if (!back) {
                require(c==17 && written==size && p==src.size());
                return;
            }
            back+=16384;
        } else {
            back=1+(c>>2)+(next()<<2)+(state==4?2048:0);
            count=state==4?3:2;
        }
        require(back<=written && count<=size-written);
        while (count--) {
            dst[written]=dst[written-back];
            ++written;
        }
        state=src[p-2]&3;
        literals(state);
    }
}

std::string normalize(std::string path) {
    for (auto& c:path) {
        if (c=='\\') c='/';
        else if (c>='A' && c<='Z') c+='a'-'A';
    }
    return path;
}
bool valid_key(const std::string& name) {
    if (name.empty() || name.size()>1024 || name.front()=='/' || name.back()=='/' ||
        name.find(':')!=std::string::npos || name.find('\0')!=std::string::npos) return false;
    const auto key="/"+name+"/";
    return key.find("//")==std::string::npos && key.find("/../")==std::string::npos &&
           key.find("/./")==std::string::npos;
}
void fetch(std::ifstream& file, uint64_t offset, Byte* buf, size_t size) {
    file.seekg(offset);
    require(bool(file.read(reinterpret_cast<char*>(buf),size)));
}
bool enabled(const Bytes& header) {
    std::string text=normalize(std::string(header.begin(),header.end()));
    text.erase(std::remove_if(text.begin(),text.end(),[](char c){return c==' '||c=='\t'||c=='\r';}),text.end());
    bool load=false, root=false;
    for (size_t start=0;start<text.size();) {
        auto end=text.find('\n',start);
        auto line=text.substr(start,end-start);
        line.resize(line.find(';')==std::string::npos?line.size():line.find(';'));
        if (line=="auto_load=true") load=true;
        if (line=="entry_point=$fs_root$/gamedata/" || line=="entry_point=gamedata/") root=true;
        if (end==std::string::npos) break;
        start=end+1;
    }
    return load && root;
}
} // namespace

struct Database {
    struct Record {
        unsigned size, packed, crc, offset;
        size_t archive;
    };
    std::vector<fs::path> archives;
    std::unordered_map<std::string,Record> records;
    void mount(const fs::path& path) {
        std::ifstream file(path,std::ios::binary);
        uint64_t total=fs::file_size(path), begin=0, end=0;
        Bytes index;
        bool active=false;
        for (uint64_t pos=0;pos<total;) {
            Byte header[8];
            require(total-pos>=8);
            fetch(file,pos,header,8);
            unsigned id=dword(header), n=dword(header+4);
            pos+=8;
            require(n<=total-pos);
            if (id==0x29a) {
                require(n && n<=65536);
                Bytes info(n);
                fetch(file,pos,info.data(),n);
                if (!enabled(info)) return;
                active=true;
            } else if (id==0) {
                require(!begin);
                begin=pos;
                end=pos+n;
            } else if ((id&0x7fffffffu)==1) {
                require(n && n<=MaxIndex && index.empty());
                index.resize(n);
                fetch(file,pos,index.data(),n);
                if (id!=1) index=DirectoryDecoder(index).decode();
            }
            pos+=n;
        }
        if (!active) return;
        require(begin && !index.empty());
        for (size_t p=0;p<index.size();) {
            require(index.size()-p>=2);
            unsigned n=word(index.data()+p);
            p+=2;
            require(n>=16 && n<=index.size()-p);
            auto* r=index.data()+p;
            p+=n;
            Record entry{dword(r),dword(r+4),dword(r+8),dword(r+n-4),archives.size()};
            if (!entry.size && !entry.packed) continue;
            auto name=normalize(std::string(reinterpret_cast<const char*>(r+12),n-16));
            require(valid_key(name) && entry.size && entry.packed && entry.offset>=begin &&
                    uint64_t(entry.offset)+entry.packed<=end);
            require(records.size()<1000000);
            records[name]=entry;
        }
        archives.push_back(path);
    }
    const Record* find(const char* key) const {
        if (!key) return nullptr;
        auto it=records.find(normalize(key));
        return it==records.end()?nullptr:&it->second;
    }
};

Database* open_database(const wchar_t* root) noexcept {
    try {
        if (!root || !*root) return nullptr;
        auto db=std::make_unique<Database>();
        auto base=fs::absolute(root);
        for (auto dir:{"levels","resources","localization","patches"}) {
            if (!fs::is_directory(base/dir)) continue;
            std::vector<fs::path> files;
            for (const auto& file:fs::directory_iterator(base/dir)) {
                auto ext=normalize(file.path().extension().u8string());
                if (ext.compare(0,3,".db")==0 && ext.find_first_not_of("0123456789",3)==std::string::npos &&
                    file.is_regular_file()) files.push_back(file.path());
            }
            std::sort(files.begin(),files.end(),[](const auto& a,const auto& b) {
                return normalize(a.filename().u8string())<normalize(b.filename().u8string());
            });
            for (const auto& file:files) db->mount(file);
        }
        return db->records.empty()?nullptr:db.release();
    } catch (...) { return nullptr; }
}
void close_database(Database* db) noexcept { delete db; }
unsigned file_size(const Database* db, const char* key) noexcept {
    try {
        auto* e=db?db->find(key):nullptr;
        return e && e->size<=MaxFile && e->packed<=MaxFile?e->size:0;
    } catch (...) { return 0; }
}
bool read_file(const Database* db, const char* key, Byte* dst, unsigned size) noexcept {
    try {
        if (!dst || !size || size!=file_size(db,key)) return false;
        const auto& e=*db->find(key);
        std::ifstream file(db->archives[e.archive],std::ios::binary);
        if (size==e.packed) fetch(file,e.offset,dst,size);
        else {
            Bytes packed(e.packed);
            fetch(file,e.offset,packed.data(),packed.size());
            expand(packed,dst,size);
        }
        return crc32(dst,size)==e.crc;
    } catch (...) { return false; }
}
} // namespace GammaCore
