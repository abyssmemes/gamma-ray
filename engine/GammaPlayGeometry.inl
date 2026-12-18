#include "GammaPlay.h"
#include "gamemtllib.h"

// Build one immutable CDB for the lifetime of this level. The input file and
// the ordinary on-disk cache are untouched. The normal game build callback
// remaps the appended material IDs along with the original CFORM.
static bool GammaPlayBuildLevel(CObjectSpace& space){
    auto* host=GammaPlayActive;
    if(!host)return false;
    host->firstAuthored=0;
#ifdef _M_X64
    if(!host->authoredCount || !host->authored || !strstr(Core.Params,"-no_cdb_cache"))return false;
    const char* folder=FS.get_path("$level$")->m_Add;
    const auto len=strlen(host->level);
    if(!folder||_strnicmp(folder,host->level,len)||
       (folder[len] && strcmp(folder+len,"\\") && strcmp(folder+len,"/")))return false;
    IReader* file=FS.r_open("$level$","level.cform");
    if(!file)return false;
    hdrCFORM h{};
    if(file->length()<sizeof(h)){FS.r_close(file);return false;}
    file->r(&h,sizeof(h));
    using DiskFace=CDB::TRI_DEPRECATED;
    static_assert(sizeof(DiskFace)==16,"CFORM disk triangle");
    const auto vb=size_t(h.vertcount)*sizeof(Fvector),ib=size_t(h.facecount)*sizeof(DiskFace);
    const auto count=host->authoredCount;
    if(h.version!=CFORM_CURRENT_VERSION||vb+ib>file->length()-sizeof(h)||
       count>GammaPlay::maxFaces||!h.facecount||!h.vertcount){
        FS.r_close(file);return false;
    }
    xr_vector<Fvector> points;
    xr_vector<DiskFace> faces;
    points.resize(h.vertcount+3*count);
    faces.resize(h.facecount+count);
    file->r(points.data(),u32(vb));file->r(faces.data(),u32(ib));
    FS.r_close(file);
    const auto def=GMLib.GetMaterialByIdx(GMLib.GetMaterialIdx("default"))->GetID();
    for(unsigned i=0;i<count;i++){
        auto &face=faces[h.facecount+i];
        face.dummy=0;
        face.material=def;
        face.sector=host->authored[i].flags>>16;
        for(unsigned j=0;j<3;j++){
            const auto *p=&host->authored[i].xyz[3*j];
            const unsigned index=h.vertcount+3*i+j;
            face.verts[j]=index;
            points[index].set(p[0],p[1],-p[2]);
            h.aabb.modify(points[index]);
        }
    }
    host->firstAuthored=h.facecount;
    h.vertcount+=3*count;h.facecount+=count;
    // ObjectSpace::Create expects the packed v4 disk layout even on x64.
    space.Create(points.data(),reinterpret_cast<CDB::TRI*>(faces.data()),h,
        build_callback,serialize_callback,deserialize_callback);
    Msg("* GRE shared collision: %u extra faces in %s",count,folder);
    return true;
#else
    return false;
#endif
}
