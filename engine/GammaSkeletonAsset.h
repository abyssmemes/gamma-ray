#pragma once
#include "scene/resources/animation.h"
#include "scene/resources/mesh.h"
#include "core/io/marshalls.h"

// OGF v4 skeleton surfaces and OMF motion banks. Byte spans live for one
// call only. Retain the packed bank rather than all decoded animation keys.
namespace GammaOgf {
struct Span {
    const uint8_t *p=nullptr;
    uint32_t left=0;
    bool ok=true;
    Span take(uint32_t size) {
        if (!ok || size>left) { ok=false; return {nullptr,0,false}; }
        Span part{p,size};
        p+=size;
        left-=size;
        return part;
    }
    uint8_t byte(){ auto s=take(1);return s.ok?s.p[0]:0; }
    uint16_t word(){ auto s=take(2);return s.ok?decode_uint16(s.p):0; }
    uint32_t dword(){ auto s=take(4);return s.ok?decode_uint32(s.p):0; }
    float number(){
        auto s=take(4);
        float value=s.ok?decode_float(s.p):0;
        if (!Math::is_finite(value)) ok=false;
        return value;
    }
    Vector3 vec() {
        const float x=number(),y=number(),z=number();
        return Vector3(x,y,-z);
    }
    String name(){
        uint32_t n=0;
        while(n<left && n<512 && p[n])++n;
        if(n==left || n==512){ok=false;return {};}
        const auto s=take(n+1);
        return s.ok ? String::utf8(reinterpret_cast<const char*>(s.p),n).to_lower() : String();
    }
    bool sections(HashMap<uint32_t,Span> &out, uint32_t limit=128) {
        while(ok && left) {
            const uint32_t id=dword(),bytes=dword();
            if((id&0x80000000U)||out.has(id)||out.size()>=limit||!ok)return false;
            out.insert(id,take(bytes));
        }
        return ok;
    }
    bool done() const {return ok && !left;}
};
using Chunks=HashMap<uint32_t,Span>;

inline bool bone_name(const String &s){
    return !s.is_empty() && !s.contains(":") && !s.contains("/") && !s.contains("\\");
}
inline bool read_bones(Span names,Span ik,Array &out){
    uint32_t count=names.dword();
    if(!count||count>256)return false;
    HashMap<String,int> indices;
    PackedStringArray parents;
    for(uint32_t i=0;i<count;++i) {
        String name=names.name();
        if(!bone_name(name)||indices.has(name))return false;
        indices.insert(name,i);
        parents.push_back(names.name());
        names.take(60); // model-space bounding box
        const auto version=ik.dword();
        if(!ik.ok||version>1)return false;
        Dictionary b;
        b["name"]=name;
        b["material"]=ik.name();
        const int kind=ik.word();
        b["shape"]=kind;
        b["flags"]=ik.word();
        auto shape=ik.take(108);
        if(kind==1) {
            Basis axes;
            for(int j=0;j<3;++j)axes.set_column(j,shape.vec()*(j==2?-1:1));
            const Vector3 center=shape.vec();
            b["offset"]=Transform3D(axes,center);
            b["size"]=shape.vec().abs()*2;
        } else if(kind==2) {
            shape.take(60);
            b["center"]=shape.vec();
            b["radius"]=shape.number();
        } else if(kind==3) {
            shape.take(76);
            b["center"]=shape.vec();
            b["axis"]=shape.vec();
            b["height"]=shape.number();
            b["radius"]=shape.number();
        }
        if(!shape.ok)return false;
        b["joint"]=ik.dword();
        PackedFloat32Array limits;
        for(int j=0;j<12;++j)limits.push_back(ik.number());
        b["limits"]=limits;
        b["spring"]=ik.number();
        b["damping"]=ik.number();
        b["joint_flags"]=ik.dword();
        b["break_force"]=ik.number();
        b["break_torque"]=ik.number();
        if(version)b["friction"]=ik.number();
        const Vector3 angles=-ik.vec(); // axial vector when mirroring Z
        const Vector3 origin=ik.vec();
        b["rest"]=Transform3D(Basis::from_euler(angles),origin);
        b["mass"]=ik.number();
        b["center_of_mass"]=ik.vec();
        if(!ik.ok||!names.ok)return false;
        out.push_back(b);
    }
    if(!names.done()||!ik.done())return false;
    int roots=0;
    for(int i=0;i<int(count);++i){
        auto *parent=indices.getptr(parents[i]);
        if(!parents[i].is_empty()&&!parent)return false;
        if(!parent)++roots;
        Dictionary b=out[i];
        b["parent"]=parent?*parent:-1;
        for(uint32_t j=0;parent;++j) {
            if(*parent==i||j>=count)return false;
            parent=indices.getptr(parents[*parent]);
        }
    }
    return roots==1;
}

inline bool surface(Span bytes,int bone_count,Dictionary &out){
    Chunks chunks;
    if(!bytes.sections(chunks)||!chunks.has(1)||!chunks.has(2)||!chunks.has(3)||!chunks.has(4))return false;
    auto header=chunks[1],tex=chunks[2],data=chunks[3],faces=chunks[4];
    if(header.byte()!=4)return false;
    const int type=header.byte();
    if(type!=4&&type!=5)return false;
    out["texture"]=tex.name().replace("\\","/");
    out["shader"]=tex.name();
    if(!tex.ok)return false;
    const uint32_t format=data.dword();
    int links=0;
    const uint32_t formats[]={0,0x12071980U,2*0x12071980U,4*0x12071980U,5*0x12071980U};
    for(int n=1;n<=4;n++)if(format==uint32_t(n)||format==formats[n])links=n;
    const int count=int(data.dword());
    const int stride[]={0,60,64,70,76};
    if(!links||count<3||count>65536||data.left!=uint32_t(count*stride[links]))return false;
    PackedVector3Array points,normals;
    PackedVector2Array uvs;
    PackedFloat32Array weights,tangents;
    PackedInt32Array bones,indices;
    points.resize(count);normals.resize(count);uvs.resize(count);
    bones.resize(count*4);weights.resize(count*4);tangents.resize(count*4);
    auto *p=points.ptrw(), *n=normals.ptrw();
    auto *uv=uvs.ptrw();
    auto *ids=bones.ptrw();
    auto *w=weights.ptrw(),*t=tangents.ptrw();
    for(int i=0;i<count;++i) {
        const int start=i*4;
        for(int j=0;j<4;++j){ids[start+j]=0;w[start+j]=0;}
        if(links>1)for(int j=0;j<links;++j)ids[start+j]=data.word();
        p[i]=data.vec();
        n[i]=data.vec().normalized();
        // Some OGF exporters left non-finite binormals on degenerate UV
        // triangles. Reconstruct only the tangent frame, never the position.
        auto frame=data.take(24);
        Vector3 tangent=frame.vec().slide(n[i]).normalized();
        if(!frame.ok||tangent.is_zero_approx()) {
            const Vector3 axis=Math::abs(n[i].y)<.9f?Vector3(0,1,0):Vector3(1,0,0);
            tangent=axis.cross(n[i]).normalized();
        }
        Vector3 bitangent=frame.vec();
        if(!frame.ok||bitangent.is_zero_approx())bitangent=n[i].cross(tangent);
        for(int j=0;j<3;++j)t[start+j]=tangent[j];
        t[start+3]=n[i].cross(tangent).dot(bitangent)<0?-1:1;
        float remaining=1;
        for(int j=0;j<links-1;++j) {
            const float influence=data.number();
            if(influence<-.001f||influence>remaining+.001f)return false;
            w[start+(links==2?1:j)]=CLAMP(influence,0.f,remaining);
            remaining-=w[start+(links==2?1:j)];
        }
        w[start+(links==2?0:links-1)]=remaining;
        uv[i].x=data.number();
        uv[i].y=data.number();
        if(links==1)ids[start]=int(data.dword());
        for(int j=0;j<links;++j)if(ids[start+j]<0||ids[start+j]>=bone_count)return false;
        if(!data.ok)return false;
    }
    const uint32_t total=faces.dword();
    if(!data.done()||!total||total>6000000||faces.left!=total*2)return false;
    uint32_t offset=0,length=total;
    if(chunks.has(6)){
        auto lod=chunks[6];
        lod.take(16);
        const auto windows=lod.dword();
        if(!windows||windows>65536||lod.left!=windows*8)return false;
        offset=lod.dword();
        length=lod.word()*3;
        if(lod.word()>count)return false;
    }
    if(!length||length%3||offset>total||length>total-offset)return false;
    faces.take(offset*2);
    indices.resize(length);
    int *index=indices.ptrw();
    for(uint32_t k=0;k<length;++k) {
        index[k]=faces.word();
        if(index[k]>=count)return false;
    }
    Array arrays;
    arrays.resize(Mesh::ARRAY_MAX);
    arrays[Mesh::ARRAY_VERTEX]=points;
    arrays[Mesh::ARRAY_NORMAL]=normals;
    arrays[Mesh::ARRAY_TANGENT]=tangents;
    arrays[Mesh::ARRAY_TEX_UV]=uvs;
    arrays[Mesh::ARRAY_BONES]=bones;
    arrays[Mesh::ARRAY_WEIGHTS]=weights;
    arrays[Mesh::ARRAY_INDEX]=indices;
    out["arrays"]=arrays;
    return true;
}
} // namespace GammaOgf

