namespace GammaBiome {
static std::vector<Plant> grove;
const Plant* plants(const CDB::MODEL* model,unsigned& n){
    n=GammaAtlas::current(model)?unsigned(grove.size()):0;
    return n?grove.data():nullptr;
}
static void build(GammaSpatial::Part& out,int base,const GammaSpatial::Part& road,const GammaSpatial::Part& trail,const GammaSpatial::Part& cityPart){
    grove.clear();
    std::vector<Fvector> vertices;
    std::vector<CDB::TRI> faces;
    unsigned state=836719,trees=0,first=0;
    auto unitSample=[&](){state=state*1664525u+1013904223u;return float(state>>8)/16777216.f;};
    out.bounds.invalidate();out.base=base;
    CDB::COLLIDER support;
    support.ray_options(CDB::OPT_ONLYNEAREST|CDB::OPT_CULL);
    auto cityFloor=[&](Fvector& p){
        Fvector o{p.x,26,p.z};
        support.ray_query(&cityPart.model,o,Fvector{0,-1,0},32);
        if(!support.r_count())return false;
        const auto* hit=support.r_begin();
        const float h=o.y-hit->range;
        if(h>1.3f||h< -1.9f)return false;
        p.y=std::max(p.y,h);
        return true;
    };
    auto place=[&](Fvector p,bool shrub,unsigned sector){
        grove.push_back({p,state,shrub});
        if(shrub)return;
        ++trees;
        // Closed hexagonal collision proxy at the same root as the R4 trunk.
        const unsigned start=unsigned(vertices.size());
        for(int k=0;k<6;k++){
            float phi=k*PI_MUL_2/6;
            for(int top=0;top<2;top++){
                float radius=top?.13f:.235f;
                Fvector pt{p.x+cosf(phi)*radius,p.y+(top?3.1f:-.48f),p.z+sinf(phi)*radius};
                vertices.push_back(pt);out.bounds.modify(pt);
            }
        }
        auto add=[&](unsigned a,unsigned b,unsigned c){
            CDB::TRI f{};f.material=11;f.sector=sector;
            f.verts[0]=start+a;f.verts[1]=start+b;f.verts[2]=start+c;faces.push_back(f);
        };
        for(unsigned j=0;j<12;j+=2){
            unsigned k=(j+2)%12;
            add(j,j+1,k);add(k,j+1,k+1);
            if(j&&k){add(0,j,k);add(1,k+1,j+1);}
        }
    };
    auto patch=[&](const GammaSpatial::Part& src,int width,int rows,bool city){
        const auto* pts=src.model.get_verts();
        const auto* facesIn=src.model.get_tris();
        unsigned stats[4]{};
        for(int row=2;row<rows-3;row++){
            const auto* v=pts+row*width;
            const float z=v->z;
            const float center=city?v[mid].x:GammaPass::guide.sample(-z).x;
            for(int i=0;i<width-1;i++){
                float dx=v[i+1].x-v[i].x;
                if(dx<.01f||_abs(v[i].x-center)>310.f)continue;
                // Denser undergrowth in stand edges, sparse emergent trees in water.
                const float thicket=.5f+.28f*sinf(z*.075f+v[i].x*.19f)+.22f*cosf(z*.131f-v[i].x*.075f);
                const float lateral=_abs(v[i].x-center);
                const float rate=lateral>95?.014f:lateral>48?.052f:.10f+.093f*thicket;
                ++stats[0];
                if(unitSample()>dx*rate)continue;
                ++stats[1];
                const CDB::TRI& face=facesIn[(row*(width-1)+i)*2+(unitSample()>.5f)];
                const auto &a=pts[face.verts[0]],&b=pts[face.verts[1]],&c=pts[face.verts[2]];
                Fvector normal;normal.mknormal(a,b,c);
                if(normal.y<.69f)continue;
                ++stats[2];
                const float u=sqrtf(unitSample()),w=unitSample()*u;
                Fvector p;p.mul(a,1-u).mad(b,u-w).mad(c,w);
                const float offset=_abs(p.x-(city?center:GammaPass::guide.sample(-p.z).x));
                bool shrub=unitSample()<(lateral>55?.12f:.47f);
                if(offset<(city?(shrub?2.55f:4.f):(shrub?4.45f:5.35f)))continue;
                ++stats[3];
                if(city){
                    if(p.z<-2641||p.z>-1775)continue;
                    if(p.z>-1964&&offset>14.f)continue;
                    if(p.z<-2420.f&&offset>10.f&&!cityFloor(p))continue;
                    bool flooded=false;
                    for(unsigned j=0;j<trail.water.size();j++){
                        if(basins[j].weight(p.x,p.z)>.05f&&p.y<trail.water[j]){
                            flooded=true;break;
                        }
                    }
                    if(flooded&&unitSample()>.13f)continue;
                    if(flooded)shrub=false;
                }
                else{
                    bool wet=false;
                    for(unsigned j=0;j<road.water.size();j++)
                        if(roadPools[j].weight(p.x,p.z)>.05f&&p.y<road.water[j])wet=true;
                    if(wet)continue;
                }
                place(p,shrub,face.sector);
            }
        }
        Msg("* Gamma grove: %d x %d cells %u density %u grade %u lane %u seed %u",width,rows,stats[0],stats[1],stats[2],stats[3],state);
    };
    patch(road,GammaPass::width,GammaPass::depth,false);
    first=unsigned(grove.size());
    patch(trail,columns,trail.model.get_verts_count()/columns,true);
    // Keep stands crossing the old rectangular boundary. Sample the full
    // vertical column and reject buildings, legacy props and paved surfaces.
    // Irregular margins and clearings leave the skyline open towards the city.
    for(int z=-2470;z>=-2644;z-=4)for(int x=-370;x<452;x+=4){
        float u=x+3.95f*unitSample(),w=z+3.95f*unitSample();
        int row=std::clamp(int((trail.model.get_verts()[0].z-w)+.5f),0,trail.model.get_verts_count()/columns-1);
        const auto* strip=trail.model.get_verts()+columns*row;
        if(u>=strip[0].x&&u<=strip[columns-1].x)continue;
        const float belt=305.f+65.f*sinf(w*.039f)+24.f*cosf(w*.13f+u*.02f);
        float fill=.59f+.23f*sinf(.051f*u+w*.083f)+.18f*cosf(.11f*u-.06f*w);
        fill*=std::clamp((belt-_abs(u-strip[mid].x))/72.f,0.f,1.f);
        fill*=std::clamp((w+2644.f)/38.f,0.f,1.f);
        if(unitSample()>fill)continue;
        support.ray_query(&cityPart.model,Fvector{u,60,w},Fvector{0,-1,0},64);
        if(!support.r_count())continue;
        const auto& hit=*support.r_begin();
        if(hit.material!=13||hit.range<58.7f||hit.range>61.9f)continue;
        place({u,60-hit.range,w},unitSample()<.18f,hit.sector);
    }
    R_ASSERT(!faces.empty());
    out.model.build(vertices.data(),int(vertices.size()),faces.data(),int(faces.size()),nullptr,nullptr,false);
    Msg("* Gamma groves: %u north %u south, %u solid trunks, %u basins",first,unsigned(grove.size())-first,trees,unsigned(trail.water.size()+road.water.size()));
}
}
