#include "GammaCut.h"
namespace GammaLand {
static std::vector<Fvector> rim;
const Fvector* border(unsigned& count){count=unsigned(rim.size());return rim.data();}

// Split the native mesh before OPCODE sees it. Keep the original arrays intact
// until the complete replacement, including all four outer edges, is ready.
static bool replace(GammaSpatial::Part* tiles,Fvector*& verts,int& nv,CDB::TRI*& tris,int& nt){
    using namespace GammaCut;
    std::vector<Fvector> extra,outer[4];
    std::vector<CDB::TRI> added;
    std::vector<int> removed;
    double area=0;
    auto emit=[&](CDB::TRI t,Fvector a,Fvector b,Fvector c){
        unsigned id=nv+unsigned(extra.size());
        extra.insert(extra.end(),{a,b,c});
        for(int k=0;k<3;k++)t.verts[k]=id+k;
        added.push_back(t);
    };
    for(int i=0;i<nt;i++){
        const auto& t=tris[i];
        // Remapped dirt and exposed cliff on the Zaton test site.
        if(t.material!=7&&t.material!=57)continue;
        Slice cut;
        if(!cut.split(verts[t.verts[0]],verts[t.verts[1]],verts[t.verts[2]]))continue;
        removed.push_back(i);
        area+=cut.inside.area();
        for(int s=0;s<4;s++){
            cut.outside[s].triangles([&](Fvector a,Fvector b,Fvector c){emit(t,a,b,c);});
        }
        collect(cut.inside,outer);
    }
    Msg("* Gamma cut: %d native faces, %.4f square metres",int(removed.size()),area);
    if(_abs(area-12800.)>.05)return false;
    std::vector<Fvector> skirt;
    if(!stitch(outer,[&](int i)->const CDB::MODEL&{return tiles[i].model;},skirt))return false;
    for(size_t i=0;i<skirt.size();i+=3)
        emit(tiles[0].model.get_tris()[0],skirt[i],skirt[i+1],skirt[i+2]);
    int newCount=nt-int(removed.size())+int(added.size());
    auto* newT=CALLOC(CDB::TRI,newCount);
    auto* newV=CALLOC(Fvector,nv+int(extra.size()));
    int src=0,dst=0;
    removed.push_back(nt);
    for(int end:removed){
        std::memcpy(newT+dst,tris+src,(end-src)*sizeof(*tris));
        dst+=end-src;src=end+1;
    }
    std::memcpy(newT+dst,added.data(),added.size()*sizeof(*tris));
    std::memcpy(newV,verts,nv*sizeof(*verts));
    std::memcpy(newV+nv,extra.data(),extra.size()*sizeof(*verts));
    CFREE(verts);CFREE(tris);
    verts=newV;tris=newT;nv+=int(extra.size());nt=newCount;
    rim.swap(skirt);
    Msg("* Gamma cut: %d transition triangles",int(rim.size()/3));
    return true;
}
}