class GammaSkeletonAsset : public RefCounted {
    GDCLASS(GammaSkeletonAsset, RefCounted);
    using View=GammaOgf::Span;
    struct Slice { uint32_t pos, length; };
    HashMap<String,Slice> clips;
    PackedStringArray order;
    PackedByteArray bank;
protected:
    static void _bind_methods(){
        ClassDB::bind_static_method("GammaSkeletonAsset",D_METHOD("decode_model","data"),&GammaSkeletonAsset::decode_model);
        ClassDB::bind_method(D_METHOD("open_motions","data","bone_names"),&GammaSkeletonAsset::open_motions);
        ClassDB::bind_method(D_METHOD("clip_names"),&GammaSkeletonAsset::clip_names);
        ClassDB::bind_method(D_METHOD("animation","clip"),&GammaSkeletonAsset::animation);
    }
public:
    static Dictionary decode_model(const PackedByteArray &bytes) {
        if(bytes.size()<52||bytes.size()>(128<<20))return {};
        View src{bytes.ptr(),uint32_t(bytes.size())};
        GammaOgf::Chunks parts,children;
        if(!src.sections(parts)||!parts.has(1)||!parts.has(9)||!parts.has(13)||!parts.has(16))return {};
        auto header=parts[1];
        if(header.byte()!=4)return {};
        const auto type=header.byte();
        if(type!=3&&type!=10)return {};
        Array bones, surfaces;
        if(!GammaOgf::read_bones(parts[13],parts[16],bones))return {};
        if(!parts[9].sections(children,256)||children.is_empty())return {};
        for(uint32_t i=0;i<children.size();++i){
            Dictionary data;
            if(!children.has(i)||!GammaOgf::surface(children[i],bones.size(),data))return {};
            surfaces.push_back(data);
        }
        PackedStringArray refs;
        if(parts.has(24)){
            auto refs_data=parts[24];
            auto count=refs_data.dword();
            if(count>64)return {};
            for(uint32_t i=0;i<count;++i)refs.push_back(refs_data.name().replace("\\","/"));
            if(!refs_data.done())return {};
        } else if(parts.has(19)) {
            auto refs_data=parts[19];
            refs=refs_data.name().replace("\\","/").split(",",false);
            if(!refs_data.done()||refs.size()>64)return {};
        }
        Dictionary out;
        out["bones"]=bones;
        out["surfaces"]=surfaces;
        out["banks"]=refs;
        out["embedded"]=parts.has(14)&&parts.has(15);
        return out;
    }

