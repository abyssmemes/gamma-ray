cbuffer View : register(b0) {
    float4 rightAxis;    // w = horizontal tangent
    float4 upAxis;       // w = vertical tangent
    float4 forwardAxis;  // w = debug tint
    float4 camera;       // x, z, altitude, time
    float4 focus;        // committed selection centre relative to camera
    float4 viewport;
    float4 jitter;
    float4 oldRight,oldUp,oldForward,eyeStep; // oldForward.w = previous time, eyeStep.w = plant velocity
    float4 oldBreeze;
    float4 mirrorRight,mirrorUp,mirrorForward,mirrorStep;
    float4 frame; // allocated scene, then presentation size
};
// Never let bilinear taps cross into inactive rows of a scaled render.
float2 frameUV(float2 uv){
    return clamp(uv*viewport.xy,.5,viewport.xy-.5)/max(viewport.xy,frame.xy);
}
float2 halfUV(float2 uv){
    return clamp(uv*viewport.xy,1,viewport.xy-1)/max(viewport.xy,frame.xy);
}
float2 displaySize(){return max(viewport.xy,frame.zw);}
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
    nointerpolation uint paintSlot : TEXCOORD4;
};
// Stable complementary 8x8 coverage. Both instances use the same pixel
// coordinates in each projection, including depth-only and shadow views.
uint detailRank(uint2 p){
    uint2 q=uint2(p.x^p.y,p.y);
    return ((q.x&1)<<5)|((q.y&1)<<4)|((q.x&2)<<2)|((q.y&2)<<1)|
        ((q.x&4)>>1)|((q.y&4)>>2);
}
float4 project(float3 d) {
    float z=dot(d,forwardAxis.xyz);
    float2 p=float2(dot(d,rightAxis.xyz)/rightAxis.w,dot(d,upAxis.xyz)/upAxis.w);
    return float4(p-jitter.xy*z,.15,z);
}
// Mirrored world positions are camera relative. A cached reflection
// needs the original eye, lens, rotation and subpixel offset.
float4 mirrorProject(float3 d) {
    if(mirrorRight.w<=0)return project(d);
    d+=mirrorStep.xyz;
    float z=dot(d,mirrorForward.xyz);
    float2 p=float2(dot(d,mirrorRight.xyz)/mirrorRight.w,dot(d,mirrorUp.xyz)/mirrorUp.w);
    return float4(p-float2(mirrorForward.w,mirrorStep.w)*z,.15,z);
}
float mirrorSlope(float3 d){
    return dot(d,mirrorRight.w>0?mirrorForward.xyz:forwardAxis.xyz);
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
    o.paintSlot=(tile.address&0x80000000u)?(tile.address&65535u)+1u:0u;
    o.uv=uv;
    return o;
}
struct Sky { float4 clip:SV_Position; float3 ray:TEXCOORD0; };
Sky skyVS(uint v:SV_VertexID){
    Sky o;
    float2 p=float2((v<<1)&2,v&2)*2-1;
    o.clip=float4(p,0,1);
    p+=jitter.xy;
    o.ray=forwardAxis.xyz+p.x*rightAxis.xyz*rightAxis.w+p.y*upAxis.xyz*upAxis.w;
    return o;
}
#include "GammaWaterOptics.hlsl"
float random2(float2 p){return gammaWaterHash(p);}
float noise(float2 p){return gammaWaterNoise(p);}
cbuffer Weather : register(b3){
    float4 daylight; // direction, intensity
    float4 solar;    // RGB, ambient
    float4 grade;    // exposure, contrast, saturation, bloom
    float4 fogLayer; // aerial extinction, mist, datum, falloff
    float4 mistRGB;  // colour, shafts
    float4 breeze;   // velocity xz, gust, turbulence
    float4 rates;    // rain, drizzle, leaves, dust
    float4 climate;  // pollen, wetness, clouds, quality
    float4 clockAir; // dt, reset, pass (sun/roof/near), quality divisor
    float4 pulse;    // impulse in world space, strength
    float4 cover;    // centre xyz, scale
    float4 band;     // horizon RGB and azimuth
    float4 water;    // horizon strength, storm cover, low fog, ripples
    float4 beam,shaft; // local mist centre/spread, height scale, density, contact view and mode
    float4 crowns[8]; // nearby GRM3 crowns, world centre and influence radius
    float4 grassGrid; // previous centre (integer cell XZ), reset, enabled
    float4 grassBody; // feet XYZ, influence radius (zero in free flight)
    float4 grassTravel; // XZ displacement, current crouch, unused
    float4 skyWindow;   // artist-placed opening, world XYZ and fade radius
    float4 skyTint;     // diffuse sky colour and power, independent of the shaft
    float4 skyScale;    // sky radiance RGB, lunar flag
    float4 cycle;       // daylight, twilight, active lamps, diffuse bounce gain
    float4 lampPos[4];  // world centre and range
    float4 lampRGB[4];  // linear colour, power
    float4 localShadow; // point-light visibility blend per active lamp
    float4 marsh;       // walk demo, sheet lightning, insect activity, drift time
    float4 optics;      // focal metres, blur pixels (-1 = GPU autofocus), sheltered wetness, clouds
    float4 airMin,airMax,airShape[12],airMedium[12],wetWindow,simulation;
    float4 broadLight,broadEye;
    float4 roomMin[9],roomMax[9];
    float4 reflectionControl; // hybrid, probe mask, twilight, sun above horizon
    float4 footsteps[8]; // water impacts from body contacts, independent of rain slots
    float4 cubeCentre[8],cubeHalf[8],scattering;
    float4 airWalls,doorStart[12],doorEnd[12];
    float4 previousBody,nearEye,nearLight,arcSource; // previous foot position and crouch, independent of eye lean
};
#define sun daylight.xyz
Texture2D<float4> mirrorColour:register(t13);
Texture2D<float> mirrorZ:register(t24);
Texture2D<float> shelter:register(t14);
SamplerState frameFilter:register(s2);
// Approximate diffuse sky access from a footprint of the overhead depth map.
// Ignore the local receiver, and fade before the snapped 64 m map boundary.
float skyAccess(float3 delta,float2 side){
    float3 p=delta+(camera.xzy-cover.xyz);
    float edge=max(abs(p.x),abs(p.z));
    if(climate.w<2||edge>=cover.w-2)return 1;
    float2 uv=p.xz*float2(.5,-.5)/cover.w+.5;
    float blocked=0,total=0;
    // Eight bilinear footprints cover 32 depth tests per fragment.
    [unroll]for(int i=0;i<8;i++){
        float angle=2.39996*i,rad=.16+.18*i;
        float2 dir=float2(cos(angle),sin(angle));
        float2 offset=dir*rad;
        float2 sampleUV=uv+offset*(.5/cover.w);
        // Filter visibility, not world-space heights. Mixing an empty
        // texel with a rooftop before the test creates false occluders.
        float4 rise=(shelter.GatherRed(frameFilter,sampleUV)-.5)*512-p.y;
        float4 mask=smoothstep(.12+rad*.55,.5+rad*1.4,rise);
        float2 f=frac(sampleUV*512-.5);
        float occluded=lerp(lerp(mask.w,mask.z,f.x),lerp(mask.x,mask.y,f.x),f.y);
        // A vertical surface gathers most of its sky light from the
        // outward hemisphere. Do not count its own trunk as a roof.
        float weight=max(.08,1+1.65*dot(float2(dir.x,-dir.y),side));
        blocked+=weight*occluded;
        total+=weight;
    }
    return 1-.69*(blocked/total)*(1-smoothstep(21,29,edge));
}
// Two histories per 0.5 m cell. Addresses are world lattice coordinates,
// not screen coordinates. A newly entered strip starts at the profile value.
Texture2D<uint> wetField:register(t34);
RWTexture2D<uint> wetWrite:register(u0);
float2 unpackWater(uint v){return float2(v&65535,v>>16)/65535.;}
[numthreads(8,8,1)]
void wetCS(uint3 id:SV_DispatchThreadID){
    int2 cell=int2(cover.xz*2)+int2(id.xy)-64;
    int2 index=cell&127;
    int2 prev=cell-int2(wetWindow.xy);
    float2 target=float2(climate.y,optics.z);
    float2 xz=(float2(cell)+.5)*.5;
    // Shelter is sampled from this frame, after the cover pass.
    int2 top=int2(id.x*4+2,511-id.y*4-2);
    float roof=cover.y+(shelter.Load(int3(top,0))-.5)*512;
    float wind=saturate(length(breeze.xy)*.14);
    float rain=saturate(rates.x+.45*rates.y);
    float variation=noise(xz*.63);
    float drain=lerp(.72,1.34,variation);
    float2 speeds=lerp(float2(.49,.14),float2(1.65,.35),rain);
    float2 load=target;
    if(wetWindow.w>0&&all(prev>=-64)&&all(prev<64)){
        float2 before=unpackWater(wetWrite[index]);
        float dry=.022+.09*cycle.x*(1-.65*climate.z)+.06*wind;
        float2 rate=lerp(dry*float2(1,.48),speeds,step(before,target));
        load=lerp(before,target,1-exp(-wetWindow.z*rate*drain));
        // Open terrain with no overhang cannot keep a stale sheltered layer.
        if(roof<.025)load.y=target.y;
    }
    uint2 packed=uint2(round(saturate(load)*65535));
    wetWrite[index]=packed.x|(packed.y<<16);
}
float2 wetHistory(float2 xz){
    float2 cell=xz*2-.5;
    int2 p=int2(floor(cell));
    float2 t=frac(cell);
    float2 a=unpackWater(wetField.Load(int3(p&127,0)));
    float2 b=unpackWater(wetField.Load(int3((p+int2(1,0))&127,0)));
    float2 c=unpackWater(wetField.Load(int3((p+int2(0,1))&127,0)));
    float2 d=unpackWater(wetField.Load(int3((p+1)&127,0)));
    return lerp(lerp(a,b,t.x),lerp(c,d,t.x),t.y);
}
float localWetness(float3 delta){
    float3 p=delta+(camera.xzy-cover.xyz);
    float edge=max(abs(p.x),abs(p.z));
    if(climate.w<2||edge>=29)return climate.y;
    float2 uv=p.xz*float2(.5,-.5)/cover.w+.5;
    float4 rise=(shelter.GatherRed(frameFilter,uv)-.5)*512-p.y;
    float4 mask=smoothstep(.24,.86,rise);
    float2 f=frac(uv*512-.5);
    float shut=lerp(lerp(mask.w,mask.z,f.x),lerp(mask.x,mask.y,f.x),f.y);
    // Thin overhanging branches still drip onto the surface below.
    float drip=saturate(dot(smoothstep(1.5,5,rise),float4(.25,.25,.25,.25)));
    float coverFactor=shut*(1-.48*drip)*(1-smoothstep(22,29,edge));
    float2 layers=float2(climate.y,optics.z);
    [branch]if(climate.w>=3)layers=lerp(wetHistory(camera.xy+delta.xz),layers,smoothstep(22,29,edge));
    return lerp(layers.x,layers.y,coverFactor);
}
float skyAccess(float3 delta){return skyAccess(delta,float2(0,0));}
// Approximate a broad opening in the canopy, not a point light. The existing
// overhead samples provide coarse occlusion. This term adds no shadow pass.
float3 windowLight(float3 delta,float3 n,float access,bool twoSided){
    float3 d=skyWindow.xyz-(camera.xzy+delta);
    float r2=dot(d,d),radius2=skyWindow.w*skyWindow.w;
    if(skyTint.w<=0||r2>=radius2)return 0;
    float cosine=dot(n,d)*rsqrt(r2+.16);
    float wrap=saturate(.09+.91*cosine);
    float facing=wrap*wrap*(.55+.45*wrap);
    if(twoSided)facing+=.38*saturate(-cosine);
    float visibility=smoothstep(.27,.98,access);
    float fade=1-smoothstep(.04,1,r2/radius2);
    return skyTint.rgb*(solar.w*skyTint.w*fade*visibility*facing);
}
// Legacy weather swatches and procedural palettes were authored for SDR.
// Convert at the input only. Material texture views already decode sRGB.
float3 linearRGB(float3 x){
    x=max(x,0);
    return lerp(x/12.92,pow((x+.055)/1.055,2.4),step(.04045,x));
}
float3 displayRGB(float3 x){
    x=max(x,0);
    return lerp(x*12.92,1.055*pow(x,1/2.4)-.055,step(.0031308,x));
}
cbuffer ProbeWindow:register(b4){float4 probeBase;}
Texture3D<float4> probeLight:register(t20);
StructuredBuffer<uint2> probeHits:register(t19);
uint probeIndex(uint3 id){
    uint3 brick=uint3(int3(probeBase.xyz/8)+int3(id>>3))&3;
    uint3 local=id&7;
    uint slot=brick.x+4*brick.y+16*brick.z;
    return slot*512+local.x+8*local.y+64*local.z;
}
// Each nibble encodes a crossing on one edge of this interpolation cell.
// A full partition restricts the lookup to its near side. At the end of a
// wall, blend the four parallel edges to retain a gradient into the opening.
float probeAxis(uint edges,float3 f){
    float4 cut=float4(edges&15,(edges>>4)&15,(edges>>8)&15,(edges>>12)&15);
    float4 side=lerp(f.xxxx,step(cut-1,14*f.x),saturate(cut));
    return lerp(lerp(side.x,side.y,f.y),lerp(side.z,side.w,f.y),f.z);
}
float3 probeCell(float3 grid,uint2 meta){
    float3 f=frac(grid);
    return floor(grid)+float3(probeAxis(meta.x,f),probeAxis(meta.x>>16,f.yzx),probeAxis(meta.y,f.zxy));
}
// Constrain trilinear footprints to the side of the receiver. Transfer
// through doors happens on the lighting path, never as a lookup shortcut.
#include "GammaRoomFootprint.hlsl"
float3 probeBounce(float3 delta,float3 n,inout float access){
    float fade=1-smoothstep(7,11,length(delta));
    [branch]if(probeBase.w==0||fade<=0)return 0;
    bool guarded=probeBase.w==2;
    // Keep the receiver on its own side of a thin partition. The quantised
    // plane has at most 1/28 m error along its edge.
    float3 grid=camera.xzy-probeBase.xyz+delta+n*(guarded?.055:.24)-.5;
    if(any(grid<0)||any(grid>=31))return 0;
    [branch]if(guarded){
        uint2 meta=probeHits[7*probeIndex(uint3(grid))];
        if((meta.x|(meta.y&65535))!=0)grid=probeCell(grid,meta);
    }
    [branch]if(airWalls.x>0){
        float3 sampleGrid=grid+.5;
        if(!roomFootprint(camera.xzy-probeBase.xyz+delta,probeBase.xyz,1,sampleGrid)||
            any(sampleGrid<.5)||any(sampleGrid>31.5))return 0;
        grid=sampleGrid-.5;
    }
    float3 uv=(grid+.5)/32;
    float3 layers=(uv.z+float3(0,2,4)+step(n,0))/6;
    float3 w=n*n;
    float4 x=probeLight.SampleLevel(frameFilter,float3(uv.xy,layers.x),0);
    // Share the alpha channel across all six lobes. Zero outside the
    // authored volume means no additional occlusion. Keep rain separate.
    if(guarded)access=lerp(access,min(access,1-.91*x.w),fade);
    if(cycle.w<=0)return 0;
    return fade*cycle.w*(w.x*x.rgb+
        w.y*probeLight.SampleLevel(frameFilter,float3(uv.xy,layers.y),0).rgb+
        w.z*probeLight.SampleLevel(frameFilter,float3(uv.xy,layers.z),0).rgb);
}
float3 sunlight(){return solar.rgb*daylight.w*(1-.66*climate.z);}
// Match DX11 cube face orientation and reversed depth. The bulb and its
// small wire housing sit inside the near plane.
static const float lampNear=.14;
float4 shadowClip(float3 d);
TextureCubeArray<float> lampDepth:register(t23);
SamplerComparisonState lampFilter:register(s3);
float lampVisibility(int i,float3 toPoint,bool soft){
    float weight=localShadow[i];
    float major=max(abs(toPoint.x),max(abs(toPoint.y),abs(toPoint.z)));
    [branch]if(weight<=0||major<=lampNear||major>=lampPos[i].w)return 1;
    float depth=lampNear/max(lampNear,major*.989-.006);
    float3 axis=toPoint/major;
    float visible;
    if(soft){
        float3 x=normalize(cross(axis,abs(axis.y)<.95?float3(0,1,0):float3(0,0,1)))*.0055;
        float3 y=cross(normalize(axis),x);
        visible=.25*(lampDepth.SampleCmpLevelZero(lampFilter,float4(axis+x,i),depth)+
            lampDepth.SampleCmpLevelZero(lampFilter,float4(axis-x,i),depth)+
            lampDepth.SampleCmpLevelZero(lampFilter,float4(axis+y,i),depth)+
            lampDepth.SampleCmpLevelZero(lampFilter,float4(axis-y,i),depth));
    }else visible=lampDepth.SampleCmpLevelZero(lampFilter,float4(axis,i),depth);
    return lerp(1,visible,weight);
}
#ifdef GAMMA_VAULT
// Photometric profile of the maintenance floodlight behind a louvred grille.
// v points from the source to the sample, also when viewed in a mirror.
float fixtureProfile(int index,float3 v){
    if(index!=1)return 1;
    float reach=dot(beam.xyz,v);
    float2 axis=normalize(beam.xz);
    float crosswise=dot(v.xz,float2(-axis.y,axis.x));
    float vertical=v.y*length(beam.xz)-dot(v.xz,axis)*beam.y;
    float2 uv=float2(.64*crosswise,vertical)/max(.1,.36+reach*beam.w);
    float edge=1-smoothstep(.41,1,dot(uv,uv));
    float fins=.36+.64*smoothstep(-.55,.65,cos(uv.y*13));
    return .046+smoothstep(.02,.52,reach)*edge*fins;
}
#endif
float3 lampFlux(int index,float3 v,out float3 direction,bool soft){
    float r2=dot(v,v);
    direction=v*rsqrt(max(.00001,r2));
    float edge=saturate(1-r2/(lampPos[index].w*lampPos[index].w));
    [branch]if(edge<=0)return 0;
    float3 intensity=lampRGB[index].rgb*lampRGB[index].w;
#ifdef GAMMA_VAULT
    intensity*=fixtureProfile(index,-v);
#endif
    return intensity*(edge*edge/(.16+r2))*lampVisibility(index,-v,soft);
}
float3 lampAt(int index,float3 delta,out float3 direction){
    return lampFlux(index,lampPos[index].xyz-camera.xzy-delta,direction,false);
}
// One bit per extra light. The two masks share a 16-byte HLSL register
// with the next cell. Negative and distant world coordinates clamp to the
// same outer cells as in GammaLightGrid.h.
struct GridPoint { float4 centre; float4 emission; };
cbuffer ExtraLights:register(b7){
    float3 lightBase;uint extraCount;
    GridPoint gridLights[64];
    uint4 gridMasks[1024];
}
uint2 lightCandidates(float3 world){
    [branch]if(!extraCount)return uint2(0,0);
    uint3 c=(uint3)clamp(floor((world-lightBase)/8),0,float3(15,7,15));
    uint index=(c.z*8+c.y)*16+c.x;
    uint4 bits=gridMasks[index>>1];
    return (index&1)!=0?bits.zw:bits.xy;
}
float3 wallTransmission(float3 origin,float3 direction,float3 distances);
float roomSegment(float3 start,float3 travel){
    float distanceM=length(travel);
    if(distanceM<.00001)return 1;
    return wallTransmission(start,travel/distanceM,distanceM).x;
}
float3 nextLightWithDistance(inout uint2 bits,float3 world,out float3 dir,out float3 travel){
    bool upper=bits.x==0;
    uint word=upper?bits.y:bits.x;
    uint id=firstbitlow(word)+(upper?32u:0u);
    if(upper)bits.y&=word-1;else bits.x&=word-1;
    GridPoint lamp=gridLights[id];
    float3 d=lamp.centre.xyz-world;
    travel=d;
    float r2=dot(d,d);
    dir=d*rsqrt(max(.00001,r2));
    float edge=saturate(1-r2/(lamp.centre.w*lamp.centre.w));
    return lamp.emission.rgb*(lamp.emission.w*edge*edge/(.16+r2));
}
float3 nextLight(inout uint2 bits,float3 world,out float3 dir){
    float3 unused;
    return nextLightWithDistance(bits,world,dir,unused);
}
float3 lampDiffuseFrom(float3 origin,float3 delta,float3 n,bool thin,bool portals){
    float3 result=0;
    uint2 bits=lightCandidates(origin+delta);
    [loop]while(any(bits)){
        float3 l;
        float3 travel;
        float3 flux=nextLightWithDistance(bits,origin+delta,l,travel);
        if(portals&&any(flux>0))flux*=roomSegment(origin+delta,travel);
        float nl=dot(n,l);
        result+=flux*(saturate(nl)+(thin?.36*saturate(-nl):0));
    }
    [loop]for(int i=0;i<int(cycle.z);i++){
        float3 l;
        float3 travel=lampPos[i].xyz-origin-delta;
        float3 flux=lampFlux(i,travel,l,false);
        if(portals&&any(flux>0))flux*=roomSegment(origin+delta,travel);
        float nl=dot(n,l);
        result+=flux*(saturate(nl)+(thin?.36*saturate(-nl):0));
    }
    return result;
}
float3 lampDiffuse(float3 delta,float3 n,bool thin){
    return lampDiffuseFrom(camera.xzy,delta,n,thin,false);
}
// Travelling gusts in world space. All passes use the simulation clock,
// including shadow and reflection views and film sub-samples.
float driftTime(){return simulation.x>=0?simulation.x:marsh.x>0?marsh.w:camera.w;}
float windPhase(float2 xz,float time,float4 wind){
    float speed=length(wind.xy);
    float2 dir=wind.xy/max(.001,speed);
    float crosswind=dot(xz,float2(-dir.y,dir.x));
    return dot(xz,dir)*.28-time*(marsh.x>0?1.44:.89+min(1.8,speed*.21))+.47*sin(crosswind*.29-time*.46);
}
float2 windField(float3 p,float time,float4 wind){
    float phase=windPhase(p.xz,time,wind);
    float gust=smoothstep(-.28,1.03,sin(phase)+.28*sin(phase*1.61+time*.21));
    float2 swirl=float2(sin(dot(p.xz,float2(1.11,.82))-time*2.41),
                        cos(dot(p.xz,float2(-.62,1.13))+time*1.85));
    float2 side=float2(-wind.y,wind.x);
    return wind.xy*(max(.14,1-.86*wind.z)+2.65*wind.z*gust)+
        (swirl*.68+side*.32*sin(phase*1.44))*wind.w*(.35+gust*wind.z)*saturate(length(wind.xy));
}
// Coherent low-frequency trunk load, delayed limb bending and a much
// smaller leaf flutter. All offsets are metres, independent of frame rate.
// Root position, not vertex order or material id, sets the trunk phase so
// separate bark and crown meshes at the same pivot stay attached.
float2 treeBend(float2 root,float3 local,float range2,bool leaves,bool prior,out float2 tilt){
    tilt=0;
    float h=max(0,local.y);
    float4 wind=prior?oldBreeze:breeze;
    float speed2=dot(wind.xy,wind.xy);
    [branch]if(h<=.6||range2>=110*110||speed2<1e-6)return 0;
    float time=prior?oldForward.w:camera.w;
    float2 load=wind.xy*rsqrt(25+speed2)*(1-smoothstep(55*55,110*110,range2));
    float2 side=float2(-load.y,load.x);
    float seed=sin(dot(root,float2(1.73,2.13)));
    float phase=windPhase(root,time-.83-.21*seed,wind);
    float gust=min(1.25,wind.z);
    float wave=sin(phase);
    // Bending increases progressively above the stiff lower trunk.
    float u=saturate((h-1.4)/13);
    float flex=u*u*(2-u);
    float2 trunk=load*(.098+.055*gust*wave)+side*(.013*gust*cos(phase+.55*seed));
    float2 offset=trunk*flex;
    tilt=trunk*(u*(4-3*u)/13);
    float detail=1-smoothstep(14*14,32*32,range2);
    [branch]if(detail>0){
        float reach=dot(local.xz,local.xz);
        float arm=smoothstep(.16,5.76,reach)*smoothstep(.6,3.8,h)*detail;
        float spring=dot(local,float3(.63,.28,.49))+seed*2;
        float pressure=sin(spring-time*2.1+.35*wave);
        float2 limb=load*(.026+.034*pressure*gust)+side*(.017*wind.w*cos(spring+time*1.57));
        offset+=arm*limb;
        tilt+=arm*limb*.33;
        if(leaves){
            // Leaf flutter affects the shading normal more than the position.
            float2 flutter=load*sin(spring*4.6-time*6.8)+side*cos(spring*3.2+time*5.3);
            float amount=detail*smoothstep(.6,3,h)*min(wind.w,1.25);
            offset+=flutter*(.006*amount);
            tilt+=flutter*(.06*amount);
        }
    }
    return offset;
}
float2 movingWind(float3 p,float time){return windField(p,time,breeze);}
// Previous minus current position in metres, before camera motion. Signed
// square-root coding preserves fine movement around zero in one R32 pixel.
// Upper bits distinguish grass, woody plants and procedural forest in probes.
uint packPlantMotion(float3 delta,uint type){
    int3 q=int3(round(sign(delta)*sqrt(saturate(abs(delta)*.5))*511));
    if(!any(q))return 0;
    uint3 bits=uint3(q)&1023u;
    return bits.x|(bits.y<<10)|(bits.z<<20)|(type<<30);
}
float3 unpackPlantMotion(uint bits){
    int3 q=int3(bits<<22,bits<<12,bits<<2)>>22;
    float3 f=float3(q)/511.;
    return f*abs(f)*2;
}
float2 windAt(float3 p){return movingWind(p,camera.w);}
// Bounded phase offset instead of multiplying instantaneous velocity by
// elapsed time, which would make the fog jump on a change of wind speed.
float2 airDrift(float2 xz){
    float freq=.89+min(1.8,length(breeze.xy)*.21);
    return breeze.xy*(driftTime()+.83*min(1,breeze.z)*cos(windPhase(xz,camera.w,breeze))/freq);
}
float horizonArc(float3 ray){
    float facing=saturate(dot(ray.xz,float2(sin(band.w),cos(band.w))));
    return water.x*pow(facing,19)*exp(-34*pow(abs(ray.y-.095),2));
}
float3 haze(float3 ray){
    float a=pow(saturate(dot(ray,sun)),7);
    return linearRGB(mistRGB.rgb)*(1-.24*climate.z)+float3(.29,.145,.05)*a*sunlight()+
        .12*band.rgb*horizonArc(ray);
}
static const float cloudPeriod=4096,cloudBase=840,cloudDepth=420;
Texture2D<float4> cloudDome:register(t30);
Texture2D<float> cloudShadow:register(t31);
SamplerState cloudWrap:register(s4);
// Project both the sky ray and the light ray onto the same moving layer.
// The shadow uses only the broad bands, with the fine noise averaged out.
float2 cloudPoint(float3 world,float3 dir){
    float h=max(0,1200-world.y);
    return (world.xz+dir.xz*h/max(.029,dir.y))*.00096-driftTime()*breeze.xy*.00095;
}
float cloudBands(float2 p){return noise(p)*.49+noise(p*2.17)*.29;}
float cloudCoverage(float vapor,float elevation){
    return smoothstep(.56,.81,vapor+climate.z*.52)*smoothstep(.01,.24,elevation);
}
float cloudTransmission(float3 delta){
    float3 world=camera.xzy+delta;
    [branch]if(optics.w>0){
        float2 hit=world.xz+sun.xz*((cloudBase-world.y)/max(.06,sun.y));
        float trans=cloudShadow.SampleLevel(cloudWrap,hit/cloudPeriod,0);
        float weight=smoothstep(.035,.17,sun.y)*(1-smoothstep(cloudBase,cloudBase+cloudDepth,world.y));
        return 1-(1-trans)*weight*(.42+.36*climate.z);
    }
    if(world.y>=1200||climate.z<=0)return 1;
    float cover=cloudCoverage(cloudBands(cloudPoint(world,sun))+.11,sun.y);
    return 1-.55*climate.z*cover;
}
// The sky, atmospheric perspective and reflected sky share solar colour.
float3 sunsetTone(){
    float gold=smoothstep(.115,.205,sun.y)*(1-skyScale.w);
    return lerp(float3(1,.32,.53),float3(1,.62,.22),gold);
}
float sunsetFacing(float3 ray){
    return saturate(dot(ray,sun)*(1-2*skyScale.w));
}
float3 skyRadiance(float3 ray,float discVisibility){
    float cosA=saturate(dot(ray,sun));
    float3 sky=linearRGB(lerp(float3(.118,.289,.483),float3(.28,.37,.48),climate.z));
    float3 color=lerp(haze(ray),sky,sqrt(saturate(ray.y*1.95)));
    float clouds=0,vapor=0;
    [branch]if(optics.w>0){
        float2 uv=.5+.5*ray.xz/(1+max(0,ray.y));
        float3 layer=cloudDome.SampleLevel(frameFilter,uv,0).rgb*step(0,ray.y);
        clouds=layer.z;
        float3 indirect=lerp(float3(.81,.87,.98),float3(.32,.39,.48),climate.z)*layer.x;
        float phase=.46+.37*cosA*cosA+1.23*pow(cosA,12);
        float3 scatter=sunlight()*phase*layer.y;
        color=color*(1-clouds)+indirect+scatter;
        vapor=.28+.46*clouds;
    }else{
        float2 p=cloudPoint(camera.xzy,ray);
        vapor=cloudBands(p)+noise(p*5.6)*.14+noise(p*13)*.08;
        clouds=cloudCoverage(vapor,ray.y);
        float3 shade=lerp(float3(.98,.93,.84),float3(.38,.455,.51),saturate(vapor+climate.z*.54-.29));
        color=lerp(color,linearRGB(shade)+.17*sunlight()*pow(cosA,9),clouds);
    }
    float veil=smoothstep(.06,.46,ray.y);
    color*=1-water.y*(.61+.31*veil+.12*clouds);
    color+=water.y*float3(.041,.028,.073)*veil;
    color*=1-water.y*.32*smoothstep(.14,.37,ray.y);
    float cloudEdge=noise(ray.xz*6+ray.y*3-driftTime()*breeze.xy*.006)*.6+vapor*.4;
    // A second drifting cloud layer breaks up the edge of the opening.
    float2 cirrus=ray.xz*float2(5,7)+float2(ray.y*3,ray.y*6)-driftTime()*breeze.xy*.009;
    float coverNoise=.49*noise(cirrus)+.29*noise(cirrus*2.71)+.15*noise(cirrus*5.8)+.07*noise(cirrus*13);
    float opening=optics.w>0?.81*clouds+.19*coverNoise:smoothstep(.16,.76,.62*coverNoise+.38*cloudEdge);
    color*=1+water.y*.36*(.5-opening);
    float arc=horizonArc(ray);
    color+=band.rgb*arc*(.55+.64*(.52-cloudEdge)+.36*(.54-opening));
    color*=lerp(1,normalize(max(.01,band.rgb))*1.56,.68*saturate(arc)*water.y);
    float horizonGlow=cycle.y*pow(saturate(1-abs(ray.y)),6);
    color=marsh.y*float3(.36,.46,.67)*(.54+clouds)+skyScale.rgb*color+float3(.51,.18,.065)*horizonGlow*(1-.74*clouds);
    [branch]if(reflectionControl.z>0){
        float toward=sunsetFacing(ray);
        float low=exp2(-4*abs(ray.y));
        float gap=pow(toward,9);
        float3 hue=sunsetTone();
        float3 violet=float3(.33,.18,.38);
        float3 scattering=lerp(violet,hue,saturate(.34*toward+.75*gap));
        float tr=1-.64*clouds;
        float veil=reflectionControl.z*(1-.52*climate.z*climate.z);
        color=lerp(color,color*float3(.87,.45,.64),saturate(veil*low));
        color+=veil*scattering*(.12+.45*low+gap*(.45+.9*low))*tr;
        color+=hue*reflectionControl.w*pow(toward,110)*1.58*tr;
    }
    float disc=skyScale.w>.5?.15*pow(cosA,90)+2.8*smoothstep(.99991,.99995,cosA):
        .24*pow(cosA,26)+.85*pow(cosA,370)+5.8*smoothstep(.99978,.99993,cosA);
    // Low sun colours the cloud opening and the reflected sky together.
    float dusk=(1-skyScale.w)*(1-smoothstep(.06,.58,sun.y));
    color+=float3(1,.29,.14)*daylight.w*dusk*pow(cosA,6)*(.27-.16*clouds);
    color+=discVisibility*reflectionControl.w*float3(10.,7.3,5.6)*smoothstep(.99971,.99992,cosA)*(1-.94*clouds);
    return color+solar.rgb*daylight.w*discVisibility*disc*(1-(optics.w>0?1:.84)*clouds)*(1-climate.z*climate.z);
}
float3 skyLight(float3 ray){return skyRadiance(ray,1);}
// Native pixel coordinates keep the HUD sharp through TAA and lens blur.
Texture2D<float4> hudStrip:register(t39);
float4 hudPS(Sky i):SV_Target{
    uint w,h;
    hudStrip.GetDimensions(w,h);
    float rows=displaySize().y;
    int margin=int(22*max(.9,rows/1080.)+.5);
    int y=i.clip.y<rows*.5?margin:int(rows)-margin-int(h);
    return hudStrip.Load(int3(int2(i.clip.xy)-int2(margin,y),0));
}
float4 skyPS(Sky i):SV_Target{
    if(viewport.z>=8)return float4(0,0,0,1);
    float3 rgb=skyLight(normalize(i.ray));
    if(forwardAxis.w>0||viewport.z>0)rgb=displayRGB(rgb);
    return float4(rgb,1);
}
float standDensity(float2 p);
float canopyLight(float3 delta);
float surfaceSun(float3 delta,float3 normal);
// Contact lighting uses one auxiliary R32 pixel. The main HDR alpha is
// spare until composition, except in the mirror where it is coverage.
// Encode 14 bits of sqrt diffuse reflectance as a normal finite half.
float4 surfaceData(float3 rgb,float3 n,float3 delta,float3 ambient,float3 albedo,bool thin,out uint packed){
    packed=0;
    if(shaft.w==0||viewport.w>0)return float4(rgb,1);
    if(dot(n,delta)>0)n=-n;
    float2 oct=n.xy/max(1e-6,dot(abs(n),float3(1,1,1)));
    if(n.z<0)oct=(1-abs(oct.yx))*float2(oct.x>=0?1:-1,oct.y>=0?1:-1);
    uint2 normal=uint2(round(saturate(.5+.5*oct)*255));
    // Occlude only the diffuse environment and the local probe term.
    uint3 share=uint3(round(saturate(ambient/max(.00001,rgb))*31));
    packed=normal.x|(normal.y<<8)|(share.r<<16)|(share.g<<21)|(share.b<<26)|(thin?0x80000000u:0u);
    uint3 reflectance=uint3(round(sqrt(saturate(albedo))*float3(31,31,15)));
    uint bits=reflectance.r|(reflectance.g<<5)|(reflectance.b<<10);
    return float4(rgb,f16tof32(0x400u+bits));
}
#include "GammaMaterialFilter.hlsl"
// Only opaque receivers in the main view can opt into wet reflections.
// Negative, finite FP16 encodes 15 levels of film response plus 4/4/3
// diffuse bits for GI. Positive alpha retains the normal 5/5/4 encoding.
float4 wetReceiver(float4 colour,float film,float rough,float distanceM){
    if(reflectionControl.x<=0||viewport.z!=0||viewport.w>0||distanceM>=26||film<=0)return colour;
    float response=smoothstep(.03,.78,film)*(1-smoothstep(.23,.62,rough));
    uint level=uint(round(15*saturate(response)));
    if(level==0)return colour;
    uint bits=f32tof16(colour.a)-0x400u;
    uint3 diffuse=uint3(round(float3(bits&31u,(bits>>5)&31u,(bits>>10)&15u)*float3(15./31,15./31,7./15)));
    uint value=diffuse.r|(diffuse.g<<4)|(diffuse.b<<8)|((level-1)<<11);
    colour.a=-f16tof32(0x400u+value);
    return colour;
}
float filmResponse(float alpha){
    return alpha<0?(1+((f32tof16(-alpha)-0x400u)>>11))*(1./15):0;
}
StructuredBuffer<uint2> groundPaint:register(t51);
Texture2DArray<float4> groundLayers:register(t52);
StructuredBuffer<float> groundScale:register(t53);
SamplerState groundRepeat:register(s5);
float3 groundTex(uint layer,float2 pointXZ,float2 gx,float2 gy,float3 fallback){
    float uv=groundScale[layer&31u];
    if(uv<=0)return fallback;
    return groundLayers.SampleGrad(groundRepeat,float3(pointXZ*uv,layer&31u),gx*uv,gy*uv).rgb;
}
float3 groundPair(uint key,float blend,float2 uv,float2 gx,float2 gy,float3 fallback){
    if(!(key&1u))return fallback;
    uint a=key>>27,b=(key>>22)&31u;
    float3 base=groundTex(a,uv,gx,gy,fallback);
    [branch]if(a!=b&&blend>0)base=lerp(base,groundTex(b,uv,gx,gy,base),blend);
    return base;
}
float3 paintTerrain(Pixel p,float2 xz,float3 fallback){
    float2 uv=xz*float2(1,-1);
    float2 gx=ddx(uv),gy=ddy(uv);
    float2 coord=saturate(p.uv)*32;
    uint2 cell=min((uint2)coord,31u);
    float2 f=coord-cell;
    uint at=(p.paintSlot-1)*1089+cell.y*33+cell.x;
    uint2 a=groundPaint[at],b=groundPaint[at+1],c=groundPaint[at+33],d=groundPaint[at+34];
    uint4 keys=uint4(a.x,b.x,c.x,d.x);
    if(!any(keys&1u))return fallback;
    float4 w=float4(1-f.x,f.x,1-f.x,f.x)*float4(1-f.y,1-f.y,f.y,f.y);
    uint4 tint=uint4(a.y,b.y,c.y,d.y);
    float3 rgb=float3(dot(w,tint&255u),dot(w,(tint>>8)&255u),dot(w,(tint>>16)&255u))/255;
    float4 mixAmount=((keys>>14)&255u)/255.0;
    float3 tex=0;
    // Most patches use the same pair across the full quad.
    [branch]if(all(((keys^a.x)&0xffc00001u)==0))
        tex=groundPair(a.x,dot(w,mixAmount),uv,gx,gy,fallback);
    else{
        [unroll]for(int i=0;i<4;++i)
            tex+=w[i]*groundPair(keys[i],mixAmount[i],uv,gx,gy,fallback);
    }
    return tex*rgb;
}
float4 landPS(Pixel p,out uint surface:SV_Target2):SV_Target0{
    surface=0;
    float3 n=normalize(p.normal);
    float distanceM=length(p.delta);
    float3 dir=p.delta/distanceM;
    float2 xz=p.delta.xz+camera.xy;
    float y=p.delta.y+camera.z;
    float2 span=fwidth(p.delta.xz);
    float footprint=max(span.x,span.y);
    // At high quality the water composite replaces submerged terrain.
    // Preserve its depth, but skip terrain lighting below the surface.
    if(y<-.05&&camera.z>0&&climate.w>=3&&viewport.z==0&&forwardAxis.w==0)
        return float4(0,0,0,1);
    float slope=1-saturate(n.y);
    float broad=noise(xz*.008);
    float rough=terrainBand(xz,.071,footprint,0);
    float detail=terrainBand(xz,.62,footprint,smoothstep(80,470,distanceM));
    float micro=terrainBand(xz,6.8,footprint,smoothstep(6,46,distanceM));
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
    float cloudShade=cloudTransmission(p.delta);
    float shadow=focus.w>0?surfaceSun(p.delta,n):1;
    if(viewport.z==8){
        if(y<0&&camera.z>0&&focus.w>0)shadow=surfaceSun(p.delta*(camera.z/-p.delta.y),float3(0,1,0));
        return float4(shadow.xxx,1);
    }
    float access=skyAccess(p.delta);
    float3 bounce=probeBounce(p.delta,n,access);
    float3 window=windowLight(p.delta,n,access,false)*.33;
    if(viewport.z==10)return float4(displayRGB(window),1);
    if(viewport.z==13)return float4(y<0&&camera.z>0?0:access.xxx,1);
    if(viewport.z==12)return float4(y<0&&camera.z>0?0:displayRGB(8*bounce),1);
    if(viewport.z<0)albedo=.46136;
    float wet=localWetness(p.delta)*(.4+.6*rough);
    if(viewport.z<0)wet=0;
    float3 reflectance=linearRGB(albedo);
    [branch]if(p.paintSlot!=0&&viewport.z>=0)reflectance=paintTerrain(p,xz,reflectance);
    reflectance*=1-.25*wet;
    float3 ambient=window+bounce+access*solar.w*float3(.49,.62,.75)*(.56+.44*n.y)*(.76+.24*shadow);
    float3 color=reflectance*(lampDiffuse(p.delta,n,false)+ambient+1.35*sunlight()*lit*cloudShade*shadow);
    float3 reflected=reflect(dir,n);
    color+=wet*(.18*pow(1-saturate(dot(-dir,n)),4)*haze(reflected)*skyScale.rgb+
        .68*pow(saturate(dot(reflected,sun)),48)*shadow*cloudShade*sunlight());
    if(y<0&&camera.z>0){
        float2 w=camera.xy+p.delta.xz*(camera.z/-p.delta.y);
        float ripple=(noise(w*float2(.55,2.4)+camera.w*.18)-.5)*.08;
        float3 refl=reflect(dir,normalize(float3(.4*ripple,1,ripple)));
        float fresnel=pow(1-saturate(-dir.y),4);
        color=lerp(float3(.006,.041,.038),skyRadiance(refl,0)*.76,.15+.72*fresnel);
        color+=sunlight()*pow(saturate(dot(refl,sun)),270)*shadow;
    }
    if(forwardAxis.w>0||viewport.z>0)color=displayRGB(color);
    if(forwardAxis.w>0){
        float2 border=min(p.uv,1-p.uv)/max(fwidth(p.uv),.00001);
        color=lerp(color,.56+.38*cos(p.level*1.67+float3(0,2,4)),.45);
        color*=.22+.78*saturate(min(border.x,border.y));
    }
    float4 receiver=surfaceData(color,n,p.delta,ambient*reflectance,reflectance,false,surface);
    // Only water held in shallow depressions forms a coherent coat on soil.
    float pooling=wet*smoothstep(.88,.99,n.y)*(1-smoothstep(.27,.6,rough));
    return wetReceiver(receiver,pooling,lerp(.68,.28,pooling),distanceM);
}
