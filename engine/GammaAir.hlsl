// Low-resolution, depth-aware integration of airborne mist and sun visibility.
Texture2D<float4> sceneColour:register(t11);
Texture2D<float4> integrated:register(t12);
float4 roofVS(uint v:SV_VertexID,uint i:SV_InstanceID):SV_Position{
    return shadowClip(landVS(v,i).delta);
}
float exposureAt(float3 d){
    if(focus.w==0)return 1;
    float3 p=lightSpace(d);
    float blend=nearShadowWeight(d),broad=1,fine=1;
    if(blend<1)broad=canopyZ.SampleCmpLevelZero(shadowFilter,p.xy*float2(.5,-.5)+.5,p.z+.00024);
    if(blend>0){
        p=sunProjection(d,true);
        fine=nearCanopy.SampleCmpLevelZero(shadowFilter,p.xy*float2(.5,-.5)+.5,p.z+.000053);
    }
    return lerp(broad,fine,blend);
}
// GRW's authored pocket adds droplets, never light. Its orientation
// cannot imprint a shaft: all lit gaps share the same shadowed source.
float mistPocket(float3 world){
    float3 q=world-beam.xyz;
    float spread=max(.55,beam.w*2.8);
    q/=float3(spread,max(.5,shaft.x*.62),spread);
    float k=saturate(1-dot(q,q));
    return shaft.y*k*k;
}
// Spatially soften tiny cutouts in light space. Four comparisons share
// one projection. No extra scene draw or additional shadow cascade.
float airVisibility(float3 d,float t){
    if(focus.w==0)return 1;
    float nearWeight=nearShadowWeight(d);
    float broad=1,fine=1;
    [branch]if(nearWeight<1){
        float3 p=sunProjection(d,false);
        float2 uv=p.xy*float2(.5,-.5)+.5;
        float radius=(.5+min(2,t*.032))/1280.;
        float2 a=float2(.92,.38)*radius,b=float2(-a.y,a.x);
        float z=p.z+.00024;
        broad=.25*(canopyZ.SampleCmpLevelZero(shadowFilter,uv+a,z)+canopyZ.SampleCmpLevelZero(shadowFilter,uv-a,z)
                  +canopyZ.SampleCmpLevelZero(shadowFilter,uv+b,z)+canopyZ.SampleCmpLevelZero(shadowFilter,uv-b,z));
    }
    [branch]if(nearWeight>0){
        float3 p=sunProjection(d,true);
        float2 uv=p.xy*float2(.5,-.5)+.5;
        float2 a=float2(.86,.51)*(.036+.062*climate.z)/24,b=float2(-a.y,a.x);
        float z=p.z+.000053;
        fine=.25*(nearCanopy.SampleCmpLevelZero(shadowFilter,uv+a,z)+nearCanopy.SampleCmpLevelZero(shadowFilter,uv-a,z)
                 +nearCanopy.SampleCmpLevelZero(shadowFilter,uv+b,z)+nearCanopy.SampleCmpLevelZero(shadowFilter,uv-b,z));
    }
    return lerp(broad,fine,nearWeight);
}
// Single-scatter energy before authored colour, exposure and shaft gain.
// The phase integrates to one over the sphere. Haze and droplets share
// extinction, so changing their ratio only redistributes the scattered flux.
static const float inverseSphere=0.079577471546;
static const float fogAlbedo=.90;
float airPhase(float cosine,float haze,float mist,float clouds){
    float mu=clamp(cosine,-1,1);
    float rayleigh=.75*(1+mu*mu);
    float g=lerp(.56,.30,saturate(clouds));
    float q=1+g*g-2*g*mu;
    float droplets=(1-g*g)*rsqrt(q)/q;
    float diffuseShare=.18+.45*haze/max(.000001,haze+mist);
    return inverseSphere*lerp(droplets,rayleigh,saturate(diffuseShare));
}
// Mean of the height profile on a segment in either direction. Use the
// same floor and ceiling as the local density, including both plateaus.
static const float minLogDensity=-3.688879454; // ln(.025)
float meanAirDensity(float initial,float drop){
    float start=initial-min(0,drop),x=abs(drop);
    float dense=clamp(start-1,0,x);
    float thin=clamp(x-start+minLogDensity,0,x);
    float slope=max(0,x-dense-thin);
    float density=exp(clamp(start,minLogDensity,1));
    float integral=dense*exp(1.)+density*(1-exp(-slope))+thin*.025;
    return x<.002?exp(clamp(start-.5*x,minLogDensity,1)):integral/max(x,.00001);
}
// Limit the slant distance at the horizon to the outdoor fog range.
float airSunDepth(float height,float elevation,float4 layer){
    float mu=saturate(elevation);
    float falloff=max(1,layer.w);
    float span=min(150.,24./max(.001,mu));
    float mean=meanAirDensity((layer.z-height)/falloff,span*mu/falloff);
    return span*max(0,layer.x+layer.y*mean);
}
float singleAirSource(float cosine,float height,float elevation,float4 layer,float clouds){
    float depth=airSunDepth(height,elevation,layer);
    return fogAlbedo*exp(-depth)*airPhase(cosine,layer.x,layer.y,clouds);
}
float3 directionalMist(float3 ray,float height){
    float source=singleAirSource(dot(ray,sun),height,sun.y,fogLayer,climate.z);
    float3 tint=lerp(1,mistRGB.rgb,.45);
    // Convert physical phase units to the existing GRW shaft scale.
    return sunlight()*mistRGB.w*tint*(source*(.56/(inverseSphere*fogAlbedo)));
}
// Forward scattering by suspended droplets. Both lobes follow the actual
// celestial direction. Their energy is integrated only along lit segments.
float3 canopyForward(float3 ray){
    float mu=saturate(dot(ray,sun));
    float2 g=float2(.68,.855);
    float2 q=1+g*g-2*g*mu;
    float2 phase=(1-g*g)*rsqrt(q)/q;
    float3 tint=lerp(1,normalize(max(.01,mistRGB.rgb))*1.732,.68);
    float horizon=1-smoothstep(.09,.62,sun.y);
    float3 low=lerp(float3(.95,1.05,.91),float3(2.37,.87,.46),horizon);
    low=lerp(low,float3(1.04,.96,1.58),saturate(reflectionControl.z)*(1-skyScale.w));
    float strength=smoothstep(.53,.92,mu)*(.92+.33*climate.z);
    float incident=exp(-airSunDepth(camera.z,sun.y,fogLayer));
    return sunlight()*incident*mistRGB.w*tint*lerp(low,float3(3.95,3.04,2.55),skyScale.w)*
        dot(phase,float2(.88,1.35))*strength;
}
// The volume stores premultiplied radiance and optical depth. Reconstruct
// the exact sampling ray when resolving silhouettes at full resolution.
float airEnd(float2 pixel){
    float2 ndc=pixel/viewport.xy*float2(2,-2)+float2(-1,1)+jitter.xy;
    float3 dir=forwardAxis.xyz+rightAxis.xyz*(ndc.x*rightAxis.w)+upAxis.xyz*(ndc.y*upAxis.w);
    float z=sceneZ.Load(int3(int2(pixel),0));
    float span=.15/max(1e-7,z);
    if(z>0&&camera.z>0&&dir.y<0)span=min(span,camera.z/-dir.y);
    return min(150,span*length(dir));
}
// Height haze beyond the near volume. Integrate the exponential height
// profile over a segment, including nearly horizontal rays. A single
// slow weather band replaces the per-step eddies and canopy sampling.
float2 distantMist(float3 origin,float3 ray,float span){
    float integral=meanAirDensity((fogLayer.z-origin.y)/fogLayer.w,ray.y*span/fogLayer.w);
    float3 centre=origin+ray*(.5*span);
    float bank=noise((centre.xz-driftTime()*breeze.xy*.16)*.086);
    float height=centre.y-fogLayer.z;
    float layer=exp2(-abs(height+.72-1.48*(bank-.5))*2.5)*(.17+2.6*smoothstep(.28,.73,bank));
    return float2(max(.025,integral)*(.5+.64*bank),water.z*layer);
}
// Two wind speeds separate slow pools of air from finer filaments. The
// density field is continuous over world coordinates and chunk boundaries.
float2 mistDensity(float3 world){
    float2 drift=airDrift(world.xz);
    float2 slow=world.xz-drift*.16;
    float2 fast=world.xz-drift*.29;
    float h=world.y-fogLayer.z;
    float bank=noise(slow*.086+float2(.023,-.04)*h);
    float fold=noise(fast*float2(.25,.18)+h*float2(.19,-.13)+.46*bank);
    float detail=noise(fast*float2(.46,.68)+float2(.42,.83)*h+fold*.61);
    float top=-.72+1.48*(bank-.5)+.82*(fold-.5)+.48*(detail-.5);
    float height=exp(clamp(-h/fogLayer.w,minLogDensity,1));
    float vapor=.58*bank+.28*fold+.14*detail;
    float base=height*(.25+1.22*smoothstep(.22,.8,vapor));
    float layer=exp2(-abs(h-top)*2.5)*(.17+2.6*smoothstep(.28,.73,vapor));
    float threads=exp2(-abs(h-top+.51)*4)*smoothstep(.32,.79,detail);
    // Narrow streamers roll just above the surface, below the main bank.
    float stream=exp2(-abs(h+1.57-.43*(fold-.5)-.19*(detail-.5))*6.2);
    return float2(base,water.z*(layer+threads*.91+stream*(.32+1.46*fold)));
}
float canopyOpenness(float3 d){
    float3 p=d+(camera.xzy-cover.xyz);
    float edge=max(abs(p.x),abs(p.z));
    if(climate.w<2||edge>29)return 1;
    // Compare the heights before filtering so foreground branches do not
    // place an interpolated roof in the middle of a clearing.
    float2 uv=p.xz*float2(.5,-.5)/cover.w+.5;
    float4 height=(shelter.GatherRed(frameFilter,uv)-.5)*512;
    float4 mask=smoothstep(.25,2.1,height-p.y);
    float2 f=frac(uv*512-.5);
    float blocked=lerp(lerp(mask.w,mask.z,f.x),lerp(mask.x,mask.y,f.x),f.y);
    return 1-.62*blocked*(1-smoothstep(22,29,edge));
}
// Analytic ray intervals keep small plumes visible even across a long
// depth range. Integrate overlapping plumes by optical depth, independent
// of the CPU pool order. Both walls and the authored bounds clip the ray.
float4 localMedia(float3 ray,float end,bool directOnly,out float centreDepth){
    centreDepth=0;
    float3 inv=lerp(-1.,1.,step(0,ray))/max(abs(ray),.00001);
    float4 result=0;
    [loop]for(int i=0;i<int(airMin.w);i++){
        int room=int(airMedium[i].w);
        float3 t0=(roomMin[room].xyz-camera.xzy)*inv,t1=(roomMax[room].xyz-camera.xzy)*inv;
        float3 enter=min(t0,t1),leave=max(t0,t1);
        float lo=max(0,max(enter.x,max(enter.y,enter.z)));
        float hi=min(end,min(leave.x,min(leave.y,leave.z)));
        if(hi<=lo)continue;
        float3 p=airShape[i].xyz-camera.xzy;
        float r=airShape[i].w;
        float mid=dot(p,ray);
        float3 side=p-mid*ray;
        float span=sqrt(max(0,r*r-dot(side,side)));
        float a=max(lo,mid-span),b=min(hi,mid+span);
        if(a>=b)continue;
        float3 q=ray*((a+b)*.5);
        float tau=0;
        // Resolve billows along the ray, not just at the projected centre.
        [unroll]for(int slice=0;slice<4;slice++){
            float3 local=(ray*lerp(a,b,(slice+.5)/4)-p)/r;
            float2 flow=local.xy+local.z*float2(.62,.39)-airMedium[i].z*float2(.13,.34);
            float fold=noise(flow*2.9+.9*noise(local.zy*3.7+flow.x));
            float curl=.7*fold+.3*noise(flow*8.3+fold);
            float mass=saturate(1-dot(local,local));
            tau+=mass*mass*smoothstep(.19,.77,curl);
        }
        tau*=(b-a)*airMedium[i].x*.55;
        float3 light=directionalMist(ray,camera.z+q.y)*airVisibility(q,length(q))*cloudTransmission(q);
        if(!directOnly)light+=solar.w*float3(.21,.24,.27)*canopyOpenness(q);
        [loop]for(int k=0;k<(directOnly?0:int(cycle.z));k++){
            float3 axis;
            light+=lampAt(k,q,axis)*.39;
        }
        if(!directOnly){
            uint2 bits=lightCandidates(camera.xzy+q);
            [loop]while(any(bits)){
                float3 axis;
                light+=nextLight(bits,camera.xzy+q,axis)*.39;
            }
        }
        float kind=airMedium[i].y;
        float3 tint=kind>1.5?float3(.47,.50,.54):kind>.5?float3(.79,.49,.24):float3(.87,.76,.58);
        result+=float4(light*tint,1)*tau;
        centreDepth+=.5*(a+b)*tau;
    }
    centreDepth/=max(.0001,result.w);
    return float4(result.rgb*((1-exp(-result.w))/max(.0001,result.w)),result.w);
}
// 1.5 m cells snapped to the same grid at all view angles. Per cell:
// transmission, collision albedo, outgoing order, integrated incoming flux.
Texture3D<float4> scatterGrid:register(t45);
RWTexture3D<float4> scatterWrite:register(u0);
static const float3 scatterSize=float3(32,16,32);
float3 scatterBase(){return floor(camera.xzy/1.5+.5)-scatterSize*.5;}
[numthreads(4,4,4)]
void scatterDensityCS(uint3 id:SV_DispatchThreadID){
    float3 world=(scatterBase()+float3(id)+.5)*1.5;
    float3 d=world-camera.xzy;
    float2 m=mistDensity(world);
    float undergrowth=(1-canopyOpenness(d))*smoothstep(1,6,length(d));
    float altitude=smoothstep(1.5,6.5,world.y-fogLayer.z);
    float thin=m.x*(1+1.65*undergrowth+.72*altitude+4.5*mistPocket(world));
    float sigma=fogLayer.x+fogLayer.y*(thin+3.45*m.y);
    float transmit=exp(-1.5*max(0,sigma));
    float collision=fogAlbedo*(1-transmit);
    float sunlightHere=exposureAt(d)*cloudTransmission(d);
    scatterWrite[id]=float4(transmit,collision,collision*sunlightHere,1.5*max(0,sigma));
}
#include "GammaScatterTransport.hlsl"
// x is the higher-order contribution along this ray. y replaces the
// corresponding fraction of the homogeneous approximation near the eye.
float2 localOrders(float3 delta,float weight){
    float3 grid=(camera.xzy+delta)/1.5-scatterBase();
    // Grid centres snap by a cell, but a camera-relative blend must not.
    // Reserve a cell of guard space for either direction of that snap.
    float3 edge=scatterSize*.5-abs(delta)/1.5;
    float fade=smoothstep(3,6,min(edge.x,min(edge.y,edge.z)));
    // Filter only centres on the receiver's side. Energy through a portal
    // is already in the neighbour solve, not a free trilinear shortcut.
    float3 sampleGrid=grid;
    if(!roomFootprint(grid,scatterBase(),1.5,sampleGrid))return float2(0,weight*fade);
    float flux=scatterGrid.SampleLevel(frameFilter,sampleGrid/scatterSize,0).w;
    return float2(flux,1)*weight*fade;
}
// A homogeneous outdoor slab cannot supply a missing indoor sample.
float enclosedShare(float3 delta){
    float3 p=camera.xzy+delta;
    uint mask=uint(airWalls.x);
    [loop]while(mask){
        uint room=firstbitlow(mask);mask&=mask-1u;
        if(all(p>=roomMin[room].xyz)&&all(p<roomMax[room].xyz))return 1;
    }
    return 0;
}
float2 orderWeight(float3 delta,float opacity){
    float2 value=0;
    [branch]if(scattering.y>0)value=localOrders(delta,opacity);
    [branch]if(airWalls.x>0&&value.y<opacity)value.y=max(value.y,opacity*enclosedShare(delta));
    return value;
}
float3 scatteredRadiance(float incoming){
    return sunlight()*(fogAlbedo*inverseSphere*incoming)*lerp(1,mistRGB.rgb,.35);
}
#include "GammaFlux.hlsl"
// Tabulated higher orders only. The ray march already includes direct
// attenuation and first-order scattering. No second extinction term.
Texture2D<float2> scatterFlux:register(t43);
float3 diffuseOrders(float tau,float3 ray,float sky){
    [branch]if(scattering.x==0||tau<=.0001||viewport.z==9)return 0;
    float2 uv=(gammaFluxIndex(tau,sun.y)+.5)/float2(64,16);
    float response=gammaFluxResponse(scatterFlux.SampleLevel(frameFilter,uv,0),sun.y,ray.y);
    return sunlight()*(response*saturate(sky))*lerp(1,mistRGB.rgb,.35);
}
// Local illumination integrates probability-weighted incoming flux. Use
// the remaining collision probability once for the slab on both ray types.
float3 combineOrders(float2 nearOrders,float transmit,float tau,float3 ray,float sky){
    if(scattering.x<=0||viewport.z==9||transmit>=1)return 0;
    float fraction=saturate(nearOrders.y/max(1e-7,1-transmit));
    return scatteredRadiance(nearOrders.x)+diffuseOrders(tau,ray,sky)*(1-fraction);
}
#ifdef GAMMA_DXR_CONTACT
cbuffer TransportOptions:register(b8){uint rtFlags;}
Texture2D<float4> rtImage:register(t48);
Texture2D<float4> rtGrid:register(t49);
Texture2D<float> rtLamps:register(t50);
float volumeVisibility(int i,float3 v,float raster){
    [branch]if((rtFlags&4)==0)return raster;
    float d=length(v);
    if(d<.15||d>=lampPos[i].w)return raster;
    float3 a=v/max(1e-5,dot(abs(v),1));
    if(a.z<0)a.xy=(1-abs(a.yx))*float2(a.x>=0?1:-1,a.y>=0?1:-1);
    float2 coord=clamp((a.xy*.5+.5)*384-.5,0,382.999);
    int2 p=int2(coord)+int2(0,i*384);
    float2 f=frac(coord);
    float4 depths=float4(rtLamps[p],rtLamps[p+int2(1,0)],rtLamps[p+int2(0,1)],rtLamps[p+1]);
    float4 visible=smoothstep(d-.055,d+.015,depths);
    return lerp(raster,lerp(lerp(visible.x,visible.y,f.x),lerp(visible.z,visible.w,f.x),f.y),.88);
}
float sunMedium(float3 p,float visibility){
    if((rtFlags&4)==0||daylight.w<=0)return visibility;
    float3 toward=normalize(sun);
    float3 u=normalize(cross(abs(toward.y)>.97?float3(1,0,0):float3(0,1,0),toward));
    float3 local=p+frac(camera.xzy);
    float2 xy=float2(dot(local,u),dot(local,cross(toward,u)));
    float depth=20-dot(local,toward);
    float fade=(1-smoothstep(12,15.9,max(abs(xy.x),abs(xy.y))))*(1-smoothstep(13,17,abs(depth-20)));
    if(fade<=0)return visibility;
    float2 pxy=clamp((xy+16)*12-.5,0,382.999);
    int2 tap=int2(pxy)+int2(0,1536);
    float4 z=float4(rtLamps[tap],rtLamps[tap+int2(1,0)],rtLamps[tap+int2(0,1)],rtLamps[tap+1]);
    float4 lit=smoothstep(depth-.16,depth+.03,z);
    float2 f=frac(pxy);
    float clear=lerp(lerp(lit.x,lit.y,f.x),lerp(lit.z,lit.w,f.x),f.y);
    // Keep alpha-tested canopy and terrain visibility from the cascades.
    return min(visibility,1-.82*fade*(1-clear));
}
float3 tracedBounce(float3 pos,float3 n){
    float3 q=pos+frac(camera.xzy)+float3(11.5,3.5,11.5)+n*.38;
    float3 edge=min(q,float3(23,7,23)-q);
    float fade=saturate(min(edge.x,min(edge.y,edge.z)));
    if(fade<=0)return 0;
    float2 uv=(q.xz+.5+float2(0,24*floor(q.y)))/float2(24,192);
    return fade*lerp(rtGrid.SampleLevel(frameFilter,uv,0).rgb,
        rtGrid.SampleLevel(frameFilter,uv+float2(0,.125),0).rgb,frac(q.y));
}
float3 waterRay(float3 pos,float3 r,float3 fallback){
    float4 clipPos=project(pos);
    float2 uv=(clipPos.xy/clipPos.w+jitter.xy)*float2(.5,-.5)+.5;
    float3 flat=normalize(pos)*float3(1,-1,1);
    float3 offset=(r-flat)*.19;
    uv+=float2(dot(offset,rightAxis.xyz),-dot(offset,upAxis.xyz))/float2(rightAxis.w,upAxis.w);
    float4 sum=0;
    float2 spacing=float2(2.35,3.1)*clamp(viewport.y/960.,.88,1.32);
    [unroll]for(int j=-2;j<=2;j++)[unroll]for(int i=-2;i<=2;i++){
        float4 v=rtImage.SampleLevel(frameFilter,halfUV(uv+float2(i,j)*spacing/viewport.xy),0);
        sum+=float4(v.rgb,1)*saturate(-v.a)*(3-abs(i))*(3-abs(j));
    }
    return lerp(fallback,sum.rgb/max(.01,sum.w),saturate(sum.w/72)*(1-smoothstep(19,26,length(pos))));
}
#else
float volumeVisibility(int i,float3 v,float raster){return raster;}
#endif
#ifdef GAMMA_VAULT
// Enclosed air has no cloud deck or solar column. Integrate the suspended
// moisture to the first receiver, then integrate each fixture on its own chord.
float vaultDensity(float3 p){
    float2 drift=p.xz*.52+float2(.055,-.023)*camera.w;
    float bank=noise(drift+p.y*float2(.24,.57));
    float eddy=noise(2.8*drift.yx+p.y*1.9+bank-camera.w*.055);
    float floorMist=exp(-max(0,p.y)*2.2);
    return fogLayer.x+fogLayer.y*(.19+.58*bank+.28*eddy+
        floorMist*(.43+5.9*smoothstep(.38,.75,.62*bank+.38*eddy)));
}
float4 vaultAir(float3 ray,float end,float phase,int steps,bool refine){
    float span=min(end,42.);
    float ds=span/steps;
    float depth=0;
    float3 sum=0;
    // A distant cloud of sand must not occlude the nearby red glow.
    // Represent the plume pool by its optical-depth weighted centroid.
    float cloudAt=0;
    float4 plume=0;
    [branch]if(airMin.w>0)plume=localMedia(ray,end,false,cloudAt);
    float loss=1-exp(-plume.w);
    float3 ambient=mistRGB.rgb*.047;
    [loop]for(int i=0;i<steps;++i){
        float t=(i+.5+(phase-.5)*.23)*ds;
        float3 p=camera.xzy+t*ray;
        float tau=vaultDensity(p)*ds;
        float opacity=(1-exp(-tau))*exp(-depth);
        float3 fill=ambient*(.35+.65*exp(-max(p.y,0)));
        sum+=opacity*fill*(1-loss*smoothstep(cloudAt-.5,cloudAt+.5,t));
        depth+=tau;
    }
    float average=depth/max(.001,span);
    [loop]for(int i=0;i<int(cycle.z);i++){
        float4 lamp=lampPos[i];
        float3 centre=lamp.xyz-camera.xzy;
        float mid=dot(centre,ray);
        float3 side=centre-mid*ray;
        float r2=lamp.w*lamp.w;
        float width2=dot(side,side);
        float halfChord=sqrt(max(0,r2-width2));
        float a=max(0,mid-halfChord),b=min(span,mid+halfChord);
        if(b<=a)continue;
        float core=sqrt(.31+width2);
        float angle=atan((a-mid)/core);
        int count=refine?4:(simulation.y>1?7:12);
        if(i==1&&!refine)count=simulation.y>1?16:28;
        float da=(atan((b-mid)/core)-angle)/count;
        float power=0;
        [loop]for(int j=0;j<count;j++){
            float t=mid+core*tan(angle+(j+.5)*da);
            float3 v=ray*t-centre;
            float edge=saturate(1-dot(v,v)/r2);
            float sigma=vaultDensity(camera.xzy+ray*t);
            float beam=saturate(-v.y*rsqrt(dot(v,v)+.03));
            float pattern=i==0?.14+1.18*smoothstep(.58,.97,beam):fixtureProfile(i,v);
            if(i==1)pattern*=1.05+.27*max(0,-dot(ray,v)*rsqrt(dot(v,v)+.01));
            float shadow=volumeVisibility(i,v,lampVisibility(i,v,false));
            float transfer=lerp(shadow,1,scattering.x>0?.13:.04);
            float haze=1-loss*smoothstep(cloudAt-.5,cloudAt+.5,t);
            power+=sigma*edge*edge*pattern*transfer*haze*exp(-average*t);
        }
        sum+=lampRGB[i].rgb*lampRGB[i].w*(power*da/core)*.19;
    }
    // Compact emitters share a smooth single-scatter approximation. Clip
    // the interval against solid depth so a hidden cap cannot halo a wall.
    {
        [loop]for(uint k=0;k<extraCount;k++){
            GridPoint bulb=gridLights[k];
            float3 r=bulb.centre.xyz-camera.xzy;
            float l=dot(r,ray);
            float radius=min(4.2,bulb.centre.w);
            float3 side=r-ray*l;
            float h=radius*radius-dot(side,side);
            if(h<=0||l+radius<=0||l-radius>=span)continue;
            float extent=sqrt(h);
            float a=max(0,l-extent),b=min(span,l+extent);
            if(b<=a)continue;
            float t=clamp(l,a,b);
            float d2=dot(side,side)+(l-t)*(l-t);
            float envelope=saturate(1-d2/(radius*radius));
            float density=vaultDensity(camera.xzy+t*ray);
            sum+=bulb.emission.rgb*bulb.emission.w*(envelope*envelope*min(b-a,2.)*
                density*.114*exp(-average*t)*(1-loss*smoothstep(cloudAt-.5,cloudAt+.5,t))/(.32+d2));
        }
    }
    sum+=plume.rgb*exp(-average*cloudAt);
    return float4(sum,depth+plume.w);
}
#endif
float4 marchAir(float3 ray,float end,float phaseOffset,int steps,bool refine){
    if(fogLayer.x+fogLayer.y<=0&&airMin.w==0)return 0;
#ifdef GAMMA_VAULT
    return vaultAir(ray,end,phaseOffset,steps,refine);
#else
    bool directOnly=viewport.z==9;
    // Fix the dense integration interval in metres. The short
    // reconstruction ray never needs the distant intervals.
    float closeEnd=min(end,24.);
    float3 fogColour=linearRGB(mistRGB.rgb);
    float3 diffuse=skyScale.rgb*lerp(fogColour,haze(ray),.12)*(.49+.14*solar.w);
    float3 overcast=lerp(diffuse,diffuse.bgr*float3(1.04,.84,1.38),water.y);
    float3 bankColour=skyScale.rgb*fogColour*float3(.76,.98,.79);
    // Warm light from the gap in the cloud deck scatters above the
    // treeline. Keep the cooler foreground and the near reeds separate.
    float3 gapLight=skyScale.rgb*band.rgb*horizonArc(ray)*(.19*water.y);
    [branch]if(reflectionControl.z>0){
        float side=sunsetFacing(ray);
        float facing=pow(side,7);
        float3 dusk=lerp(float3(.29,.16,.30),sunsetTone(),.28*side+.72*facing);
        float weight=reflectionControl.z*(1-.49*climate.z*climate.z);
        float3 fill=dusk*weight*(.18+.86*facing);
        diffuse+=fill;overcast+=fill*.7;bankColour+=fill*.73;
        gapLight=lerp(gapLight,sunsetTone()*facing*.55,saturate(weight));
    }
    float3 solarLight=directionalMist(ray,camera.z);
    float3 forwardLight=canopyForward(ray);
    float column=0,litColumn=0;
    float2 higher=0;
    float3 airTint=lerp(1,normalize(max(fogColour,.001))*1.72,.72);
    float cloudNear=cloudTransmission(ray*min(6,end));
    float cloudFar=cloudTransmission(ray*end);
    float optical=0,through=1;
    float3 light=0;
    float prev=0;
    [loop]for(int i=0;i<steps;i++){
        // Exact lengths of adjacent segments, jitter only the evaluation
        // point. More samples in the first metres between the tree trunks.
        float f=(i+1.)/steps;
        float next=closeEnd*f*(.36+.64*f);
        float ds=next-prev;
        float phase=frac(phaseOffset+i*.618034);
        float t=prev+ds*(.16+.68*phase);
        prev=next;
        float3 d=ray*t;
        float2 mist=mistDensity(camera.xzy+d);
        float local=mist.y;
        float clearance=lerp(.06,1,smoothstep(.55,4.6,t));
        float veil=clearance*(1-.48*smoothstep(.04,.38,ray.y));
        float openSky=canopyOpenness(d);
        float undergrowth=(1-openSky)*smoothstep(1,6,t);
        float altitude=smoothstep(1.5,6.5,d.y+camera.z-fogLayer.z);
        float pocket=mistPocket(camera.xzy+d);
        float thin=fogLayer.x+fogLayer.y*mist.x*(1+undergrowth*1.65+.72*altitude+4.5*pocket);
        float thick=fogLayer.y*local*3.45;
        float tau=(thin+thick)*ds*veil;
        float trans=exp(-tau);
        // Cover both sides of the stratum for narrow leaf shadows. The
        // two extra taps use hardware PCF and only the current cascade.
        float visible=refine?exposureAt(d):airVisibility(d,t);
        [branch]if(!refine&&t<12&&focus.w>0){
            // Keep the side taps inside this interval, even for rays
            // terminating on a foreground trunk. Cover complementary depths.
            float3 left=ray*(next-ds*(.99-.22*phase));
            float3 right=ray*(next-ds*(.23-.22*phase));
            visible=visible*.5+.25*(exposureAt(left)+exposureAt(right));
        }
#ifdef GAMMA_DXR_CONTACT
        visible=sunMedium(d,visible);
#endif
        float exposed=visible*lerp(cloudNear,cloudFar,t/max(.001,end));
        float3 ambient=lerp(lerp(diffuse,overcast,altitude),bankColour,thick/max(.000001,thin+thick));
        // Higher contrast through broken canopy. A broad dark-adapted
        // foreground reveals the volume even with the sun out of frame.
        float foliage=(1-openSky)*smoothstep(.7,2.8,t);
        float depthWeight=1-smoothstep(8,24,t);
        float mistResponse=depthWeight*(1.4+12*foliage+9*pocket);
        float3 source=solarLight*exposed*(.66+.56*saturate(local)+airTint*mistResponse);
        float path=1-smoothstep(5,17,t);
        float medium=through*(1-trans)*path*(.85+.66*(1-openSky));
        if(scattering.x>0&&!directOnly)higher+=orderWeight(d,through*(1-trans));
        column+=medium;
        litColumn+=medium*visible;
        if(!directOnly)source+=ambient*(.32+.68*openSky)+gapLight*smoothstep(12,65,t)*(.35+.65*openSky);
        light+=through*(1-trans)*source;
        through*=trans;
        optical+=tau;
    }
    // A penumbra receives less forward light than a continuous opening.
    // Use only the near shadowed column, not the brightness of the sky.
    float litFraction=saturate(litColumn/max(.00001,column));
    float forwardVisibility=litFraction*(.27+.93*litFraction);
    light+=forwardLight*cloudNear*(column*forwardVisibility);
    // Four coarse intervals after 24 m. No PCSS, shelter or fine noise
    // in this part. Carry through both transmittance and in-scattered
    // colour, so the distant horizon cannot overwrite the near bank.
    [branch]if(!refine&&end>24){
        float horizon=1-.48*smoothstep(.04,.38,ray.y);
        [unroll]for(int j=0;j<4;j++){
            float next=min(end,24.+126.*(j+1)*(j+1)/16.);
            float ds=next-prev;
            float t=prev+ds*.5;
            float2 mist=distantMist(camera.xzy+ray*prev,ray,ds);
            float height=smoothstep(1.5,6.5,camera.z+t*ray.y-fogLayer.z);
            float thin=fogLayer.x+fogLayer.y*mist.x*(1+.72*height);
            float local=mist.y*(1-smoothstep(38,90,t));
            float thick=fogLayer.y*3.45*local;
            float tau=(thin+thick)*ds*horizon;
            float trans=exp(-tau);
            float3 ambient=lerp(lerp(diffuse,overcast,height),bankColour,thick/max(.000001,thin+thick));
            float visibility=lerp(airVisibility(ray*t,t),.74,smoothstep(48,112,t));
            float3 source=airTint*solarLight*(visibility*cloudFar)*(.56+.55*saturate(local));
            if(!directOnly)source+=ambient+gapLight*smoothstep(12,65,t);
            light+=through*(1-trans)*source;
            if(airWalls.x>0&&scattering.x>0)higher.y+=through*(1-trans)*enclosedShare(ray*t);
            through*=trans;optical+=tau;
            prev=next;
        }
    }
    light+=combineOrders(higher,through,optical,ray,cloudNear*lerp(.18,1.,litFraction));
    // Small lights have their own bounded intervals. Sampling them on the
    // far terrain grid would miss the lamp when a ray ends at the horizon.
    [loop]for(int lamp=0;lamp<(directOnly?0:int(cycle.z));lamp++){
        float3 centre=lampPos[lamp].xyz-camera.xzy;
        float along=dot(centre,ray);
        float3 side=centre-ray*along;
        float halfSpan=sqrt(max(0,lampPos[lamp].w*lampPos[lamp].w-dot(side,side)));
        float a=max(0,along-halfSpan),b=along+halfSpan;
        [branch]if(b>a&&end>a){
            // Fix samples to the light sphere. A far branch may truncate
            // the integral but must never move the samples near the bulb.
            // dt/(.16+r^2) = dAngle/width, matching lampFlux's soft core.
            float width=sqrt(.16+dot(side,side));
            float angle=atan((a-along)/width);
            int samples=refine?4:8;
            float stepAngle=(atan(halfSpan/width)-angle)/samples;
            float tau=a*(fogLayer.x+fogLayer.y);
            float flux=0;
            [loop]for(int j=0;j<samples;j++){
                float limit=j+1==samples?b:along+width*tan(angle+stepAngle);
                if(end<=a)break;
                float t=along+width*tan(angle+.5*stepAngle);
                float3 q=ray*t;
                float3 v=q-centre;
                float2 mist=mistDensity(camera.xzy+q);
                float extinction=fogLayer.x+fogLayer.y*(mist.x+.64*mist.y);
                float edge=saturate(1-dot(v,v)/(lampPos[lamp].w*lampPos[lamp].w));
                float coverage=saturate((end-a)/max(.0001,limit-a));
                flux+=edge*edge*coverage*extinction*exp(-tau-extinction*(t-a))*volumeVisibility(lamp,v,lampVisibility(lamp,v,true));
                tau+=extinction*(limit-a);
                a=limit;angle+=stepAngle;
            }
            light+=lampRGB[lamp].rgb*lampRGB[lamp].w*(flux*stepAngle/width)*.60;
        }
    }
    [branch]if(airMin.w>0){
        float unusedDepth;
        float4 local=localMedia(ray,end,directOnly,unusedDepth);
        light=light*exp(-local.w)+local.rgb;
        optical+=local.w;
    }
    return float4(light,optical);
#endif
}
float4 airPS(Sky input):SV_Target{
    if(fogLayer.x+fogLayer.y<=0&&airMin.w==0)return 0;
    float2 pixel=input.clip.xy*(viewport.xy/floor(viewport.xy/clockAir.w));
    // Keep the low-res light march on the stable view grid. Opaque
    // coverage still uses the current jittered depth buffer.
    float3 ray=normalize(input.ray-rightAxis.xyz*(rightAxis.w*jitter.x)-upAxis.xyz*(upAxis.w*jitter.y));
    float end=max(.001,airEnd(pixel));
    int steps=climate.w<1.5?5:climate.w<2.5?10:20-int(simulation.y)*3;
    // Distribute neighbouring rays across each integration interval.
    // TAA already moves the ray in XY. Re-randomising depth as well
    // pumps entire 4x4 blocks of light even when the camera stands still.
    float phaseOffset=frac(52.9829189*frac(dot(floor(input.clip.xy),float2(.06711056,.00583715))));
    return marchAir(ray,end,phaseOffset,steps,false);
}
Texture2D<float4> previousHDR:register(t25);
Texture2D<float4> previousAir:register(t40);
// Reproject the scattering layer rather than a moving leaf behind it.
// Use the actual surface to reject occlusions. The prior light is never
// allowed to replace current optical depth or trail a camera cut.
float4 filterAirHistory(float4 current,float3 ray,float stop,float2 dims,float2 pixel){
    [branch]if(jitter.z<1.5||current.w<.001)return current;
    float3 direction=normalize(ray-rightAxis.xyz*(rightAxis.w*jitter.x)-upAxis.xyz*(upAxis.w*jitter.y));
    float3 anchor=direction*min(stop,7.)+eyeStep.xyz;
    float z=dot(anchor,oldForward.xyz);
    float2 pos=.5+float2(.5,-.5)*float2(dot(anchor,oldRight.xyz)/oldRight.w,dot(anchor,oldUp.xyz)/oldUp.w)/max(.001,z);
    float2 grid=pos*dims;
    float motion=length(pixel-grid);
    [branch]if(z<=0||motion>4||any(grid<.5)||any(grid>dims-.5))return current;
    float4 prior=previousAir.SampleLevel(frameFilter,halfUV(grid/floor(viewport.xy*.5)),0);
    [branch]if(prior.w<=0)return current;
    float depth=abs(previousHDR.Load(int3(int2(pos*viewport.xy),0)).a);
    float expected=dot(direction*stop+eyeStep.xyz,oldForward.xyz);
    float oldDistance=min(150,.15/max(.00001,depth)*stop/max(.001,expected));
    float edge=abs(oldDistance-stop)/max(.22,stop);
    float density=abs(current.w-prior.w)/max(.025,current.w);
    // The full-resolution depth of one twig is not representative of
    // the entire fog cell. Allow matching optical paths at rest, even
    // when the twig moves across the depth sample between TAA phases.
    float common=(1-smoothstep(.04,.16,density))*(1-smoothstep(.1,1.5,motion));
    float trust=max(common,1-smoothstep(.04,.18,edge))*(1-smoothstep(.10,.32,density))*
                (1-smoothstep(.35,4,motion));
    // A short time constant smooths the 50 ms distant cascade. Bound
    // the old radiance to keep new light and moving shadows responsive.
    float3 limit=.004+.36*max(current.rgb,prior.rgb);
    float settled=smoothstep(.72,.88,jitter.w);
    float keep=min(jitter.w+.065*settled,exp(-max(.001,clockAir.x)*7.8))*trust;
    current.rgb+=clamp(prior.rgb-current.rgb,-limit,limit)*keep;
    return current;
}
// A single small bilateral pass over the fog grid, before upsampling.
// Keep foreground silhouettes separate from bright air behind them.
float4 smoothAirPS(Sky input):SV_Target{
    int2 dims=int2(floor(viewport.xy/clockAir.w));
    int2 p=int2(input.clip.xy);
    float2 ratio=viewport.xy/dims;
    float stop=airEnd((p+.5)*ratio);
    float4 centre=integrated.Load(int3(p,0));
    float4 sum=centre;
    float total=1;
    // Broader support removes residual phase patterns at quarter resolution.
    [unroll]for(int y=-2;y<=2;y++)[unroll]for(int x=-2;x<=2;x++){
        int r2=x*x+y*y;
        if(!r2||r2>5)continue;
        int2 q=clamp(p+int2(x,y),0,dims-1);
        float4 tap=integrated.Load(int3(q,0));
        float z=airEnd((q+.5)*ratio);
        float error=(z-stop)/max(.10,.085*stop);
        float weight=exp2(-.49*r2)*saturate(1-error*error);
        sum+=tap*weight;total+=weight;
    }
    return filterAirHistory(sum/total,input.ray,stop,dims,input.clip.xy);
}
float4 resolveAir(float2 uv,float end,bool refine=true){
    float2 dims=floor(viewport.xy/clockAir.w);
    float2 coord=uv*dims-.5;
    int2 cell=int2(floor(coord));
    float2 sub=frac(coord);
    float weights=0;
    float4 sums=0;
    [unroll]for(int y=0;y<2;y++)[unroll]for(int x=0;x<2;x++){
        int2 pos=clamp(cell+int2(x,y),0,int2(viewport.xy/clockAir.w)-1);
        float4 v=integrated.Load(int3(pos,0));
        float sampleEnd=airEnd((float2(pos)+.5)*(viewport.xy/dims));
        float k=(x?sub.x:1-sub.x)*(y?sub.y:1-sub.y);
        float diff=(sampleEnd-end)/max(.24,.065*end);
        k/=1+diff*diff;
        // Limit extrapolation at reed silhouettes. A long background ray
        // must not project the entire fog bank onto a leaf in the foreground.
        float ratio=min(1.5,end/max(.1,sampleEnd));
        float tau=v.w*ratio;
        float lightScale=v.w<.002?ratio:(1-exp(-tau))/max(.0001,1-exp(-v.w));
        // Near the eye the medium is intentionally much thinner. Keep the
        // foreground correction local instead of erasing distant silhouettes.
        float nearScale=lerp(min(1,ratio),1,smoothstep(2,10,end));
        sums+=float4(v.rgb*lightScale,tau)*(nearScale*k);
        weights+=k;
    }
    float4 air=sums/max(weights,1e-9);
    // Thin silhouettes may fall entirely between fog rays. If no tap
    // reaches this layer, reconstruct just the missing column.
    [branch]if(refine&&weights<.12&&end<24){
        float2 ndc=uv*float2(2,-2)+float2(-1,1)+jitter.xy;
        float3 ray=normalize(forwardAxis.xyz+rightAxis.xyz*(ndc.x*rightAxis.w)+upAxis.xyz*(ndc.y*upAxis.w));
        float4 local=marchAir(ray,end,.5,4,true);
        air=lerp(air,local,(1-smoothstep(.003,.12,weights))*(1-smoothstep(18,24,end)));
    }
    return air;
}
float3 airComposite(float3 rgb,float3 ray,float dist,bool sky,float2 uv){
    float end=clamp(dist,.001,150);
    float4 air=0;
    if(climate.w>0)air=resolveAir(uv,end);
    else{
        air.w=end*(fogLayer.x+.65*fogLayer.y)*lerp(.05,1,smoothstep(1,12,end));
        air.rgb=skyScale.rgb*linearRGB(mistRGB.rgb)*.58*(1-exp(-air.w));
    }
    if(!sky&&dist>150){
        float density=distantMist(camera.xzy+ray*150,ray,dist-150).x;
        float tail=(dist-150)*(fogLayer.x+fogLayer.y*density);
        rgb=lerp(skyScale.rgb*linearRGB(mistRGB.rgb)*.62,rgb,exp(-tail));
    }
    // The eye adapts to a bright opening. Let the illuminated fog carry
    // the highlights, retaining silhouettes and the solar disc in HDR.
    if(marsh.x>0&&climate.w>=2){
        float facing=smoothstep(.56,.965,dot(forwardAxis.xyz,sun));
        float daylightAdapt=smoothstep(.5,4,dist)*facing*smoothstep(.05,.62,daylight.w)*saturate(mistRGB.w)*
            saturate((fogLayer.x+fogLayer.y)*210);
        float3 base=min(rgb,.32);
        rgb-=daylightAdapt*base*(sky?.83:.68);
    }
    float3 c=rgb*exp(-air.w*(sky?.47:1))+air.rgb;
#ifdef GAMMA_VAULT
    // Bulbs already have emissive geometry. Do not draw their proxy centres.
    return c;
#endif
    [loop]for(int lamp=0;lamp<int(cycle.z);lamp++){
        float3 centre=lampPos[lamp].xyz-camera.xzy;
        float along=dot(centre,ray);
        float3 side=centre-ray*along;
        if(along>0&&along<dist)c+=lampRGB[lamp].rgb*lampRGB[lamp].w*exp(-dot(side,side)*1250)*3*
            exp(-air.w*saturate(along/end));
    }
    return c;
}
float2 ringWave(float2 pos){
    return gammaRainRing(pos,camera.w,saturate(rates.x+rates.y*.35));
}
// The main volume already contains the eye-to-water segment. Only integrate
// above the surface, along the outgoing ray. Use a short, deterministic
// quadrature so the fog does not sparkle when a ripple moves across a trunk.
float3 mirrorAir(float3 colour,float3 origin,float3 r,float distance){
    if(fogLayer.x+fogLayer.y<=0)return colour;
    float span=min(distance,60);
    float2 higher=0;
    float3 tint=linearRGB(mistRGB.rgb)*skyScale.rgb;
    if(reflectionControl.z>0)tint+=sunsetTone()*reflectionControl.z*(.10+.55*pow(sunsetFacing(r),8));
    float3 direct=directionalMist(r,camera.z+origin.y)*cloudTransmission(origin+r*(span*.5));
    float3 light=0;
    float through=1;
    [loop]for(int i=0;i<4;i++){
        float ds=span*((2*i+1)/16.);
        float3 d=origin+r*(span*(i*i/16.)+.5*ds);
#ifdef GAMMA_VAULT
        float tau=ds*vaultDensity(camera.xzy+d);
        float3 direction;
        float3 incident=lampAt(1,d,direction);
        float trans=exp(-tau);
        light+=through*(1-trans)*(.04*mistRGB.rgb+.115*incident);
        through*=trans;
    }
    return colour*through+light;
#else
        float2 medium=mistDensity(camera.xzy+d);
        float open=canopyOpenness(d);
        float thin=fogLayer.x+fogLayer.y*medium.x*(1+1.65*(1-open));
        float thick=fogLayer.y*medium.y*3.45;
        float trans=exp(-(thin+thick)*ds);
        float3 ambient=tint*lerp(.49+.14*solar.w,float3(.76,.98,.79),thick/max(.000001,thin+thick));
        if(scattering.x>0)higher+=orderWeight(d,through*(1-trans));
        light+=through*(1-trans)*(ambient*(.32+.68*open)+direct*exposureAt(d)*(.49+.65*saturate(medium.y)));
        through*=trans;
    }
    float tail=(distance-span)*fogLayer.x;
    if(scattering.x>0){
        if(airWalls.x>0&&tail>0)
            higher.y+=through*(1-exp(-tail))*enclosedShare(origin+r*((span+distance)*.5));
        light+=combineOrders(higher,through*exp(-tail),-log(max(through,.0001))+tail,
            r,cloudTransmission(origin+r*(span*.5)));
    }
    return light+through*lerp(tint*.55,colour,exp(-tail));