    bool open_motions(const PackedByteArray &bytes,const PackedStringArray &names) {
        if(bytes.size()<16||bytes.size()>(128<<20)||names.is_empty()||names.size()>256)return false;
        View src{bytes.ptr(),uint32_t(bytes.size())};
        GammaOgf::Chunks parts,motions;
        if(!src.sections(parts)||!parts.has(14)||!parts.has(15))return false;
        View table=parts[15];
        const auto version=table.word(), groups=table.word();
        if(version<3||version>4||!groups||groups>64)return false;
        HashSet<String> available;
        for(const String &bone:names)if(GammaOgf::bone_name(bone))available.insert(bone);
        PackedStringArray remap;
        remap.resize(names.size());
        for(int part=0;part<groups;++part) {
            (void)table.name();
            const int count=table.word();
            if(!table.ok||count>names.size())return false;
            for(int i=0;i<count;++i){
                const auto name=table.name();
                const int index=int(table.dword());
                if(!table.ok||index<0||index>=names.size()||!remap[index].is_empty()||!available.has(name))return false;
                remap.set(index,name);
                available.erase(name);
            }
        }
        if(!available.is_empty()||remap.has(String())||!parts[14].sections(motions,16384)||!motions.has(0))return false;
        const auto count=motions[0].dword();
        if(count<1||count>=16384||count+1!=motions.size())return false;
        HashMap<String,Slice> next;
        for(uint32_t i=1;i<=count;++i){
            if(!motions.has(i))return false;
            auto block=motions[i];
            const String clip=block.name();
            if(clip.is_empty()||!block.ok||block.left<4||next.has(clip))return false;
            next.insert(clip,Slice{uint32_t(block.p-bytes.ptr()),block.left});
        }
        clips=std::move(next);
        bank=bytes;
        order=remap;
        return true;
    }
    PackedStringArray clip_names() const {
        PackedStringArray list;
        for(const auto &m:clips)list.push_back(m.key);
        return list;
    }

