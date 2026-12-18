// Physical strip between the two surveyed navigation fringes. The renderer
// streams tiles from these same vertices, preserving the support diagonal.
namespace GammaCauseway {
constexpr int width=GammaBiome::columns,half=width/2;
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
// A vertical probe can fall exactly on a diagonal shared by two triangles.
// Compute barycentrics in double precision from the actual CDB vertices.
// Rows have constant z and strictly increasing x, including the tapered ends.
static bool vertical(const CDB::MODEL& m,const Fvector& o,float length,CDB::RESULT& hit){
    const int rows=m.get_verts_count()/width-1;
    const auto* v=m.get_verts();
    if(rows<1||o.z>v[0].z||o.z<v[rows*width].z)return false;
    int low=0,high=rows;
    while(high-low>1){
        const int mid=(low+high)/2;
        if(v[mid*width].z>=o.z)low=mid;else high=mid;
    }
    const int row=low;
    const auto* a=v+row*width;
    const auto* b=a+width;
    const double t=(double(a->z)-o.z)/(double(a->z)-b->z);
    auto x=[&](int i){return double(a[i].x)+t*(double(b[i].x)-a[i].x);};
    low=0;high=width-1;
    if(o.x<x(low)||o.x>x(high))return false;
    while(high-low>1){
        const int mid=(low+high)/2;
        if(x(mid)<=o.x)low=mid;else high=mid;
    }
    const double split=double(a[high].x)+t*(double(b[low].x)-a[high].x);
    const bool second=o.x>split;
    const int id=(row*(width-1)+low)*2+int(second);
    const auto& tri=m.get_tris()[id];
    const double u=second?1-t:(o.x-x(low))/(double(a[high].x)-a[low].x);
    const double w=second?(o.x-split)/(double(b[high].x)-b[low].x):t;
    const auto& p=v[tri.verts[0]];
    const auto& q=v[tri.verts[1]];
    const auto& r=v[tri.verts[2]];
    const double d=double(o.y)-(p.y*(1-u-w)+q.y*u+r.y*w);
    if(d<=0||d>length)return false;
    hit.id=id;hit.u=float(u);hit.v=float(w);hit.range=float(d);
    hit.verts[0]=p;hit.verts[1]=q;hit.verts[2]=r;hit.dummy=tri.dummy;
    return true;
}
static void probe(const CDB::MODEL& m){
    CDB::COLLIDER raw;raw.ray_options(CDB::OPT_ONLYNEAREST);
    const auto* v=m.get_verts();
    unsigned missed=0,checked=0;
    for(int i=0;i<m.get_tris_count();i+=2){
        const auto& f=m.get_tris()[i];
        const auto& a=v[f.verts[0]];
        const auto& b=v[f.verts[1]];
        const auto& c=v[f.verts[2]];
        for(float mix:{0.f,.25f,.5f,.75f}){
            Fvector o;o.lerp(b,c,mix);
            // A rounded diagonal midpoint can lie just outside a sloping bank.
            if(o.x<=std::min(a.x,c.x)||i%(2*(width-1))==2*(width-2))continue;
            o.y+=.5f;
            CDB::RESULT hit{};
            R_ASSERT2(vertical(m,o,2.f,hit),"Uncovered causeway edge");
            Fvector p;p.mul(hit.verts[0],1-hit.u-hit.v).mad(hit.verts[1],hit.u).mad(hit.verts[2],hit.v);
            R_ASSERT2(_abs(o.x-p.x)<.001f&&_abs(o.z-p.z)<.001f&&_abs(o.y-p.y-hit.range)<.001f&&
                hit.u>=0&&hit.v>=0&&hit.u+hit.v<=1.00001f,"Bad causeway barycentrics");
            raw.ray_query(&m,o,Fvector{0,-1,0},2.f);
            if(!raw.r_count())++missed;
            else R_ASSERT2(_abs(raw.r_begin()->range-hit.range)<.001f,"Causeway height mismatch");
            ++checked;
        }
    }
    Msg("* Gamma vertical: %u edge probes, %u BVH misses",checked,missed);
}
static void surveyApproach(const GammaSpatial::Part& part){
    auto* out=_fsopen("gamma-city-approach.csv","w",_SH_DENYWR);
    if(!out)return;
    fputs("x,z,floor,mat,ceiling,barrier\n",out);
    const auto& m=part.model;
    CDB::COLLIDER ray;
    const auto* v=m.get_verts();
    for(int z=-2421;z>=-2770;--z)for(int x=-70;x<=185;++x){
        Fvector o{float(x),65.f,float(z)};
        float floor=-60,over=65;
        unsigned mat=0;
        ray.ray_options(0);
        ray.ray_query(&m,o,Fvector{0,-1,0},110);
        for(auto* it=ray.r_begin();it!=ray.r_end();++it){
            const auto* t=m.get_tris()[it->id].verts;
            Fvector n;n.mknormal(v[t[0]],v[t[1]],v[t[2]]);
            float y=o.y-it->range;
            if(n.y>.4f&&y<1.5f&&y>floor){floor=y;mat=it->material;}
            if(y>1.5f)over=std::min(over,y);
        }
        bool blocked=false;
        for(float h:{.5f,1.5f}){
            o.y=floor+h;
            ray.ray_options(CDB::OPT_ONLYFIRST);
            ray.ray_query(&m,o,Fvector{0,0,-1},1.03f);
            if(ray.r_count()){blocked=true;break;}
        }
        fprintf(out,"%d,%d,%.2f,%u,%.2f,%d\n",x,z,floor,mat,over,int(blocked));
    }
    fclose(out);
}
static void build(GammaSpatial::Part& dst,int base,const GammaSpatial::Part& north,
                  const GammaSpatial::Part& south,Fvector start,Fvector end){
    if(strstr(Core.Params,"-gamma_grove_survey"))surveyApproach(south);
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
        // Skirt the building beside the final AI landing instead of
        // following its rooftop and constructing a ramp over the wall.
        const float remain=p.z-end.z;
        if(remain>0&&remain<24.f)p.x+=2.12f*sinf(PI*powf(remain/24.f,.68f));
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
        if(remain<65.f)heights[r]=end.y+.13f;
        if(!r||r==rows)heights[r]=p.y+.17f;
    }
    R_ASSERT2(sector[0]&&sector[1],"Trail endpoint has no collision sector");
    // Upper envelope with a bounded longitudinal grade. Taper the two
    // approach lips into existing terrain instead of stacking coplanar faces.
    const float slope=.44f*dz;
    for(int r=1;r<=rows;r++)heights[r]=std::max(heights[r],heights[r-1]-slope);
    for(int r=rows-1;r>=0;r--)heights[r]=std::max(heights[r],heights[r+1]-slope);
    // Sample the native approach, preferring the authored ground to roofs
    // and other overhead geometry. Keep the centre walking surface intact.
    auto ground=[&](bool southSide,float x,float z,float fallback){
        const auto* m=southSide?&south.model:&north.model;
        Fvector o{x,100,z};
        ray.ray_query(m,o,Fvector{0,-1,0},175);
        float score=FLT_MAX,y=fallback;
        for(auto* it=ray.r_begin();it!=ray.r_end();++it){
            if(it->material==0||it->material==45||it->material==23)continue;
            const auto* v=m->get_verts();const auto* t=m->get_tris()[it->id].verts;
            Fvector n;n.mknormal(v[t[0]],v[t[1]],v[t[2]]);
            if(n.y<.4f)continue;
            const float h=o.y-it->range;
            float rank=_abs(h-fallback)+(it->material==13||it->material==7?0:6);
            if(rank<score){score=rank;y=h;}
        }
        return y;
    };
    for(const auto& pool:GammaBiome::basins){
        const int center=std::clamp(int((start.z-pool.z)/dz+.5f),0,rows);
        dst.water.push_back(heights[center]-.53f);
    }
    std::vector<Fvector> vertices;
    std::vector<CDB::TRI> faces;
    vertices.reserve((rows+1)*width);faces.reserve(rows*2*(width-1));
    dst.bounds.invalidate();dst.base=base;
    for(int r=0;r<=rows;r++){
        const auto& p=centers[r];
        const float gap=std::min(north.bounds.min.z-p.z,p.z-south.bounds.max.z);
        const bool towardCity=p.z<seam;
        const float wide=std::clamp((gap+48.f)/44.f,0.f,1.f);
        const float extent=wide*wide*(3-2*wide);
        const float lip=std::max(0.f,1.f-std::min(r,rows-r)*.25f);
        for(int i=-half;i<=half;i++){
            // Retain metre-scale samples near the track. The outer bands
            // fan out to both map edges, well beyond the old 96 m banks.
            const int k=abs(i);
            const float side=i<0?-1.f:1.f;
            const float edge=towardCity?699.f:663.f;
            const float a=std::min(1.f,k/32.f),b=std::max(0.f,(k-32.f)/32.f);
            const float inner=32.f+52.f*extent;
            const float outer=62.f+(edge-side*p.x-62.f)*extent;
            const float x=side*(a*inner+b*b*(outer-inner)),d=_abs(x);
            const float bank=std::clamp((d-3)/8.f,0.f,1.f);
            const float relief=1.6f*sinf(.05f*x+.033f*r)+.89f*sinf(.14f*x-.07f*r)+.37f*cosf(.38f*x+.12f*r);
            float y=heights[r]-.035f*std::min(d,4.f)+bank*(relief-.46f)-.2f*lip;
            const float u=p.x+x;
            if(gap<38.f&&d>3.f){
                const float z=towardCity?std::min(p.z,south.bounds.max.z-1.5f):std::max(p.z,north.bounds.min.z+1.5f);
                const float h=ground(towardCity,u,z,towardCity?end.y:start.y);
                const float w=std::clamp((38.f-gap)/38.f,0.f,1.f);
                const float width=std::clamp((d-3.f)/11.f,0.f,1.f);
                const float shoulder=std::clamp((d-7.f)/13.f,0.f,1.f);
                float edgeY=h+.12f+bank*(.51f+.44f*relief);
                if(gap<0.f)edgeY-=std::min(1.f,-gap/13.f)*shoulder*(1.9f+.5f*relief);
                y+=(edgeY-y)*w*w*(3-2*w)*width;
            }
            if(gap>0&&d>3.f){
                unsigned n=0;
                for(const auto& basin:GammaBiome::basins){
                    const float level=dst.water[n++];
                    const float w=basin.weight(u,p.z)*bank;
                    y+=(level-1.1f+.36f*relief-y)*w;
                }
            }
            Fvector v{u,y,p.z};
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
    if(strstr(Core.Params,"-gamma_trail_check"))probe(dst.model);
    Msg("* Gamma crossing: %u rows %u faces sectors %u %u ends %.3f %.3f",rows,unsigned(faces.size()),
        sector[0],sector[1],heights.front()-start.y,heights.back()-end.y);
}
}
