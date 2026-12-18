#pragma once
// Static X-Ray level data. No render-device objects, virtual filesystem or
// D3DX declarations are needed to interpret the little-endian file format.
#include "GammaFrame12.h"
#include <cmath>
#include <cstdint>
#include <cstring>
#include <string>
#include <vector>

namespace GammaLevel12 {
namespace F=GammaFrame12;
struct Bytes {
    const uint8_t* p=nullptr;
    size_t n=0;
    bool take(size_t len,Bytes& out){
        if(!p||len>n)return false;
        out={p,len};p+=len;n-=len;return true;
    }
    bool copy(void* dst,size_t len){
        Bytes b;if(!take(len,b))return false;
        std::memcpy(dst,b.p,len);return true;
    }
    bool word(unsigned& value){return copy(&value,4);}
    bool chunk(unsigned& id,Bytes& out){
        unsigned len;
        return word(id)&&!(id&0x80000000u)&&word(len)&&take(len,out);
    }
    bool text(std::string& out){
        const auto end=static_cast<const uint8_t*>(std::memchr(p,0,n));
        if(!end||end-p>2048)return false;
        out.assign(reinterpret_cast<const char*>(p),end-p);
        n-=end-p+1;p=end+1;return true;
    }
};
template<size_t N> bool directory(Bytes input,Bytes (&entries)[N]){
    while(input.n){
        unsigned id;Bytes b;
        if(!input.chunk(id,b))return false;
        if(id<N){
            if(entries[id].p)return false;
            entries[id]=b;
        }
    }
    return true;
}
struct Material {std::string shader,texture;};
struct Window {unsigned offset;uint16_t faces,points;};
static_assert(sizeof(Window)==8);
inline bool windows(Bytes& data,Window& first){
    Bytes unused,items;unsigned count;
    if(!data.take(16,unused)||!data.word(count)||count>1048576||!data.take(size_t(count)*8,items))return false;
    return !count||items.copy(&first,sizeof(first));
}
struct Layout {
    struct Stream {
        Bytes data;
        unsigned count=0,stride=0;
        int normal=-1,uv=-1;
        bool floatUV=false;
    };
    std::vector<Stream> vb;
    std::vector<Bytes> ib;
    std::vector<Window> slides;
    bool parse(Bytes file){
        Bytes entries[12]{};
        if(!directory(file,entries))return false;
        auto vertices=entries[9],indices=entries[10],sw=entries[11];
        unsigned count;
        if(!vertices.word(count)||!count||count>65536)return false;
        vb.resize(count);
        for(auto& stream:vb){
            // X-Ray serializes each declaration as stream/offset/type/method/usage/index.
            constexpr unsigned widths[]={4,8,12,16,4,4,4,8,4,4,8,4,8,4,4,4,8};
            bool position=false;
            for(unsigned i=0;;++i){
                uint8_t d[8];
                if(i>64||!vertices.copy(d,8))return false;
                if(d[0]==255)break;
                unsigned offset=d[2]+256u*d[3],type=d[4];
                if(d[0]||d[1]||type>=17)return false;
                unsigned end=offset+widths[type];
                if(end>256)return false;
                if(stream.stride<end)stream.stride=end;
                if(d[7])continue;
                if(d[6]==0)position=offset==0&&type==2;
                if(d[6]==3)stream.normal=int(offset);
                if(d[6]==5){stream.uv=int(offset);stream.floatUV=type==1;}
            }
            if(!position||!vertices.word(stream.count)||!stream.count||stream.count>2097152||
               stream.normal+4>int(stream.stride)||stream.uv+(stream.floatUV?8:4)>int(stream.stride)||
               !vertices.take(size_t(stream.count)*stream.stride,stream.data))return false;
        }
        if(!indices.word(count)||!count||count>65536)return false;
        ib.resize(count);
        for(auto& span:ib){
            unsigned length;
            if(!indices.word(length)||!length||length>32*1024*1024||!indices.take(size_t(length)*2,span))return false;
        }
        if(sw.p){
            if(!sw.word(count)||count>65536)return false;
            slides.resize(count);
            for(auto& slide:slides)if(!windows(sw,slide))return false;
        }
        return true;
    }
    static bool unpack(const Stream& stream,std::vector<F::Vertex>& out){
        out.resize(stream.count);
        for(unsigned i=0;i<stream.count;++i){
            auto& v=out[i];v={};
            auto* src=stream.data.p+size_t(i)*stream.stride;
            std::memcpy(&v.x,src,12);v.ny=1;
            if(stream.normal>=0){
                const auto* normal=src+stream.normal;
                v.nx=normal[2]/127.5f-1;v.ny=normal[1]/127.5f-1;v.nz=normal[0]/127.5f-1;
            }
            if(stream.uv>=0){
                auto* uv=src+stream.uv;
                if(stream.floatUV)std::memcpy(&v.u,uv,8);
                else{int16_t t[2];std::memcpy(t,uv,4);v.u=t[0]/1024.f;v.v=t[1]/1024.f;}
            }
            if(!std::isfinite(v.x)||!std::isfinite(v.y)||!std::isfinite(v.z)||
               !std::isfinite(v.u)||!std::isfinite(v.v))return false;
        }
        return true;
    }
};
struct Level {
    std::vector<Material> materials;
    std::vector<F::Mesh> meshes;
    bool parse(Bytes file,const Layout& geometry,bool flipZ){
        Bytes entries[4]{};
        if(!directory(file,entries))return false;
        auto names=entries[2],visuals=entries[3];
        unsigned count;
        if(!names.word(count)||count<2||count>65534)return false;
        materials.resize(count);
        for(auto& mat:materials){
            std::string line;
            if(!names.text(line))return false;
            if(line.empty())continue;
            const auto slash=line.find('/');
            if(slash==std::string::npos)return false;
            mat.shader=line.substr(0,slash);
            mat.texture=line.substr(slash+1,line.find(',',slash+1)-slash-1);
            for(auto& c:mat.shader)if(c>='A'&&c<='Z')c+='a'-'A';
            if(mat.texture.size()>220||mat.texture.find("..")!=std::string::npos||
               mat.texture.find(':')!=std::string::npos||mat.texture.find_first_of("/\\$")==0)mat.texture.clear();
        }
        while(visuals.n){
            unsigned id;Bytes object,fields[22]{};
            if(!visuals.chunk(id,object)||!directory(object,fields))return false;
            const auto header=fields[1];
            if(header.n<44||header.p[0]!=4)return false;
            const auto kind=header.p[1];
            if(kind!=0&&kind!=2&&kind!=7&&kind!=11)continue;
            F::Mesh m{};
            m.shader=header.p[2]+256u*header.p[3];
            if(!m.shader||!fields[21].p)continue;
            if(m.shader>=count||!fields[21].copy(&m.vb,24))return false;
            std::memcpy(&m.bounds,header.p+28,16);
            m.model[0].x=m.model[1].y=m.model[2].z=m.model[3].w=1;
            Window slide{};
            if(kind==7||kind==11){
                if(!fields[12].copy(m.model,64))return false;
                m.kind=1;
                if(kind==11&&fields[20].p){
                    unsigned index;
                    if(!fields[20].word(index)||index>=geometry.slides.size())return false;
                    slide=geometry.slides[index];
                }
            }else if(kind==2&&fields[6].p&&!windows(fields[6],slide))return false;
            if(slide.faces){
                if(slide.offset>m.length||slide.faces*3u>m.length-slide.offset||m.start>UINT32_MAX-slide.offset)return false;
                m.start+=slide.offset;m.length=slide.faces*3u;
            }
            if(m.vb>=geometry.vb.size()||m.ib>=geometry.ib.size())return false;
            auto vc=geometry.vb[m.vb].count;auto ic=geometry.ib[m.ib].n/2;
            if(!m.length||m.length%3||!m.count||m.base>vc||m.count>vc-m.base||m.start>ic||m.length>ic-m.start)return false;
            const auto finite=[](F::Vec v){
                return std::isfinite(v.x)&&std::isfinite(v.y)&&std::isfinite(v.z)&&std::isfinite(v.w);
            };
            if(!finite(m.bounds)||m.bounds.w<0)return false;
            for(const auto& row:m.model)if(!finite(row))return false;
            const auto& shader=materials[m.shader].shader;
            if(shader.find("water")!=std::string::npos)m.kind|=6;
            else if(shader.find("trans")!=std::string::npos||shader.find("glass")!=std::string::npos||
                    shader.find("lightplanes")!=std::string::npos)m.kind|=2;
            if(flipZ){
                m.bounds.z=-m.bounds.z;
                for(auto& row:m.model)row.z=-row.z;
            }
            if(meshes.size()>=1048576)return false;
            meshes.push_back(m);
        }
        return !meshes.empty();
    }
};
}
