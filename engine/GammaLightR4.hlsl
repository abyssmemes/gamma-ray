// FP16 deferred-light input, before the R4 combine and colour curve.
// One receiver per 2x2 block. Positive view-space Z, metres.
cbuffer Frame:register(b0){
    float4 right,up,forward,eye; // eye.w = wetness
    float4 sun,light,sky;       // sun.w = fog extinction
    uint2 size; uint flags,quality;
}
Texture2D<float4> position:register(t0);
Texture2D<float4> irradiance:register(t1);
RWTexture2D<float4> result:register(u0);
#ifdef GRE_RAY
RaytracingAccelerationStructure geometry:register(t2);
float trace(float3 origin,float3 direction,float distance){
    RayDesc ray;
    ray.Origin=origin;
    ray.Direction=direction;
    ray.TMin=.035;
    ray.TMax=distance;
    RayQuery<RAY_FLAG_FORCE_OPAQUE> q;
    q.TraceRayInline(geometry,0,255,ray);
    while(q.Proceed()){}
    return q.CommittedStatus()==COMMITTED_TRIANGLE_HIT?q.CommittedRayT():-1;
}
#endif
float3 world(float3 d){return d.x*right.xyz+d.y*up.xyz+d.z*forward.xyz;}
float3 rayAt(int2 p){return float3(((float2(p)+.5)/size*2-1)*float2(right.w,-up.w),1);}
float2 project(float3 p){return .5+p.xy*float2(.5/right.w,-.5/up.w)/max(.01,p.z);}
float zAt(int2 p){return position.Load(int3(p,0)).z;}
float depthAt(int2 p){
    float z=zAt(p);
    return z>.02&&z<4000?z:4000;
}
float3 contactRadiance(int2 p){return max(0,irradiance.Load(int3(p,0)).rgb);}
// SHARED_CONTACT
#include "GammaContactR4.hlsl"
float3 delta(int2 p,int2 step,float3 pos){
    float a=zAt(p+step),b=zAt(p-step);
    return abs(a-pos.z)<abs(b-pos.z)?rayAt(p+step)*a-pos:pos-rayAt(p-step)*b;
}
float4 surface(float3 p,float tolerance){
    float2 uv=project(p);
    if(p.z<.12||any(uv<=0)||any(uv>=1))return 0;
    int2 pixel=int2(uv*size);
    float gap=abs(p.z-zAt(pixel));
    float edge=min(min(uv.x,uv.y),min(1-uv.x,1-uv.y));
    float confidence=smoothstep(.004,.06,edge)*(1-smoothstep(tolerance*.35,tolerance,gap));
    return float4(min(12,max(0,irradiance.Load(int3(pixel,0)).rgb)),confidence);
}
#if defined(GRE_COMPUTE) || defined(GRE_RAY)
RWTexture2D<float4> planeResult:register(u1);
// DX12_GRAPHICS
#endif
#ifdef GRE_RAY
// Hit normals from the same triangles as the acceleration structure.
float traceSurface(float3 origin,float3 direction,float limit,out float3 normal){
    RayDesc ray={origin,.035,direction,limit};
    RayQuery<RAY_FLAG_FORCE_OPAQUE> q;
    q.TraceRayInline(geometry,0,255,ray);
    while(q.Proceed()){}
    normal=0;
    if(q.CommittedStatus()!=COMMITTED_TRIANGLE_HIT)return -1;
    uint id=q.CommittedPrimitiveIndex()*3;
    float3 a=vertexAt(id);
    normal=normalize(cross(vertexAt(id+1)-a,vertexAt(id+2)-a));
    if(dot(normal,direction)>0)normal=-normal;
    return q.CommittedRayT();
}
float3 incoming(float3 start,float3 direction,float t,float3 n){
    float3 pointAt=start+direction*t;
    float3 v=pointAt-eye.xyz;
    float4 seen=surface(float3(dot(v,right.xyz),dot(v,up.xyz),dot(v,forward.xyz)),.12+.024*t);
    float3 ambient=sky.rgb*(.16+.1*n.y);
    float facing=saturate(dot(n,sun.xyz));
    if(facing>0&&seen.a<.99&&trace(pointAt+n*.04,sun.xyz,16)<0)
        ambient+=.23*light.rgb*facing;
    return lerp(localProbe(ambient,start,direction,t),seen.rgb,seen.a);
}
#endif
float4 screen(float3 origin,float3 dir){
    float stride=.085,previous=0;
    [loop]for(uint j=0;j<(quality>1?10:6);++j){
        float3 p=origin+dir*stride;
        float2 uv=project(p);
        if(p.z<.12||any(uv<=0)||any(uv>=1))break;
        float z=zAt(int2(uv*size));
        if(z>0&&p.z>=z){
            if(!j||p.z-z>stride-previous+.09)break;
            [unroll]for(int i=0;i<4;i++){
                float mid=(previous+stride)*.5;
                float3 m=origin+dir*mid;
                float d=zAt(int2(project(m)*size));
                if(d>0&&m.z>=d)stride=mid;else previous=mid;
            }
            return surface(origin+dir*stride,.06+.03*stride);
        }
        previous=stride;stride*=1.65;
    }
    return 0;
}
#if defined(GRE_COMPUTE) || defined(GRE_RAY)
float4 reflectPlane(int2 p,float opaque){
    float3 ray=world(rayAt(p));
    if(ray.y>-.015)return 0;
    float z=(forward.w-eye.y)/ray.y;
    if(z<.18||z>32||(opaque>.02&&opaque<z-.07))return 0;
    float3 start=eye.xyz+z*ray;
    start.y+=.055;
    float3 dir=normalize(ray*float3(1,-1,1));
#ifdef GRE_RAY
    if(flags&2048){
        float3 n;
        float d=traceSurface(start,dir,20,n);
        if(d>0)return float4(incoming(start,dir,d,n),z);
        return 0;
    }
#endif
    float3 c=localProbe(-1,start,dir,0);
    return min(c.r,min(c.g,c.b))<0?0:float4(c,z);
}
#endif
[numthreads(8,8,1)]
void computeLight(uint2 q:SV_DispatchThreadID){
    uint2 p=q*2;
    if(any(p>=size))return;
    float4 g=position.Load(int3(p,0));
#if defined(GRE_COMPUTE) || defined(GRE_RAY)
    if(flags&1073741824u)planeResult[q]=reflectPlane(p,g.z);
#endif
    if(g.z<.45||g.z>=40){result[q]=0;return;}
    float3 v=rayAt(p)*g.z;
    float3 n=cross(delta(p,int2(1,0),v),delta(p,int2(0,1),v));
    n*=rsqrt(max(1e-10,dot(n,n)));
    if(dot(v,n)>0)n=-n;
    float3 nw=world(n);
    float3 origin=eye.xyz+world(v)+nw*.04;
    float3 normalRay=normalize(v);
    float hemi=saturate(((asuint(g.w)>>13)&255)/254.8);
    uint packed=((asuint(g.w)>>21)&15)|((asuint(g.w)>>27)&16);
    bool foliage=abs(packed*(1.3333333/31)-.15)<.04;
    float3 current=max(0,irradiance.Load(int3(p,0)).rgb);
    float4 contact=float4(0,0,0,1);
    [branch]if((flags&8)&&dot(n,n)>.5)
        contact=gammaContact(p,v/g.z,g.z,n,2*up.w/size.y,light.w);
    float3 radiance=contact.rgb;
    float fade=1-smoothstep(16,32,length(v));
    float coat=eye.w*hemi*smoothstep(.12,.88,nw.y)*fade;
    [branch]if((flags&256)&&coat>.01&&!foliage){
        float3 dir=reflect(normalRay,n);
        float3 dirWorld=world(dir);
        float4 hit=screen(v+n*.035,dir);
        float3 probe=sky.rgb*(.28+.72*saturate(dirWorld.y));
#if defined(GRE_COMPUTE) || defined(GRE_RAY)
        if(hit.a<.99&&(flags&2048)==0)probe=localProbe(probe,origin,dirWorld,0);
#endif
#ifdef GRE_RAY
        if(flags&2048){
            float3 h;
            float d=traceSurface(origin,dirWorld,18,h);
            if(d>0){
                probe=incoming(origin,dirWorld,d,h);
                hit.a*=.3;
            }
        }
#endif
        float grazing=pow(1-saturate(dot(-normalRay,n)),4);
        radiance+=coat*(.042+.29*grazing)*(lerp(probe,hit.rgb,hit.a)-current*.3);
    }
#ifdef GRE_RAY
    if((flags&1024)&&dot(nw,sun.xyz)>0&&trace(origin,sun.xyz,18)>0)
        radiance-=min(current,light.rgb)*(.34*fade);
    if((flags&4096)&&g.z<18&&dot(n,n)>.5){
        // Fixed world-space probe direction prevents the bounce rotating with the view.
        float3 wd=normalize(nw+float3(.19,.24,.1));
        float3 h;
        float t=traceSurface(origin,wd,6,h);
        if(t>0){
            float3 diffuse=incoming(origin,wd,t,h);
            if(flags&32768){
                float3 next=origin+wd*t+h*.04;
                float3 dir=normalize(h+float3(-.27,.09,.19));
                float3 h2;
                float t2=traceSurface(next,dir,5,h2);
                if(t2>0)diffuse+=.32*incoming(next,dir,t2,h2)*saturate(1-t2/5);
            }
            radiance+=.16*min(1.5,diffuse)*saturate(1-t/6)*(1-smoothstep(14,18,g.z));
        }
    }
    if((flags&8192)&&sun.w>0&&g.z>1){
        float visible=0;
        uint count=quality>1?3:1;
        [loop]for(uint i=0;i<count;i++){
            float3 mid=eye.xyz+world(v)*((i+.5)/count);
            visible+=trace(mid,sun.xyz,16)>0?0:1;
        }
        visible*=smoothstep(1,2,g.z)*(1-smoothstep(29,39,g.z))/count;
        radiance+=light.rgb*(1-exp(-sun.w*length(v)))*(.025+.10*pow(saturate(dot(world(normalRay),sun.xyz)),5))*visible;
    }
#endif
    result[q]=float4(clamp(radiance,-8,12),contact.a);
}
