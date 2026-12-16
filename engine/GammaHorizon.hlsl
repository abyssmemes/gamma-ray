cbuffer View : register(b0) {
    float4 rightAxis;    // w = horizontal tangent
    float4 upAxis;       // w = vertical tangent
    float4 forwardAxis;  // w = debug tint
    float4 camera;       // x, z, altitude, time
    float4 focus;        // committed selection centre relative to camera
    float4 viewport;
};
struct SampleData { float3 fine; float3 coarse; };
struct PatchData { float2 origin; float size; uint address; };
StructuredBuffer<SampleData> terrain : register(t0);
StructuredBuffer<PatchData> patches : register(t1);
struct Pixel {
    float4 clip : SV_Position;
    float3 delta : TEXCOORD0;
    float3 normal : TEXCOORD1;
    float2 uv : TEXCOORD2;
    nointerpolation float level : TEXCOORD3;
};
float4 project(float3 d) {
    return float4(dot(d,rightAxis.xyz)/rightAxis.w,dot(d,upAxis.xyz)/upAxis.w,.15,dot(d,forwardAxis.xyz));
}
Pixel landVS(uint v:SV_VertexID,uint instance:SV_InstanceID){
    PatchData tile=patches[instance];
    uint mask=tile.address>>16;
    uint i=v%33,j=v/33;
    if((i==0&&(mask&1))||(i==32&&(mask&2)))j&=~1u;
    if((j==0&&(mask&4))||(j==32&&(mask&8)))i&=~1u;
    SampleData s=terrain[(tile.address&65535)*1089+j*33+i];
    float2 uv=float2(i,j)/32;
    float2 d=tile.origin+uv*tile.size;
    float2 a=abs(d-focus.xy);
    float m=smoothstep(3.12,3.88,max(a.x,a.y)/tile.size);
    float3 h=lerp(s.fine,s.coarse,m);
    Pixel o;
    o.delta=float3(d.x,h.x-camera.z,d.y);
    o.clip=project(o.delta);
    o.normal=float3(-h.y,1,-h.z);
    o.level=log2(tile.size/64);
    o.uv=uv;
    return o;
}
struct Sky { float4 clip:SV_Position; float3 ray:TEXCOORD0; };
Sky skyVS(uint v:SV_VertexID){
    Sky o;
    float2 p=float2((v<<1)&2,v&2)*2-1;
    o.clip=float4(p,0,1);
    o.ray=forwardAxis.xyz+p.x*rightAxis.xyz*rightAxis.w+p.y*upAxis.xyz*upAxis.w;
    return o;
}
float random2(float2 p){
    float3 q=frac(p.xyx*float3(.1031,.1030,.0973));
    q+=dot(q,q.yzx+33.33);
    return frac((q.x+q.y)*q.z);
}
float noise(float2 p){
    float2 i=floor(p),u=frac(p);
    u=u*u*(3-2*u);
    return lerp(lerp(random2(i),random2(i+float2(1,0)),u.x),
                lerp(random2(i+float2(0,1)),random2(i+1),u.x),u.y);
}
static const float3 sun=float3(-.392,.274,.878);
float3 haze(float3 ray){
    float a=pow(saturate(dot(ray,sun)),6);
    return lerp(float3(.62,.733,.79),float3(1,.813,.597),a);
}
float3 skyLight(float3 ray){
    float cosA=saturate(dot(ray,sun));
    float3 color=lerp(haze(ray),float3(.145,.324,.536),sqrt(saturate(ray.y*1.6)));
    float2 p=ray.xz/max(ray.y,.025)*1.3+camera.w*.001;
    float vapor=noise(p)*.55+noise(p*2.2)*.26+noise(p*5.6)*.13+noise(p*13)*.06;
    float clouds=smoothstep(.49,.74,vapor)*smoothstep(.03,.26,ray.y);
    color=lerp(color,lerp(float3(.94,.92,.865),float3(.55,.61,.68),smoothstep(.55,.84,vapor)),.82*clouds);
    return color+float3(1,.72,.37)*(.38*pow(cosA,40)+.62*pow(cosA,750)+smoothstep(.99977,.99988,cosA));
}
float4 skyPS(Sky i):SV_Target{return float4(skyLight(normalize(i.ray)),1);}
float standDensity(float2 p);
float canopyLight(float3 delta);
float4 landPS(Pixel p):SV_Target{
    float3 n=normalize(p.normal);
    float distanceM=length(p.delta);
    float3 dir=p.delta/distanceM;
    float2 xz=p.delta.xz+camera.xy;
    float y=p.delta.y+camera.z;
    float slope=1-saturate(n.y);
    float broad=noise(xz*.008);
    float rough=noise(xz*.071);
    float detail=lerp(noise(xz*.62),.5,smoothstep(80,470,distanceM));
    float micro=lerp(noise(xz*6.8),.5,smoothstep(6,46,distanceM));
    float field=saturate(.58*broad+.32*rough+.3*detail-.11);
    float3 grass=lerp(float3(.115,.213,.155),float3(.57,.53,.27),field);
    float3 rock=lerp(float3(.18,.185,.20),float3(.54,.49,.43),rough*.63+detail*.37);
    float3 albedo=lerp(grass,rock,smoothstep(.10,.4,slope+.15*(rough-.5)));
    albedo=lerp(albedo,float3(.87,.902,.93),smoothstep(595,810,y+130*broad+75*rough-460*slope));
    albedo*=.7+.32*detail+.28*micro;
    if(focus.w>0){
        float forest=standDensity(xz)*smoothstep(3,12,y)*(1-smoothstep(490,655,y))*(1-smoothstep(.18,.34,slope));
        albedo=lerp(albedo,float3(.085,.158,.107)*(.62+.65*rough),
            forest*lerp(.43,.94,smoothstep(930,1320,distanceM)));
    }
    albedo=lerp(float3(.45,.38,.28)*(.74+.45*rough),albedo,smoothstep(0,5,y-1.5*detail));
    float lit=saturate(dot(n,sun));
    float cloudShade=.62+.38*smoothstep(.13,.65,noise(xz*.00092));
    float3 color=albedo*(float3(.52,.65,.78)*(.56+.44*n.y)+float3(1.36,1.18,.86)*lit*cloudShade);
    if(focus.w>0)color*=lerp(float3(.51,.60,.69),1,canopyLight(p.delta));
    if(y<0&&camera.z>0){
        float2 w=camera.xy+p.delta.xz*(camera.z/-p.delta.y);
        float ripple=(noise(w*float2(.55,2.4)+camera.w*.18)-.5)*.08;
        float3 refl=reflect(dir,normalize(float3(.4*ripple,1,ripple)));
        float fresnel=pow(1-saturate(-dir.y),4);
        color=lerp(float3(.073,.224,.215),skyLight(refl)*.76,.15+.72*fresnel);
        color+=float3(1,.76,.38)*pow(saturate(dot(refl,sun)),270);
    }
    float fog=1-exp(-distanceM*(.000165+.00019*exp(-max(y,0)/210)));
    color=lerp(color,haze(dir),fog);
    if(forwardAxis.w>0){
        float2 border=min(p.uv,1-p.uv)/max(fwidth(p.uv),.00001);
        color=lerp(color,.56+.38*cos(p.level*1.67+float3(0,2,4)),.45);
        color*=.22+.78*saturate(min(border.x,border.y));
    }
    return float4(color,1);
}
