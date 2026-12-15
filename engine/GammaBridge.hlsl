// R4 G-buffer, world-space surfaces. Keep the markings continuous across packages.
cbuffer Frame : register(b0) { row_major float4x4 vp; row_major float4x4 view; }
struct In {float3 p:POSITION; float3 n:NORMAL; uint mat:COLOR0;float2 weights:TEXCOORD0;};
struct V {float4 h:SV_Position; float3 world:TEXCOORD0; float3 n:TEXCOORD1; nointerpolation uint mat:TEXCOORD2;float2 weights:TEXCOORD3;};
V VS(In v) {
    V o;
    o.h=mul(float4(v.p,1),vp);
    o.world=v.p;o.n=v.n;o.mat=v.mat;o.weights=v.weights;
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
    if(v.mat>=6){
        float2 uvLand=v.world.xz;
        float footprint=max(length(ddx(uvLand)),length(ddy(uvLand)));
        float flecks=lerp(noise(uvLand*25.5),.5,smoothstep(.012,.075,footprint));
        float sand=lerp(grit,.5,smoothstep(.003,.027,footprint));
        float marbling=noise(uvLand*.29)*.55+noise(uvLand*1.8)*.30+noise(uvLand*7)*.15;
        float wet=smoothstep(.0,1.0,v.weights.x+(marbling-.5)*.75);
        float3 needles=float3(.34,.282,.17);
        float3 moss=float3(.268,.296,.178);
        float3 meadow=lerp(needles,moss,wet)*(.65+.73*marbling);
        float offset=uvLand.x-(255.7+.34*(uvLand.y-494)+1.6*sin((494-uvLand.y)*.136));
        float road=1-smoothstep(1.12,1.95,abs(offset)+(marbling-.5)*1.45+.15*(flecks-.5));
        float rut=1-smoothstep(.09,.38,abs(abs(offset)-.82+.16*(marbling-.5)));
        float3 gravel=lerp(float3(.435,.376,.306),float3(.265,.234,.172),wet);
        gravel*=.79+.43*marbling+.31*(flecks-.5)-.21*rut;
        gravel+=.11*smoothstep(.73,.95,flecks);
        float spine=(1-smoothstep(.14,.65,abs(offset)))*smoothstep(.22,.68,marbling);
        gravel=lerp(gravel,meadow,spine*.86);
        base=lerp(meadow,gravel,road)*(.82+.25*sand+.12*(flecks-.5));
        if(v.mat==7){
            base=lerp(float3(.53,.435,.22),float3(.347,.393,.175),wet);
            base*=(.36+.72*v.weights.y)*(.64+.7*marbling);
        }
    }
    float3 norm=normalize(mul(float4(v.n,0),view).xyz);
    float z=mul(float4(v.world,1),view).z;
    float2 normal=float2(atan2(norm.y,norm.x+.000001)/3.14159265,norm.z);
    float hemi=v.mat>=6?.71:(v.world.y>24?.78:.4);
    uint material=0x44000000u|(uint(hemi*255.9)<<13)|(5u<<21);
    Targets result;
    result.pos=float4(normal,z,asfloat(material));
    result.albedo=float4(base,v.mat==2?.27:.055);
    return result;
}
