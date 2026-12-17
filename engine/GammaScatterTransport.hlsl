// Compute transmission up to three collinear sample distances at once.
// The closed side of a shared wall must not square a portal's open fraction.
float wallOpening(uint room,float3 hit){
    float opening=0;
    [loop]for(int i=0;i<int(airWalls.y);++i){
        uint pair=uint(doorStart[i].w),a=pair&15u,b=pair>>4;
        if(room!=a&&room!=b)continue;
        if(all(hit>=doorStart[i].xyz-.0001)&&all(hit<=doorEnd[i].xyz+.0001)){
            bool counted=room==b&&(uint(airWalls.x)&(1u<<a))!=0;
            opening=max(opening,counted?1:doorEnd[i].w);
        }
    }
    return opening;
}
float3 wallTransmission(float3 origin,float3 direction,float3 distances){
    float3 transfer=1;
    uint mask=uint(airWalls.x);
    float3 inv=rcp(lerp(-1,1,step(0,direction))*max(abs(direction),1e-7));
    [loop]while(mask){
        uint room=firstbitlow(mask);
        mask&=mask-1u;
        float3 low=roomMin[room].xyz,high=roomMax[room].xyz;
        bool3 parallel=abs(direction)<1e-7;
        if(any(parallel&((origin<low)|(origin>=high))))continue;
        float3 a=(low-origin)*inv,b=(high-origin)*inv;
        float3 begin=lerp(min(a,b),-1e8,float3(parallel));
        float3 end=lerp(max(a,b),1e8,float3(parallel));
        float enter=max(begin.x,max(begin.y,begin.z)),leave=min(end.x,min(end.y,end.z));
        if(leave<=enter||leave<0||enter>distances.z)continue;
        // Half-open rooms assign a centre exactly on a shared plane to
        // the positive side, independent of the direction of traversal.
        bool inside=all(origin>=low)&&all(origin<high);
        if(!inside&&enter>=0){
            float opening=wallOpening(room,origin+direction*enter);
            bool inclusive=!any((begin==enter)&(direction<0));
            transfer*=lerp(1,opening,inclusive?step(enter,distances):1-step(distances,enter));
        }
        if(leave<=distances.z&&(inside||enter>=0)){
            float opening=wallOpening(room,origin+direction*leave);
            bool inclusive=any((end==leave)&(direction>0));
            transfer*=lerp(1,opening,inclusive?step(leave,distances):1-step(distances,leave));
        }
    }
    return transfer;
}
[numthreads(4,4,4)]
void scatterSeedCS(uint3 id:SV_DispatchThreadID){
    // Integrate from the lit boundary up to the incident face of this
    // cell. Its own interception probability already includes its thickness.
    float4 cell=scatterGrid.Load(int4(id,0));
    float3 centre=float3(id)+.5;
    // The world lattice snaps; the length of the incident path must not.
    float3 relative=centre-(frac(camera.xzy/1.5+.5)-.5);
    // The first and last centres exchange their scattering weight during
    // a cell crossing. Keep extinction along intermediate segments intact.
    float3 margin=min(relative,scatterSize-relative);
    cell.yz*=smoothstep(0,1,min(margin.x,min(margin.y,margin.z)));
    float3 reach=lerp(relative,scatterSize-relative,step(0,sun))/max(abs(sun),.00001);
    float entry=.5/max(.001,max(abs(sun.x),max(abs(sun.y),abs(sun.z))));
    float span=max(0,min(reach.x,min(reach.y,reach.z))-entry);
    float stride=span/12;
    float tau=0;
    [unroll]for(int j=0;j<12;j++){
        // A ray skimming the edge must see the same density on both
        // sides of a lattice snap. Only the common interior has all taps.
        float3 samplePos=relative+sun*(entry+stride*(j+.5));
        float3 coord=clamp(samplePos,1,scatterSize-1)+(centre-relative);
        tau+=scatterGrid.SampleLevel(frameFilter,coord/scatterSize,0).w;
    }
    float incident=cell.z*exp(-tau*stride);
    [branch]if(airWalls.x>0){
        float3 origin=(scatterBase()+centre)*1.5;
        // The density integration is local, but the ceiling of a large
        // room may lie beyond the grid boundary.
        incident*=wallTransmission(origin,sun,1e7).z;
    }
    scatterWrite[id]=float4(cell.xy,incident,0);
}
float incidentFlux(int3 cell,int3 axis){
    // Outside the field Texture.Load returns zero. Lost flux escapes the
    // local solve. Every segment between emitter and receiver attenuates once.
    float4 a=scatterGrid.Load(int4(cell+axis,0));
    float4 b=scatterGrid.Load(int4(cell+axis*2,0));
    float c=scatterGrid.Load(int4(cell+axis*3,0)).z;
    [branch]if(airWalls.x>0){
        float3 origin=(scatterBase()+float3(cell)+.5)*1.5;
        float3 transfer=wallTransmission(origin,float3(axis),float3(1.5,3,4.5));
        return a.z*transfer.x+a.x*(b.z*transfer.y+b.x*c*transfer.z);
    }
    return a.z+a.x*(b.z+b.x*c);
}
[numthreads(4,4,4)]
void scatterStepCS(uint3 id:SV_DispatchThreadID){
    int3 p=int3(id);
    float4 here=scatterGrid.Load(int4(p,0));
    float incoming=(incidentFlux(p,int3(1,0,0))+incidentFlux(p,int3(-1,0,0))+
                    incidentFlux(p,int3(0,1,0))+incidentFlux(p,int3(0,-1,0))+
                    incidentFlux(p,int3(0,0,1))+incidentFlux(p,int3(0,0,-1)))/6;
    scatterWrite[id]=float4(here.xy,here.y*incoming,here.w+incoming);
}
