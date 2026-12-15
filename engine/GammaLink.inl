namespace GammaLink {

struct Header { unsigned version,nv,nt; Fbox bounds; };
struct Grid {
    int width;
    float west,north,step;
    std::vector<float> y;
    Grid(int w,float x,float z,float pitch):width(w),west(x),north(z),step(pitch),y(w*w,-10000.f){}
    void triangle(const Fvector& a,const Fvector& b,const Fvector& c){
        const double bx=b.x-a.x,bz=b.z-a.z,cx=c.x-a.x,cz=c.z-a.z,det=bx*cz-bz*cx;
        if(det>=-1e-7)return;
        int x0=std::max(0,int(ceilf((std::min({a.x,b.x,c.x})-west)/step)));
        int x1=std::min(width-1,int(floorf((std::max({a.x,b.x,c.x})-west)/step)));
        int z0=std::max(0,int(ceilf((north-std::max({a.z,b.z,c.z}))/step)));
        int z1=std::min(width-1,int(floorf((north-std::min({a.z,b.z,c.z}))/step)));
        for(int j=z0;j<=z1;j++)for(int i=x0;i<=x1;i++){
            double x=west+i*step-a.x,z=north-j*step-a.z;
            double u=(x*cz-z*cx)/det,v=(z*bx-x*bz)/det;
            if(u>=-1e-6&&v>=-1e-6&&u+v<=1.000001){
                auto& value=y[j*width+i];
                value=std::max(value,float(a.y+u*(b.y-a.y)+v*(c.y-a.y)));
            }
        }
    }
    bool read(){
        IReader* file=FS.r_open("$game_levels$","jupiter\\level.cform");
        if(!file)return false;
        Header h{};
        if(file->length()>=sizeof h)file->r(&h,sizeof h);
        bool ok=h.version==4&&sizeof h+size_t(h.nv)*sizeof(Fvector)+size_t(h.nt)*sizeof(CDB::TRI_DEPRECATED)==file->length();
        if(ok){
            const auto* v=(const Fvector*)file->pointer();
            const auto* t=(const CDB::TRI_DEPRECATED*)(v+h.nv);
            for(unsigned i=0;i<h.nt;i++){
                if(t[i].material!=15)continue;
                const auto* f=t[i].verts;
                if(f[0]>=h.nv||f[1]>=h.nv||f[2]>=h.nv){ok=false;break;}
                triangle(v[f[0]],v[f[1]],v[f[2]]);
            }
        }
        FS.r_close(file);
        return ok;
    }
};

// Sample only the local installation. Neither level's raw geometry is packaged.
static bool join(GammaLand::Mesh* mesh,const Fvector* v,const CDB::TRI* faces,int count){
    Grid north(129,216,544,.5f),south(129,160,576,.5f);
    if(!south.read()){Msg("! Gamma link: Jupiter CFORM unavailable");return false;}
    for(int i=0;i<count;i++)if(faces[i].material==7||faces[i].material==57){
        const auto* f=faces[i].verts;
        north.triangle(v[f[0]],v[f[1]],v[f[2]]);
    }
    for(auto* g:{&north,&south}){
        for(float y:g->y)if(!(y>-100&&y<100)){
            Msg("! Gamma link: incomplete ground at X %.0f",g->west);return false;
        }
    }
    constexpr int w=129;
    auto smooth=[](float t){t=std::clamp(t,0.f,1.f);return t*t*(3-2*t);};
    // Retain the authored perimeter. The centres are translated copies of
    // the two sampled surfaces, with their local slopes intact.
    const float dy[2]={3.7f,17.5f-south.y[64]};
    for(int s=0;s<2;s++){
        auto& tile=mesh[2*s].vertices;
        const auto& sampled=s?south.y:north.y;
        for(int j=0;j<w;j++)for(int i=0;i<w;i++){
            const int k=j*w+i;
            float a=smooth(std::min(i,128-i)/32.f)*smooth((s?128-j:j)/64.f);
            tile[k].y+=(sampled[k]+dy[s]-tile[k].y)*a;
        }
    }
    auto& a=mesh[0].vertices;
    auto& b=mesh[2].vertices;
    auto& mid=mesh[1].vertices;
    for(int i=0;i<w;i++){
        float h0=a[128*w+i].y,h1=b[i].y;
        float d0=h0-a[127*w+i].y,d1=b[w+i].y-h1;
        mid[i].y=h0;mid[32*w+i].y=h1;
        for(int j=1;j<32;j++){
            float t=(j-1)/30.f;
            mid[j*w+i].y=(h0+d0)*(1-smooth(t))+(h1-d1)*smooth(t)+
                t*(1-t)*30*((1-t)*d0-t*d1);
        }
    }
    auto height=[&](int i,int j){
        return j<128?a[j*w+i].y:j<160?mid[(j-128)*w+i].y:b[(j-160)*w+i].y;
    };
    for(int p=0;p<3;p++){
        const int offset=p==0?0:p==1?128:160;
        for(int k=0;k<int(mesh[p].vertices.size());k++){
            const int i=k%w,j=offset+k/w;
            const int l=std::max(0,i-1),r=std::min(128,i+1),u=std::max(0,j-1),d=std::min(288,j+1);
            auto& n=GammaLand::rows[p][k].normal;
            n.set(2*(height(l,j)-height(r,j))/(r-l),1,2*(height(i,d)-height(i,u))/(d-u)).normalize();
        }
    }
    Msg("* Gamma link: Zaton 216 544 Jupiter 160 576 samples 16641+16641 lift %.3f %.3f",dy[0],dy[1]);
    return true;
}
}
