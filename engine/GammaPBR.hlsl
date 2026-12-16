// GRM2 opaque surfaces. Albedo and emission SRVs decode sRGB; other maps are linear.
Texture2D<float4> baseOcclusion : register(t7);
Texture2D<float4> normalSurface : register(t8);
Texture2D<float4> radianceMap : register(t9);
SamplerState tiled : register(s1);
cbuffer Surface : register(b1) {
    float4 factors; // roughness, metallic, ready, resident top mip
    float4 emission;
    float4 averageColour;
    float4 response;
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
    if(response.x>0){
        float vein=noise((p.delta.xz+camera.xy)*97+p.delta.y*13);
        albedo*=.78+.39*vein;
    }
    bool cutout=factors.z>1.5;
    if(factors.z<0)discard;
    if(cutout)clip(base.a-.38);
    float occlusion=cutout?1:base.a;
    float dryRough=clamp(factors.x*packed.b,.055,1);
    float metal=saturate(factors.y*packed.a);
    float3 geometric=normalize(p.normal);
    float3 n=mappedNormal(geometric,p.delta,p.uv,packed.rg*2-1);
    bool thinSurface=cutout||response.x>0;
    // Horizon submits both sides. Orient opaque back faces as a unit, so a
    // flipped microfacet cannot light the underside of a rough surface.
    if(thinSurface){
        if(dot(n,p.delta)>0)n=-n;
    }else if(dot(geometric,p.delta)>0){
        geometric=-geometric;
        n=-n;
    }
    // A normal map describes microrelief, not a surface that holds a puddle.
    // Water darkens a draining surface without polishing away its roughness.
    float catchment=smoothstep(.24,.9,geometric.y);
    float moisture=climate.y*lerp(.28,1,catchment);
    float film=thinSurface?0:moisture*catchment;
    if(thinSurface)moisture=climate.y*saturate(n.y*.73+.28)*(cutout?.3:1);
    float rough=lerp(dryRough,min(dryRough,.24),film);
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
    albedo*=1-.26*moisture*(1-metal);

    float dist=length(p.delta);
    float3 v=-p.delta/dist,l=normalize(sun);
    float shaftLight=localIrradiance(p.delta);
    float access=skyAccess(p.delta);
    if(mode==9)return float4(saturate(shaftLight).xxx,1);
    if(thinSurface){
        float sunlit=visibleSun;
        float wrap=.26+.74*abs(dot(n,l));
        float rim=pow(saturate(dot(-v,l)),4);
        float3 irradiance=float3(.47,.57,.73)*solar.w*lerp(.62,1,access)*(.85+.15*n.y)+
            sunlight()*(wrap+.53*rim)*sunlit;
        if(!cutout){
            // Thin blades transmit light at grazing angles. A damp cuticle
            // catches the sky along the curled margin, with darker roots.
            float glint=pow(saturate(dot(reflect(-v,n),normalize(float3(-.51,.57,.65)))),17);
            float edge=pow(abs(2*frac(p.uv.x)-1),8);
            float height=saturate(camera.z+p.delta.y);
            irradiance*=float3(1.18,.98,.65)*(.36+.88*height);
            albedo*=.66+.34*noise((p.delta.xz+camera.xy)*23);
            float rimSpec=pow(saturate(dot(reflect(-v,n),-beamAxis.xyz)),18);
            float transmissive=pow(saturate(1-dot(n,v)),3);
            glow+=climate.y*(.41*glint+.12*edge*rim+.029*transmissive)*(.22+.78*sunlit)*height;
            glow+=beamTint.rgb*shaftLight*(.31*rimSpec+.24*edge+.038)*height;
            // Local UVs keep droplets attached to a bending blade.
            if(climate.w>=2&&climate.y>.01&&dist<9){
                float2 beadUV=p.uv*float2(1,39);
                float seed=random2(floor(beadUV));
                float2 q=frac(beadUV)-float2(.12+.76*seed,.28+.42*seed);
                float footprint=max(length(ddx(beadUV)),length(ddy(beadUV)));
                float spread=.085+min(.26,footprint*.46);
                float drop=exp(-dot(q,q)*2/(spread*spread))*(.085*.085)/(spread*spread);
                float sparkle=saturate(.28+sunlit*.41+shaftLight*.55);
                glow+=drop*step(.69,seed)*sparkle*climate.y*float3(.84,.91,1)*height*(1-smoothstep(4,9,dist));
            }
        }
        irradiance+=beamTint.rgb*shaftLight*(.24+.83*abs(dot(n,beamAxis.xyz)));
        float3 thin=irradiance*albedo+glow;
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
    float3 color=direct+occlusion*(diffuseSky*sqrt(access)+indirect*access)+glow;
    if(forwardAxis.w>0)color=displayRGB(color);
    if(forwardAxis.w>0)color=lerp(color,float3(1,.32,.68),.48);
    return float4(color,1);
}
