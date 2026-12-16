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
cbuffer Weather : register(b3){
    float4 daylight; // direction, intensity
    float4 solar;    // RGB, ambient
    float4 grade;    // exposure, contrast, saturation, bloom
    float4 fogLayer; // aerial extinction, mist, datum, falloff
    float4 mistRGB;  // colour, shafts
    float4 breeze;   // velocity xz, gust, turbulence
    float4 rates;    // rain, drizzle, leaves, dust
    float4 climate;  // pollen, wetness, clouds, quality
    float4 clockAir; // dt, reset, pass (sun/roof/near/beam), quality divisor
    float4 pulse;    // impulse in world space, strength
    float4 cover;    // centre xyz, scale
    float4 band;     // horizon RGB and azimuth
    float4 water;    // horizon strength, storm cover, low fog, ripples
    float4 beam,beamAxis,beamTint; // position/radius, direction/length, tint/power
};
#define sun daylight.xyz
float3 sunlight(){return solar.rgb*daylight.w*(1-.66*climate.z);}
float2 windAt(float3 p){
    float phase=dot(p.xz,float2(.072,.057))-camera.w*1.33;
    float gust=sin(phase)+.4*sin(phase*2.13+p.y*.05);
    return breeze.xy*(1+.43*gust*breeze.z)+
        float2(sin(p.z*.61+camera.w),cos(p.x*.47-camera.w*1.7))*breeze.w*.38;
}
float horizonArc(float3 ray){
    float facing=saturate(dot(ray.xz,float2(sin(band.w),cos(band.w))));
    return water.x*pow(facing,19)*exp(-34*pow(abs(ray.y-.095),2));
}
float3 haze(float3 ray){
    float a=pow(saturate(dot(ray,sun)),7);
    return mistRGB.rgb*(1-.15*climate.z)+float3(.38,.19,.072)*a*sunlight()+.23*band.rgb*horizonArc(ray);
}
float3 skyRadiance(float3 ray,float discVisibility){
    float cosA=saturate(dot(ray,sun));
    float3 sky=lerp(float3(.118,.289,.483),float3(.28,.37,.48),climate.z);
    float3 color=lerp(haze(ray),sky,sqrt(saturate(ray.y*1.95)));
    float2 p=ray.xz/max(ray.y,.029)*1.15-camera.w*breeze.xy*.00095;
    float vapor=noise(p)*.49+noise(p*2.17)*.29+noise(p*5.6)*.14+noise(p*13)*.08;
    float clouds=smoothstep(.56,.81,vapor+climate.z*.52)*smoothstep(.01,.24,ray.y);
    float3 shade=lerp(float3(.98,.93,.84),float3(.38,.455,.51),saturate(vapor+climate.z*.54-.29));
    color=lerp(color,shade+.17*sunlight()*pow(cosA,9),clouds);
    float veil=smoothstep(.06,.46,ray.y);
    color*=1-water.y*(.45+.4*veil+.16*clouds);
    color+=water.y*float3(.15,.099,.18)*veil;
    float cloudEdge=noise(ray.xz*6+ray.y*3-camera.w*breeze.xy*.006)*.6+vapor*.4;
    // A second drifting cloud layer breaks up the edge of the opening.
    float2 cirrus=ray.xz*float2(5,7)+float2(ray.y*3,ray.y*6)-camera.w*breeze.xy*.009;
    float coverNoise=.49*noise(cirrus)+.29*noise(cirrus*2.71)+.15*noise(cirrus*5.8)+.07*noise(cirrus*13);
    float opening=smoothstep(.16,.76,.62*coverNoise+.38*cloudEdge);
    color*=1+water.y*.36*(.5-opening);
    color+=band.rgb*horizonArc(ray)*(.52+.38*(.52-cloudEdge)+.22*(.54-opening));
    float disc=.22*pow(cosA,26)+.52*pow(cosA,370)+1.4*smoothstep(.99978,.99993,cosA);
    return color+solar.rgb*daylight.w*discVisibility*disc*(1-.84*clouds)*(1-climate.z*climate.z);
}
float3 skyLight(float3 ray){return skyRadiance(ray,1);}
float4 skyPS(Sky i):SV_Target{
    if(viewport.z>=8)return float4(0,0,0,1);
    return float4(skyLight(normalize(i.ray)),1);
}
float standDensity(float2 p);
float canopyLight(float3 delta);
float surfaceSun(float3 delta,float3 normal);
float localIrradiance(float3 delta);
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
    float cloudShade=.68+.32*smoothstep(.13,.65,noise((xz-breeze.xy*camera.w)*.00092));
    float shadow=focus.w>0?surfaceSun(p.delta,n):1;
    if(viewport.z==8){
        if(y<0&&camera.z>0&&focus.w>0)shadow=surfaceSun(p.delta*(camera.z/-p.delta.y),float3(0,1,0));
        return float4(shadow.xxx,1);
    }
    float local=localIrradiance(p.delta);
    if(viewport.z==9)return float4(saturate(local).xxx,1);
    float wet=climate.y*(.4+.6*rough);
    float3 color=albedo*(1-.25*wet)*(solar.w*float3(.49,.62,.75)*(.56+.44*n.y)*(.76+.24*shadow)+
        1.35*sunlight()*lit*cloudShade*shadow);
    color+=albedo*local*beamTint.rgb*.44*saturate(dot(n,-beamAxis.xyz));
    float3 reflected=reflect(dir,n);
    color+=wet*(.18*pow(1-saturate(dot(-dir,n)),4)*haze(reflected)+
        .68*pow(saturate(dot(reflected,sun)),48)*shadow*sunlight());
    if(y<0&&camera.z>0){
        float2 w=camera.xy+p.delta.xz*(camera.z/-p.delta.y);
        float ripple=(noise(w*float2(.55,2.4)+camera.w*.18)-.5)*.08;
        float3 refl=reflect(dir,normalize(float3(.4*ripple,1,ripple)));
        float fresnel=pow(1-saturate(-dir.y),4);
        color=lerp(float3(.073,.224,.215),skyRadiance(refl,0)*.76,.15+.72*fresnel);
        color+=sunlight()*pow(saturate(dot(refl,sun)),270)*shadow;
    }
    if(forwardAxis.w>0){
        float2 border=min(p.uv,1-p.uv)/max(fwidth(p.uv),.00001);
        color=lerp(color,.56+.38*cos(p.level*1.67+float3(0,2,4)),.45);
        color*=.22+.78*saturate(min(border.x,border.y));
    }
    return float4(color,1);
}
