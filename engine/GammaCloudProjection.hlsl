Texture2D<float> gammaCloudCover:register(t47);
#ifdef GAMMA_VOLUME_CONTROL
#define GRE_CLOUD_SHADE (.68+airWalls.z)
#else
uniform float4 gammaWeatherOptics;
#define GRE_CLOUD_SHADE (.68+gammaWeatherOptics.x)
#endif
// Material and volume passes can have different sampler layouts. Manual
// wrapping also keeps the filtering continuous at negative world positions.
float gammaCloudTransmission(float3 p,float3 axis){
    uint w,h;gammaCloudCover.GetDimensions(w,h);
    if(w!=256||h!=256||axis.y<=.035)return 1;
    float2 hit=p.xz+axis.xz*((840-p.y)/max(.06,axis.y));
    float2 uv=frac(hit/4096)*256-.5;
    int2 a=int2(floor(uv)),b=a+1;
    float2 f=frac(uv);
    float v=lerp(lerp(gammaCloudCover.Load(int3(a&255,0)),
                       gammaCloudCover.Load(int3(int2(b.x,a.y)&255,0)),f.x),
                 lerp(gammaCloudCover.Load(int3(int2(a.x,b.y)&255,0)),
                       gammaCloudCover.Load(int3(b&255,0)),f.x),f.y);
    return 1-GRE_CLOUD_SHADE*(1-v)*smoothstep(.035,.17,axis.y)*(1-smoothstep(840,1260,p.y));
}
