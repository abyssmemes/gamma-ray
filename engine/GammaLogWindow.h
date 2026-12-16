#pragma once
#include <cstdint>
#include <cstdio>
#include <cstring>

// A file prefix represents exactly the entries no longer in the console.
// Flush always rewrites the resident tail at the same offset. A short write
// leaves both the prefix and the source queue unchanged for retry.
namespace GammaLog {
struct Digest {
    std::uint64_t bytes=0;
    std::uint32_t hash=2166136261u;
    void add(const char* text,size_t length){
        bytes+=length;
        for(size_t i=0;i<length;++i)hash=(hash^static_cast<unsigned char>(text[i]))*16777619u;
    }
};
struct History {
    Digest prefix;
    std::uint64_t retired=0;
    template<class Lines,class Text,class Sink>
    bool save(Lines& lines,size_t keep,Text text,Sink& sink,Digest& full){
        const size_t cut=lines.size()>keep?lines.size()-keep:0;
        Digest cursor=prefix,next=prefix;
        if(!sink.begin(prefix.bytes))return false;
        bool ok=true;
        for(size_t i=0;ok&&i<lines.size();++i){
            const char* value=text(lines[i]);
            if(!value)value="";
            const size_t length=std::strlen(value);
            ok=sink.write(value,length)&&sink.write("\r\n",2);
            cursor.add(value,length);
            cursor.add("\r\n",2);
            if(i+1==cut)next=cursor;
        }
        if(!sink.finish()||!ok)return false;
        if(cut){
            Lines tail;
            tail.reserve(keep);
            tail.insert(tail.end(),lines.begin()+cut,lines.end());
            lines.swap(tail);
            retired+=cut;
            prefix=next;
        }
        full=cursor;
        return true;
    }
};
struct File {
    const char* path;
    FILE* stream=nullptr;
    bool begin(std::uint64_t offset){
        stream=std::fopen(path,"r+b");
        if(!stream)return false;
        if(!_fseeki64(stream,0,SEEK_END)&&_ftelli64(stream)>=static_cast<__int64>(offset)&&
            !_fseeki64(stream,static_cast<__int64>(offset),SEEK_SET))return true;
        std::fclose(stream);
        stream=nullptr;
        return false;
    }
    bool write(const char* data,size_t n){return std::fwrite(data,1,n,stream)==n;}
    bool finish(){
        const bool ok=!std::ferror(stream)&&!std::fflush(stream);
        return std::fclose(stream)==0&&ok;
    }
};
}
