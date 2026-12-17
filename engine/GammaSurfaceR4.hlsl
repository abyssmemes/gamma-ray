#include "GammaSpecular.hlsl"
#include "GammaCloudProjection.hlsl"
// R4 stores gloss, not a metal/roughness pair. Preserve its material
// response and thin foliage transmission. Use a dielectric water film.
float3 gammaSurface(float3 original,float3 base,float gloss,float3 pos,float3 normal,
                    float3 toLight,float wetness,float up,float thin,float attenuation,float variance){
    if(thin>0||pos.z<=0||dot(toLight,toLight)<1e-7)return original;
    float3 n=normal*rsqrt(max(1e-7,dot(normal,normal)));
    float3 v=-normalize(pos),l=normalize(toLight);
    float3 h=(v+l)*rsqrt(max(1e-7,dot(v+l,v+l)));
    float nv=saturate(dot(n,v)),nl=saturate(dot(n,l)),nh=saturate(dot(n,h));
    float rough=lerp(.87,.27,saturate(gloss));
    float film=saturate(wetness)*smoothstep(.18,.82,up);
    rough=lerp(rough,max(.18,.41*rough),film);
    float a2=min(1,rough*rough*rough*rough+variance);
    float3 f=gammaFresnel(lerp(.04,.021,film).xxx,dot(v,h));
    float3 diffuse=(1-f)*base*(1-.19*film)/3.14159265;
    float3 spec=gammaGGX(nh,nl,max(.001,nv),a2)*f*smoothstep(0,.16,nv);
    float3 lobes=(diffuse+spec)*nl*attenuation;
    return lerp(original,lobes,.38+.36*film);
}
