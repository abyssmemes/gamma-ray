// Two instance streams use the same first 32 bytes. The input also carries
// world bounds and command ranges, the compacted stream only transforms.
struct PlacementInput {
    float4 originScale:INSTANCE0;
    float2 rotation:INSTANCE1;
};
float3 rotatePlacement(float3 p,PlacementInput t){
    float2 r=t.rotation;
    return float3(r.x*p.x+r.y*p.z,t.originScale.w*p.y,r.x*p.z-r.y*p.x);
}
SurfacePixel instanceVS(Building v,float2 uv:TEXCOORD,PlacementInput t){
    SurfacePixel o;
    o.delta=rotatePlacement(v.position,t)+(t.originScale.xyz-camera.xzy);
    o.clip=project(o.delta);
    o.normal=rotatePlacement(v.normal.xyz*2-1,t)/t.originScale.w;
    o.albedo=v.color.rgb;
    o.uv=uv;
    return o;
}
float4 instanceShadowVS(Building v,PlacementInput t):SV_Position{
    float3 d=rotatePlacement(v.position,t)+(t.originScale.xyz-camera.xzy);
    return float4(lightSpace(d),1);
}
ByteAddressBuffer inputRows:register(t10);
RWByteAddressBuffer survivors:register(u4);
RWByteAddressBuffer meshCommands:register(u5);
cbuffer MeshCount:register(b2){uint candidateCount;uint3 padding;}
[numthreads(64,1,1)]
void instanceCS(uint id:SV_DispatchThreadID){
    if(id>=candidateCount)return;
    uint src=id*64;
    uint4 mid=inputRows.Load4(src+32);
    float3 center=asfloat(mid.xyz)-camera.xzy;
    float3 halfBox=asfloat(inputRows.Load3(src+48));
    if(!visibleVolume(center,halfBox,24))return;
    uint4 rot=inputRows.Load4(src+16);
    uint offset;
    meshCommands.InterlockedAdd(mid.w*16+4,1,offset);
    uint dest=(rot.z+offset)*32;
    survivors.Store4(dest,inputRows.Load4(src));
    survivors.Store4(dest+16,rot);
    [loop]for(uint j=1;j<rot.w;++j)meshCommands.InterlockedAdd((mid.w+j)*16+4,1);
}
