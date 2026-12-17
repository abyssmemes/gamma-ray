#include "GammaFlux.hlsl"
float4 gammaLocalCount;
float4 gammaLocalSphere[12],gammaLocalMaterial[12];
float4 gammaLocalMin[9],gammaLocalMax[9];
// Integrate a quadratic radial density on the visible segment only.
// Room slabs clip smoke at walls, even when its radius exceeds the room.
float3 gammaLocalLight(float3 rgb,float3 eye,float3 path,float3 ambient){
    float reach=length(path);
    if(reach<=.0001)return rgb;
    float3 ray=path/reach;
    float3 inv=(step(0,ray)*2-1)/max(abs(ray),.000001);
    float depth=0;
    float3 source=0;
    [loop]for(int i=0;i<min(12,(int)gammaLocalCount.x);i++){
        float4 cloud=gammaLocalSphere[i],m=gammaLocalMaterial[i];
        float3 to=cloud.xyz-eye;
        float t=dot(to,ray);
        float3 offset=to-t*ray;
        float rr=cloud.w*cloud.w,h=rr-dot(offset,offset);
        if(h<=0)continue;
        int room=clamp((int)m.w,0,8);
        float3 a=(gammaLocalMin[room].xyz-eye)*inv,b=(gammaLocalMax[room].xyz-eye)*inv;
        float3 low=min(a,b),high=max(a,b);
        float from=max(max(0,t-sqrt(h)),max(low.x,max(low.y,low.z)))-t;
        float endT=min(min(reach,t+sqrt(h)),min(high.x,min(high.y,high.z)))-t;
        if(endT<=from)continue;
        float d=(endT-from)*(h-(endT*endT+endT*from+from*from)/3)/max(rr,.000001);
        float tau=max(0,d)*m.x*(m.y>1.5?.64:.4);
        source+=tau*(m.y>1.5?float3(.42,.46,.51):m.y>.5?float3(.84,.61,.32):float3(.72,.67,.61));
        depth+=tau;
    }
    return lerp(rgb,source*max(ambient,0)/max(.00001,depth),1-exp(-depth));
}
// The same table as Horizon, embedded in the bytecode to avoid claiming
// texture or sampler slots owned by the game and by shader extensions.
float2 readGammaFlux(uint2 xy){
    uint bits=gammaFluxPacked[xy.y*64+xy.x];
    return float2(bits&65535u,bits>>16)*(1./65535.);
}
float3 gammaFogLight(float3 pos,float fogAmount,float3 vertical,float elevation,float3 lightRGB,float3 tint){
    [branch]if(!(pos.z>0&&fogAmount>0))return 0;
    float tau=-log(max(.00033546,1-saturate(fogAmount)));
    float2 uv=gammaFluxIndex(tau,elevation);
    uint2 a=min((uint2)uv,uint2(62,14));
    float2 w=uv-a;
    float2 flux=lerp(lerp(readGammaFlux(a),readGammaFlux(a+uint2(1,0)),w.x),
                     lerp(readGammaFlux(a+uint2(0,1)),readGammaFlux(a+uint2(1,1)),w.x),w.y);
    float response=gammaFluxResponse(flux,elevation,dot(normalize(pos),vertical));
    return response*max(lightRGB,0)*lerp(1,saturate(tint),.35);
}
