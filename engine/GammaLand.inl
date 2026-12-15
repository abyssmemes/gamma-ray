#include "GammaLand.h"
namespace GammaLand {
static std::vector<Surface> rows[3];
const Surface* shading(const CDB::MODEL* owner,int i){
    return GammaSpatial::part(owner,i)&&!rows[i].empty()?rows[i].data():nullptr;
}
static void clear(){
    for(auto& r:rows)std::vector<Surface>().swap(r);
}
struct Mesh {
    std::vector<Fvector> vertices;
    std::vector<CDB::TRI> faces;
    void build(GammaSpatial::Part& p){
        p.bounds.invalidate();
        for(const auto& v:vertices)p.bounds.modify(v);
        p.surfaces.assign(faces.size(),6);
        p.model.build(vertices.data(),int(vertices.size()),faces.data(),int(faces.size()),nullptr,nullptr,false);
    }
};
static bool load(Mesh& mesh,int index,unsigned material,unsigned sector){
    const unsigned width=129,depth=index==1?33:129;
    const float north=index==0?544.f:index==1?480.f:464.f;
    const std::string prefix=strstr(Core.Params,"-gamma_custom")?"gamma-sculpt-":"gamma-land-";
    const std::string filename=prefix+std::to_string(index)+".grt";
    std::ifstream in(filename,std::ios::binary);
    unsigned h[4]{};
    if(!in.read((char*)h,sizeof h)||memcmp(h,"GRT1",4)||h[1]!=unsigned(index)||
       h[2]!=width*depth||h[3]!=2*(width-1)*(depth-1))return false;
    static_assert(sizeof(Fvector)==12 && sizeof(Surface)==16,"GRT1 layout");
    auto& vertices=mesh.vertices;vertices.resize(h[2]);
    auto& faces=mesh.faces;faces.resize(h[3]);
    if(!in.read((char*)vertices.data(),vertices.size()*sizeof(Fvector)))return false;
    for(unsigned k=0;k<h[2];k++){
        const auto& v=vertices[k];
        if(v.x!=216.f+.5f*(k%width)||v.z!=north-.5f*(k/width)||!(v.y>-16&&v.y<45))return false;
    }
    for(unsigned k=0;k<h[3];k++){
        const unsigned a=k/2+(k/2)/(width-1);
        unsigned f[4];
        if(!in.read((char*)f,sizeof f)||f[0]!=a+((k&1)?width:0)||f[1]!=a+1||
            f[2]!=a+width+(k&1)||f[3]!=6)return false;
        auto& t=faces[k];
        for(int j=0;j<3;++j)t.verts[j]=f[j];
        t.dummy=0;t.material=material;t.sector=sector;
    }
    auto& attrs=rows[index];attrs.resize(h[2]);
    if(!in.read((char*)attrs.data(),attrs.size()*sizeof(Surface))||in.peek()!=EOF)return false;
    for(const auto& s:attrs){
        if(!(s.blend>=0 && s.blend<=1 && s.normal.y>0 && _abs(s.normal.square_magnitude()-1)<.0001f))return false;
    }
    return true;
}
static bool aligned(const Mesh* p){
    for(int i=1;i<3;i++){
        const auto& left=p[i-1].vertices;
        const auto* a=left.data()+left.size()-129;
        const auto* b=p[i].vertices.data();
        if(memcmp(a,b,129*sizeof(Fvector))||
           memcmp(rows[i-1].data()+rows[i-1].size()-129,rows[i].data(),129*sizeof(Surface)))return false;
        for(int j=0;j<129;j++)
            if(_abs(a[j-129].y-2*a[j].y+b[j+129].y)>.11f)return false;
    }
    return true;
}
}
