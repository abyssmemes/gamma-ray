// R4 loader side of the native renderer. Keep ranges, not pointers to AXR
// streams or D3D11 resources. Open level.geom only on native activation.
#include "GammaFrame12.h"
#include "../../xrEngine/Environment.h"
#include "../../xrEngine/GammaPlay.h"
namespace GammaFrame12 {
bool drawLevel12();
static void record(IReader* data,const ogf_header& h,dxRender_Visual* visual){
    if(!GammaPlayActive||GammaAtlasR4::loading||!h.shader_id)return;
    if(h.type!=MT_TREE_PM&&h.type!=MT_TREE_ST&&h.type!=MT_NORMAL&&h.type!=MT_PROGRESSIVE)return;
    if(data->find_chunk(OGF_GCONTAINER)<24)return;
    Mesh m{};
    m.vb=data->r_u32();m.base=data->r_u32();m.count=data->r_u32();
    m.ib=data->r_u32();m.start=data->r_u32();m.length=data->r_u32();
    m.shader=h.shader_id;
    m.bounds={h.bs.c.x,h.bs.c.y,h.bs.c.z,h.bs.r};
    Fmatrix model=Fidentity;
    if(h.type==MT_TREE_PM||h.type==MT_TREE_ST){
        if(data->find_chunk(OGF_TREEDEF2)<sizeof(model))return;
        data->r(&model,sizeof(model));m.kind=1;
        if(h.type==MT_TREE_PM&&data->find_chunk(OGF_SWICONTAINER)){
            auto* windows=RImplementation.getSWI(data->r_u32());
            if(windows&&windows->count){
                m.start+=windows->sw[0].offset;m.length=windows->sw[0].num_tris*3;
            }
        }
    }else if(h.type==MT_PROGRESSIVE&&data->find_chunk(OGF_SWIDATA)>=28){
        data->advance(16);
        if(data->r_u32()){m.start+=data->r_u32();m.length=data->r_u16()*3;}
    }
    if(visual&&visual->shader&&visual->shader->E[0]){
        const auto& f=visual->shader->E[0]->flags;
        if(f.isWater)m.kind|=6;
        else if(f.bStrictB2F)m.kind|=2;
    }
    memcpy(m.model,&model,sizeof(model));
    mesh(m);
}
static bool decode(CStreamReader* stream,bool vb){
    if(!stream)return false;
    unsigned count=stream->r_u32();
    if(count>65536)return false;
    for(unsigned id=0;id<count;id++){
        if(!vb){
            unsigned n=stream->r_u32();
            if(!n||n>32*1024*1024)return false;
            std::vector<u16> buf(n);stream->r(buf.data(),n*2);
            indices(id,buf.data(),n);
            continue;
        }
        D3DVERTEXELEMENT9 decl[MAXD3DDECLLENGTH+1];
        int normal=-1,uv=-1;bool floats=false;
        for(unsigned j=0;j<=MAXD3DDECLLENGTH;j++){
            auto& d=decl[j];stream->r(&d,sizeof(d));
            if(d.Stream==0xff)break;
            if(j==MAXD3DDECLLENGTH)return false;
            if(d.Usage==D3DDECLUSAGE_NORMAL)normal=d.Offset;
            if(d.Usage==D3DDECLUSAGE_TEXCOORD&&!d.UsageIndex){uv=d.Offset;floats=d.Type==D3DDECLTYPE_FLOAT2;}
        }
        unsigned n=stream->r_u32(),stride=D3DXGetDeclVertexSize(decl,0);
        if(!n||n>2097152||stride<12||stride>256||normal+4>int(stride)||uv+(floats?8:4)>int(stride))return false;
        std::vector<unsigned char> bytes(size_t(n)*stride);
        stream->r(bytes.data(),n*stride);
        std::vector<Vertex> decoded(n);
        for(unsigned j=0;j<n;j++){
            auto& v=decoded[j];
            auto* p=bytes.data()+size_t(j)*stride;
            memcpy(&v.x,p,12);v.ny=1;
            if(normal>=0){
                v.nx=p[normal+2]/127.5f-1;v.ny=p[normal+1]/127.5f-1;v.nz=p[normal]/127.5f-1;
            }
            if(uv>=0){
                if(floats)memcpy(&v.u,p+uv,8);
                else{short t[2];memcpy(t,p+uv,4);v.u=t[0]/1024.f;v.v=t[1]/1024.f;}
            }
        }
        vertices(id,decoded.data(),n);
    }
    return true;
}
void loadSky(){
    for(int j=0;j<2;j++){
        auto* active=g_pGamePersistent->Environment().Current[j];
        if(!active||!active->sky_texture_name.size())continue;
        string_path skyName;sprintf_s(skyName,"%s.dds",active->sky_texture_name.c_str());
        if(auto* image=FS.r_open("$game_textures$",skyName)){
            skyTexture(j,(const unsigned char*)image->pointer(),image->length());
            FS.r_close(image);
        }
    }
}
bool loadLevel(){
    auto* src=FS.rs_open("$level$","level.geom");
    if(!src)return false;
    auto* vb=src->open_chunk(fsL_VB);
    bool ok=decode(vb,true);if(vb)vb->close();
    auto* ib=src->open_chunk(fsL_IB);
    ok=ok&&decode(ib,false);if(ib)ib->close();
    FS.r_close(src);
    if(!ok)return false;
    loadSky();
    for(unsigned id=1;id<materials();id++){
        auto* name=textureName(id);
        if(!name||!*name)continue;
        string_path file;sprintf_s(file,"%s.dds",name);
        auto* tex=FS.r_open("$level$",file);
        if(!tex)tex=FS.r_open("$game_textures$",file);
        if(tex){
            texture(id,(const unsigned char*)tex->pointer(),tex->length());
            FS.r_close(tex);
        }
    }
    return true;
}
}
