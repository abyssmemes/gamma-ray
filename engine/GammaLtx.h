#pragma once
#include <algorithm>
#include <string>
#include <unordered_map>
#include <vector>

// Byte-oriented CoP LTX. The resolver sees only keys below the supplied
// configs root. No file is executed. Publish only a completely parsed tree.
namespace GammaLtx {
using Text=std::string;
inline Text lower(Text s) {
    for(char& c:s)if(c>='A'&&c<='Z')c+='a'-'A';
    return s;
}
inline Text trim(const Text& s) {
    auto first=s.find_first_not_of(" \t\r\n");
    return first==Text::npos?Text():s.substr(first,s.find_last_not_of(" \t\r\n")-first+1);
}
inline Text resolve(Text dir,Text path) {
    std::replace(path.begin(),path.end(),'\\','/');
    if(path.empty()||path.front()=='/'||path.find(':')!=Text::npos||
       path.find('\0')!=Text::npos||path.size()>1024)return {};
    size_t pos=0;
    while(pos<path.size()){
        auto end=path.find('/',pos);
        auto part=path.substr(pos,end-pos);
        if(part==".."){
            if(dir.empty())return {};
            dir.resize(dir.find_last_of('/')==Text::npos?0:dir.find_last_of('/'));
        }else if(!part.empty()&&part!="."){
            if(!dir.empty())dir+='/';
            dir+=part;
        }
        if(end==Text::npos)break;
        pos=end+1;
    }
    if(dir.size()>1024||dir.size()<5||lower(dir.substr(dir.size()-4))!=".ltx")return {};
    return dir;
}
struct Section {
    std::vector<Text> order;
    std::unordered_map<Text,Text> values;
    void set(const Text& key,const Text& value) {
        auto entry=values.emplace(key,value);
        if(entry.second)order.push_back(key);
        else entry.first->second=value;
    }
};
struct Settings {
    std::unordered_map<Text,Section> sections;
    std::vector<Text> names,files;
    const Section* find(const Text& section) const {
        auto it=sections.find(lower(section));
        return it==sections.end()?nullptr:&it->second;
    }
    const Text* lookup(const Text& section,const Text& key) const {
        auto* s=find(section);
        if(!s)return nullptr;
        auto it=s->values.find(key);
        return it==s->values.end()?nullptr:&it->second;
    }
};

template<class Reader> struct Parser {
    Reader& read;
    Settings result;
    Text error;
    std::vector<Text> stack;
    size_t total=0, assigns=0, expanded=0;
    bool fail(const Text& reason,const Text& file,size_t line) {
        error=file+"("+std::to_string(line)+") "+reason;
        return false;
    }
    bool put(Section& target,const Text& key,const Text& value) {
        expanded+=key.size()+value.size();
        if(expanded>128u*1024*1024||++assigns>1500000)return false;
        target.set(key,value);
        return true;
    }
    bool parse(const Text& path) {
        auto name=lower(path);
        if(path.empty()||stack.size()>=48||result.files.size()>=4096||
           std::find(stack.begin(),stack.end(),name)!=stack.end())
            return fail("invalid or recursive include",path,0);
        Text raw;
        if(!read(path,raw))return fail("cannot read",path,0);
        total+=raw.size();
        if(total>(64u<<20)||raw.find('\0')!=Text::npos)return fail("invalid file",path,0);
        stack.push_back(name);
        result.files.push_back(path);
        auto slash=path.find_last_of('/');
        const auto dir=slash==Text::npos?Text():path.substr(0,slash);
        Text current,logical;
        bool quoted=false;
        size_t line=0,pos=raw.compare(0,3,"\xef\xbb\xbf")==0?3:0;
        while(pos<raw.size()){
            ++line;
            auto end=raw.find_first_of("\r\n",pos);
            if(end==Text::npos)end=raw.size();
            if(end-pos+logical.size()>65536)return fail("line too long",path,line);
            for(size_t i=pos;i<end;++i){
                char c=raw[i];
                if(c=='"')quoted=!quoted;
                if(!quoted&&(c==';'||(c=='/'&&i+1<end&&raw[i+1]=='/')))break;
                logical+=c;
            }
            pos=end;
            if(pos<raw.size()&&raw[pos]=='\r')++pos;
            if(pos<raw.size()&&raw[pos]=='\n')++pos;
            if(quoted){logical+="\r\n";continue;}
            auto text=trim(logical);
            logical.clear();
            if(text.empty())continue;
            if(text.compare(0,8,"#include")==0){
                auto file=trim(text.substr(8));
                if(file.size()<3||file.front()!='"'||file.back()!='"')return fail("bad include",path,line);
                auto key=resolve(dir,file.substr(1,file.size()-2));
                if(key.empty())return fail("bad include path",path,line);
                if(!parse(key))return false;
                continue;
            }
            if(text.front()=='['){
                auto close=text.find(']');
                if(close==Text::npos||close<2)return fail("bad section",path,line);
                current=lower(trim(text.substr(1,close-1)));
                if(current.empty()||current.size()>512||result.names.size()>=100000||result.find(current))
                    return fail("invalid or repeated section "+current,path,line);
                result.names.push_back(current);
                auto& section=result.sections[current];
                auto parents=trim(text.substr(close+1));
                if(!parents.empty()&&parents.front()==':'){
                    for(size_t i=1;i<parents.size();){
                        auto sep=parents.find(',',i);
                        auto base=trim(parents.substr(i,sep-i));
                        auto* src=result.find(base);
                        if(!src||src==&section)return fail("missing parent "+base,path,line);
                        for(const auto& k:src->order)if(!put(section,k,src->values.at(k)))return fail("inheritance limit",path,line);
                        if(sep==Text::npos)break;
                        i=sep+1;
                    }
                }
                continue;
            }
            if(current.empty())continue;
            auto sep=text.find('=');
            Text key=trim(text.substr(0,sep)),value;
            if(key.empty())continue;
            if(sep!=Text::npos){
                bool literal=false;
                for(size_t i=sep+1;i<text.size();++i){
                    char c=text[i];
                    if(c=='"')literal=!literal;
                    if(literal||(c!=' '&&c!='\t'&&c!='\r'&&c!='\n'))value+=c;
                }
            }
            if(!put(result.sections[current],key,value))return fail("item limit",path,line);
        }
        stack.pop_back();
        return !quoted||fail("unterminated string",path,line);
    }
};
template<class Reader> bool load(Settings& settings,const Text& entry,Reader reader,Text& error) {
    Parser<Reader> parser{reader};
    if(!parser.parse(resolve("",entry))||parser.result.names.empty()){
        error=parser.error.empty()?"no sections":parser.error;
        return false;
    }
    settings=std::move(parser.result);
    error.clear();
    return true;
}
}
