// GRM2 opaque surfaces. Albedo and emission SRVs decode sRGB; other maps are linear.
Texture2D<float4> baseOcclusion : register(t7);
Texture2D<float4> normalSurface : register(t8);
Texture2D<float4> radianceMap : register(t9);
SamplerState tiled : register(s1);
cbuffer Surface : register(b1) {
    float4 factors; // roughness, metallic, ready, resident top mip
    float4 emission;
    float4 averageColour;
};
struct SurfacePixel {
    float4 clip:SV_Position;
    float3 delta:TEXCOORD0;
    float3 normal:TEXCOORD1;
    float3 albedo:COLOR;
    float2 uv:TEXCOORD2;
};
SurfacePixel mappedVS(Building v,float2 uv:TEXCOORD){
    SurfacePixel o;
    o.delta=v.position-camera.xzy;
    o.clip=project(o.delta);
    o.normal=v.normal.xyz*2-1;
    o.albedo=v.color.rgb;
    o.uv=uv;
    return o;
}
float3 mappedNormal(float3 normal,float3 delta,float2 uv,float2 xy){
    float3 dx=ddx(delta),dy=ddy(delta);
    float2 a=ddx(uv),b=ddy(uv);
    float det=a.x*b.y-a.y*b.x;
    float3 t=(dx*b.y-dy*a.y)*sign(det);
    float3 v=(dy*a.x-dx*b.x)*sign(det);
    t-=normal*dot(normal,t);
    float norm2=dot(t,t);
    if(norm2<1e-24||abs(det)<1e-17)return normal;
    t*=rsqrt(norm2);
    float3 bitangent=cross(normal,t);
    bitangent*=sign(dot(bitangent,v));
    return normalize(t*xy.x+bitangent*xy.y+normal*sqrt(saturate(1-dot(xy,xy))));
}
float3 fresnelSchlick(float3 f0,float cosTheta){
    return f0+(1-f0)*pow(1-saturate(cosTheta),5);
}
float3 displayRGB(float3 x){
    x=saturate(x);
    return lerp(x*12.92,1.055*pow(x,1/2.4)-.055,step(.0031308,x));
}
float4 mappedPS(SurfacePixel p):SV_Target{
    float2 uv=float2(p.uv.x,1-p.uv.y);
    float4 base=averageColour,packed=float4(.5,.5,1,1);
    float3 glow=emission.rgb;
    if(factors.z>0){
        base=baseOcclusion.Sample(tiled,uv);
        packed=normalSurface.Sample(tiled,uv);
        if(emission.w>0)glow*=radianceMap.Sample(tiled,uv).rgb;
    }
    float3 albedo=p.albedo*base.rgb;
    float occlusion=base.a;
    float rough=clamp(factors.x*packed.b,.055,1);
    float metal=saturate(factors.y*packed.a);
    float3 n=mappedNormal(normalize(p.normal),p.delta,p.uv,packed.rg*2-1);
    int mode=int(viewport.z);
    if(mode==1)return float4(displayRGB(albedo),1);
    if(mode==2)return float4(n*.5+.5,1);
    if(mode==3)return float4(rough.xxx,1);
    if(mode==4)return float4(metal.xxx,1);
    if(mode==5)return float4(occlusion.xxx,1);
    if(mode==6)return float4(displayRGB(glow),1);
    if(mode==7)return float4(factors.w<0?float3(.25,.25,.25):
        lerp(float3(.16,.93,.58),float3(.96,.21,.08),saturate(factors.w/5)),1);

    float dist=length(p.delta);
    float3 v=-p.delta/dist,l=normalize(sun);
    float3 h=(v+l)*rsqrt(max(1e-8,dot(v+l,v+l)));
    float nl=saturate(dot(n,l)),nv=max(.001,saturate(dot(n,v))),nh=saturate(dot(n,h));
    float3 f0=lerp(.04,albedo,metal);
    float3 f=fresnelSchlick(f0,dot(v,h));
    // GGX normal distribution and height-correlated Smith visibility.
    float a2=rough*rough*rough*rough;
    float den=nh*nh*(a2-1)+1;
    float distribution=a2/max(1e-10,3.14159265*den*den);
    float visibility=.5/max(.00001,nl*sqrt(nv*nv*(1-a2)+a2)+nv*sqrt(nl*nl*(1-a2)+a2));
    float3 diffuse=(1-metal)*(1-f)*albedo/3.14159265;
    float shade=focus.w>0?canopyLight(p.delta):1;
    float cloud=.62+.38*smoothstep(.13,.65,noise((p.delta.xz+camera.xy)*.00092));
    float3 direct=(diffuse+distribution*visibility*f)*nl*float3(4.3,3.7,2.7)*shade*cloud;
    float3 ambient=float3(.46,.56,.69)*(.59+.41*n.y);
    float3 reflected=reflect(-v,n);
    float3 env=lerp(float3(.078,.096,.067),skyLight(reflected),smoothstep(-.22,.06,reflected.y));
    float3 indirect=ambient*albedo*(1-metal)+lerp(env*env,ambient*.45,rough)*
        fresnelSchlick(f0,nv)*(1-.55*rough);
    float3 color=displayRGB(direct+occlusion*indirect+glow);
    float fog=1-exp(-dist*(.000165+.00019*exp(-max(camera.z+p.delta.y,0)/210)));
    if(forwardAxis.w>0)color=lerp(color,float3(1,.32,.68),.48);
    return float4(lerp(color,haze(-v),fog),1);
}
