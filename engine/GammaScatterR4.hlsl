#include "GammaFlux.hlsl"
Texture3D<float4> gammaVolumeGrid:register(t45);
float4 gammaLocalCount;
float4 gammaLowMist;
// Integral of (1+x*x)^(-3/2), with the horizontal ray limit evaluated
// separately. Long rays do not require additional volume grid samples.
float gammaFloodplain(float3 eye,float3 path){
    float a=(eye.y-gammaLowMist.x)*.27;
    float b=a+(path.y-path.z*gammaLowMist.y)*.27;
    float u=rsqrt(1+a*a),v=rsqrt(1+b*b);
    float lineDensity=abs(b-a)>.003?(b*v-a*u)/(b-a):u*u*u;
    float2 mid=eye.xz+.5*path.xz;
    float drift=.85+.24*sin(dot(mid,float2(.033,.018))+gammaLowMist.w)
                    +.14*cos(dot(mid,float2(.073,-.034))-gammaLowMist.w*.57);
    float span=min(length(path),500);
    float tau=gammaLowMist.z*span*saturate(lineDensity)*drift;
    return 1-exp(-tau);
}
float4 gammaLocalMin[9],gammaLocalMax[9];
#include "GammaRoomFootprint.hlsl"
float gammaOutsideSpan(float3 eye,float3 ray,float begin,float reach){
    float outside=reach-begin;
    uint mask=uint(gammaLocalCount.z);
    float3 inv=(step(0,ray)*2-1)/max(abs(ray),1e-7);
    [loop]while(mask){
        uint i=firstbitlow(mask);mask&=mask-1;
        float3 low=gammaLocalMin[i].xyz,high=gammaLocalMax[i].xyz;
        bool3 parallel=abs(ray)<1e-7;
        if(any(parallel&((eye<low)|(eye>=high))))continue;
        float3 a=(low-eye)*inv,b=(high-eye)*inv;
        float3 l=lerp(min(a,b),-1e8,float3(parallel)),h=lerp(max(a,b),1e8,float3(parallel));
        float from=max(begin,max(l.x,max(l.y,l.z))),to=min(reach,min(h.x,min(h.y,h.z)));
        outside-=max(0,to-from);
    }
    return max(0,outside);
}
float3 gammaVolumeLight(float3 farLight,float3 eye,float3 path,float3 sunRGB,float3 tint,SamplerState linearClamp){
    float reach=length(path);
    if(reach<.01)return farLight;
    float3 ray=path/reach;
    float3 extent=float3(16,8,16);
    float3 size=2*extent;
    float3 start=extent+frac(eye/1.5+.5)-.5;
    float3 edge=(extent-2)*1.5/max(abs(ray),.00001);
    float lengthNear=min(reach,min(edge.x,min(edge.y,edge.z)));
    float stride=lengthNear/6;
    float trans=1,flux=0;
    [loop]for(int i=0;i<6;i++){
        float3 p=start+ray*((i+.5)*stride/1.5);
        float3 sampleGrid=p;
        if(gammaLocalCount.z>0&&!roomFootprint(p,eye/1.5-start,1.5,sampleGrid))continue;
        float4 cell=gammaVolumeGrid.SampleLevel(linearClamp,sampleGrid/size,0);
        float loss=1-pow(max(cell.x,.0001),stride/1.5);
        flux+=trans*loss*cell.w;
        trans*=1-loss;
    }
    float3 nearLight=max(0,sunRGB)*lerp(1,saturate(tint),.35)*(.92*.07957747*flux);
    return farLight*(gammaOutsideSpan(eye,ray,lengthNear,reach)/reach)+nearLight;
}
float4 gammaLocalSphere[12],gammaLocalMaterial[12];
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
