#include "GammaFlux.hlsl"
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
