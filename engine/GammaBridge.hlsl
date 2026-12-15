// R4 G-buffer, world-space surfaces. Keep the markings continuous across packages.
cbuffer Frame : register(b0) { row_major float4x4 vp; row_major float4x4 view; }
struct In {float3 p:POSITION; float3 n:NORMAL; uint mat:COLOR0;};
struct V {float4 h:SV_Position; float3 world:TEXCOORD0; float3 n:TEXCOORD1; nointerpolation uint mat:TEXCOORD2;};
V VS(In v) {
    V o;
    o.h=mul(float4(v.p,1),vp);
    o.world=v.p;o.n=v.n;o.mat=v.mat;
    return o;
}
float hash(float2 p){
    float3 a=frac(p.xyx*float3(.1031,.1030,.0973));
    a+=dot(a,a.yzx+33.33);
    return frac((a.x+a.y)*a.z);
}
float noise(float2 p){
    float2 i=floor(p),f=frac(p);
    f=f*f*(3-2*f);
    return lerp(lerp(hash(i),hash(i+float2(1,0)),f.x),
                lerp(hash(i+float2(0,1)),hash(i+1),f.x),f.y);
}
struct Targets {float4 pos:SV_Target0;float4 albedo:SV_Target1;};
Targets PS(V v){
    float2 xz=v.world.xz-float2(255.703,549);
    float x=dot(xz,float2(-.96,.28)),s=dot(xz,float2(-.28,-.96));
    float2 uv=abs(v.n.y)>.8?float2(x,s):float2(abs(v.n.x)>.6?s:x,v.world.y);
    float weather=noise(uv*1.55)*.52+noise(uv*6.2)*.31+noise(uv*27)*.17;
    float grit=hash(floor(uv*95));
    float3 base=float3(.45,.44,.39);
    if(v.mat==0){
        base=float3(.24,.245,.23);
        float lane=abs(x);
        bool paint=(abs(lane-3.59)<.055)||(lane<.064&&frac(s*.25)<.45);
        if(paint && v.n.y>.9)base=lerp(base,float3(.85,.79,.57),smoothstep(.3,.57,weather+.18*grit));
        base*=1-.21*smoothstep(3.25,4,lane);
    }else if(v.mat==1){
        base*=.76+.24*smoothstep(0,.013,abs(frac(uv.x*.46)-.5));
        if(abs(v.n.y)<.2)base*=.68+.32*noise(uv*float2(12,.55));
    }else if(v.mat==2 || v.mat==4){
        base=lerp(float3(.16,.22,.2),float3(.49,.225,.096),smoothstep(.31,.65,weather));
    }else if(v.mat==3)base=float3(.93,.59,.14);
    base*=.69+.48*weather+.15*grit;
    float3 norm=normalize(mul(float4(v.n,0),view).xyz);
    float z=mul(float4(v.world,1),view).z;
    float2 normal=float2(atan2(norm.y,norm.x+.000001)/3.14159265,norm.z);
    float hemi=v.world.y>24?.78:.4;
    uint material=0x44000000u|(uint(hemi*255.9)<<13)|(5u<<21);
    Targets result;
    result.pos=float4(normal,z,asfloat(material));
    result.albedo=float4(base,v.mat==2?.27:.055);
    return result;
}
