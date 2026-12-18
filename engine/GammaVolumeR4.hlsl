#define GAMMA_VOLUME_CONTROL
// The direct shadow map has a short lifetime in R4. Sample it before
// another cascade or local lamp reuses the depth surface.
cbuffer EnvironmentR4:register(b0){
    row_major float4x4 worldToShadow;
    float4 camera; // x,z,y,time
    float3 sun;float hasShadow;
    float4 airProfile; // extinction, low fog height, low fog density, rain
    float4 windCover; // wind xz, cloud cover, number of puffs
    float4 roomMin[9],roomMax[9],doorStart[12],doorEnd[12],airWalls;
    float4 puffs[12],media[12];
}
#include "GammaCloudProjection.hlsl"
Texture2D<float> sunShadow:register(t0);
Texture3D<float4> scatterGrid:register(t45);
RWTexture3D<float4> scatterWrite:register(u0);
SamplerState frameFilter:register(s2);
SamplerComparisonState sunFilter:register(s0);
static const float3 scatterSize=float3(32,16,32);
float3 scatterBase(){return floor(camera.xzy/1.5+.5)-scatterSize*.5;}
float visibility(float3 p){
    if(hasShadow==0)return 1;
    float4 q=mul(float4(p,1),worldToShadow);
    if(q.w<=0)return 1;
    float3 uv=q.xyz/q.w;
    if(uv.z<=0||uv.z>=1)return 1;
    float edge=min(min(uv.x,1-uv.x),min(uv.y,1-uv.y));
    if(edge<=0)return 1;
    float sunlit=sunShadow.SampleCmpLevelZero(sunFilter,uv.xy,uv.z);
    return lerp(1,sunlit,smoothstep(0,.05,edge));
}
[numthreads(4,4,4)]
void scatterDensityCS(uint3 id:SV_DispatchThreadID){
    float3 p=(scatterBase()+float3(id)+.5)*1.5;
    float2 drift=p.xz-windCover.xy*camera.w*.24;
    float cloud=.5+.25*sin(dot(drift,float2(.033,.024)))+.25*cos(dot(drift,float2(-.02,.047)));
    float low=exp(-(airWalls.w>0?airWalls.w:.28)*max(0,p.y-airProfile.y));
    float thickness=airProfile.x*(1+.85*airProfile.w+2*low*airProfile.z);
    [loop]for(int i=0;i<int(windCover.w);i++){
        int room=int(media[i].w);
        if(any(p<roomMin[room].xyz)||any(p>=roomMax[room].xyz))continue;
        float3 d=p-puffs[i].xyz;
        float r=max(.8,puffs[i].w);
        thickness+=.19*media[i].x*saturate(1-dot(d,d)/(r*r))*pow(saturate(puffs[i].w/r),3);
    }
    float tau=1.5*thickness,transmit=exp(-tau),collision=.92*(1-transmit);
    uint w,h;gammaCloudCover.GetDimensions(w,h);
    float through=visibility(p)*(w==256?gammaCloudTransmission(p,sun):1-windCover.z*(.2+(.68+airWalls.z)*cloud));
    scatterWrite[id]=float4(transmit,collision,collision*through,tau);
}
#include "GammaScatterTransport.hlsl"
