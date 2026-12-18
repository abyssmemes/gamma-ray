// R4 G-buffer, world-space surfaces. Keep the markings continuous across packages.
cbuffer Frame : register(b0) { row_major float4x4 vp; row_major float4x4 view; float4 clock; float4 eye; }
struct In {float3 p:POSITION; float3 n:NORMAL; uint mat:COLOR0;float2 weights:TEXCOORD0;};
struct V {float4 h:SV_Position; float3 world:TEXCOORD0; float3 n:TEXCOORD1; nointerpolation uint mat:TEXCOORD2;float2 weights:TEXCOORD3;};
V VS(In v) {
    V o;
    o.h=mul(float4(v.p,1),vp);
    o.world=v.p;o.n=v.n;o.mat=v.mat;o.weights=v.weights;
    return o;
}
// Atlas-space stand records are immutable. Only the GPU writes the visible list.
struct Crown {float4 root;float4 shape;};
StructuredBuffer<Crown> forest : register(t0);
AppendStructuredBuffer<Crown> visibleCrowns : register(u0);
[numthreads(64,1,1)]
void CSCanopy(uint3 tid:SV_DispatchThreadID){
    if(tid.x>=(uint)eye.w)return;
    Crown t=forest[tid.x];
    float3 offset=t.root.xyz-eye.xyz;
    float d2=dot(offset,offset);
    float start=t.shape.w*clock.y-4;
    if(d2<start*start||d2>clock.z*clock.z)return;
    float3 center=t.root.xyz+float3(0,t.root.w*.5,0);
    float4 h=mul(float4(center,1),vp);
    float pad=(t.root.w*.5+max(t.shape.x,t.shape.y))*max(clock.w,1.0);
    if(h.w < -pad || any(abs(h.xy)>h.w+pad))return;
    visibleCrowns.Append(t);
}
// Low-cost crown volumes retain parallax when viewed from above.
// Tapered and round canopies share a closed, two-ring hull. A small
// deterministic offset keeps the skyline irregular at grazing angles.
V VSCanopy(uint id:SV_VertexID,uint instance:SV_InstanceID){
    Crown t=forest[instance];
    float seed=t.shape.z;
    float angle=seed*6.28;
    float3 p,n;
    float shade=1;
    if(id<72){
        uint k=id%12;
        uint ring=(k==0)?3:(k==1||k==2||k==3||k==5||k==6)?2:k==10?0:1;
        uint seg=id/12+((k==2||k==5||k==7||k==8||k==9)?1:0);
        float a=angle+seg*1.04719755;
        float2 dir=float2(cos(a),sin(a));
        float pine=smoothstep(.52,.82,seed);
        float r=ring==1?1.0:ring==2?.88-.49*pine:0;
        r*=.87+.155*sin(a*2+seed*74)+.08*cos(a*3+seed*63);
        float y=ring==3?1:ring==2?.86-.13*pine:ring==1?.48-.18*pine:.27-.12*pine;
        y+=r*.098*sin(a*3+seed*38);
        p=float3((dir.x*r+.27*y*sin(seed*53))*t.shape.x,t.root.w*y,dir.y*r*t.shape.y);
        n=normalize(float3(dir.x*r,ring==0?-1:ring==1?-.13:.65,dir.y*r));
        shade=.65+.54*y;
    }else{
        uint k=id%6;
        float a=angle+((id%18)/6+((k==2||k==4||k==5)?1:0))*2.0943951;
        float2 dir=float2(cos(a),sin(a));
        p=float3(.19*dir.x,(k==1||k==3||k==4)?.52*t.root.w:-.17,.19*dir.y);
        n=float3(dir.x,0,dir.y);
        shade=.29;
    }
    p.x+=.072*sin(clock.x*.88+seed*35)*saturate(p.y/t.root.w);
    V o;
    o.world=t.root.xyz+p;
    o.h=mul(float4(o.world,1),vp);
    o.n=n;o.mat=16;o.weights=float2(seed,shade);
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
#include "GammaMaterialFilter.hlsl"
struct Targets {float4 pos:SV_Target0;float4 albedo:SV_Target1;};
// Opaque crowns get early depth rejection even with a cutout water pass.
// The full terrain shader (including clip and derivatives) is never run here.
[earlydepthstencil]
Targets PSCanopy(V v){
    float3 normal=normalize(mul(float4(v.n,0),view).xyz);
    float z=mul(float4(v.world,1),view).z;
    float3 albedo=lerp(float3(.161,.204,.122),float3(.344,.309,.162),v.weights.x*v.weights.x);
    float2 packed=float2(atan2(normal.y,normal.x+.000001)/3.14159265,normal.z);
    Targets result;
    result.pos=float4(packed,z,asfloat(0x44000000u|(181u<<13)|(5u<<21)));
    result.albedo=float4(albedo*v.weights.y,.028);
    return result;
}
Targets PS(V v){
    float2 xz=v.world.xz-float2(255.703,549);
    float x=dot(xz,float2(-.96,.28)),s=dot(xz,float2(-.28,-.96));
    float2 uv=abs(v.n.y)>.8?float2(x,s):float2(abs(v.n.x)>.6?s:x,v.world.y);
    float2 span=fwidth(uv);
    float resolution=max(span.x,span.y);
    float grit=.5;
    [branch]if(resolution*95<1)grit=lerp(hash(floor(uv*95)),.5,smoothstep(.18,1,resolution*95));
    float weather=.5;
    [branch]if(v.mat<6)weather=terrainBand(uv,1.55,resolution,0)*.52+
        terrainBand(uv,6.2,resolution,0)*.31+terrainBand(uv,27,resolution,0)*.17;
    float3 base=float3(.45,.44,.39);
    if(v.mat==0){
        base=float3(.24,.245,.23);
        float lane=abs(x);
        float width=fwidth(x);
        float stripe=stripeCoverage(lane-3.59,.055,width);
        float dash=stripeCoverage(x,.064,width)*dashCoverage(s*.25,.45,fwidth(s)*.25);
        if(v.n.y>.9)base=lerp(base,float3(.85,.79,.57),max(stripe,dash)*smoothstep(.3,.57,weather+.18*grit));
        base*=1-.21*smoothstep(3.25,4,lane);
    }else if(v.mat==1){
        base*=1-.24*dashCoverage(uv.x*.46-.4935,.013,span.x*.46);
        if(abs(v.n.y)<.2)base*=.68+.32*terrainBand(uv*float2(12,.55),1,max(span.x*12,span.y*.55),0);
    }else if(v.mat==2 || v.mat==4){
        base=lerp(float3(.16,.22,.2),float3(.49,.225,.096),smoothstep(.31,.65,weather));
    }else if(v.mat==3)base=float3(.93,.59,.14);
    base*=.69+.48*weather+.15*grit;
    float3 shadingNormal=v.n;
    if(v.mat==15){
        float2 p=v.world.xz;
        float2 shore=v.weights;
        clip(1.19-dot(shore,shore)-.085*sin(12*shore.y+3*shore.x)-.068*cos(15*shore.x-4*shore.y));
        float2 d=p;
        float turbidity=terrainBand(p,.32,resolution,0);
        float duckweed=smoothstep(.59,.78,turbidity*.71+.29*terrainBand(p,6,resolution,0));
        float2 slopes=float2(sin(d.x*3.5+d.y+clock.x*1.53),sin(d.y*5.4-d.x-clock.x*1.88));
        shadingNormal=normalize(float3(slopes.x*.048,1,slopes.y*.04));
        float3 sight=normalize(mul(float4(v.world,1),view).xyz);
        float fresnel=pow(1-saturate(abs(dot(sight,mul(float4(shadingNormal,0),view).xyz))),4);
        base=lerp(float3(.068,.094,.074),float3(.255,.34,.36),fresnel)*(.86+.28*turbidity);
        base=lerp(base,float3(.18,.235,.071),duckweed);
    }else if(v.mat>=10){
        float2 st=abs(v.n.y)>.8?v.world.xz:float2(abs(v.n.x)>.6?v.world.z:v.world.x,v.world.y);
        float footprint=max(length(ddx(st)),length(ddy(st)));
        float stain=terrainBand(st*float2(1.7,.43),1,footprint,0);
        float chips=terrainBand(st,17,footprint,0);
        float3 cement=float3(.47,.46,.42)*(.54+.45*stain+.37*chips+.12*grit);
        float wear=smoothstep(.26,.66,stain+.25*chips);
        float band=frac((v.weights.x-1.45)/4.006);
        base=cement;
        if(v.mat==11) {
            base*=lerp(1,float3(.27,.55,.53),smoothstep(.285,.30,band)*wear);
            base*=1-.45*dashCoverage(band-.30,.016,fwidth(band));
        }
        if(v.mat==13)base=lerp(.39*cement,float3(.64,.41,.13),wear*.67);
        if(v.mat==12)base*=.79;
    }else if(v.mat>=6){
        float2 uvLand=v.world.xz;
        float footprint=max(length(ddx(uvLand)),length(ddy(uvLand)));
        float flecks=terrainBand(uvLand,25.5,footprint,0);
        float sand=lerp(grit,.5,smoothstep(.003,.027,footprint));
        float marbling=terrainBand(uvLand,.29,footprint,0)*.55+
            terrainBand(uvLand,1.8,footprint,0)*.30+terrainBand(uvLand,7,footprint,0)*.15;
        float wet=smoothstep(.0,1.0,(v.mat==8?.52:v.weights.x)+(marbling-.5)*.75);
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
        if(v.mat==8){
            float station=-uvLand.y;
            float approach=smoothstep(427,450,station)*(1-smoothstep(882,910,station));
            float lane=abs(v.weights.x)*lerp(1.94,1,approach);
            float edge=lane+.64*(marbling-.5)+.12*(flecks-.5);
            float width=max(.055,fwidth(v.weights.x)*lerp(1.94,1,approach));
            float stripe=stripeCoverage(lane-2.64,.0675,width);
            float dash=stripeCoverage(lane,.06,width)*dashCoverage(uvLand.y*.115-.55,.45,fwidth(uvLand.y)*.115);
            float paint=approach*max(dash,stripe)*smoothstep(.35,.77,marbling+.17*sand);
            float tyre=1-smoothstep(.12,.38,abs(abs(lane-1.36)-.82));
            float3 asphalt=float3(.237,.229,.207)*(.67+.56*marbling+.32*(sand-.5)+.21*(flecks-.5)-.07*tyre);
            float patch=smoothstep(.51,.58,terrainBand(uvLand,.52,footprint,0)+.21*(flecks-.5));
            asphalt=lerp(asphalt,gravel,.35*patch);
            asphalt=lerp(asphalt,float3(.75,.69,.52),paint);
            asphalt=lerp(gravel,asphalt,.25+.75*approach);
            base=lerp(asphalt,lerp(gravel,meadow,smoothstep(3.05,4.9,edge)),smoothstep(2.76,3.29,edge));
        }
        if(v.mat==9){
            float side=abs(v.weights.x);
            float mud=smoothstep(2.2,4.8,side+.85*(marbling-.5));
            float damp=.5+.5*sin(v.world.z*.025+v.world.x*.035);
            base=lerp(gravel,meadow,mud)*lerp(1,.62,damp*marbling);
        }
        if(v.mat==7){
            base=lerp(float3(.53,.435,.22),float3(.347,.393,.175),wet);
            base*=(.36+.72*v.weights.y)*(.64+.7*marbling);
        }
    }
    float3 norm=normalize(mul(float4(shadingNormal,0),view).xyz);
    float z=mul(float4(v.world,1),view).z;
    float2 normal=float2(atan2(norm.y,norm.x+.000001)/3.14159265,norm.z);
    float hemi=v.mat>=6?.71:(v.world.y>24?.78:.4);
    uint material=0x44000000u|(uint(hemi*255.9)<<13)|(5u<<21);
    Targets result;
    result.pos=float4(normal,z,asfloat(material));
    result.albedo=float4(base,v.mat==15?.48:v.mat==2?.27:.055);
    return result;
}