    Ref<Animation> animation(const String &clip) const {
        const auto *entry=clips.getptr(clip.to_lower());
        if(!entry)return {};
        View input{bank.ptr()+entry->pos,entry->length};
        const int count=int(input.dword());
        if(count<1||count>65535||count*order.size()>2000000)return {};
        Ref<Animation> anim;
        anim.instantiate();
        anim->set_length(count/30.0);
        anim->set_step(1.f/30.f);
        for(const String &bone:order){
            const NodePath path(String("Skeleton3D:")+bone);
            const int flags=input.byte();
            if(!input.ok||(flags&~15))return {};
            const bool floating=flags&8, wide=flags&4, fixed=flags&2, moving=flags&1;
            const int rotations=fixed?1:count;
            if(!fixed)input.take(4); // checksum
            View r=input.take(rotations*(floating?16:8));
            if(!r.ok)return {};
            const int rotation=anim->add_track(Animation::TYPE_ROTATION_3D);
            anim->track_set_path(rotation,path);
            Quaternion previous;
            for(int i=0;i<rotations;++i){
                auto component=[&](){return floating?r.number():float(int16_t(r.word()))/32767.f;};
                // X-Ray's row-vector convention transposes the rotation.
                // Mirror the resulting transform across the XY plane.
                const float x=component(),y=component(),z=component(),w=component();
                Quaternion q(x,y,-z,w);
                if(!r.ok||q.length_squared()<.0001f||q.length_squared()>4.f)return {};
                q.normalize();
                if(i&&q.dot(previous)<0)q=-q;
                anim->rotation_track_insert_key(rotation,i/30.0,q);
                previous=q;
            }
            View t;
            Vector3 offset,scale;
            if(moving){
                input.take(4);
                t=input.take(count*(floating?12:(wide?6:3)));
                if(!floating)scale=input.vec();
            }
            if(!moving||!floating)offset=input.vec();
            if(!input.ok)return {};
            const int translation=anim->add_track(Animation::TYPE_POSITION_3D);
            anim->track_set_path(translation,path);
            for(int i=0;i<(moving?count:1);++i){
                Vector3 v=offset;
                if(moving&&floating)v=t.vec();
                else if(moving)for(int j=0;j<3;++j)
                    v[j]+=scale[j]*(wide?int(int16_t(t.word())):int(int8_t(t.byte())));
                if(!t.ok||!v.is_finite())return {};
                anim->position_track_insert_key(translation,i/30.0,v);
            }
        }
        return input.done()?anim:Ref<Animation>();
    }
};
