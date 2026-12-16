// Packed first-hit lobes in a toroidal brick cache. Re-evaluate with this
// frame's light sources. The six output slabs are in linear world order.
StructuredBuffer<uint2> probeHits:register(t19);
RWTexture3D<float4> probeWrite:register(u0);
float4 unpackProbe(uint v){
    return float4(v&255,(v>>8)&255,(v>>16)&255,v>>24)/255.;
}
[numthreads(4,4,4)]
void relightCS(uint3 id:SV_DispatchThreadID){
    uint3 brick=uint3(int3(probeBase.xyz/8)+int3(id>>3))&3;
    uint3 local=id&7;
    uint slot=brick.x+4*brick.y+16*brick.z;
    uint offset=6*(slot*512+local.x+8*local.y+64*local.z);
    // A shared probe must use the same local origin across window shifts.
    float3 centre=probeBase.xyz+float3(id)+.5;
    // Upper cone coverage approximates access to the sky below overhangs.
    float access=1-.85*((probeHits[offset+2].x>>24)/255.);
    float3 radiance[6],total=0;
    [unroll]for(uint face=0;face<6;face++){
        uint2 hit=probeHits[offset+face];
        radiance[face]=0;
        [branch]if(hit.x>>24){
            float4 colour=unpackProbe(hit.x),surface=unpackProbe(hit.y);
            float3 n=normalize(surface.xyz*2-1);
            float3 axis=face<2?float3(1,0,0):face<4?float3(0,1,0):float3(0,0,1);
            float3 localHit=axis*((face&1)?-4:4)*surface.w+n*.09;
            float3 d=(centre-camera.xzy)+localHit;
            float sky=access*solar.w*(.52+.48*n.y);
            float vis=exposureAt(d)*cloudTransmission(d)*saturate(dot(n,sun));
            float3 flux=float3(.49,.62,.75)*sky+sunlight()*vis+lampDiffuseFrom(centre,localHit,n,false);
            radiance[face]=colour.rgb*colour.w*flux*(1-.22*climate.y);
            total+=radiance[face];
        }
    }
    [unroll]for(uint k=0;k<6;k++){
        // Cosine-weighted hemisphere. Exclude the opposite direction.
        float3 light=.44*radiance[k]+.14*(total-radiance[k]-radiance[k^1]);
        probeWrite[id+uint3(0,0,k*32)]=float4(max(light,0),0);
    }
}
