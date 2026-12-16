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
};
struct SurfacePixel {
    float4 clip:SV_Position;
    float3 delta:TEXCOORD0;
    float3 normal:TEXCOORD1;
    float3 albedo:COLOR;
    float2 uv:TEXCOORD2;
    float3 rest:TEXCOORD3;
};
SurfacePixel mappedVS(Building v,float2 uv:TEXCOORD){
    SurfacePixel o;
    o.delta=v.position-camera.xzy;
    o.clip=project(o.delta);
    o.normal=v.normal.xyz*2-1;
    o.albedo=v.color.rgb;
    o.rest=v.position;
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
float4 mappedPS(SurfacePixel p):SV_Target{
    if(viewport.w>0)clip(camera.z+p.delta.y-.025);
    float2 uv=float2(p.uv.x,1-p.uv.y);
    float4 base=averageColour,packed=float4(.5,.5,1,1);
    float3 glow=emission.rgb;
    if(factors.z>0){
        base=baseOcclusion.Sample(tiled,uv);
        packed=normalSurface.Sample(tiled,uv);
        if(emission.w>0)glow*=radianceMap.Sample(tiled,uv).rgb;
    }
    float3 albedo=p.albedo*base.rgb;
    bool cutout=factors.z>1.5;
    if(factors.z<0)discard;
    if(cutout)clip(base.a-.38);
    float occlusion=cutout?1:base.a;
    float dryRough=clamp(factors.x*packed.b,.055,1);
    float metal=saturate(factors.y*packed.a);
    float3 geometric=normalize(p.normal);
    float3 n=mappedNormal(geometric,p.delta,p.uv,packed.rg*2-1);
    bool thinSurface=cutout||response.x>0;
    float3 eyeRay=p.delta;
    if(viewport.w>0)eyeRay.y+=2*camera.z;
    // Horizon submits both sides. Orient opaque back faces as a unit, so a
    // flipped microfacet cannot light the underside of a rough surface.
    if(thinSurface){
        if(dot(n,eyeRay)>0)n=-n;
    }else if(dot(geometric,p.delta)>0){
        geometric=-geometric;
        n=-n;
    }
    // A normal map describes microrelief, not a surface that holds a puddle.
    // Water darkens a draining surface without polishing away its roughness.
    float catchment=smoothstep(.24,.9,geometric.y);
    float moisture=climate.y*lerp(.28,1,catchment);
    float film=moisture*catchment;
    if(thinSurface){
        // Sample the undeformed plant, so streaks of water follow the blade.
        // Very rough fibres (seed heads, woody twigs) retain a matte finish.
        float2 grain=p.rest.xz*13+float2(p.rest.y*4,-p.rest.y*6);
        float streak=noise(grain);
        float retention=1-smoothstep(.77,.98,dryRough);
        moisture=climate.y*(cutout?.3:1)*(.56+.44*abs(geometric.y));
        film=cutout?0:climate.y*retention*smoothstep(.22,.79,streak);
        if(response.x>0)albedo*=.85+.25*streak;
    }
    // Absorbent surfaces darken but do not develop a glossy water layer.
    if(response.z>0)film=0;
    float rough=lerp(dryRough,min(dryRough,thinSurface?.39:.24),film);
    int mode=int(viewport.z);
    if(mode==1)return float4(displayRGB(albedo),1);
    if(mode==2)return float4(n*.5+.5,1);
    if(mode==3)return float4(rough.xxx,1);
    if(mode==4)return float4(metal.xxx,1);
    if(mode==5)return float4(occlusion.xxx,1);
    if(mode==6)return float4(displayRGB(glow),1);
    if(mode==7)return float4(factors.w<0?float3(.25,.25,.25):
        lerp(float3(.16,.93,.58),float3(.96,.21,.08),saturate(factors.w/5)),1);
    float visibleSun=focus.w>0?surfaceSun(p.delta,geometric):1;
    if(mode==8)return float4(visibleSun.xxx,1);
    albedo*=1-(.26*moisture+(thinSurface?.27*film:0))*(1-metal);
    bool clay=mode<0&&!cutout;
    if(clay){
        albedo=.18;rough=1;metal=0;film=0;glow=0;occlusion=1;
        n=dot(geometric,eyeRay)>0?-geometric:geometric;
    }

    float dist=length(p.delta);
    float3 v=-p.delta/dist,l=normalize(sun);
    float shaftLight=localIrradiance(p.delta);
    bool tree=response.y>0;
    float access=skyAccess(p.delta,tree?geometric.xz:float2(0,0));
    if(mode==9)return float4(saturate(shaftLight).xxx,1);
    float3 side=thinSurface?n:normalize(geometric*.52+n*.48);
    float3 window=windowLight(p.delta,side,access,thinSurface)*(thinSurface?.32:tree?1.08:.36);
    if(tree&&!thinSurface)window*=lerp(.48,1,smoothstep(.04,1.05,p.rest.y));
    if(mode==10)return float4(displayRGB(window),1);
    if(thinSurface){
        v=-normalize(eyeRay);
        float sunlit=visibleSun;
        float wrap=.26+.74*abs(dot(n,l));
        float back=pow(saturate(dot(-v,l)),4);
        float3 irradiance=float3(.47,.57,.73)*solar.w*lerp(.62,1,access)*(.85+.15*n.y)+
            sunlight()*(wrap+.53*back)*sunlit;
        if(tree){
            // Keep the crown interior dark, with transmission at the edges.
            float through=saturate(dot(-n,l));
            irradiance=solar.w*float3(.47,.57,.73)*access*(.72+.28*n.y)+
                sunlight()*sunlit*(.14+.86*saturate(dot(n,l))+.42*through+.68*back);
        }
        float3 reflectedLight=0;
        if(!cutout){
            float height=saturate(p.rest.y);
            irradiance*=float3(1.07,1,.83)*(.36+.86*height);
            // Keep transmission tinted by the plant. The wet lobe responds
            // only to visible light, with a narrower response on smooth films.
            float3 r=reflect(-v,n);
            float facing=saturate(dot(n,v));
            float power=lerp(12,106,(1-rough)*(1-rough));
            float3 fromSun=sunlight()*sunlit*pow(saturate(dot(r,l)),power);
            float3 fromBeam=beamTint.rgb*shaftLight*pow(saturate(dot(r,-beamAxis.xyz)),power);
            float3 fromSky=haze(r)*solar.w*access*smoothstep(.06,.64,r.y);
            float fresnel=.035+.23*pow(1-facing,4);
            reflectedLight=(fromSun+fromBeam+fromSky*.65)*film*height*
                fresnel*smoothstep(0,.12,facing)*(1-.65*rough);
            // Only resolved beads receive a separate, light-dependent sparkle.
            if(climate.w>=2&&climate.y>.01&&response.z==0&&dist<9){
                float2 beadUV=p.uv*float2(1,34);
                float seed=random2(floor(beadUV));
                float2 q=frac(beadUV)-float2(.12+.76*seed,.28+.42*seed);
                float footprint=max(length(ddx(beadUV)),length(ddy(beadUV)));
                float radius2=.11*.11;
                float area=radius2+.18*footprint*footprint;
                float drop=exp(-dot(q,q)*2/area)*radius2/area;
                float3 sparkle=sunlight()*sunlit*(.29+.76*back)+beamTint.rgb*shaftLight*.56+fromSky*.38;
                reflectedLight+=drop*step(.67,seed)*sparkle*film*height*2.1*(1-smoothstep(4,9,dist));
            }
        }
        irradiance+=beamTint.rgb*shaftLight*(.24+.83*abs(dot(n,beamAxis.xyz)));
        float3 thin=(irradiance+window)*albedo+reflectedLight+glow;
        if(forwardAxis.w>0)thin=displayRGB(thin);
        if(forwardAxis.w>0)thin=lerp(thin,float3(1,.32,.68),.48);
        return float4(thin,1);
    }
    float3 h=(v+l)*rsqrt(max(1e-8,dot(v+l,v+l)));
    float nl=saturate(dot(n,l)),nv=max(.001,saturate(dot(n,v))),nh=saturate(dot(n,h));
    float3 f0=lerp(.04,albedo,metal);
    float3 f=fresnelSchlick(f0,dot(v,h));
    // GGX normal distribution and height-correlated Smith visibility.
    // A cloud-softened sun subtends a wider solid angle than a point source.
    // Broaden its specular lobe without increasing total specular energy.
    float a2=min(1,rough*rough*rough*rough+.053*climate.z*climate.z);
    float den=nh*nh*(a2-1)+1;
    float distribution=a2/max(1e-10,3.14159265*den*den);
    float visibility=.5/max(.00001,nl*sqrt(nv*nv*(1-a2)+a2)+nv*sqrt(nl*nl*(1-a2)+a2));
    float3 diffuse=(1-metal)*(1-f)*albedo/3.14159265;
    float shade=visibleSun;
    float cloud=.62+.38*smoothstep(.13,.65,noise((p.delta.xz+camera.xy)*.00092));
    float facing=smoothstep(0,.16,dot(n,v));
    float3 direct=(diffuse+distribution*visibility*f*facing)*nl*4.1*sunlight()*shade*cloud;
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
    indirect+=window*film*specVisibility*(.16+.58*(1-nv))*pow(gapReflection,lerp(38,8,rough));
    // A thin wet coat picks up the broad sky opening even on dark timber.
    float sheen=pow(1-saturate(dot(geometric,v)),3);
    float2 wetUV=(p.delta.xz+camera.xy)*float2(1,2.2);
    float pool=smoothstep(.54,.78,.38*noise(wetUV*4)+.32*noise(wetUV*32)+.30*noise(wetUV*116));
    float relief=saturate(length(packed.rg-.5)*19);
    float reflection=pow(saturate(dot(reflected,normalize(float3(-.24,.49,.84)))),34);
    indirect+=film*film*float3(.93,.87,.98)*(.005+.995*pool)*(.52+.48*visibleSun)*
        (.013*sheen+2.72*reflection*relief)*saturate(n.y)*specVisibility;
    float sheenLight=pow(saturate(dot(reflected,-beamAxis.xyz)),22);
    direct+=shaftLight*beamTint.rgb*(albedo*.33+.23*sheenLight*film*specVisibility);
    // Weathered metal reflects a broad sky lobe in shadow.
    indirect+=metal*albedo*solar.w*(.18+.48*saturate(n.y))*(1-.33*rough);
    // Broad diffuse light is less sensitive to a narrow hole in the canopy.
    if(clay)direct=albedo*(1.3*nl*sunlight()*shade*cloud+shaftLight*beamTint.rgb*.33);
    float3 color=direct+occlusion*(diffuseSky*sqrt(access)+(clay?0:indirect*access))+glow;
    if(forwardAxis.w>0)color=displayRGB(color);
    if(forwardAxis.w>0)color=lerp(color,float3(1,.32,.68),.48);
    return float4(color,1);
}
