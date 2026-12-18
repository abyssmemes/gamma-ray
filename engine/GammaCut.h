#pragma once
// XZ rectangle or XYZ volume, also used by the R4 loader before uploading the level buffers.
namespace GammaCut {
constexpr float limits[]={208,288,392,552};
inline float axis(const Fvector& p,int side){return side<2?p.x:(side<4?p.z:p.y);}
inline float along(const Fvector& p,int side){return side<2?p.z:p.x;}
struct Polygon {
    Fvector v[10];
    int n=0;
    double area()const{
        double sum=0;
        for(int i=1;i+1<n;i++)
            sum+=double(v[i].z-v[0].z)*(v[i+1].x-v[0].x)-double(v[i].x-v[0].x)*(v[i+1].z-v[0].z);
        return sum*.5;
    }
    template<class Emit> void triangles(Emit emit)const{
        for(int i=1;i+1<n;++i){
            Fvector a,b,c;
            a.sub(v[i],v[0]);b.sub(v[i+1],v[0]);c.crossproduct(a,b);
            if(c.square_magnitude()>1e-12f)emit(v[0],v[i],v[i+1]);
        }
    }
};
struct Slice {
    Polygon inside,outside[6];
    bool split(const Fvector& a,const Fvector& b,const Fvector& c,const float* planes=limits,bool vertical=false,bool volume=false){
        const int count=volume?6:4;
        for(int s=0;s<count;s++){
            const float sign=s%2?-1.f:1.f;
            if((axis(a,s)-planes[s])*sign<=0 && (axis(b,s)-planes[s])*sign<=0 &&
               (axis(c,s)-planes[s])*sign<=0)return false;
        }
        inside={ {a,b,c},3 };
        for(int s=0;s<count;s++){
            Polygon keep;
            auto& rest=outside[s];
            for(int i=0;i<inside.n;i++){
                const auto& p=inside.v[i];
                const auto& q=inside.v[(i+1)%inside.n];
                float d=(axis(p,s)-planes[s])*(s%2?-1.f:1.f);
                float e=(axis(q,s)-planes[s])*(s%2?-1.f:1.f);
                if(d>=0)keep.v[keep.n++]=p;
                if(d<=0)rest.v[rest.n++]=p;
                if(d*e<0){
                    // Canonical order gives both neighbours the same float bits.
                    Fvector r;
                    if(d>0)r.lerp(p,q,d/(d-e));else r.lerp(q,p,e/(e-d));
                    if(p.x==q.x)r.x=p.x;
                    if(p.z==q.z)r.z=p.z;
                    if(p.y==q.y)r.y=p.y;
                    (s<2?r.x:(s<4?r.z:r.y))=planes[s];
                    keep.v[keep.n++]=rest.v[rest.n++]=r;
                }
            }
            inside=keep;
            if(inside.n<3)return false;
        }
        return vertical||_abs(inside.area())>1.e-9;
    }
};

inline void collect(const Polygon& p,std::vector<Fvector>* edge){
    for(int s=0;s<4;s++)for(int k=0;k<p.n;k++)
        if(axis(p.v[k],s)==limits[s])edge[s].push_back(p.v[k]);
}
// The full resolution render mesh and CFORM can use different subdivisions.
// Each must meet its own boundary exactly.
template<class Model> bool stitch(std::vector<Fvector>* outer,Model model,std::vector<Fvector>& skirt){
    for(int s=0;s<4;s++){
        auto& edge=outer[s];
        std::sort(edge.begin(),edge.end(),[s](const Fvector& a,const Fvector& b){return along(a,s)<along(b,s);});
        edge.erase(std::unique(edge.begin(),edge.end(),[s](const Fvector& a,const Fvector& b){
            return along(a,s)==along(b,s)&&_abs(a.y-b.y)<.001f;
        }),edge.end());
        int start=s<2?2:0;
        if(edge.size()<2||along(edge.front(),s)!=limits[start]||along(edge.back(),s)!=limits[start+1])return false;
        for(size_t j=1;j<edge.size();j++)if(along(edge[j-1],s)>=along(edge[j],s)){
            Msg("! Gamma cut: ambiguous at %f (%f vs %f)",along(edge[j],s),edge[j].y,edge[j-1].y);return false;
        }
        std::vector<Fvector> inner;
        if(s<2){
            for(int i=2;i>=0;i--){
                const auto& m=model(i);
                for(int j=m.get_verts_count()/129-1-(i==2?0:1);j>=0;j--)
                    inner.push_back(m.get_verts()[j*129+s*128]);
            }
        }else{
            const auto* v=model(s==2?2:0).get_verts()+(s==2?128*129:0);
            inner.assign(v,v+129);
        }
        // Zip the two polylines by relative distance, including every native
        // intersection and every GRT sample. The corners share their diagonal.
        size_t inPos=0,outPos=0;
        while(inPos+1<inner.size()||outPos+1<edge.size()){
            auto a=inner[inPos],b=edge[outPos];
            const bool advance=outPos+1==edge.size() || (inPos+1<inner.size() &&
                (along(inner[inPos+1],s)-along(inner.front(),s))*(limits[start+1]-limits[start]) <
                (along(edge[outPos+1],s)-limits[start])*(along(inner.back(),s)-along(inner.front(),s)));
            auto c=advance?inner[++inPos]:edge[++outPos];
            if((b.z-a.z)*(c.x-a.x)<(b.x-a.x)*(c.z-a.z))std::swap(a,b);
            skirt.insert(skirt.end(),{a,b,c});
        }
    }
    return true;
}
}
