// R4 world in metres. The shader receives the same camera and weather as
// deferred lighting. All intermediate colours are linear FP16.
cbuffer Frame : register(b0){
    float4 right,up,forward,eye;
    float4 sun,light,sky;
    uint2 size;uint flags,quality;
    float4 haze,grade;
    float4 priorRight,priorUp,priorForward,deltaEye,lens,weather;
}
cbuffer Object : register(b1){float4 axisX,axisY,axisZ,translation;}
#include "GammaWaterOptics.hlsl"
Texture2D<float4> base : register(t0);
Texture2D<float4> previousLighting:register(t7);
TextureCube<float4> sky0:register(t3);
TextureCube<float4> sky1:register(t4);
Texture2D<float4> ground:register(t5);
Texture2D<float4> opaqueScene:register(t6);
SamplerState filtered : register(s0);
#ifdef GRE_RAY
RaytracingAccelerationStructure geometry:register(t1);
ByteAddressBuffer triangles:register(t2);
float3 hitPoint(uint i){return asfloat(triangles.Load3(i*12));}
float hit(float3 p,float3 d,float range,out float3 n){
    RayDesc r={p,.04,d,range};
    RayQuery<RAY_FLAG_FORCE_OPAQUE> q;
    q.TraceRayInline(geometry,0,255,r);
    while(q.Proceed()){}
    n=0;
    if(q.CommittedStatus()!=COMMITTED_TRIANGLE_HIT)return -1;
    uint i=q.CommittedPrimitiveIndex()*3;
    float3 a=hitPoint(i);
    n=normalize(cross(hitPoint(i+1)-a,hitPoint(i+2)-a));
    if(dot(n,d)>0)n=-n;
    return q.CommittedRayT();
}
#endif
float3 rotate(float3 p){return axisX.xyz*p.x+axisY.xyz*p.y+axisZ.xyz*p.z;}
struct Pixel {float4 clip:SV_Position;float3 normal:NORMAL;float2 uv:TEXCOORD;float3 pointWS:TEXCOORD1;};
Pixel worldVS(float3 p:POSITION,float3 n:NORMAL,float2 uv:TEXCOORD){
    Pixel o;
    o.pointWS=rotate(p)+translation.xyz;
    if(((uint)translation.w&1)!=0){
        float2 wind=o.pointWS.xz*.22;
        float sway=sin(wind.x+forward.w*1.55)+.35*sin(wind.y*1.7+forward.w*2.1);
        o.pointWS.xz+=float2(.023,.009)*sway*saturate(p.y*.4);
    }
    float3 v=o.pointWS-eye.xyz;
    float z=dot(v,forward.xyz);
    o.clip=float4(dot(v,right.xyz)/right.w,dot(v,up.xyz)/up.w,(z-.07)*sky.w/(sky.w-.07),z);
    o.uv=uv;o.normal=rotate(n);
    return o;
}
float4 screenVS(uint id:SV_VertexID):SV_Position{
    return float4(id==1?3:-1,id==2?3:-1,0,1);
}
float3 atmosphere(float3 d){
    float altitude=saturate(d.y);
    float3 c=lerp(haze.rgb,sky.rgb*1.35,sqrt(altitude));
    float cosine=saturate(dot(d,sun.xyz));
    float sn=sin(light.w),cs=cos(light.w);
    float2 flatDir=float2(d.x*cs-d.z*sn,d.x*sn+d.z*cs);
    // Map the horizon to the lower cube edge, matching R4's half box.
    float3 axis=float3(flatDir.x,2*altitude-max(abs(flatDir.x),abs(flatDir.y)),flatDir.y);
    float3 a=sky0.SampleLevel(filtered,axis,0).rgb;
    float3 b=sky1.SampleLevel(filtered,axis,0).rgb;
    float3 clouds=lerp(a,b,saturate(haze.w));
    if(any(clouds>0))c=lerp(c*.36,clouds*(.6+sky.rgb*1.35),smoothstep(.0,.08,d.y));
    return c+light.rgb*(.18*pow(cosine,12)+4*pow(cosine,4200));
}
float4 skyPS(float4 pos:SV_Position):SV_Target{
    float2 uv=(pos.xy/size*2-1)*float2(right.w,-up.w);
    return float4(atmosphere(normalize(forward.xyz+uv.x*right.xyz+uv.y*up.xyz)),4000);
}
float3 indirect(float3 n){
    return max(.008,sky.rgb*(.21+.24*saturate(n.y))+.14*haze.rgb);
}
float4 worldPS(Pixel i,bool face:SV_IsFrontFace):SV_Target{
    uint kind=(uint)translation.w;
    bool water=(kind&4)!=0;
    bool blend=(kind&2)!=0;
    float4 albedo=base.Sample(filtered,i.uv);
    if((kind&1)&&!water)clip(albedo.a-.38);
    if(kind&8)albedo=float4(.17,.19,.15,1);
    float3 p=i.pointWS;
    if(kind&16){
        float3 grain=ground.Sample(filtered,p.xz*.55).rgb;
        if(any(grain>0))albedo.rgb=lerp(albedo.rgb*.3+grain*.7,albedo.rgb,smoothstep(15,55,length(p-eye.xyz)));
    }
    float3 v=p-eye.xyz;
    float dist=max(.001,length(v));
    float3 d=v/dist;
    float3 n=i.normal;
    if(dot(n,n)<.01)n=cross(ddx(p),ddy(p));
    n*=rsqrt(max(1e-12,dot(n,n)));
    if(dot(n,d)>0)n=-n;
    float wet=eye.w*smoothstep(.16,.84,n.y);
    float footprint=max(length(ddx(p.xz)),length(ddy(p.xz)));
    float2 drift=p.xz-float2(sin(weather.y),cos(weather.y))*forward.w*(.22+.06*weather.z);
    float2 slopes=0;
    if(water){
        float t=forward.w;
        slopes=float2(gammaWaterNoise(drift*float2(2.3,6)),gammaWaterNoise(drift.yx*float2(4,3.1)))-.5;
        float fine=1-smoothstep(.018,.16,footprint);
        float2 capillary=float2(gammaWaterNoise(18*p.xz+.73*t),gammaWaterNoise(24*p.zx-.37*t))-.5;
        slopes+=fine*(capillary*.86+weather.w*weather.x*gammaRainRing(p.xz,t,weather.x));
        float amount=(.026+min(.027,.003*weather.z))*lerp(.32,1,fine);
        n=normalize(float3(slopes.x*amount,1,slopes.y*amount));wet=1;
        albedo=float4(.025,.055,.046,.79);
    }
    float3 r=reflect(d,n);
    float3 reflection=atmosphere(r);
    float3 fill=indirect(n);
    float visible=1,litFog=1;
    float nl=saturate(dot(n,sun.xyz));
#ifdef GRE_RAY
    float3 start=p+n*.055;
    float3 h;
    if(dist<32){
        if((flags&1024)&&nl>0&&hit(start,sun.xyz,18,h)>0)visible=smoothstep(22,32,dist);
        if((flags&2048)&&wet>.01&&(!water||(flags&1073741824u))){
            float z=hit(start,r,20,h);
            if(z>0){
                float3 reflected=indirect(h)+.19*light.rgb*saturate(dot(sun.xyz,h));
                // Reuse the shaded colour only when the hit is actually
                // visible in the opaque pass. Avoid sampling it on solid draws.
                if(water){
                    float3 delta=start+r*z-eye.xyz;
                    float depth=dot(delta,forward.xyz);
                    float2 uv=.5+float2(dot(delta,right.xyz)/right.w,-dot(delta,up.xyz)/up.w)*.5/max(.001,depth);
                    if(depth>0&&all(uv>=0)&&all(uv<1)){
                        float4 scene=opaqueScene.Load(int3(int2(uv*size),0));
                        float weight=1-smoothstep(.06,.12+depth*.02,abs(scene.a-depth));
                        reflected=lerp(reflected,scene.rgb,weight);
                    }
                }
                reflection=lerp(reflected,reflection,smoothstep(17,32,dist));
            }
        }
        if((flags&4096)&&dist<14){
            float3 b=normalize(n+float3(.2,.26,.17));
            float z=hit(start,b,6,h);
            if(z>0){
                float3 spill=indirect(h)+light.rgb*saturate(dot(sun.xyz,h))*.33;
                if(flags&32768){
                    float3 b2=normalize(h+float3(.14,.25,-.23)),h2;
                    if(hit(start+b*z+h*.04,b2,5,h2)>0)spill+=indirect(h2)*.28;
                }
                fill+=spill*.27*(1-z/6)*(1-smoothstep(9,14,dist));
            }
        }
        if((flags&8192)&&sun.w>0){
            // Fixed strata avoid introducing frame-to-frame noise in mist.
            uint samples=1+min(quality&3,2u);
            float occluded=0;
            [loop]for(uint k=0;k<samples;k++){
                float3 samplePos=eye.xyz+v*((k+.5)/samples);
                if(hit(samplePos,sun.xyz,18,h)>0)occluded+=1;
            }
            litFog-=.82*(1-smoothstep(15,32,dist))*occluded/samples;
        }
    }
#endif
    float3 c=albedo.rgb*(fill*1.65+light.rgb*nl*visible);
    if(kind&1)c+=albedo.rgb*(.14+light.rgb*.27*saturate(dot(d,sun.xyz)));
    if(water&&(flags&256)&&(flags&1073741824u)){
        float3 stepRay=float3(dot(r,right.xyz),dot(r,up.xyz),dot(r,forward.xyz));
        float3 at=float3(dot(v,right.xyz),dot(v,up.xyz),dot(v,forward.xyz));
        float t=.18;
        [loop]for(uint k=0;k<16;k++){
            float3 q=at+stepRay*t;
            if(q.z<.1)break;
            float2 uv=.5+q.xy*float2(.5/right.w,-.5/up.w)/q.z;
            if(any(uv<0)||any(uv>=1))break;
            float4 sampleHit=opaqueScene.Load(int3(int2(uv*size),0));
            if(sampleHit.a>0&&sampleHit.a<q.z){
                if(q.z-sampleHit.a<.25*t+.06){
                    float2 edge=min(uv,1-uv);
                    reflection=lerp(reflection,sampleHit.rgb,smoothstep(0,.05,min(edge.x,edge.y)));
                }
                break;
            }
            t*=1.38;
        }
    }
    if((flags&256)&&wet>0){
        float fresnel=pow(1-saturate(dot(-d,n)),5);
        float f=water?.14+.58*fresnel:.035+.34*fresnel;
        c=lerp(c,reflection,saturate(f*wet));
        c+=light.rgb*(visible*wet*.75*pow(saturate(dot(r,sun.xyz)),water?480:75));
        if(water)c+=light.rgb*gammaSunPath(r,drift,slopes,sun.xyz,.46,footprint,float3(1,.78,.56),visible*.16);
    }
    float air=1-exp(-dist*max(.00015,sun.w)*.74*(1+.8*saturate(1-p.y*.08)));
    float3 mist=lerp(haze.rgb*.37,atmosphere(float3(d.x,.028,d.z)),smoothstep(55,210,dist))+light.rgb*litFog*(.08+.55*pow(saturate(dot(d,sun.xyz)),7));
    c=lerp(c,mist,saturate(air+smoothstep(.82*sky.w,sky.w,dist)));
    return float4(c,blend?min(.94,albedo.a):dot(v,forward.xyz));
}
// HORIZON_FILMIC
struct Output {float4 colour:SV_Target0;float4 memory:SV_Target1;};
float4 sampleAt(int2 p){return base.Load(int3(clamp(p,0,int2(size)-1),0));}
Output outputPS(float4 pos:SV_Position){
    Output o;
    int2 pixel=int2(pos.xy);
    float4 centre=sampleAt(pixel);
    float3 c=centre.rgb;
    float z=centre.a;
    float2 uvHere=pos.xy/size;
    float3 lo=c,hi=c;
    float shading=0;
    [unroll]for(int i=0;i<4;i++){
        int2 off=int2(i&1,1-(i&1))*(i<2?1:-1);
        float3 tap=sampleAt(pixel+off).rgb;
        lo=min(lo,tap);hi=max(hi,tap);
        if((flags&8)&&z<24){
            float gap=z-sampleAt(pixel+off*int(clamp(36/max(.12,z),2,22))).a;
            shading+=smoothstep(.015,.12,gap)*(1-smoothstep(.12,.62,gap));
        }
    }
    c*=1-.075*shading;
    if(deltaEye.w>0){
        float2 q=(uvHere*2-1)*float2(right.w,-up.w);
        float3 v=(forward.xyz+q.x*right.xyz+q.y*up.xyz)*z;
        if(z<3999)v+=deltaEye.xyz;
        float depth=dot(v,priorForward.xyz);
        float2 uv=.5+.5*float2(dot(v,priorRight.xyz)/priorRight.w,-dot(v,priorUp.xyz)/priorUp.w)/max(.001,depth);
        if(depth>0&&all(uv>0)&&all(uv<1)){
            float4 old=previousLighting.SampleLevel(filtered,uv,0);
            if(z>=3999?old.a>=3999:abs(depth-old.a)<depth*.022){
                float keep=deltaEye.w*saturate(1-length(uv-uvHere)*5);
                c=lerp(c,clamp(old.rgb,lo*.7,hi+.001),keep);
            }
        }
    }
    o.memory=float4(c,z);
    if(flags&4){
        float focus=lens.x;
        if(focus<=0){
            int2 mid=int2(size)/2;
            float a=sampleAt(mid).a,b=sampleAt(mid+int2(5,0)).a,d=sampleAt(mid-int2(5,0)).a;
            focus=max(min(a,b),min(max(a,b),d));
        }
        float radius=clamp((1/max(.22,focus)-1/max(z,.22))*lens.y*size.y/1440.,0,12);
        if(radius>.55&&focus<4){
            float3 total=c;
            float weight=1;
            [unroll]for(int j=0;j<12;j++){
                float2 dir=float2(cos(j*2.4),sin(j*2.4));
                float4 tap=sampleAt(pixel+int2(round(dir*sqrt((j+.5)/12)*radius)));
                float ok=smoothstep(focus,focus+.16,tap.a);
                total+=tap.rgb*ok;weight+=ok;
            }
            c=total/weight;
        }
    }
    if(flags&2){
        float3 sum=0;
        [unroll]for(int i=0;i<8;i++){
            float2 uv=(pos.xy+float2(cos(i*2.4),sin(i*2.4))*(2+i))/size;
            float3 tap=base.SampleLevel(filtered,saturate(uv),0).rgb;
            sum+=max(0,tap-1)/(1+.3*tap);
        }
        c+=sum*(grade.w*.035);
    }
    c=max(0,c)*grade.x;
    // GRE requests a linear half-float frame only for an HDR viewport.
    // Preserve diffuse grey, use the display's headroom for highlights.
    if(lens.z>1){
        if(flags&128){
            float lum=max(1e-6,dot(c,float3(.2126,.7152,.0722)));
            c=max(0,lerp(lum.xxx,c,grade.z))*pow(lum/.18,grade.y-1);
        }
        float peak=max(c.r,max(c.g,c.b));
        float excess=max(0,peak-.7);
        float shoulder=lens.z-.7;
        c*=min(1,(.7+shoulder*excess/(shoulder+excess))/max(1e-6,peak));
        o.colour=float4(c,1);
        return o;
    }
    if(flags&128)c=filmic(c);
    o.colour=float4(pow(saturate(c),1/2.2),1);
    return o;
}
