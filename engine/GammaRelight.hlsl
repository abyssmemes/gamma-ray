// Packed first-hit lobes in a toroidal brick cache. Re-evaluate with this
// frame's light sources. The six output slabs are in linear world order.
RWTexture3D<float4> probeWrite:register(u0);
float4 unpackProbe(uint v){
    return float4(v&255,(v>>8)&255,(v>>16)&255,v>>24)/255.;
}
[numthreads(4,4,4)]
void relightCS(uint3 id:SV_DispatchThreadID){
    uint index=probeIndex(id);
    uint offset=probeBase.w==1?6*index:7*index+1;
    // A shared probe must use the same local origin across window shifts.
    float3 centre=probeBase.xyz+float3(id)+.5;
    float blocked=0;
    [branch]if(probeBase.w==2)blocked=((probeHits[offset-1].y>>16)&255)/255.;
    float access=probeBase.w==2?1-blocked:1-.85*((probeHits[offset+2].x>>24)/255.);
    float3 radiance[6],total=0;
    [loop]for(uint face=0;face<6;face++){
        uint2 hit=probeHits[offset+face];
        radiance[face]=0;
        [branch]if(cycle.w>0&&(hit.x>>24)){
            float4 colour=unpackProbe(hit.x),surface=unpackProbe(hit.y);
            float3 n=normalize(surface.xyz*2-1);
            float3 axis=face<2?float3(1,0,0):face<4?float3(0,1,0):float3(0,0,1);
            float3 localHit=axis*((face&1)?-4:4)*surface.w+n*.09;
            float3 d=(centre-camera.xzy)+localHit;
            float sky=access*solar.w*(.52+.48*n.y);
            float vis=exposureAt(d)*cloudTransmission(d)*saturate(dot(n,sun));
            // Trace both legs: lamp/sun to diffuse hit, then hit to probe.
            // No static probe rebake when a portal fraction changes.
            float transfer=1;
            [branch]if(airWalls.x>0){
                transfer=roomSegment(centre,localHit);
                float3 hitWorld=centre+localHit;
                if(vis>0)vis*=wallTransmission(hitWorld,sun,1e7).x;
                if(sky>0)sky*=wallTransmission(hitWorld,float3(0,1,0),1e7).x;
            }
            float3 flux=float3(.49,.62,.75)*sky+sunlight()*vis+lampDiffuseFrom(centre,localHit,n,false,airWalls.x>0);
            radiance[face]=colour.rgb*colour.w*flux*((1-.22*climate.y)*transfer);
            total+=radiance[face];
        }
    }
    [unroll]for(uint k=0;k<6;k++){
        // Cosine-weighted hemisphere. Exclude the opposite direction.
        float3 light=.44*radiance[k]+.14*(total-radiance[k]-radiance[k^1]);
        probeWrite[id+uint3(0,0,k*32)]=float4(max(light,0),blocked);
    }
}
