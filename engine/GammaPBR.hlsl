// GRM2 opaque surfaces. Albedo and emission SRVs decode sRGB; other maps are linear.
Texture2D<float4> baseOcclusion : register(t7);
Texture2D<float4> normalSurface : register(t8);
Texture2D<float4> radianceMap : register(t9);
SamplerState tiled : register(s1);
cbuffer Surface : register(b1) {
    float4 factors; // roughness, metallic, ready, resident top mip
    float4 emission;
    float4 averageColour;
    float4 response; // wind, canopy, porous, grass
    float4 farFactors; // tail roughness, tail metalness, luminous tube, reserved
};
void detailClip(float2 position,uint packed){
    if((packed&0x6000u)==0)return;
    bool farPixel=detailRank(uint2(position))<(packed>>26);
    if(farPixel!=((packed&0x4000u)!=0))discard;
}
struct SurfacePixel {
    float4 clip:SV_Position;
    float3 delta:TEXCOORD0;
    float3 normal:TEXCOORD1;
    float3 albedo:COLOR;
    float2 uv:TEXCOORD2;
    float3 rest:TEXCOORD3;
    float3 motion:TEXCOORD4;
    nointerpolation uint lodBits:TEXCOORD5;
};
SurfacePixel mappedVS(Building v,float2 uv:TEXCOORD){
    SurfacePixel o;
    o.delta=v.position-camera.xzy;
    o.clip=project(o.delta);
    o.normal=v.normal.xyz*2-1;
    o.albedo=v.color.rgb;
    o.rest=v.position;
    o.motion=0;
    o.lodBits=0;
    o.uv=uv;
    return o;
}
float3 mappedNormal(float3 normal,float3 dx,float3 dy,float2 a,float2 b,float2 xy){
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
#include "GammaSpecular.hlsl"
// When several microfacet directions fall inside one pixel, broaden a
// cosine-power highlight and lower its peak by its change in solid angle.
float filteredHighlight(float cosine,float power,float variance){
    float filtered=power/(1+power*variance);
    return pow(saturate(cosine),filtered)*((filtered+1)/(power+1));
}
// Reproject a wet receiver into the reflected geometry that is already
// available for water. Fade to the sky and local diffuse probe as confidence
// drops near screen edges, high steps and grazing depth discontinuities.
float3 wetEnvironment(float3 env,float3 bounce,float3 p,float3 ray,float film,float rough,float up){
    float h=p.y+camera.z;
    if(viewport.w>0||viewport.z!=0||climate.w<3||film<.02||h<0||h>.9||up<.65||ray.y<=0)return env;
    float3 mirrored=p-float3(0,2*h,0);
    float3 dir=ray*float3(1,-1,1);
    float4 start=mirrorProject(mirrored);
    if(start.w<.16)return env;
    float2 uv=start.xy/start.w*float2(.5,-.5)+.5;
    float slope=mirrorSlope(dir);
    float travel=0;
    [unroll]for(int stepIndex=0;stepIndex<2;stepIndex++){
        float depth=mirrorZ.SampleLevel(frameFilter,halfUV(uv),0);
        travel=(.15/max(depth,1e-6)-start.w)/max(.08,slope);
        float4 hit=mirrorProject(mirrored+dir*clamp(travel,0,32));
        uv=hit.xy/max(.15,hit.w)*float2(.5,-.5)+.5;
    }
    float2 edge=min(uv,1-uv);
    float visible=smoothstep(.002,.10,min(edge.x,edge.y))*smoothstep(.08,.4,slope);
    visible*=smoothstep(.03,.46,travel)*(1-smoothstep(18,32,travel));
    float4 colour=mirrorColour.SampleLevel(frameFilter,halfUV(uv),0);
    float depth=mirrorZ.SampleLevel(frameFilter,halfUV(uv),0);
    float error=abs((start.w+travel*slope)*depth-.15);
    visible*=1-smoothstep(.008,.055,error);
    float3 fallback=env+.42*bounce;
    float3 reflection=colour.rgb+fallback*(1-colour.a);
    float coverage=film*(1-rough)*smoothstep(.65,.96,up)*(1-smoothstep(.32,.9,h));
    return lerp(env,lerp(fallback,reflection,visible),coverage);
}
// The far bank contributes a small, blurred footprint to the water.
// Skip normal reconstruction, PCSS and wet microdetail there. The two
// materials use the same alpha test, world lighting and cloud shadow.
float3 bankLighting(SurfacePixel p,float3 albedo,float3 glow,float3 n,bool thin,float ao,float waterLoad){
    float3 uvz=sunProjection(p.delta,false);
    float shadow=focus.w>0?canopyZ.SampleCmpLevelZero(shadowFilter,uvz.xy*float2(.5,-.5)+.5,uvz.z+.00028):1;
    float diffuse=thin?.24+.76*abs(dot(n,sun)):saturate(dot(n,sun));
    float3 direct=sunlight()*cloudTransmission(p.delta)*shadow*diffuse;
    float3 sky=solar.w*float3(.46,.56,.69)*(.59+.41*n.y);
    float3 local=lampDiffuse(p.delta,n,thin);
    float metal=thin?0:saturate(farFactors.y);
    float moisture=waterLoad*(thin?(factors.z>1.5?.3:1)*(.56+.44*abs(n.y)):
        lerp(.28,1,smoothstep(.24,.9,n.y)));
    float3 base=albedo*(1-.26*moisture*(1-metal));
    // Integrate unresolved metal highlights as a broad tinted sky lobe.
    // AO belongs to indirect light only. A cutout's alpha is coverage.
    float3 diffuseLight=(sky*ao+direct*(thin?1:1.25)+local)*(1-metal);
    float3 conductor=metal*(sky*ao*(1-.55*farFactors.x)+.22*(direct+local));
    return (diffuseLight+conductor)*base+glow;
}
// SV_Position.w is reciprocal view depth in both raster passes. Use
// the projected world footprint so zoom brings texture detail back.
float materialFootprint(float invDepth){
    return (viewport.w>0?4:2)*upAxis.w/(viewport.y*max(invDepth,1e-6));
}
float4 filteredBase(float2 uv,float invDepth){
    // Leave UV scale and anisotropy to the sampler. A smaller bias for
    // coverage-preserving mips keeps fine branches in both depth passes.
    float bias=smoothstep(.012,.046,materialFootprint(invDepth))*(factors.z>1.5?.43:.78);
    return baseOcclusion.SampleBias(tiled,uv,bias);
}
#ifdef GAMMA_DXR_CONTACT
Texture2D<float> rayContactDepth:register(t46);
int rayLampBlocker(float3 position){
    float hit=-rayContactDepth.Load(int3(position.xy,0));
    // Negative entries carry the lamp index and half the reverse depth.
    if(hit<1||abs(frac(hit)*2-position.z)>=position.z*.0002)return -1;
    return int(hit)-1;
}
float applyRayContact(float visibility,float3 position,float3 delta){
    // The mask stores the receiver's reverse depth, zero for a miss.
    if(position.z>.15/26){
        float hit=rayContactDepth.Load(int3(position.xy,0));
        if(abs(hit-position.z)<position.z*.0002)
            return min(visibility,lerp(.045,1,smoothstep(18,26,length(delta))));
    }
    return visibility;
}
#endif
float4 mappedPS(SurfacePixel p,out uint motion:SV_Target1,out uint surface:SV_Target2):SV_Target0{
    surface=0;
    motion=any(abs(p.motion)>2)?0xc0000000u:packPlantMotion(p.motion,response.w>0?1u:(response.x>0||response.y>0)?2u:3u);
    detailClip(p.clip.xy,p.lodBits);
    if(viewport.w>0)clip(camera.z+p.delta.y-.025);
    float2 uv=float2(p.uv.x,1-p.uv.y);
    float4 base=averageColour,packed=float4(.5,.5,1,1);
    float3 glow=emission.rgb;
    if(factors.z>0){
        base=filteredBase(uv,p.clip.w);
        if(emission.w>0)glow*=radianceMap.Sample(tiled,uv).rgb;
    }
    float3 albedo=p.albedo*base.rgb;
    bool cutout=factors.z>1.5;
    if(factors.z<0)discard;
    if(cutout)clip(base.a-.38);
    float3 geometric=normalize(p.normal);
    // The luminous column is narrower than the glass envelope. Resolve
    // its bright centre from the smooth cylindrical normal. Average it
    // over the pixel footprint when the tube is only a few pixels wide.
    [branch]if(farFactors.z>0){
        float3 sight=p.delta;
        if(viewport.w>0)sight.y+=2*camera.z;
        float facing=abs(dot(geometric,normalize(sight)));
        float core=pow(saturate(facing),14);
        float aa=smoothstep(.13,.8,length(fwidth(geometric)));
        core=lerp(core,.32,aa);
        float peak=max(glow.r,max(glow.g,glow.b));
        glow=glow*(.13+.78*facing)+core*(.74*peak+.26*glow);
    }
    bool thinSurface=cutout||response.x>0;
    float3 eyeRay=p.delta;
    if(viewport.w>0)eyeRay.y+=2*camera.z;
    float range2=dot(eyeRay,eyeRay);
    // Keep full contact data through the 32 m GTAO radius. Limit
    // the band paying for both shaders and restore detail on zoom.
    float zoom=saturate((.66-upAxis.w)*4);
    float cheap=viewport.w>0?smoothstep(8*8,13*13,range2):
        smoothstep(24*24,lerp(32*32,40*40,zoom),range2);
#ifndef GAMMA_VAULT
    if(simulation.y>1&&thinSurface)
        cheap=max(cheap,smoothstep(6*6,13*13,range2)*(1-zoom));
#endif
    if(viewport.z!=0||forwardAxis.w>0||(marsh.x>0&&any(emission.rgb>0)))cheap=0;
    float3 farLight=0;
    // Evaluate gradients before the divergent return. Distant geometry and
    // clipped transparent texels do not fetch roughness/normal textures.
    float2 du=ddx(p.uv),dv=ddy(p.uv);
    float2 uvDx=du*float2(1,-1),uvDy=dv*float2(1,-1);
    float2 footprintUV=abs(du)+abs(dv);
    float3 dpDx=ddx(p.delta),dpDy=ddy(p.delta);
    float3 restWidth=thinSurface?fwidth(p.rest):0;
    float plantWidth=max(restWidth.x,restWidth.z)+.5*restWidth.y;
    float occlusion=cutout?1:base.a;
    float waterLoad=localWetness(p.delta);
    [branch]if(cheap>0){
        float3 face=dot(geometric,eyeRay)>0?-geometric:geometric;
        farLight=bankLighting(p,albedo,glow,face,thinSurface,occlusion,waterLoad);
        if(cheap>=1)return float4(farLight,1);
    }
    [branch]if(factors.z>0)packed=normalSurface.SampleGrad(tiled,uv,uvDx,uvDy);
    float dryRough=clamp(factors.x*packed.b,.055,1);
    float metal=saturate(factors.y*packed.a);
    float2 reliefNormal=packed.rg*2-1;
    if(response.w>0&&response.z==0&&climate.w>=2){
        // A folded blade has a raised midrib and fine fibres along its length.
        // Fade the two scales independently before they become subpixel.
        float u=frac(p.uv.x)-.5;
        float rib=u*exp(-abs(u)*13)*7*(1-smoothstep(.05,.38,footprintUV.x));
        float fibres=sin(103*u+sin(7*p.uv.y))*.042*(1-smoothstep(.012,.058,footprintUV.x));
        reliefNormal.x+=rib+fibres;
    }
    float3 n=mappedNormal(geometric,dpDx,dpDy,du,dv,reliefNormal);
    // The Marsh bulb follows the same dusk fade as its point light.
    if(marsh.x<0&&glow.g>3.5&&camera.y+p.delta.z< -760)glow*=marsh.z;
    if(marsh.x>0&&any(glow>0)){
        float bulb=cycle.z>0?saturate(lampRGB[0].w):0;
        float centre=abs(dot(geometric,normalize(eyeRay)));
        glow*=bulb*(.22+1.32*centre*centre);
        albedo=float3(.36,.31,.24);
    }
    // Horizon submits both sides. Orient opaque back faces as a unit, so a
    // flipped microfacet cannot light the underside of a rough surface.
    if(thinSurface){
        if(dot(n,eyeRay)>0)n=-n;
    }else if(dot(geometric,eyeRay)>0){
        geometric=-geometric;
        n=-n;
    }
    // A normal map describes microrelief, not a surface that holds a puddle.
    // Water darkens a draining surface without polishing away its roughness.
    float catchment=smoothstep(.24,.9,geometric.y);
    float moisture=waterLoad*lerp(.28,1,catchment);
    float film=moisture*catchment;
    if(thinSurface){
        // Sample the undeformed plant, so streaks of water follow the blade.
        // Very rough fibres (seed heads, woody twigs) retain a matte finish.
        float2 grain=p.rest.xz*13+float2(p.rest.y*4,-p.rest.y*6);
        float streak=lerp(noise(grain),.5,smoothstep(.28,.95,13*plantWidth));
        float retention=1-smoothstep(.77,.98,dryRough);
        moisture=waterLoad*(cutout?.3:1)*(.56+.44*abs(geometric.y));
        film=cutout?0:waterLoad*retention*smoothstep(.22,.79,streak);
        if(response.w>0&&response.z>0){
            // Matte seed fibres have a broad backlit rim instead of a wet coat.
            float tuft=1-smoothstep(.035,.16,max(footprintUV.x,footprintUV.y));
            albedo*=1+.24*(streak-.5)*tuft;
        }
        if(response.x>0)albedo*=.85+.25*streak;
    }
    // Absorbent surfaces darken but do not develop a glossy water layer.
    if(response.z>0)film=0;
    if(!thinSurface&&climate.w>=2){
        // Rough, sheltered pores absorb moisture before a continuous
        // specular film forms. Keep detail in the substrate as it dries.
        float capacity=(1-metal)*saturate(.7*dryRough+.3*(1-occlusion));
        film*=smoothstep(.03,.36+.51*capacity,waterLoad);
        float3 fine=normalize(lerp(geometric,n,1.18-.34*film));
        n=normalize(lerp(n,fine,1-smoothstep(3,11,length(eyeRay))));
    }
    float rough=lerp(dryRough,min(dryRough,thinSurface?.39:.24),film);
#ifdef GAMMA_VAULT
    float3 wp=camera.xzy+p.delta;
    float puddle=0;
    if(!any(glow>0)){
        float2 ground=wp.xz;
        float2 wall=float2(dot(ground,float2(1,1)),wp.y);
        float runs=noise(wall*float2(6,.34)+noise(wall*.87));
        float grit=noise(ground*2.12+.22*noise(ground*9));
        float footing=1-smoothstep(.12,.73,wp.y);
        float blotch=smoothstep(.36,.62,.48*noise(ground*.63)+.52*grit);
        float stain=lerp(.26*smoothstep(.3,.82,runs)+.31*footing,.4*blotch,catchment);
        albedo*=lerp(float3(1,1,1),float3(.17,.24,.18),stain);
        puddle=footing*catchment*blotch;
        film=max(film,puddle);
        n=normalize(lerp(n,geometric,puddle*.85));
        rough=lerp(rough,.117,puddle);
    }
#endif
    int mode=int(viewport.z);
    if(mode==14)return float4(waterLoad,film,rough,1);
    if(mode==1)return float4(displayRGB(albedo),1);
    if(mode==2)return float4(n*.5+.5,1);
    if(mode==3)return float4(rough.xxx,1);
    if(mode==4)return float4(metal.xxx,1);
    if(mode==5)return float4(occlusion.xxx,1);
    if(mode==6)return float4(displayRGB(glow),1);
    if(mode==7)return float4(factors.w<0?float3(.25,.25,.25):
        lerp(float3(.16,.93,.58),float3(.96,.21,.08),saturate(factors.w/5)),1);
    float visibleSun=focus.w>0?surfaceSun(p.delta,geometric):1;
#ifdef GAMMA_DXR_CONTACT
    if(viewport.w==0)visibleSun=applyRayContact(visibleSun,p.clip.xyz,p.delta);
#endif
    if(mode==8)return float4(visibleSun.xxx,1);
    albedo*=1-(.26*moisture+(thinSurface?.27*film:0))*(1-metal);
    bool clay=mode<0&&!cutout;
    if(clay){
        albedo=.18;rough=1;metal=0;film=0;glow=0;occlusion=1;
        n=dot(geometric,eyeRay)>0?-geometric:geometric;
    }

    float dist=max(.001,length(eyeRay));
    float3 v=-eyeRay/dist,l=normalize(sun);
    bool tree=response.y>0;
    float access=skyAccess(p.delta,tree?geometric.xz:float2(0,0));
    float3 side=thinSurface?n:normalize(geometric*.52+n*.48);
    float3 bounce=probeBounce(p.delta,side,access);
    float3 window=windowLight(p.delta,side,access,thinSurface)*(thinSurface?.32:tree?1.08:.36);
    if(tree&&!thinSurface)window*=lerp(.48,1,smoothstep(.04,1.05,p.rest.y));
    if(mode==10)return float4(displayRGB(window),1);
    if(mode==13)return float4(access.xxx,1);
    if(mode==12)return float4(displayRGB(8*bounce),1);
    if(thinSurface){
        float sunlit=visibleSun*cloudTransmission(p.delta);
        float wrap=.26+.74*abs(dot(n,l));
        float back=pow(saturate(dot(-v,l)),4);
        float3 diffuseEnv=float3(.47,.57,.73)*solar.w*lerp(.62,1,access)*(.85+.15*n.y);
        float3 irradiance=diffuseEnv+sunlight()*(wrap+.53*back)*sunlit;
        if(tree){
            // Keep the crown interior dark, with transmission at the edges.
            float through=saturate(dot(-n,l));
            diffuseEnv=solar.w*float3(.47,.57,.73)*access*(.72+.28*n.y);
            irradiance=diffuseEnv+sunlight()*sunlit*(.14+.86*saturate(dot(n,l))+.42*through+.68*back);
        }
        if(cutout){
            // Thin edges transmit more sunlight than the leaf centre. Average
            // the edge effect away once the fine silhouette is unresolved.
            float edge=1-smoothstep(.38,.94,base.a);
            float thickness=lerp(1,.54,edge*(1-smoothstep(.02,.14,max(footprintUV.x,footprintUV.y))));
            float3 absorb=tree?float3(.52,.73,1.34):float3(.74,.48,.98);
            irradiance+=sunlight()*sunlit*exp(-absorb*thickness)*saturate(dot(-n,l))*(.32+.67*back);
        }
        if(response.w>0&&response.z==0){
            // Sun through a blade favours the thinner edges. Average the
            // rib across its footprint as a blade narrows below a pixel.
            float across=abs(frac(p.uv.x)-.5)*2;
            float footprint=footprintUV.x;
            float rib=1-smoothstep(.04,.18+footprint,across);
            float thickness=lerp(1+.42*rib-.39*across*across,.94,smoothstep(.14,.75,footprint));
            float through=saturate(-dot(n,l));
            float3 trans=exp(-float3(.53,.42,.88)*thickness);
            irradiance+=sunlight()*sunlit*trans*through*(.46+1.34*back);
            float ground=lerp(1,.79+.23*saturate(p.rest.y),.84);
            irradiance*=ground;diffuseEnv*=ground;
        }
        float3 reflectedLight=0;
        if(!cutout){
            float height=saturate(p.rest.y);
            float3 tint=float3(1.07,1,.83)*(.36+.86*height);
            irradiance*=tint;diffuseEnv*=tint;
            // Keep transmission tinted by the plant. The wet lobe responds
            // only to visible light, with a narrower response on smooth films.
            float3 r=reflect(-v,n);
            float facing=saturate(dot(n,v));
            float power=lerp(12,106,(1-rough)*(1-rough));
            float3 fromSun=sunlight()*sunlit*pow(saturate(dot(r,l)),power);
            if(response.w>0&&response.z>0){
                float fringe=pow(1-facing,3)*(.16+.84*back);
                irradiance+=sunlight()*sunlit*fringe*1.32;
            }
            // A grazing wet blade catches the canopy gap along its
            // rolled edge. Keep the narrow highlight off the flat face.
            if(response.w>0&&response.z==0){
                float rim=pow(1-facing,3)*smoothstep(.015,.15,facing);
                float edge=smoothstep(.65,.99,abs(frac(p.uv.x)-.5)*2);
                float grainLight=lerp(noise(p.rest.xz*18+p.rest.y*6),.5,smoothstep(.28,.95,18*plantWidth));
                float gleam=waterLoad*height*(.42+.58*grainLight);
                edge=lerp(edge,.175,smoothstep(.14,.75,footprintUV.x));
                float3 edgeLight=window+sunlight()*sunlit*.31;
                reflectedLight+=edgeLight*gleam*rim*(.62+1.84*edge);
            }
            float3 fromSky=haze(r)*solar.w*access*smoothstep(.06,.64,r.y);
            float fresnel=.035+.23*pow(1-facing,4);
            reflectedLight+=(fromSun+fromSky*.65)*film*height*
                fresnel*smoothstep(0,.12,facing)*(1-.65*rough);
            // Only resolved beads receive a separate, light-dependent sparkle.
            if(climate.w>=2&&climate.y>.01&&response.z==0&&dist<9){
                float2 beadUV=p.uv*float2(1,34);
                float seed=random2(floor(beadUV));
                float2 q=frac(beadUV)-float2(.12+.76*seed,.28+.42*seed);
                float footprint=max(length(du*float2(1,34)),length(dv*float2(1,34)));
                float radius2=.11*.11;
                float area=radius2+.18*footprint*footprint;
                float drop=exp(-dot(q,q)*2/area)*radius2/area;
                float3 sparkle=sunlight()*sunlit*(.29+.76*back)+fromSky*.38;
                reflectedLight+=drop*step(.67,seed)*sparkle*film*height*2.1*(1-smoothstep(4,9,dist));
            }
        }
        float3 thin=(irradiance+bounce+window+lampDiffuse(p.delta,n,true))*albedo+reflectedLight+glow;
        if(forwardAxis.w>0)thin=displayRGB(thin);
        if(forwardAxis.w>0)thin=lerp(thin,float3(1,.32,.68),.48);
        return surfaceData(lerp(thin,farLight,cheap),geometric,p.delta,(diffuseEnv+bounce+window)*albedo,albedo,true,surface);
    }
#ifdef GAMMA_VAULT
    // The enclosed volume has no direct sky, cloud shadow, or solar lobe.
    // Retain the normal-mapped dielectric, local lamps and probe response.
    float nv=max(.001,saturate(dot(n,v)));
    float3 nx=ddx(n),ny=ddy(n);
    float variance=climate.w>=2?min(.055,.12*(dot(nx,nx)+dot(ny,ny))):0;
    float3 direct=0;
    float3 ambient=solar.w*float3(.46,.56,.69)*(.59+.41*n.y);
    float3 diffuseSky=ambient*albedo*(1-metal);
    float3 reflected=reflect(-v,n);
    float3 f0=lerp(.04,albedo,metal);
    float3 skyF=f0+(max(f0,1-rough)-f0)*pow(1-nv,5);
    float horizon=saturate(1+dot(reflected,geometric));
    float specVisibility=smoothstep(0,.16,dot(n,v))*horizon*horizon;
    float3 indirect=(ambient*.45+bounce*.24)*skyF*(1-.55*rough)*specVisibility;
    indirect+=metal*albedo*solar.w*(.18+.48*saturate(n.y))*(1-.33*rough);
#else
    float3 h=(v+l)*rsqrt(max(1e-8,dot(v+l,v+l)));
    float nl=saturate(dot(n,l)),nv=max(.001,saturate(dot(n,v))),nh=saturate(dot(n,h));
    float3 f0=lerp(.04,albedo,metal);
    float3 f=gammaFresnel(f0,dot(v,h));
    // GGX normal distribution and height-correlated Smith visibility.
    // A cloud-softened sun subtends a wider solid angle than a point source.
    // Broaden its specular lobe without increasing total specular energy.
    float3 nx=ddx(n),ny=ddy(n);
    float variance=climate.w>=2?min(.055,.12*(dot(nx,nx)+dot(ny,ny))):0;
    float a2=min(1,rough*rough*rough*rough+.053*climate.z*climate.z+variance);
    float specularGGX=gammaGGX(nh,nl,nv,a2);
    float3 diffuse=(1-metal)*(1-f)*albedo/3.14159265;
    float shade=visibleSun;
    float cloud=cloudTransmission(p.delta);
    float facing=smoothstep(0,.16,dot(n,v));
    float3 direct=(diffuse+specularGGX*f*facing)*nl*4.1*sunlight()*shade*cloud;
    float3 ambient=solar.w*float3(.46,.56,.69)*(.59+.41*n.y);
    // The wide horizon opening also illuminates diffuse relief in shade.
    // Evaluate it with the normal, independent of the camera direction.
    float3 opening=normalize(float3(sin(band.w),.52,cos(band.w)));
    float skyWrap=saturate(.28+.72*dot(n,opening));
    float3 fill=solar.w*band.rgb*water.x*(.34*skyWrap*skyWrap);
    if(tree){
        float ground=lerp(.48,1,smoothstep(.04,1.05,p.rest.y));
        ambient*=ground*(.26+.45*access);
        fill*=ground*1.65;
    }
    fill+=window;
    float3 reflected=reflect(-v,n);
    float3 env=lerp(float3(.007,.009,.006),skyRadiance(reflected,0),smoothstep(-.22,.06,reflected.y));
    env=wetEnvironment(env,bounce,p.delta,reflected,film,rough,geometric.y);
    // One sky reflection lobe. Limit grazing Fresnel on rough surfaces and
    // mask normal-map facets that face away from the eye or below the horizon.
    float3 grazing=max(f0,1-rough);
    float3 skyF=f0+(grazing-f0)*pow(1-nv,5);
    float horizon=saturate(1+dot(reflected,geometric));
    float specVisibility=facing*horizon*horizon;
    float3 diffuseSky=(ambient+fill)*albedo*(1-metal);
    float3 indirect=lerp(env,ambient*.45,rough)*skyF*(1-.55*rough)*specVisibility;
    // The same opening lights wet upturned ridges and the boards below.
    // Gate it by actual film coverage so porous bark stays matte.
    float3 gap=skyWindow.xyz-camera.xzy-p.delta;
    float gapReflection=saturate(dot(reflected,gap)*rsqrt(.16+dot(gap,gap)));
    indirect+=window*film*specVisibility*(.16+.58*(1-nv))*filteredHighlight(gapReflection,lerp(38,8,rough),variance);
    // A thin wet coat picks up the broad sky opening even on dark timber.
    float sheen=pow(1-saturate(dot(geometric,v)),3);
    float2 wetUV=(p.delta.xz+camera.xy)*float2(1,2.2);
    float footprint=max(length(dpDx.xz*float2(1,2.2)),length(dpDy.xz*float2(1,2.2)));
    float3 resolved=1-smoothstep(.18,.78,footprint*float3(4,32,116));
    float3 filmNoise=float3(noise(wetUV*4),noise(wetUV*32),noise(wetUV*116));
    // Thresholding a prefiltered mask restores the very frequencies that
    // were removed. Average the resulting coverage as well as its inputs.
    float pool=smoothstep(.47,.71,.5+dot((filmNoise-.5)*resolved,float3(.38,.32,.30)));
    pool=lerp(.23,pool,resolved.x*resolved.x);
    float relief=saturate(length(packed.rg-.5)*19);
    float reflection=filteredHighlight(dot(reflected,normalize(float3(-.24,.49,.84))),34,variance);
    // Intermittent specular from the broad real sky window, modulated
    // by water collected in the actual normal-map recesses.
    float clearCoat=film*film*pool*specVisibility*smoothstep(.7,.99,geometric.y);
    float skyLobe=filteredHighlight(gapReflection,7,variance);
    indirect+=window*clearCoat*skyLobe*(.28+1.8*sheen)*(.38+.62*relief);
    indirect+=skyScale.rgb*film*film*float3(.93,.87,.98)*(.005+.995*pool)*(.52+.48*visibleSun*cloud)*
        (.013*sheen+2.72*reflection*relief)*saturate(n.y)*specVisibility;
    // Weathered metal reflects a broad sky lobe in shadow.
    indirect+=metal*albedo*solar.w*(.18+.48*saturate(n.y))*(1-.33*rough);
    // Broad diffuse light is less sensitive to a narrow hole in the canopy.
    if(clay)direct=albedo*(1.3*nl*sunlight()*shade*cloud);
#endif
#ifdef GAMMA_DXR_CONTACT
    int blockedLamp=-1;
    if(viewport.w==0&&daylight.w<=0&&cycle.z>0&&p.clip.z>.15/26)
        blockedLamp=rayLampBlocker(p.clip.xyz);
#endif
    uint2 nearby=lightCandidates(camera.xzy+p.delta);
    [loop]for(int k=0;k<int(cycle.z)||any(nearby);k++){
        float3 pointDir,flux;
        if(k<int(cycle.z))flux=lampFlux(k,lampPos[k].xyz-camera.xzy-p.delta,pointDir,true);
        else flux=nextLight(nearby,camera.xzy+p.delta,pointDir);
#ifdef GAMMA_DXR_CONTACT
        if(k==blockedLamp)flux*=lerp(.045,1,smoothstep(18,26,dist));
#endif
        float gloss=filteredHighlight(dot(reflected,pointDir),lerp(100,5,rough),variance);
#ifdef GAMMA_VAULT
        // Broken reflection of the fixture in a water film. Stretch the
        // lobe vertically and suppress it on grout and dry tile.
        float2 lateral=reflected.xz-pointDir.xz;
        float verticalOffset=reflected.y-pointDir.y;
        float streak=dot(lateral,lateral)*31+verticalOffset*verticalOffset*5;
        direct+=flux*(puddle*exp(-streak)*1.8*saturate(pointDir.y*4));
#endif
        direct+=flux*saturate(dot(n,pointDir))*(albedo*(1-metal)+
            (clay?0:gloss*skyF*(1+film*4)*specVisibility));
    }
    float3 color=direct+occlusion*(bounce*albedo*(1-metal)+diffuseSky*sqrt(access)+(clay?0:indirect*access))+glow;
    if(forwardAxis.w>0)color=displayRGB(color);
    if(forwardAxis.w>0)color=lerp(color,float3(1,.32,.68),.48);
    float3 environment=occlusion*(bounce*albedo+diffuseSky*sqrt(access));
    float4 result=surfaceData(lerp(color,farLight,cheap),geometric,p.delta,environment,albedo*occlusion*(1-metal),false,surface);
    if(clay||response.z>0||any(glow>0))return result;
    float coat=max(film,waterLoad*(1-smoothstep(.23,.39,rough)));
    return wetReceiver(result,coat,rough,dist);
}
