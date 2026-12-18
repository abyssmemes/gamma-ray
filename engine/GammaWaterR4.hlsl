#include "GammaWaterOptics.hlsl"
#include "GammaCloudProjection.hlsl"
uniform float4 wind_params;
Texture2D<float4> gammaWaterRays:register(t45);
float2 gammaWaterUV(float2 p,float time){
    float2 axis=float2(sin(wind_params.x),cos(wind_params.x));
    float2 drift=p-axis*(min(wind_params.y,20)*.19*time);
    return float2(dot(drift,float2(-axis.y,axis.x)),dot(drift,axis));
}
float2 gammaRainSlopes(float2 p,float time,float rain,float dist,float footprint){
    float fade=(1-smoothstep(10,20,dist))*(1-smoothstep(.014,.06,footprint));
    [branch]if(rain<=0||fade<=0)return 0;
    return fade*(gammaRainRing(p*.97,time,rain)+.43*gammaRainRing(p*1.63+8,time,rain));
}
float3 gammaWaterLight(float3 reflected,float3 light,float3 colour,float2 uv,float footprint,float visibility,float rain){
    float low=smoothstep(.01,.06,light.y)*(1-smoothstep(.16,.34,light.y));
    [branch]if(low<=0||visibility<=0||dot(reflected,light)<.73)return 0;
    float2 slopes=float2(gammaWaterNoise(uv*float2(1.7,11)),gammaWaterNoise(uv*float2(5,19)))-.5;
    float3 hue=lerp(float3(1,.32,.53),float3(1,.62,.22),smoothstep(.115,.205,light.y));
    return colour*gammaSunPath(reflected,uv,slopes,light,saturate(wind_params.y*.42),footprint,hue,
        .48*low*visibility*(1-.76*rain*rain));
}