#endif
}
// Fade before the filter footprint runs off the cached image. A clamped
// border texel would otherwise stretch into a bright stripe during pans.
float mirrorCoverage(float2 uv){
    float2 inset=min(uv,1-uv)*viewport.xy;
    return smoothstep(2,16,min(inset.x,inset.y));
}
float3 waterMirror(float3 sky,float3 origin,float3 r){
    float4 base=mirrorProject(origin);
    float2 uv=base.xy/max(.001,base.w)*float2(.5,-.5)+.5;
    float3 mirrored=r*float3(1,-1,1);
    // Interpolate in projected space from the water contact to the ray's
    // vanishing point. Translation affects only the contact, even on a
    // sloping wave. Inverse depth is linear in this parameter.
    float4 direction=mirrorProject(mirrored-mirrorStep.xyz);
    float2 vanishing=direction.xy/max(.001,direction.w)*float2(.5,-.5)+.5;
    // One thin reed in the contact estimate must not swing an entire
    // reflected wave between near and far depths as the grid moves.
    float2 spread=float2(.83,-.62)/viewport.xy;
    float contactZ=.5*(mirrorZ.SampleLevel(frameFilter,halfUV(uv-spread),0)+
                        mirrorZ.SampleLevel(frameFilter,halfUV(uv+spread),0));
    float fraction=saturate(1-base.w*contactZ/.15);
    float2 sampleUV=lerp(uv,vanishing,fraction);
    float valid=mirrorCoverage(sampleUV)*smoothstep(.01,.10,min(base.w,direction.w));
    // Cover both axes of the half-resolution raster. A single diagonal
    // leaves bright pinholes that change on refresh during sideways motion.
    // Average associated RGB, coverage and reversed depth with equal weights.
#ifdef GAMMA_VAULT
    // Compact rough reflection. Match colour and coverage across the
    // half-resolution lobe. The vertical spread softens fluorescent tubes
    // at grazing incidence without blurring the bank or the primary view.
    float4 scene=0;
    float z=0;
    float2 spacing=float2(2.64,3.38)*clamp(viewport.y/960.,.85,1.32)/viewport.xy;
    [unroll]for(int y=-2;y<=2;y++)[unroll]for(int x=-2;x<=2;x++){
        float2 uvTap=halfUV(sampleUV+spacing*float2(x,y));
        float weight=(3-abs(x))*(3-abs(y))/81.;
        float4 tap=mirrorColour.SampleLevel(frameFilter,uvTap,0);
        // Smooth shoulder in linear HDR limits the energy of tiny emitters.
        float peak=max(tap.r,max(tap.g,tap.b));
        tap.rgb*=rcp(1+.57*peak);
        scene+=weight*tap;
        // Five depth taps are sufficient for the outgoing fog path.
        if((x==0&&y==0)||(abs(x)==1&&abs(y)==1))
            z+=.2*mirrorZ.SampleLevel(frameFilter,uvTap,0);
    }
#else
    float radius=.79+fraction*(.19+.45*saturate(water.w*length(breeze.xy)*.58));
    float2 a=float2(.94,.54)*radius/viewport.xy;
    float2 b=float2(-.54,.94)*radius/viewport.xy;
    float4 scene=.25*(mirrorColour.SampleLevel(frameFilter,halfUV(sampleUV-a),0)+
                      mirrorColour.SampleLevel(frameFilter,halfUV(sampleUV+a),0)+
                      mirrorColour.SampleLevel(frameFilter,halfUV(sampleUV-b),0)+
                      mirrorColour.SampleLevel(frameFilter,halfUV(sampleUV+b),0));
    float z=.25*(mirrorZ.SampleLevel(frameFilter,halfUV(sampleUV-a),0)+
                 mirrorZ.SampleLevel(frameFilter,halfUV(sampleUV+a),0)+
                 mirrorZ.SampleLevel(frameFilter,halfUV(sampleUV-b),0)+
                 mirrorZ.SampleLevel(frameFilter,halfUV(sampleUV+b),0));
#endif
    scene*=valid;
    z*=valid;
    float3 skyFill=lerp(sky,linearRGB(mistRGB.rgb)*skyScale.rgb,.105);
    // Fade distant silhouettes with their reflected depth, not the
    // distance of the patch of water. Retain the sky underneath.
    float fade=1-smoothstep(50,92,.15*scene.a/max(z,1e-7));
    float3 bank=linearRGB(mistRGB.rgb)*skyScale.rgb*.56;
    float3 colour=skyFill*(1-scene.a)+scene.rgb*fade+bank*scene.a*(1-fade);
    float forward=max(.01,direction.w);
    float travel=max(0,(.15*scene.a/max(z,1e-7)-base.w)/forward);
    float path=lerp(14,min(travel,150),scene.a);
    return mirrorAir(colour,origin,r,path);
}
// Bounded local ray march. Only use solid hits which approach from the
// visible side. Never feed last frame's reflection or the submerged bed back.
float4 traceLocal(float3 origin,float3 dir,float bias){
    // Clip the segment in homogeneous space. A step beyond the viewport
    // must not discard an earlier hit that is still well inside the image.
    float3 from=project(origin).xyw,delta=project(dir).xyw;
    float4 side=from.zzzz+float4(from.xy,-from.xy);
    if(from.z<=.15||any(side<=0))return 0;
    float4 rate=delta.zzzz+float4(delta.xy,-delta.xy);
    float4 edge=side/max(-rate,1e-7);
    float limit=min((from.z-.15)/max(-delta.z,1e-7),min(min(edge.x,edge.y),min(edge.z,edge.w)));
    float reach=bias*(simulation.y>=2?pow(1.76,4):pow(1.76,7));
    float last=min(limit*.99995,reach);
    if(last<=bias)return 0;
    float travel=bias,prev=0;
    int count=simulation.y>=2?5:8;
    [loop]for(int i=0;i<count;i++){
        float3 cp=from+delta*travel;
        float2 uv=cp.xy/cp.z*float2(.5,-.5)+.5;
        float z=sceneZ.Load(int3(int2(uv*viewport.xy),0));
        float gap=cp.z-.15/max(z,1e-7);
        if(gap>0){
            if(i==0||gap>travel-prev+.065)return 0;
            float2 found=uv;
            float lo=prev,hi=travel;
            [unroll]for(int j=0;j<4;j++){
                float mid=.5*(lo+hi);
                float3 q=from+delta*mid;
                float2 t=q.xy/q.z*float2(.5,-.5)+.5;
                float depth=sceneZ.Load(int3(int2(t*viewport.xy),0));
                if(q.z*depth>.15){hi=mid;found=t;}else lo=mid;
            }
            // A final depth-plane intersection removes the quantised hit
            // position on flat surfaces. Keep the original bracket at edges.
            float real=.15/max(1e-7,sceneZ.Load(int3(int2(found*viewport.xy),0)));
            float tPlane=(real-from.z)/max(.0001,delta.z);
            if(delta.z>.0001&&tPlane>=lo&&tPlane<=hi){
                float3 plane=from+delta*tPlane;
                float2 coord=plane.xy/plane.z*float2(.5,-.5)+.5;
                float other=.15/max(1e-7,sceneZ.Load(int3(int2(coord*viewport.xy),0)));
                if(abs(other-plane.z)<abs(real-(from.z+delta.z*hi))+.00001){
                    found=coord;hi=tPlane;real=other;
                }
            }
            float3 hit=origin+dir*hi;
            float err=abs(from.z+delta.z*hi-real);
            float2 border=min(found,1-found);
            float confidence=(1-smoothstep(.015,.045+.025*hi,err))*smoothstep(.005,.065,min(border.x,border.y));
            confidence*=smoothstep(.006,.055,camera.z+hit.y)*(1-smoothstep(.76*reach,reach,hi));
            return float4(sceneColour.SampleLevel(frameFilter,frameUV(found),0).rgb,confidence);
        }
        if(travel>=last)break;
        prev=travel;travel=min(last,travel*1.76);
    }
    return 0;
}
// Premultiplied directional reflectance. Open sky texels preserve GRI and
// the live sky. Project the receiver ray onto each proxy box before lookup.
TextureCubeArray<float4> reflectionBoxes:register(t42);
float3 localEnvironment(float3 origin,float3 dir,float3 fallback,float mip){
    float skyAccess=1;
    float3 low=probeBounce(origin,dir,skyAccess);
    float3 base=fallback*skyAccess+low*(1-skyAccess);
    float4 value=0;
    float weight=0;
    [loop]for(int i=0;i<int(cubeCentre[0].w);++i){
        float3 p=camera.xzy+origin-cubeCentre[i].xyz;
        float3 extent=cubeHalf[i].xyz;
        float border=min(extent.x-abs(p.x),min(extent.y-abs(p.y),extent.z-abs(p.z)));
        if(border<=0)continue;
        float3 lengths=(extent-sign(dir)*p)/max(abs(dir),1e-6);
        float3 lookup=p+dir*min(lengths.x,min(lengths.y,lengths.z));
        // A small probe must still have full influence at its centre.
        float fade=min(1.5,min(extent.x,min(extent.y,extent.z)));
        float w=smoothstep(0,fade,border);
        value+=w*reflectionBoxes.SampleLevel(frameFilter,float4(lookup,i),mip);
        weight+=w;
    }
    value/=max(1.,weight);
    float3 irradiance=skyScale.rgb*solar.w*.48+.18*sunlight();
    return base*(1-value.a)+value.rgb*irradiance;
}
float3 sunsetGlitter(float3 reflected,float2 windUV,float dist,float2 slopes,float visibility){
    if(reflectionControl.y==3)return 0;
    float spread=saturate(water.w*length(breeze.xy)*.42);
    float footprint=2*upAxis.w*dist*dist/(viewport.y*max(.3,camera.z));
    float power=reflectionControl.w*visibility*(1-.76*climate.z*climate.z);
    return gammaSunPath(reflected,windUV,slopes,sun,spread,footprint,sunsetTone(),power);
}
#ifdef GAMMA_VAULT
// Shallow, turbid floodwater. The depth buffer gives the vertical water
// column even when a step or the concrete footing rises above the floor.
float3 vaultWater(float3 ray,float dist,float column,float3 bed){
    float3 origin=ray*dist;
    float3 world=camera.xzy+origin;
    float2 xz=world.xz;
    float facing=saturate(-ray.y);
    float footprint=2*upAxis.w*dist/(viewport.y*max(.04,facing));
    float2 flow=xz+camera.w*float2(.022,-.013);
    float coarse=noise(flow*float2(1.13,1.68));
    float grain=noise(flow*float2(4.1,5.3)+coarse*.71);
    float film=smoothstep(.43,.76,.56*coarse+.44*grain);
    float silt=.88+.3*coarse+.26*film;
    // Refracted path length below the interface (air to water, n=1.33).
    float path=min(2,column*rsqrt(.4375+.5625*facing*facing));
    float3 transmission=exp(-path*silt*float3(9.5,7.4,11.2));
    // Broad interference from slow currents and small surface corrugations.
    // Limit the latter by projected footprint before distorting the mirror.
    float2 ripples=flow*float2(5.2,14.1)+float2(coarse*1.23,camera.w*.16);
    float fine=(noise(ripples)-.5)*(1-smoothstep(.018,.079,footprint));
    float2 slopes=float2(noise(flow*float2(2.8,1.4))-.5,coarse-.5)*.022;
    slopes+=(grain-.5)*float2(-.011,.013)*(1-smoothstep(.03,.13,footprint));
    slopes+=fine*float2(.007,.016);
    float nearWeight=climate.w>=2?1-smoothstep(5.6,7.85,length(origin.xz)):0;
    float2 ring=0;
    [branch]if(nearWeight>0)ring=impactSlopes(xz)*nearWeight;
    slopes+=ring*.043;
    float3 n=normalize(float3(slopes.x*water.w,1,slopes.y*water.w));
    float3 r=reflect(ray,n);
    float3 reflection=0;
    [branch]if(climate.w>=3){
        float3 fill=0;
        [branch]if(reflectionControl.x>0)fill=localEnvironment(origin,r,0,2.4);
#ifdef GAMMA_DXR_CONTACT
        [branch]if(rtFlags&1)reflection=waterRay(origin,r,fill);
        else
#endif
        reflection=waterMirror(fill,origin,r);
        // Do not let a one-pixel SSR hit from a thin grille or bulb
        // replace the rough planar lobe. Only add nearby contact detail.
        [branch]if(reflectionControl.x>0&&dist<8){
            float4 hit=traceLocal(origin,r,.068);
            float confidence=.18*hit.a*(1-smoothstep(4,8,dist));
            reflection=lerp(reflection,min(hit.rgb,reflection+.12),confidence);
        }
    }
    float3 incident=float3(.091,.121,.126);
    float3 glint=0;
    uint2 nearby=lightCandidates(world);
    [loop]for(int k=0;k<int(cycle.z)||any(nearby);k++){
        float3 axis,flux;
        if(k<int(cycle.z))flux=lampAt(k,origin,axis);
        else flux=nextLight(nearby,world,axis);
        float surface=saturate(axis.y);
        incident+=flux*(.17+.45*surface);
        float alignment=saturate(dot(r,axis));
        glint+=flux*pow(alignment,28)*.52*surface;
    }
    float3 suspended=incident*float3(.066,.087,.056)*(.83+.34*grain);
    float crest=dot(ring,-ray.xz);
    suspended*=1+clamp(crest*1.6+fine*.29,-.51,.68);
    float3 body=lerp(suspended,bed,transmission);
    float fresnel=.096+.55*pow(1-saturate(dot(-ray,n)),4);
    float boundary=smoothstep(0,.03,column);
    float response=(1-.32*film)*boundary;
    reflection*=1+clamp(crest*.93+fine*.49,-.42,.4);
    return lerp(body,reflection,fresnel*response)+glint*response;
}
#endif
float3 reflectedWater(float3 ray,float dist){
    float3 origin=ray*dist;
    float2 xz=origin.xz+camera.xy;
    float speed=length(breeze.xy);
    float2 along=speed>.001?breeze.xy/speed:float2(0,1);
    float2 lateral=float2(-along.y,along.x);
    float2 p=xz-airDrift(xz)*.19;
    float2 windUV=float2(dot(p,lateral),dot(p,along));
    // At grazing angles a pixel spans several waves along the view ray.
    // Integrate away the fine train first, preserving broad wind motion.
    float footprint=2*upAxis.w*dist*dist/(viewport.y*max(.15,camera.z));
    float crest=(noise(windUV*float2(1.7,11))-.5)*(1-smoothstep(.04,.21,footprint));
    float crossWave=(noise(windUV*float2(5,19)+crest*.37)-.5)*(1-smoothstep(.024,.11,footprint));
    float2 wave=(along*(crest+.45*crossWave)+lateral*crossWave*.45)*(.17+.45*saturate(speed*.32));
    float nearWeight=climate.w>=2?1-smoothstep(5.6,7.85,length(xz-camera.xy)):0;
    float2 rings=0;
    [branch]if(nearWeight>0)rings=impactSlopes(xz)*nearWeight*1.93;
    [branch]if(nearWeight<1&&dist<20&&rates.x+rates.y>0)
        rings+=(1-nearWeight)*(1-smoothstep(10,20,dist))*(1.35*ringWave(xz*.97)+.58*ringWave(xz*1.63+8));
    // Fine capillary waves stretch reflections across the channel. Fade
    // detail before its wavelength falls below the pixel footprint.
    float ripple=sin(43*windUV.y+2.5*crest+3.1*crossWave);
    wave+=along*(.062*ripple*(1-smoothstep(5,17,dist))*saturate(speed*.47));
    wave+=rings;
    wave*=water.w*lerp(.023,.004,smoothstep(5,80,dist));
    float3 n=normalize(float3(wave.x,1,wave.y));
    float3 r=reflect(ray,n);
    float3 colour=skyRadiance(r,0);
    [branch]if(climate.w>=3){
        // The unresolved bank reflects its low haze. A direct copy of
        // bright horizon radiance would produce a luminous waterline.
        float3 farWater=linearRGB(mistRGB.rgb)*skyScale.rgb*.46+.018*colour;
        farWater+=reflectionControl.z*sunsetTone()*(.04+.23*pow(sunsetFacing(r),8));
        [branch]if(dist>21){
            // One undistorted lookup keeps the shoreline attached even
            // when the detailed reflection ray has faded out.
            float4 clipPos=mirrorProject(origin);
            float2 bankUV=clipPos.xy/max(.001,clipPos.w)*float2(.5,-.5)+.5;
            float4 bank=mirrorColour.SampleLevel(frameFilter,halfUV(bankUV),0);
            float reach=mirrorCoverage(bankUV)*(1-smoothstep(38,76,dist));
            farWater=lerp(farWater,bank.rgb+farWater*(1-bank.a),.82*reach);
        }
        float localWeight=reflectionControl.x*(1-smoothstep(7,10,dist))*smoothstep(0,.04,r.y);
        bool hybrid=localWeight>0;
        [branch]if(hybrid)colour=lerp(colour,localEnvironment(origin,r,colour,1.15),localWeight);
        [branch]if(dist<38)colour=lerp(waterMirror(colour,origin,r),farWater,smoothstep(21,38,dist));
        else colour=farWater;
#ifdef GAMMA_DXR_CONTACT
        [branch]if((rtFlags&1)&&dist<26)colour=waterRay(origin,r,colour);
#endif
        [branch]if(hybrid){
            float4 hit=traceLocal(origin,r,.068);
            colour=lerp(colour,hit.rgb,.68*hit.a*localWeight);
        }
    }
    else colour=lerp(colour,linearRGB(mistRGB.rgb)*skyScale.rgb,.30)*.83;
    float travel=dist*.038;
    int steps=(climate.w==0||climate.w>=3)?0:climate.w<2?9:18;
    [loop]for(int i=0;i<steps;++i){
        float3 hit=origin+r*travel;
        float4 clipPos=project(hit);
        if(clipPos.w<.15)break;
        float2 uv=clipPos.xy/clipPos.w*float2(.5,-.5)+.5;
        if(any(uv<=0)||any(uv>=1))break;
        float z=sceneZ.Load(int3(int2(uv*viewport.xy),0));
        float gap=clipPos.w-.15/max(1e-7,z);
        if(gap>0&&gap<.17+travel*.39){
            float3 reflected=sceneColour.SampleLevel(frameFilter,frameUV(uv),0).rgb;
            colour=lerp(reflected,linearRGB(mistRGB.rgb)*skyScale.rgb,1-exp(-travel*fogLayer.y));
            break;
        }
        travel*=1.34;
    }
    float f=pow(1-saturate(dot(-ray,n)),4);
    float glint=abs(wave.y)*1.09+abs(wave.x)*.42;
    // The sky-facing side of each crest catches more light. Let the
    // opposite side fall into shade without subtracting the entire reflection.
    float slope=dot(rings,-ray.xz)*water.w*(1-smoothstep(7,20,dist));
    glint+=.102*max(0,slope);
    colour*=1+.78*clamp(slope,-.72,.5);
    float sunVis=cloudTransmission(origin)*(focus.w>0?surfaceSun(origin,float3(0,1,0)):1);
    float3 local=0;
    uint2 nearby=lightCandidates(camera.xzy+origin);
    [loop]for(int k=0;k<int(cycle.z)||any(nearby);k++){
        float3 lampDir,lamp;
        if(k<int(cycle.z))lamp=lampAt(k,origin,lampDir);
        else lamp=nextLight(nearby,camera.xzy+origin,lampDir);
        local+=lamp*pow(saturate(dot(r,lampDir)),74)*.78;
    }
    float fresnel=climate.w>=3?.35+.59*f:.34+.56*f;
    float3 sunset=sunsetGlitter(r,windUV,dist,float2(crest,crossWave),sunVis);
    return sunset+local+lerp(skyScale.rgb*float3(.009,.015,.011),colour,fresnel)+skyScale.rgb*glint*.22*(.7+.3*sunVis)+
        sunlight()*pow(saturate(dot(r,sun)),190)*.49*sunVis*(1-.82*climate.z);
}
// Opposite depth samples cancel the slope of a flat surface. Reject distant
// layers so that silhouettes do not project dark halos onto the background.
float contactVisibility(int2 p,float z){
    float center=.15/max(z,1e-6);
    if(center>32||climate.w<2)return 1;
    float pixels=viewport.y/(2*upAxis.w*center);
    float occ=0;
    [unroll]for(int i=0;i<6;i++){
        float angle=i*2.39996323;
        float r=clamp(pixels*(.025+.025*i),2,29);
        int2 offset=int2(round(float2(cos(angle),sin(angle))*r));
        int2 limit=int2(viewport.xy)-1;
        float2 depths=float2(sceneZ.Load(int3(clamp(p-offset,0,limit),0)),
                             sceneZ.Load(int3(clamp(p+offset,0,limit),0)));
        float2 rise=center-.15/max(depths,1e-6);
        float radius=r/pixels;
        float2 slope=rise*rsqrt(radius*radius+rise*rise);
        float2 weight=1-smoothstep(.16,.49,abs(rise));
        float2 anglePair=slope*weight;
        occ+=saturate(anglePair.x+anglePair.y-.12);
    }
    return 1-.46*occ/6*(1-smoothstep(15,32,center));
}
// One screen-space colour transfer from nearby visible surfaces. Samples
// are taken from opaque linear HDR, never from the composited result.
float3 bounceLight(int2 pixel,float3 pos,float3 normal,float3 receiver){
    float range=length(pos);
    if(cycle.w<=0||climate.w<3||range>16||camera.z+pos.y<=.002)return 0;
    float radius=clamp(.65*viewport.y/(2*upAxis.w*range),3,58);
    float3 sum=0;
    [loop]for(int i=0;i<8;i++){
        float a=i*2.39996323;
        int2 q=pixel+int2(round(float2(cos(a),sin(a))*radius*(.22+.11*i)));
        if(any(q<0)||any(q>=int2(viewport.xy)))continue;
        float z=sceneZ.Load(int3(q,0));
        if(z<=0)continue;
        float2 ndc=(q+.5)/viewport.xy*float2(2,-2)+float2(-1,1)+jitter.xy;
        float3 other=(forwardAxis.xyz+rightAxis.xyz*rightAxis.w*ndc.x+upAxis.xyz*upAxis.w*ndc.y)*(.15/z);
        float3 diff=other-pos;
        float r2=dot(diff,diff);
        if(r2>.9||other.y+camera.z<.002)continue;
        float facing=saturate(dot(normal,diff)*rsqrt(r2+.002)-.08);
        float3 source=min(sceneColour.Load(int3(q,0)).rgb,.8);
        if(airWalls.x>0&&facing>0)facing*=roomSegment(camera.xzy+pos,diff);
        sum+=source*facing*(1-smoothstep(.05,.9,r2));
    }
    return sum*(cycle.w*.085*(1-smoothstep(9,16,range)))*saturate(sqrt(max(0,receiver))*3+.12);
}
// Integrate cosine-weighted visibility along a set of view-space slices.
// Each side retains the highest nearby horizon and the surface responsible
// for it. The same visibility query bounds the single diffuse colour transfer.
Texture2D<uint> contactSurface:register(t28);
float3 contactNormal(uint packed){
    float2 p=float2(packed&255u,(packed>>8)&255u)*(2./255.)-1;
    float3 n=float3(p,1-abs(p.x)-abs(p.y));
    n.xy-=clamp(-n.z,0,1)*float2(n.x>=0?1:-1,n.y>=0?1:-1);
    return normalize(n);
}
float3 ambientShare(uint packed){
    return float3((packed>>16)&31u,(packed>>21)&31u,(packed>>26)&31u)/31;
}
float3 diffuseTint(float alpha){
    uint v=f32tof16(abs(alpha))-0x400u;
    float3 r=alpha<0?float3(v&15u,(v>>4)&15u,(v>>8)&7u)/float3(15,15,7):
        float3(v&31u,(v>>5)&31u,(v>>10)&15u)/float3(31,31,15);
    return r*r;
}
struct ContactLight {float visibility;float3 transfer;};
float sideIntegral(float nv,float nt,float c){
    // Integral of (nv*cos(a) + nt*sin(a))*sin(a) from 0 to acos(c).
    float s=sqrt(saturate(1-c*c));
    return .5*(nv*s*s+nt*(acos(clamp(c,-1,1))-s*c));
}
ContactLight groundTruthAO(int2 pixel,float3 dir,float z,float3 view,uint surface,float3 tint){
    ContactLight result;
    result.visibility=1;result.transfer=0;
    float depth=.15/z;
    float range=depth*length(dir);
    if(range>=32)return result;
    bool thin=(surface&0x80000000u)!=0;
    float3 n=contactNormal(surface);
    float nv=max(.002,dot(n,view));
    float pixelSize=2*upAxis.w/viewport.y;
    float radius=thin?.30:.62;
    float maxPixels=clamp(radius/(depth*pixelSize),3,64);
    float fade=1-smoothstep(16,32,range);
    float occluded=0,full=0;
    float3 bounce=0;
    // Adjacent pixels cover complementary sectors, then a bilateral
    // resolve combines samples only across a continuous receiver.
    float seed=frac(dot(float2(pixel),float2(.75487767,.56984029)));
    float phase=frac(seed+.5*jitter.x*viewport.x);
    float stratum=frac(3.17*seed+.5*jitter.y*viewport.y);
    int directions=4-int(simulation.y);
    [loop]for(int i=0;i<directions;i++){
        float angle=(i+phase)*(3.14159265/directions);
        float2 axis=float2(cos(angle),sin(angle));
        float3 along=rightAxis.xyz*axis.x-upAxis.xyz*axis.y;
        float3 tangent=normalize(along-view*dot(view,along));
        float nt=dot(n,tangent);
        float projected=sqrt(nv*nv+nt*nt);
        full+=projected;
        [unroll]for(int side=0;side<2;side++){
            float signSide=side?1:-1;
            float slope=nt*signSide;
            float openCos=clamp(-slope/projected,-1,1);
            float horizon=openCos;
            int2 hit=pixel;
            float3 toHit=0,hitOffset=0;
            [unroll]for(int j=0;j<4;j++){
                float f=j==0?0:(j-.52+.92*frac(stratum+i*.37+side*.51))/3.;
                int2 off=int2(round(axis*(signSide*(1.5+(maxPixels-1.5)*f*f))));
                int2 q=pixel+off;
                float otherZ=sceneZ.Load(int3(q,0));
                // DX11 returns zero outside the image, just like reversed-Z sky.
                if(otherZ<=0)continue;
                float other=.15/otherZ;
                float3 delta=dir*(other-depth)+
                    (rightAxis.xyz*off.x-upAxis.xyz*off.y)*(pixelSize*other);
                float r2=dot(delta,delta);
                if(r2>=radius*radius||camera.z+dir.y*depth+delta.y<=.002)continue;
                float3 toward=delta*rsqrt(max(1e-9,r2));
                // Test the real receiver plane after rounding the pixel offset.
                // This suppresses self-shadow on grazing boards and sloped banks.
                float front=smoothstep(.025,.16,dot(n,toward));
                float weight=front*(1-smoothstep(.04,1,r2/(radius*radius)));
                float candidate=lerp(openCos,dot(view,toward),weight);
                if(candidate>horizon){
                    horizon=candidate;hit=q;toHit=toward;hitOffset=delta;
                }
            }
            [branch]if(horizon>openCos){
                uint blocker=contactSurface.Load(int3(hit,0));
                bool sheet=(blocker&0x80000000u)!=0;
                float loss=max(0,sideIntegral(nv,slope,openCos)-sideIntegral(nv,slope,horizon));
                loss*=sheet?.44:1;
                occluded+=loss;
                if(cycle.w>0&&range<16){
                    float facing=dot(contactNormal(blocker),-toHit);
                    float emit=sheet?abs(facing):saturate(facing);
                    float3 radiance=sceneColour.Load(int3(hit,0)).rgb;
                    // Bound wet highlights and avoid treating a mirror as a lamp.
                    float3 diffuse=min(radiance,.48)*(.42+.58*ambientShare(blocker));
                    if(airWalls.x>0&&emit>0)emit*=roomSegment(camera.xzy+dir*depth,hitOffset);
                    bounce+=diffuse*(loss*emit);
                }
            }
        }
    }
    float norm=rcp(max(.001,full));
    result.visibility=1-saturate(occluded*norm)*fade*(thin?.55:.94);
    result.transfer=bounce*tint*(cycle.w*norm*(1-smoothstep(9,16,range)));
    return result;
}
// Store fourth-root radiance so the small colour transfer in deep shade
// survives the 8-bit intermediate without quantising final scene lighting.
Texture2D<uint> oldSurface:register(t36);
Texture2D<uint> plantMotion:register(t27);
Texture2D<float4> oldContact:register(t37);
// The half grid is anchored to the top-left receiver in each 2x2 block.
// Use that receiver's motion, normal and depth, never the block average.
float4 integrateContacts(int2 p,float3 ray,float z,uint surface,float4 current){
    if(jitter.w==0)return current;
    uint code=eyeStep.w>0?plantMotion.Load(int3(p,0)):0;
    if(code==0xc0000000u)return current;
    float3 prior=ray+(eyeStep.xyz+unpackPlantMotion(code))*(z/.15);
    float f=dot(prior,oldForward.xyz);
    float2 back=float2(dot(prior,oldRight.xyz)/oldRight.w,dot(prior,oldUp.xyz)/oldUp.w);
    float2 uv=.5+back*float2(.5,-.5)/max(.001,f);
    if(f<=0||any(uv<=0)||any(uv>=1))return current;
    int2 q=int2(uv*viewport.xy*.5);
    float prevZ=previousHDR.Load(int3(q*2,0)).a;
    if(abs(prevZ*f-z)>.022*z)return current;
    uint old=oldSurface.Load(int3(q*2,0));
    if(((surface^old)&0x80000000u)||dot(contactNormal(surface),contactNormal(old))<.86)return current;
    float4 saved=oldContact.Load(int3(q,0));
    // No portal state is stored alongside history. Retain temporal AO,
    // but do not reintroduce last frame's illumination through a shut door.
    if(airWalls.x>0)saved.rgb=current.rgb;
    float4 limit=float4(.045,.045,.045,.12);
    float keep=min(.76,jitter.w)*(1-smoothstep(.07,.28,abs(current.a-saved.a)));
    return lerp(current,clamp(saved,current-limit,current+limit),keep);
}
float4 contactPS(Sky input):SV_Target{
    int2 p=int2(input.clip.xy);
    if(shaft.w>1){
        p*=2;
        input.ray+=(upAxis.xyz*upAxis.w/viewport.y-rightAxis.xyz*rightAxis.w/viewport.x);
    }
    float z=sceneZ.Load(int3(p,0));
    float depth=.15/max(z,1e-7);
    if(z<=0||depth>=32||camera.z+input.ray.y*depth<=.002)return float4(0,0,0,1);
    uint surface=contactSurface.Load(int3(p,0));
    float3 tint=diffuseTint(sceneColour.Load(int3(p,0)).a);
    ContactLight contact=groundTruthAO(p,input.ray,z,-normalize(input.ray),surface,tint);
    float4 current=float4(sqrt(sqrt(max(contact.transfer,0))),contact.visibility);
    if(shaft.w>1)return integrateContacts(p,input.ray,z,surface,current);
    return current;
}
Texture2D<float4> contactField:register(t29);
float4 readContact(int2 p){
    float4 s=contactField.Load(int3(p,0));
    s.rgb*=s.rgb;
    s.rgb*=s.rgb;
    return s;
}
// A denoising footprint is not a light path. Keep RGB on the same
// side of partitions even for coplanar floors of identical material.
uint contactRoom(float3 p){
    uint mask=uint(airWalls.x);
    [loop]while(mask){
        uint i=firstbitlow(mask);
        if(all(p>=roomMin[i].xyz)&&all(p<roomMax[i].xyz))return i+1;
        mask&=mask-1u;
    }
    return 0;
}
float4 upsampleContact(int2 p,float z,float3 dir,uint surface){
    float3 n=contactNormal(surface);
    float4 sum=0;
    float weight=0;
    float scale=2*upAxis.w/viewport.y;
    int2 start=(p-1)>>1;
    float3 world=camera.xzy+dir*(.15/z);
    uint room=contactRoom(world);
    [unroll]for(int j=0;j<2;j++)[unroll]for(int i=0;i<2;i++){
        int2 cell=clamp(start+int2(i,j),0,int2(viewport.xy)/2-1);
        int2 q=cell*2;
        float neighbor=sceneZ.Load(int3(q,0));
        float dz=z/max(neighbor,1e-7);
        uint other=contactSurface.Load(int3(q,0));
        float2 offset=q-p;
        float3 delta=(dz-1)*dir+(offset.x*rightAxis.xyz-offset.y*upAxis.xyz)*(scale*dz);
        float align=saturate(dot(n,contactNormal(other)));
        float plane=dot(delta,n)/(.01*z+1.15*scale);
        float w=rcp(1+dot(offset,offset))*align*align*saturate(1-plane*plane);
        w*=1-smoothstep(.016,.048,abs(dz-1));
        if(((surface^other)&0x80000000u)||neighbor<=0||camera.z*z+.15*(dir.y+delta.y)<=.002*z)w=0;
        [branch]if(airWalls.x>0&&w>0){
            if(contactRoom(world+delta*(.15/z))!=room)continue;
        }
        sum+=w*readContact(cell);
        weight+=w;
    }
    return weight>.001?sum/max(.001,weight):float4(0,0,0,1);
}
float4 filterContacts(int2 p,float z,float3 dir,uint surface){
    [branch]if(shaft.w>1)return upsampleContact(p,z,dir,surface);
    float3 normal=contactNormal(surface);
    float4 result=readContact(p)*4;
    float total=4;
    float depth=.15/z;
    float scale=2*upAxis.w/viewport.y;
    float3 world=camera.xzy+dir*depth;
    uint room=contactRoom(world);
    // Plane distance works at grazing angles where a plain Z threshold
    // would reject other samples belonging to the very same floorboard.
    [unroll]for(int j=-1;j<=1;j++)[unroll]for(int i=-1;i<=1;i++){
        if(!i&&!j)continue;
        int2 q=p+int2(i,j);
        float neighbor=sceneZ.Load(int3(q,0));
        if(neighbor<=0)continue;
        float d=.15/neighbor;
        float3 delta=(d-depth)*dir+(i*rightAxis.xyz-j*upAxis.xyz)*(scale*d);
        if(camera.z+dir.y*depth+delta.y<=.002)continue;
        uint other=contactSurface.Load(int3(q,0));
        float align=saturate(dot(normal,contactNormal(other)));
        float plane=dot(delta,normal)/(.0015+depth*scale*.7);
        float w=(i&&j?1:2)*align*align*align*align*saturate(1-plane*plane);
        w*=1-smoothstep(.015,.043,abs(d-depth)/depth);
        if((surface^other)&0x80000000u)w=0;
        [branch]if(airWalls.x>0&&w>0){
            if(contactRoom(world+delta)!=room)continue;
        }
        result+=w*readContact(q);
        total+=w;
    }
    return result/total;
}
float3 reflectFilm(float3 c,float3 pos,float3 n,float3 ray,float dist,float coat){
    if(coat<=0||dist>=26||dot(n,n)<.5)return c;
    float3 reflected=reflect(ray,n);
    float nearWeight=1-smoothstep(7,12,dist);
    if(nearWeight<=0&&cubeCentre[0].w==0)return c;
    float3 radiance=localEnvironment(pos,reflected,c,lerp(3.25,.85,coat));
    [branch]if(nearWeight>0){
        float4 hit=traceLocal(pos+.028*n,reflected,.065);
        radiance=lerp(radiance,hit.rgb,hit.a*nearWeight*coat);
    }
#ifdef GAMMA_DXR_CONTACT
    [branch]if(rtFlags&1){
        float4 cp=project(pos);
        float4 v=rtImage.SampleLevel(frameFilter,halfUV(cp.xy/cp.w*float2(.5,-.5)+.5),0);
        float match=1-smoothstep(.008,.06,abs(v.w*cp.w/.15-1));
        radiance=lerp(radiance,v.rgb,match*coat);
    }
#endif
    float grazing=pow(1-saturate(dot(-ray,n)),4);
    float weight=coat*(.042+.29*grazing)*(1-smoothstep(16,26,dist));
    return lerp(c,radiance,weight);
}
float4 composePS(Sky input):SV_Target{
    int2 p=int2(input.clip.xy);
    float2 texel=1/viewport.xy;
    float2 uv=input.clip.xy*texel;
    float4 rawSurface=sceneColour.Load(int3(p,0));
    float3 c=rawSurface.rgb;
    if(viewport.z==9){
        if(climate.w<=0)return float4(0,0,0,1);
        return float4(displayRGB(resolveAir(uv,airEnd(input.clip.xy)).rgb),1);
    }
    if(viewport.z>0||forwardAxis.w>0)return float4(c,1);
    float z=sceneZ.Load(int3(p,0));
    float3 ray=normalize(input.ray);
    float d=z>0?min(17000,.15/(z*max(.01,dot(ray,forwardAxis.xyz)))):150;
    float3 pos=ray*d;
    float3 normal=cross(ddx(pos),ddy(pos));
    normal*=rsqrt(max(1e-16,dot(normal,normal)));
    if(dot(normal,ray)>0)normal=-normal;
    if(climate.w>=2&&jitter.z==0){
        // Mild spatial edge filter to soften sub-pixel foliage and wire silhouettes.
        float3 a=sceneColour.SampleLevel(frameFilter,frameUV(uv+texel*float2(-.62,-.62)),0).rgb;
        float3 b=sceneColour.SampleLevel(frameFilter,frameUV(uv+texel*float2(.62,-.62)),0).rgb;
        float3 e=sceneColour.SampleLevel(frameFilter,frameUV(uv+texel*float2(-.62,.62)),0).rgb;
        float3 f=sceneColour.SampleLevel(frameFilter,frameUV(uv+texel*float2(.62,.62)),0).rgb;
        float3 avg=.25*(a+b+e+f);
        float contrast=length(sqrt(max(c,0))-sqrt(max(avg,0)));
        c=lerp(c,avg,.48*smoothstep(.045,.22,contrast));
    }
    bool solid=z>0&&camera.z+pos.y>.002;
    if(shaft.w>0){
        float4 contact=float4(0,0,0,1);
        [branch]if(solid&&d<32){
            uint surface=contactSurface.Load(int3(p,0));
            contact=filterContacts(p,z,input.ray,surface);
            c=max(0,c-rawSurface.rgb*ambientShare(surface)*(1-contact.a))+contact.rgb;
            if(rawSurface.a<0)normal=contactNormal(surface);
        }
        if(shaft.z==2)return float4(contact.aaa,1);
        if(shaft.z==3)return float4(displayRGB(96*contact.rgb),1);
    }else if(solid)c=c*contactVisibility(p,z)+bounceLight(p,pos,normal,c);
#ifdef GAMMA_DXR_CONTACT
    [branch]if((rtFlags&2)&&solid&&d<21){
        float3 tint=shaft.w>0?diffuseTint(rawSurface.a):saturate(sqrt(max(0,c)));
        c+=tint*tracedBounce(pos,normal);
    }
#endif
    // Reflection quality is independent of whether the user enables GTAO.
    [branch]if(solid&&rawSurface.a<0)c=reflectFilm(c,pos,normal,ray,d,filmResponse(rawSurface.a));
    if(z>0&&camera.z>0&&camera.z+ray.y*d<-.002){
        d=camera.z/-ray.y;
#ifdef GAMMA_VAULT
        c=vaultWater(ray,d,max(0,-(camera.z+pos.y)),c);
#else
        c=reflectedWater(ray,d);
#endif
    }
    return float4(max(airComposite(c,ray,d,z==0,uv),0),1);
}
// History is linear HDR on the stable pixel grid. Alpha stores reverse
// depth, negative for the water surface. Particles never enter this buffer.

