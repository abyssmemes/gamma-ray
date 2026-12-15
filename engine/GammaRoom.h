#pragma once

namespace GammaSpatial {
// Oriented gallery. Local coordinates are lateral displacement u, world height
// y and distance s along the roadway. The roof belongs to the exterior.
struct Room {
    float x,z,dx,dz,width,start,end,floorY,ceiling,windowStart,windowEnd,sill,lintel;
    int outside=-1,inside=-1,firstPortal=-1;
    unsigned probes=0;
    Fvector world(float u,float y,float s)const{
        return Fvector{x+dz*u+dx*s,y,z-dx*u+dz*s};
    }
    float along(const Fvector& p)const{return dx*(p.x-x)+dz*(p.z-z);}
    float lateral(const Fvector& p)const{return dz*(p.x-x)-dx*(p.z-z);}
    bool contains(const Fvector& p)const{
        const float s=along(p);
        return s>=start&&s<end && p.y>=floorY && p.y<ceiling && fabsf(lateral(p))<width;
    }
    Fvector centre()const{return world(0,(floorY+ceiling)*.5f,(start+end)*.5f);}
    // Vertices are ordered with normals pointing towards the interior.
    void opening(int index,Fvector (&v)[4])const{
        const bool door=index<2;
        const float side=(index&1)?width:-width;
        const float s=(index&1)?end:start;
        if(door){
            v[0]=world(-width,floorY,s);v[1]=world(width,floorY,s);
            v[2]=world(width,ceiling,s);v[3]=world(-width,ceiling,s);
        }else{
            v[0]=world(side,sill,windowEnd);v[1]=world(side,sill,windowStart);
            v[2]=world(side,lintel,windowStart);v[3]=world(side,lintel,windowEnd);
        }
        if(index&1)std::swap(v[1],v[3]);
    }
};
XRCDB_API const Room* room(const CDB::MODEL* owner);
XRCDB_API void bindRoom(CDB::MODEL* owner,int sector,int firstPortal);
XRCDB_API void recordView(unsigned view);
XRCDB_API unsigned lastView();
}
