// Opaque, baked vertex colours (MTL Kd) and world-space normals.
struct Building {
    float3 position:POSITION;
    float4 normal:NORMAL;
    float4 color:COLOR;
};
struct BuildingPixel {
    float4 clip:SV_Position;
    float3 delta:TEXCOORD0;
    float3 normal:TEXCOORD1;
    float3 albedo:COLOR;
    float2 spec:TEXCOORD2;
};
BuildingPixel buildingVS(Building v){
    BuildingPixel o;
    o.delta=v.position-camera.xzy;
    o.clip=project(o.delta);
    o.normal=v.normal.xyz*2-1;
    o.albedo=v.color.rgb;
    o.spec=float2(v.color.a,v.normal.w);
    return o;
}
float4 buildingShadowVS(Building v):SV_Position{
    return shadowClip(v.position-camera.xzy);
}
float4 buildingPS(BuildingPixel p,out uint surface:SV_Target2):SV_Target0{
    surface=0;
    float3 n=normalize(p.normal);
    float diffuse=saturate(dot(n,sun));
    float shade=focus.w>0?surfaceSun(p.delta,n):1;
    if(viewport.z==8)return float4(shade.xxx,1);
    float cloud=cloudTransmission(p.delta);
    float3 ambient=float3(.51,.61,.75)*(.62+.38*n.y);
    float access=skyAccess(p.delta);
    if(viewport.z==13)return float4(access.xxx,1);
    float3 window=windowLight(p.delta,n,access,false)*.36;
    if(viewport.z==10)return float4(displayRGB(window),1);
    if(viewport.z<0){p.albedo=.18;p.spec=0;}
    float moisture=viewport.z<0?0:localWetness(p.delta);
    float3 reflectance=p.albedo*(1-.18*moisture);
    float3 indirect=ambient*solar.w*access+window;
    float3 color=reflectance*(indirect+1.34*sunlight()*diffuse*cloud*shade);
    color+=p.albedo*lampDiffuse(p.delta,n,false);
    float distanceM=length(p.delta);
    float3 ray=p.delta/distanceM;
    float3 refl=reflect(ray,n);
    float gloss=p.spec.y*p.spec.y;
    float highlight=pow(saturate(dot(refl,sun)),max(2,1000*gloss));
    color+=p.spec.x*highlight*shade*cloud*sunlight();
    if(p.spec.x>.1){
        float fresnel=pow(1-saturate(abs(dot(n,ray))),5);
        float3 env=lerp(float3(.015,.03,.02),skyRadiance(refl,shade),smoothstep(-.22,.06,refl.y));
        float amount=saturate(p.spec.x*(.22+gloss+fresnel));
        color=lerp(color,env,amount);
        reflectance*=1-amount;
    }
    if(forwardAxis.w>0||viewport.z>0)color=displayRGB(color);
    if(forwardAxis.w>0)color=lerp(color,float3(1,.32,.68),.48);
    float4 receiver=surfaceData(color,n,p.delta,indirect*reflectance,reflectance,false,surface);
    float coat=moisture*smoothstep(.06,.5,p.spec.x);
    return wetReceiver(receiver,coat,lerp(.62,.19,saturate(gloss+.5*coat)),distanceM);
}