// Five bilinear reads approximate a separable Catmull-Rom reconstruction.
// Merge the two positive taps on each axis and drop only the tiny corner
// terms. Renormalise to preserve uniform fog and clamp against current RGB.
float3 historyColour(float2 uv){
    float2 p=uv*viewport.xy-.5;
    float2 f=frac(p),base=floor(p)+.5;
    float2 left=-.5*f*(1-f)*(1-f);
    float2 right=-.5*f*f*(1-f);
    float2 centre=1-left-right;
    float2 offset=f*(.5+f*(2-1.5*f))/centre;
    float2 mid=(base+offset)/viewport.xy;
    float2 a=(base-1)/viewport.xy,b=(base+2)/viewport.xy;
    float3 c=previousHDR.SampleLevel(frameFilter,frameUV(mid),0).rgb*centre.x*centre.y;
    c+=previousHDR.SampleLevel(frameFilter,frameUV(float2(a.x,mid.y)),0).rgb*left.x*centre.y;
    c+=previousHDR.SampleLevel(frameFilter,frameUV(float2(b.x,mid.y)),0).rgb*right.x*centre.y;
    c+=previousHDR.SampleLevel(frameFilter,frameUV(float2(mid.x,a.y)),0).rgb*centre.x*left.y;
    c+=previousHDR.SampleLevel(frameFilter,frameUV(float2(mid.x,b.y)),0).rgb*centre.x*right.y;
    return c/(1-(left.x+right.x)*(left.y+right.y));
}
// Independent of the native TAA resolve. Use the unjittered motion of
// the actual surface sampled this frame, including displacing foliage.
Texture2D<float> particleCoverage:register(t44);
struct TemporalInputs {
    float4 colour:SV_Target0;
    float2 velocity:SV_Target1;
    float depth:SV_Target2;
    float responsive:SV_Target3;
};
TemporalInputs upscalePS(Sky input){
    TemporalInputs o;
    int3 at=int3(input.clip.xy,0);
    o.colour=float4(sceneColour.Load(at).rgb,1);
    float z=sceneZ.Load(at);
    bool pond=z>0&&camera.z>0&&input.ray.y*.15<-(camera.z+.002)*z;
    if(pond)z=-.15*input.ray.y/camera.z;
    o.depth=saturate(z);o.velocity=0;
    o.colour.a=pond?-z:z;
    o.responsive=particleCoverage.Load(at);
    [branch]if(jitter.w==0)return o;
    uint code=eyeStep.w>0&&!pond?plantMotion.Load(at):0;
    [branch]if(code==0xc0000000u){o.responsive=1;return o;}
    float3 prior=input.ray+(eyeStep.xyz+unpackPlantMotion(code))*(z/.15);
    float forward=dot(prior,oldForward.xyz);
    [branch]if(forward>.001){
        float2 back=float2(dot(prior,oldRight.xyz)/oldRight.w,dot(prior,oldUp.xyz)/oldUp.w);
        float2 previous=(.5+back*float2(.5,-.5)/forward)*viewport.xy;
        float2 current=input.clip.xy+jitter.xy*viewport.xy*float2(.5,-.5);
        o.velocity=clamp(previous-current,-viewport.xy,viewport.xy);
    }
    return o;
}
float4 historyDepths(float2 pos){
    // Gather returns even zero-weight neighbours. At a scaled right/bottom
    // edge those neighbours can belong to an old, larger viewport.
    float2 pixel=pos*viewport.xy;
    [branch]if(all(pixel<viewport.xy-.51))
        return previousHDR.GatherAlpha(frameFilter,frameUV(pos));
    int2 a=int2(floor(pixel-.5));
    int2 last=int2(viewport.xy)-1,b=clamp(a+1,0,last);
    a=clamp(a,0,last);
    return float4(previousHDR.Load(int3(a.x,b.y,0)).a,previousHDR.Load(int3(b,0)).a,
                  previousHDR.Load(int3(b.x,a.y,0)).a,previousHDR.Load(int3(a,0)).a);
}
float4 temporalPS(Sky input):SV_Target{
    int2 pixel=int2(input.clip.xy);
    float2 uv=input.clip.xy/viewport.xy;
    float3 centre=sceneColour.Load(int3(pixel,0)).rgb;
    float z=sceneZ.Load(int3(pixel,0));
    bool pond=z>0&&camera.z>0&&input.ray.y*.15<-(camera.z+.002)*z;
    if(pond)z=-.15*input.ray.y/camera.z;
    float depth=pond?-z:z;
    [branch]if(jitter.w==0)return float4(centre,depth);
    // Reproject the centre of the pixel, not the current subpixel sample.
    // A direction at infinity must not translate with the camera.
    float3 dir=input.ray-rightAxis.xyz*(rightAxis.w*jitter.x)-upAxis.xyz*(upAxis.w*jitter.y);
    // Motion is the material point's displacement back to last frame.
    // Keep the water plane independent of any submerged geometry.
    uint code=eyeStep.w>0&&!pond?plantMotion.Load(int3(pixel,0)):0;
    [branch]if(code==0xc0000000u)return float4(centre,depth); // changed mesh or teleport
    float3 deformation=unpackPlantMotion(code);
    float3 stepToOld=eyeStep.xyz+deformation;
    float reprojectionZ=z;
    // A stationary reflected trunk moves like a virtual object below
    // the surface. Keep the plane depth for waves, highlights and sky.
    // Rotation alone needs no depth adjustment.
    [branch]if(pond&&climate.w>=3&&dot(eyeStep.xyz,eyeStep.xyz)>1e-8){
#if defined(GAMMA_VAULT) && defined(GAMMA_DXR_CONTACT)
        [branch]if(rtFlags&1){
            // Travel from the reflected eye to the virtual image includes
            // the eye-to-water segment. The planar depth is stale in RT mode.
            float hit=rtImage.Load(int3(pixel/2,0)).w;
            float travel=max(0,(-hit-1)*16);
            float wetDistance=length(dir)*.15/max(z,1e-7);
            reprojectionZ*=lerp(1,wetDistance/(wetDistance+travel),.86);
        }else
#endif
        {
        float4 plane=mirrorProject(dir*(.15/max(z,1e-7)));
        float2 at=plane.xy/max(.001,plane.w)*float2(.5,-.5)+.5;
        float reflectedZ=mirrorZ.SampleLevel(frameFilter,halfUV(at),0);
        float ratio=saturate(plane.w*reflectedZ/.15);
        float strength=.86*mirrorCoverage(at)*smoothstep(.04,.23,ratio);
        reprojectionZ*=lerp(1,ratio,strength);
        }
    }
    float3 prior=dir+stepToOld*(reprojectionZ/.15);
    float forward=dot(prior,oldForward.xyz);
    float2 back=float2(dot(prior,oldRight.xyz)/oldRight.w,dot(prior,oldUp.xyz)/oldUp.w);
    float2 pos=.5+back*float2(.5,-.5)/max(.001,forward);
    [branch]if(forward<=0||any(pos<=0)||any(pos>=1))return float4(centre,depth);

    // Reconstruct today's sample at the grid centre. Use a narrow kernel
    // and the local envelope to reject stale colours from moving foliage.
    float2 shift=jitter.xy*viewport.xy*float2(.5,-.5);
    float3 total=0,lo=centre,hi=centre,second=0,mean=0;
    float weight=0;
    // Recover coverage for fast, slender blades when little history survives.
    float bendPixels=length(deformation)*z*viewport.y/(.3*upAxis.w);
    // Broaden the reconstruction of subpixel geometry, including sky
    // samples in the gaps. Keep the close foreground and water separate.
    float distant=pond?0:1-smoothstep(.15/46.,.15/17.,z);
    float kernel=lerp(4.85,2.85,max(distant,smoothstep(2,12,bendPixels)));
    // Separate the Gaussian to avoid evaluating nine exponentials.
    float3 dx=shift.x+float3(-1,0,1),dy=shift.y+float3(-1,0,1);
    float3 wx=exp2(-kernel*dx*dx),wy=exp2(-kernel*dy*dy);
    [unroll]for(int y=-1;y<=1;y++)[unroll]for(int x=-1;x<=1;x++){
        float w=wx[x+1]*wy[y+1];
        float3 c=sceneColour.Load(int3(clamp(pixel+int2(x,y),0,int2(viewport.xy)-1),0)).rgb;
        total+=w*c;weight+=w;
        lo=min(lo,c);hi=max(hi,c);
        mean+=c;second+=c*c;
    }
    float3 current=total/weight;
    mean/=9;
    float3 extent=1.52*sqrt(max(0,second/9-mean*mean));
    lo=max(lo,min(mean-extent,current));
    hi=min(hi,max(mean+extent,current));

    float3 old=historyColour(pos);
    float4 depths=historyDepths(pos);
    float expected=depth/forward;
    // The history stores the water plane even when its colour follows
    // the reflected object. Test the old ray against that same plane.
    if(pond)expected=.15*prior.y/(forward*max(.001,camera.z-eyeStep.y));
    float4 error=abs(depths-expected)/max(abs(expected),.00001);
    float closest=min(min(error.x,error.y),min(error.z,error.w));
    float confidence=1-smoothstep(.025,.12,closest);
    float3 clamped=clamp(old.rgb,lo,hi);
    float change=length(old.rgb-clamped)/max(.015,length(current)+length(clamped));
    float speed=length((uv-pos)*viewport.xy);
    // Retain partial coverage on thin silhouettes during rotation, but
    // discard mismatched layers during translation and limit wave trails.
    float parallax=length(stepToOld)*z*viewport.y/(.3*upAxis.w);
    float edge=lerp(.72,.94,distant)*(1-smoothstep(.08,1.6,parallax));
    // If every tap belongs to an opaque foreground layer, a moving
    // silhouette has uncovered this pixel even when the camera stood still.
    // Distant branch and sky edges need subpixel coverage. Reserve
    // strict rejection for the layer directly behind a nearby occluder.
    if(expected>0&&all(depths>max(.15/12.,expected*1.12+.00001)))edge=0;
    float keep=jitter.w*lerp(edge,1,confidence)*(1-.84*smoothstep(.08,.62,change));
    [branch]if(shaft.w>0&&depth>0&&confidence>.01&&all(error<.12)){
        // Repeated geometry can have matching depth but different normals.
        // Reject rotated faces while retaining coverage on thin leaves.
        uint a=contactSurface.Load(int3(pixel,0));
        int2 q=min(int2(pos*viewport.xy),int2(viewport.xy)-1);
        uint b=oldSurface.Load(int3(q,0));
        float agreement=dot(contactNormal(a),contactNormal(b));
        float limit=smoothstep(.35,.82,agreement);
        if((a|b)&0x80000000u)limit=lerp(.68,1.,limit);
        // Fall back to coverage filtering for subpixel distant surfaces.
        keep*=lerp(1.,limit,confidence*smoothstep(.15/30.,.15/10.,depth));
    }
    keep*=1-.54*smoothstep(10,65,speed);
    if(pond){
        // Plane motion is reliable for a pure turn. Under translation
        // reflected geometry can have different parallax from the water.
        float stable=(1-smoothstep(.25,12,parallax))*confidence;
        keep=min(keep,lerp(.48,.78,stable));
    }
    return float4(lerp(current,clamped,keep),depth);
}
// A single 32x32 stratified log-luminance meter. Trim the brightest 4%
// and darkest 8% by population so a small opening cannot drive adaptation.
RWTexture2D<float> adaptEV:register(u7);
Texture2D<float> eyeEV:register(t17);
groupshared uint luminanceBins[128];
[numthreads(16,16,1)]
void adaptCS(uint3 cell:SV_GroupThreadID,uint i:SV_GroupIndex){
    uint w,h;
    w=uint(viewport.x);h=uint(viewport.y);
    if(i<128)luminanceBins[i]=0;
    GroupMemoryBarrierWithGroupSync();
    [unroll]for(uint k=0;k<4;k++){
        float2 uv=(cell.xy*2+float2(k&1,k>>1)+.5)/32;
        float3 rgb=sceneColour.Load(int3(int2(uv*float2(w,h)),0)).rgb;
        float ev=log2(max(dot(rgb,float3(.2126,.7152,.0722)),.001));
        uint bin=uint(clamp((ev+10)*8,0,127));
        InterlockedAdd(luminanceBins[bin],1);
    }
    GroupMemoryBarrierWithGroupSync();
    if(i==0){
        int count=0;
        float total=0;
        [loop]for(int b=0;b<128;b++){
            int end=count+int(luminanceBins[b]);
            int weight=max(0,min(end,983)-max(count,82));
            total+=weight*((b+.5)/8-10);
            count=end;
        }
        float target=clamp(log2(.075)-total/901,-1.5,1.5);
        float previous=adaptEV[uint2(0,0)];
        float rate=target<previous?3.2:.92;
        adaptEV[uint2(0,0)]=lerp(previous,target,1-exp(-rate*clockAir.x));
    }
}
// Apply one exposure after transparent particles. Compress by peak RGB
// to keep the hue of the bright sky throughout the shoulder.
float3 filmic(float3 c){
    float lum=max(1e-6,dot(c,float3(.2126,.7152,.0722)));
    c=max(0,lerp(lum.xxx,c,grade.z))*pow(lum/.18,grade.y-1);
    float peak=max(c.r,max(c.g,c.b));
    const float knee=.34;
    float excess=max(0,peak-knee);
    float mapped=knee+(1-knee)*excess/(1-knee+excess);
    return c*min(1,mapped/max(peak,1e-6));
}
// Film lens. Resolve the actual water plane in front of the submerged
// terrain, keep the subject sharp and reject nearer silhouettes in far blur.
float focusDepth(float2 uv){
    int2 p=clamp(int2(uv*viewport.xy),0,int2(viewport.xy)-1);
    float z=sceneZ.Load(int3(p,0));
    float depth=.15/max(z,1e-7);
    float dy=forwardAxis.y+upAxis.w*upAxis.y*(1-2*uv.y+jitter.y)
        +rightAxis.w*rightAxis.y*(2*uv.x-1+jitter.x);
    if(z>0&&camera.z>0&&dy<0)depth=min(depth,camera.z/-dy);
    return depth;
}
// Reciprocal metres, blur radius, candidate and dwell time. Keep the
// entire focus loop on the GPU, including water and alpha-tested geometry.
RWTexture2D<float> nextLens:register(u6);
Texture2D<float> liveLens:register(t41);
groupshared float centreDepth[25];
[numthreads(5,5,1)]
void autofocusCS(uint3 cell:SV_GroupThreadID,uint i:SV_GroupIndex){
    float2 uv=.5+(float2(cell.xy)-2)*.006*viewport.y/viewport.xy;
    float d=focusDepth(uv);
#ifdef GRE_R4_LENS
    if(viewmodel(uv))d=4000;
#endif
    centreDepth[i]=d;
    GroupMemoryBarrierWithGroupSync();
    // Rank ties by lane so exactly one thread owns the median.
    uint rank=0,support=0;
    [unroll]for(uint j=0;j<25;j++){
        float other=centreDepth[j];
        rank+=other<d||(other==d&&j<i)?1:0;
        support+=abs(other-d)<.12*d?1:0;
    }
    if(rank!=12)return;
    float4 state;
    [unroll]for(uint k=0;k<4;k++)state[k]=nextLens[uint2(k,0)];
    float dt=clockAir.x;
    // A few moving twigs cannot keep pulling focus across the frame.
    // A narrow field of view should also let the player inspect props
    // across a flooded bay. Use the live lens, including the zoom ramp.
#ifdef GRE_R4_LENS
    bool inspect=focusMode.x==1;
    bool cinema=focusMode.x==2;
    float range=cinema?7.5:inspect?3.8:2.2;
    float dwell=cinema?.075:inspect?.12:.18;
    float motion=cinema?0:focusMode.z;
    float aim=cinema?0:focusMode.y;
    float target=d<range&&d>.12&&support>=13&&motion<.95&&aim<.3?rcp(max(.22,d)):0;
#else
    float zoom=marsh.x<0?1-smoothstep(.39,.66,upAxis.w):0;
    float range=marsh.x<0?7.5+4*zoom:5.2;
    float target=d<range&&support>=10?rcp(max(.22,d)):0;
    float dwell=.06;
#endif
    float tolerance=max(.028,.17*target);
    if(abs(target-state.z)>tolerance)state.w=0;
    state.z=target;
    state.w=min(1,state.w+dt);
#ifdef GRE_R4_LENS
    if(motion>.2||aim>.05)state.y*=exp(-22*dt*max(motion,aim));
    if(state.w<dwell&&state.x>0&&target>0&&abs(target-state.x)>.25*state.x)state.y*=exp(-12*dt);
#endif
    if(state.w>=(target>0?dwell:.095)){
        // Keep the same subject detection and dwell time for slow camera moves.
        float drive=dt*saturate(-optics.y);
#ifdef GRE_R4_LENS
        float strength=target>0?(1-smoothstep(cinema?3.8:inspect?1.2:.72,range,d))*(1-motion)*(1-aim):0;
#else
        float strength=target>0?1-smoothstep(marsh.x<0?3.8+3.2*zoom:2.4,range,d):0;
#endif
        if(target>0){
            if(state.y<.1)state.x=target;
            else if(abs(state.x-target)>.012*target)
                state.x=lerp(state.x,target,1-exp(-18*drive));
        }
        // Keep the last plane while opening back out to a wide view.
#ifdef GRE_R4_LENS
        float maxRadius=min(optics.z,cinema?20:inspect?13:7)*viewport.y/1440.;
#else
        float maxRadius=clamp((marsh.x<0?16+6*zoom:13)*viewport.y/1440.,5,22);
#endif
        state.y=lerp(state.y,strength*maxRadius,1-exp(-12*drive));
        if(state.y<.1&&strength==0)state.xy=0;
    }
    [unroll]for(uint channel=0;channel<4;channel++)nextLens[uint2(channel,0)]=state[channel];
}
float2 lensSettings(){
    if(optics.y>=0)return optics.xy;
    float2 live=float2(liveLens.Load(int3(0,0,0)),liveLens.Load(int3(1,0,0)));
    return float2(rcp(max(.01,live.x)),live.y);
}
float signedBlur(float d){
    float2 lens=lensSettings();
    float relative=1-lens.x/max(.05,d);
    float tolerance=optics.y<0?.09:.045;
#ifdef GRE_R4_LENS
    if(optics.y<0&&focusMode.x==0)tolerance=.18;
    lens.y*=focusMode.x==2?1:1-smoothstep(.04,.65,focusMode.y);
    return sign(relative)*min(min(24,lens.y),max(0,abs(relative)-tolerance)*lens.y);
#else
    return sign(relative)*min(24,max(0,abs(relative)-tolerance)*lens.y);
#endif
}
// Reuse the mirror after water composition. The half-size RGB taps cover
// the gaps between aperture samples. Alpha is signed circle of confusion.
float4 lensPrefilterPS(Sky input):SV_Target{
    if(lensSettings().y<.01)return 0;
    float2 uv=input.clip.xy*2/viewport.xy;
#ifdef GRE_R4_LENS
    if(viewmodel(uv))return float4(sceneColour.SampleLevel(frameFilter,frameUV(uv),0).rgb,0);
#endif
    return float4(sceneColour.SampleLevel(frameFilter,frameUV(uv),0).rgb,signedBlur(focusDepth(uv)));
}
float4 lensPS(Sky input):SV_Target{
    float2 uv=input.clip.xy/viewport.xy;
    float3 c=sceneColour.Load(int3(int2(input.clip.xy),0)).rgb;
    if(lensSettings().y<.01)return float4(c,1);
#ifdef GRE_R4_LENS
    if(viewmodel(uv))return float4(c,1);
#endif
    float coc=signedBlur(focusDepth(uv)),radius=abs(coc);
    [branch]if(radius<.55)return float4(c,1);
    float3 sum=c;
    float weight=1;
    const int taps=optics.y<0?18:48;
    [loop]for(int i=0;i<taps;++i){
        float a=i*2.399963;
        float distance=sqrt((i+.5)/taps)*radius;
        float2 tap=uv+float2(cos(a),sin(a))*distance/viewport.xy;
        float4 source=mirrorColour.SampleLevel(frameFilter,halfUV(tap),0);
        // A nearer, sharp silhouette must not smear onto a distant layer.
        float w=coc>0?smoothstep(.05,.95,source.a/max(1,distance)):1;
        sum+=source.rgb*w;
        weight+=w;
    }
    return float4(lerp(c,sum/weight,smoothstep(.55,2,radius)),1);
}
// Scatter a small share of the strongest HDR emitters into the optical
// halo. Work after occlusion and fog, before TAA, focus and tone mapping.
float4 extractGlarePS(Sky input):SV_Target{
    float2 centre=input.clip.xy*4;
    float3 sum=0;
    [unroll]for(int y=-1;y<=1;y+=2)[unroll]for(int x=-1;x<=1;x+=2){
        float3 c=sceneColour.SampleLevel(frameFilter,frameUV((centre+float2(x,y))/viewport.xy),0).rgb;
        float peak=max(c.r,max(c.g,c.b));
        float3 chroma=c/max(.001,peak);
        // A white-hot centre is surrounded by a saturated gas envelope.
        float3 hue=chroma*chroma;
        // Retain the tint of a saturated shoulder around a pale core.
        hue*=lerp(1,chroma,saturate(2*(1-min(chroma.r,min(chroma.g,chroma.b)))));
        sum+=hue*(max(0,peak-.82)/(1+.073*peak));
    }
    return float4(sum*.25,1);
}
float3 glareTap(float2 p,float scale){
    float2 uv=clamp(p,.5,ceil(viewport.xy*.25)-.5)*scale/frame.xy;
    return sceneColour.SampleLevel(frameFilter,uv,0).rgb;
}
float4 spreadGlare(float2 p,float2 dir,float scale){
    float3 c=glareTap(p,scale)*.16;
    [unroll]for(int i=1;i<=6;i++){
        float x=i*1.55-.52;
        float weight=.132*exp(-x*x*.045)+.011;
        c+=(glareTap(p+dir*x,scale)+glareTap(p-dir*x,scale))*weight;
    }
    return float4(c,1);
}
float4 spreadGlareXPS(Sky input):SV_Target{return spreadGlare(input.clip.xy,float2(1,0),2);}
float4 spreadGlareYPS(Sky input):SV_Target{return spreadGlare(input.clip.xy,float2(0,1),1);}
float4 resolveGlarePS(Sky input):SV_Target{
    float2 p=input.clip.xy*.25;
    float3 blur=glareTap(p,2);
    float3 broad=glareTap(p+float2(4,0),2)+glareTap(p-float2(4,0),2)+
        glareTap(p+float2(0,4),2)+glareTap(p-float2(0,4),2);
    return float4((blur*.39+broad*.025)*grade.w,0);
}
Texture3D<float4> displayLut:register(t38);
float4 developPS(Sky input):SV_Target{
    float2 texel=1/viewport.xy;
    float2 uv=input.clip.xy/displaySize();
    int2 sourcePixel=int2(uv*viewport.xy);
    float3 c=all(displaySize()==viewport.xy)?sceneColour.Load(int3(sourcePixel,0)).rgb:
        sceneColour.SampleLevel(frameFilter,frameUV(uv),0).rgb;
    // Diagnostic only, after history and metering. Show physical plant
    // displacement per frame, independent of eye translation and jitter.
    [branch]if(eyeStep.w>1){
        uint packed=plantMotion.Load(int3(sourcePixel,0));
        float amount=length(unpackPlantMotion(packed));
        float intensity=amount/(amount+.005);
        float luma=dot(c,float3(.2126,.7152,.0722));
        float3 base=(.026+.34*sqrt(saturate(luma))).xxx;
        float3 colour=(packed>>30)==3?float3(.48,.62,1):(packed>>30)==1?float3(.28,1,.79):float3(1,.64,.17);
        return float4(lerp(base,colour,sqrt(intensity)),1);
    }
    // After the depth-aware resolve, isolate single-pixel outliers on
    // subpixel branches. Keep continuous silhouettes and bright highlights.
    if(climate.w>=2){
        float3 north=sceneColour.SampleLevel(frameFilter,frameUV(uv-float2(0,texel.y)),0).rgb;
        float3 south=sceneColour.SampleLevel(frameFilter,frameUV(uv+float2(0,texel.y)),0).rgb;
        float3 east=sceneColour.SampleLevel(frameFilter,frameUV(uv+float2(texel.x,0)),0).rgb;
        float3 west=sceneColour.SampleLevel(frameFilter,frameUV(uv-float2(texel.x,0)),0).rgb;
        float3 low=min(min(north,south),min(east,west));
        float3 high=max(max(north,south),max(east,west));
        if(jitter.z>0){
            // Restore local contrast only in the displayed frame. Never feed
            // sharpening back into history or create an outline in flat mist.
            float3 detail=c-(north+south+east+west)*.25;
            float3 limit=min(.22*c,.36*(high-low));
            c+=clamp(detail*.66,-limit,limit);
        }else{
            float3 median=clamp(c,low,high);
            float3 dif=abs(c-median);
            float strength=smoothstep(.08,.56,length(dif)/max(.035,length(high)));
            c=lerp(c,median,.74*strength*(1-smoothstep(.32,.76,max(c.r,max(c.g,c.b)))));
        }
    }
    if(grade.w>0){
        float3 bloom=0;
        [unroll]for(int i=0;i<8;i++){
            float a=i*2.39996;
            float2 shift=float2(cos(a),sin(a))*(1.5+i*1.36);
            float3 sampleRgb=sceneColour.SampleLevel(frameFilter,frameUV(uv+texel*shift),0).rgb;
            float energy=dot(sampleRgb,float3(.2126,.7152,.0722));
            bloom+=sampleRgb*saturate(1-.53/max(energy,.001));
        }
        c+=grade.w*bloom*.125;
    }
    float2 edge=uv-.5;
    c*=grade.x*exp2(eyeEV.Load(int3(0,0,0)))*(1-.45*water.y*dot(edge,edge));
    // Split tone only in the Marsh exhibit. The luminance masks are
    // evaluated before the shoulder so the bulb keeps its amber core.
    if(marsh.x>0){
        float luma=dot(c,float3(.2126,.7152,.0722));
        float shade=1-smoothstep(.01,.124,luma);
        float day=cycle.x*(1-.56*cycle.y);
        c*=lerp(float3(1,1,1),float3(1.055,.98,1.12),day*shade);
        c+=float3(.0013,.00075,.0020)*shade*day;
    }
    if(marsh.x<0){
        c*=1-.8*dot(edge,edge);
        float lum=dot(c,float3(.2126,.7152,.0722));
        c=lerp(c,lum.xxx,.26*smoothstep(.32,1.7,lum));
    }
    float3 rgb=displayRGB(filmic(c));
    [branch]if(simulation.w>0&&simulation.z>=2){
        float3 p=(saturate(rgb)*(simulation.z-1)+.5)/simulation.z;
        rgb=saturate(rgb+displayLut.SampleLevel(frameFilter,p,0).rgb*simulation.w);
    }
    return float4(rgb,1);
}
#ifdef GAMMA_NATIVE_DEVELOP
// One group per hardware tile. Read a one-pixel halo so thin silhouettes
// and contrasting neighbours across a tile boundary remain full rate.
RWTexture2D<uint> nativeRates:register(u6);
groupshared uint zMin,zMax,protect;
groupshared uint3 cMin,cMax;
[numthreads(8,8,1)]
void rateCS(uint2 tile:SV_GroupID,uint2 local:SV_GroupThreadID,uint lane:SV_GroupIndex){
    if(!lane){zMin=0xffffffffu;cMin=0xffffffffu;zMax=protect=0;cMax=0;}
    GroupMemoryBarrierWithGroupSync();
    for(uint y=local.y;y<GAMMA_TILE+2;y+=8)
    for(uint x=local.x;x<GAMMA_TILE+2;x+=8){
        int2 p=int2(tile*GAMMA_TILE+uint2(x,y))-1;
        if(any(p<0)||any(p>=int2(viewport.xy))){InterlockedOr(protect,1);continue;}
        float z=sceneZ.Load(int3(p,0));
        uint surface=contactSurface.Load(int3(p,0));
        uint motion=plantMotion.Load(int3(p,0));
        float2 coord=(float2(p)+.5)/viewport.xy*float2(2,-2)+float2(-1,1)+jitter.xy;
        float height=camera.z+(.15/max(z,1e-7))*(forwardAxis.y+
            rightAxis.y*rightAxis.w*coord.x+upAxis.y*upAxis.w*coord.y);
        if(z<=0||z>.15/32||height<=.12||motion!=0||(surface&0x80000000u)!=0){
            InterlockedOr(protect,1);continue;
        }
#ifdef GAMMA_RATE_LENS
        // Only the defocused background can share aperture taps.
        if(signedBlur(.15/z)<2){InterlockedOr(protect,1);continue;}
#endif
        float3 rgb=max(0,sceneColour.Load(int3(p,0)).rgb);
        uint3 components=asuint(rgb);
        InterlockedMin(zMin,asuint(z));InterlockedMax(zMax,asuint(z));
        InterlockedMin(cMin.x,components.x);InterlockedMax(cMax.x,components.x);
        InterlockedMin(cMin.y,components.y);InterlockedMax(cMax.y,components.y);
        InterlockedMin(cMin.z,components.z);InterlockedMax(cMax.z,components.z);
    }
    GroupMemoryBarrierWithGroupSync();
    if(!lane)nativeRates[tile]=!protect&&asfloat(zMax)<=1.04*asfloat(zMin)&&
        all(asfloat(cMax)-asfloat(cMin)<.003+.04*asfloat(cMin))?5:0;
}
#endif
