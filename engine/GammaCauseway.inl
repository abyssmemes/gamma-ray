// Physical strip between the two surveyed navigation fringes. The renderer
// streams tiles from these same vertices, preserving the support diagonal.
namespace GammaCauseway {
constexpr int width=65,half=width/2;
static const CDB::MODEL* cutting=nullptr;
static Fvector from{},to{};
static void readLine(){
    std::ifstream in("gamma-zones.gru");
    std::string row;
    for(int n=0;n<6;++n)std::getline(in,row);
    in>>row>>from.x>>from.y>>from.z>>to.x>>to.y>>to.z;
    R_ASSERT2(in&&row=="trail"&&_valid(from)&&_valid(to)&&from.z-to.z>64&&from.z-to.z<3000,"Bad SDK trail");
}
// Clip perimeter barriers and fence panels only along the trail. Work in skewed
// coordinates so even very long barrier faces retain both outside pieces.
static void openEdge(CDB::MODEL* m,Fvector*& v,int& nv,CDB::TRI*& t,int& nt){
    if(m!=cutting)return;
    auto line=[](float z){return from.x+(to.x-from.x)*((from.z-z)/(from.z-to.z));};
    const float plane[]={-3.25f,3.25f,to.z+1,from.z-1};
    std::vector<Fvector> points;
    std::vector<CDB::TRI> extra;
    int count=0;
    for(int i=0;i<nt;++i){
        auto tri=t[i];
        if(tri.material==0||tri.material==45||tri.material==23){
            Fvector q[3];
            for(int j=0;j<3;j++){q[j]=v[tri.verts[j]];q[j].x-=line(q[j].z);}
            GammaCut::Slice clip;
            if(clip.split(q[0],q[1],q[2],plane,true)){
                for(auto& piece:clip.outside)piece.triangles([&](Fvector a,Fvector b,Fvector c){
                    auto face=tri;unsigned k=0;
                    for(auto p:{a,b,c}){
                        face.verts[k++]=nv+unsigned(points.size());
                        p.x+=line(p.z);points.push_back(p);
                    }
                    extra.push_back(face);
                });
                continue;
            }
        }
        t[count++]=tri;
    }
    Msg("* Gamma crossing: clipped %d barrier faces",nt-count);
    nt=count;
    if(points.empty())return;
    auto* vertices=CALLOC(Fvector,nv+int(points.size()));
    auto* triangles=CALLOC(CDB::TRI,nt+int(extra.size()));
    memcpy(vertices,v,sizeof(Fvector)*nv);memcpy(vertices+nv,points.data(),sizeof(Fvector)*points.size());
    memcpy(triangles,t,sizeof(CDB::TRI)*nt);memcpy(triangles+nt,extra.data(),sizeof(CDB::TRI)*extra.size());
    CFREE(v);CFREE(t);v=vertices;t=triangles;nv+=int(points.size());nt+=int(extra.size());
}
static void build(GammaSpatial::Part& dst,int base,const GammaSpatial::Part& north,
                  const GammaSpatial::Part& south,Fvector start,Fvector end){
    const float length=start.z-end.z;
    R_ASSERT2(length>64&&length<3000&&_abs(end.x-start.x)<150,"Unsupported trail span");
    const int rows=int(ceilf(length));
    const float dz=length/rows,slopeLimit=.43f;
    const float seam=(north.bounds.min.z+south.bounds.max.z)*.5f;
    std::vector<float> heights(rows+1);
    std::vector<Fvector> centers(rows+1);
    unsigned sector[2]{};
    CDB::COLLIDER ray;
    ray.ray_options(CDB::OPT_CULL);
    for(int r=0;r<=rows;r++){
        const float t=float(r)/rows;
        auto& p=centers[r];
        p.lerp(start,end,t);
        float gap=std::min(north.bounds.min.z-p.z,p.z-south.bounds.max.z);
        p.x+=std::clamp(gap/50.f,0.f,1.f)*(7*sinf(.025f*r)+3*sinf(.057f*r));
        heights[r]=p.y;
        if(gap>2)continue;
        const int side=p.z<seam;
        auto* model=side?&south.model:&north.model;
        float high=-1000;
        for(float lateral:{0.f,-1.f,1.f}){
            Fvector q=p;q.y=100;q.x+=lateral;
            ray.ray_query(model,q,Fvector{0,-1,0},150);
            for(auto* hit=ray.r_begin();hit!=ray.r_end();++hit){
                const auto& f=model->get_tris()[hit->id];
                const auto* v=model->get_verts();
                Fvector normal;normal.mknormal(v[f.verts[0]],v[f.verts[1]],v[f.verts[2]]);
                const float y=q.y-hit->range;
                if(normal.y<.36f||y>p.y+29||hit->material==45||hit->material==0||hit->material==23)continue;
                if(high<y){
                    high=y;
                    if(!r||r==rows)sector[side]=hit->sector;
                }
            }
        }
        if(high>-1000){
            // The top hit can be a canopy or roof. Anchor both approaches
            // to AI ground and never let high scenery lift the trail ends.
            const float ceiling=std::min(start.y+r*slopeLimit*dz,end.y+(rows-r)*slopeLimit*dz);
            heights[r]=std::min(ceiling,high)+.17f;
        }
        if(!r||r==rows)heights[r]=p.y+.17f;
    }
    R_ASSERT2(sector[0]&&sector[1],"Trail endpoint has no collision sector");
    // Upper envelope with a bounded longitudinal grade. Taper the two
    // approach lips into existing terrain instead of stacking coplanar faces.
    const float slope=.44f*dz;
    for(int r=1;r<=rows;r++)heights[r]=std::max(heights[r],heights[r-1]-slope);
    for(int r=rows-1;r>=0;r--)heights[r]=std::max(heights[r],heights[r+1]-slope);
    std::vector<Fvector> vertices;
    std::vector<CDB::TRI> faces;
    vertices.reserve((rows+1)*width);faces.reserve(rows*2*(width-1));
    dst.bounds.invalidate();dst.base=base;
    for(int r=0;r<=rows;r++){
        const auto& p=centers[r];
        const float gap=std::min(north.bounds.min.z-p.z,p.z-south.bounds.max.z);
        const float wide=std::clamp((gap+15.f)/40.f,0.f,1.f);
        for(int i=-half;i<=half;i++){
            const float x=i*(.13f+2.87f*wide),d=_abs(x);
            const float bank=std::clamp((d-3)/8.f,0.f,1.f);
            const float relief=1.6f*sinf(.05f*x+.033f*r)+.89f*sinf(.14f*x-.07f*r)+.37f*cosf(.38f*x+.12f*r);
            const float lip=std::max(0.f,1.f-std::min(r,rows-r)*.25f);
            Fvector v{p.x+x,heights[r]-.035f*std::min(d,4.f)+bank*(relief-.46f)-.2f*lip,p.z};
            vertices.push_back(v);dst.bounds.modify(v);
        }
        if(!r)continue;
        for(int i=0;i<width-1;i++){
            unsigned a=(r-1)*width+i;
            auto face=[&](unsigned x,unsigned y,unsigned z){
                CDB::TRI tri{};tri.verts[0]=x;tri.verts[1]=y;tri.verts[2]=z;
                tri.material=7;tri.sector=sector[p.z<seam];faces.push_back(tri);
            };
            face(a,a+1,a+width);face(a+width,a+1,a+width+1);
        }
    }
    dst.model.build(vertices.data(),int(vertices.size()),faces.data(),int(faces.size()),nullptr,nullptr,false);
    Msg("* Gamma crossing: %u rows %u faces sectors %u %u ends %.3f %.3f",rows,unsigned(faces.size()),
        sector[0],sector[1],heights.front()-start.y,heights.back()-end.y);
}
}
