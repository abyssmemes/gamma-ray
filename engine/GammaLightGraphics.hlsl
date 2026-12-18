// Native D3D12 passes. Six 90 degree views share one depth-tested FP16 atlas.
// Atlas alpha holds radial distance in metres. A cleared texel represents sky.
ByteAddressBuffer triangles : register(t3);
Texture2D<float4> probeAtlas : register(t4);
Texture2D<float4> rawLight : register(t5);
Texture2D<float4> oldLight : register(t6);
cbuffer Capture : register(b1){float4 capture;} // origin, face
cbuffer Previous : register(b2){float4 oldRight,oldUp,oldForward,oldEye;}
static const uint faceSize=128;
float3 vertexAt(uint index){return asfloat(triangles.Load3(index*12));}
float3 faceDirection(float3 d,uint face){
    float3 r=face<2?d.zyx:(face<4?d.xzy:d);
    if(face&1)r.z=-r.z;
    return r;
}
struct ProbeVertex {float4 clip:SV_Position;float3 relative:TEXCOORD0;};
ProbeVertex probeVS(uint id:SV_VertexID){
    ProbeVertex o;
    o.relative=vertexAt(id)-capture.xyz;
    float3 p=faceDirection(o.relative,(uint)capture.w);
    o.clip=float4(p.xy,(p.z-.12)*(52./51.88),p.z);
    return o;
}
float4 probePS(ProbeVertex i):SV_Target{
    float3 n=cross(ddx(i.relative),ddy(i.relative));
    n*=rsqrt(max(1e-12,dot(n,n)));
    if(dot(n,i.relative)>0)n=-n;
    float3 v=i.relative+capture.xyz-eye.xyz;
    float4 seen=surface(float3(dot(v,right.xyz),dot(v,up.xyz),dot(v,forward.xyz)),.08+.018*length(v));
    float3 ambient=sky.rgb*(.18+.13*n.y)+light.rgb*.24*saturate(dot(sun.xyz,n));
    return float4(lerp(ambient,min(6,seen.rgb),seen.a),length(i.relative));
}
float4 probeSample(float3 d){
    float3 a=abs(d);
    uint f=a.x>=max(a.y,a.z)?0:(a.y>=a.z?2:4);
    if(d[f/2]<0)f++;
    float3 s=faceDirection(d,f);
    float2 uv=saturate(.5+float2(.5,-.5)*s.xy/max(.0001,s.z));
    uint2 at=uint2(f%3,f/3)*faceSize+min(uint2(uv*faceSize),faceSize-1);
    return probeAtlas.Load(int3(at,0));
}
float3 localProbe(float3 fallback,float3 start,float3 dir,float hitDistance){
    if((flags&16384)==0)return fallback;
    float3 offset=start-capture.xyz;
    float t=hitDistance;
    [branch]if(t<=0){
        // Traverse the radial depth atlas, then refine the first crossing.
        float lo=.12;
        t=.65;
        [loop]for(uint j=0;j<7;j++){
            float3 x=offset+dir*t;
            float radial=probeSample(x).a;
            if(radial>0&&length(x)>=radial)break;
            lo=t;t*=1.83;
        }
        if(t>28)return fallback;
        [unroll]for(uint k=0;k<4;k++){
            float m=(lo+t)*.5;
            float3 x=offset+dir*m;
            float r=probeSample(x).a;
            if(r>0&&length(x)>=r)t=m;else lo=m;
        }
    }
    float3 target=offset+dir*t;
    float4 sample1=probeSample(target);
    float error=abs(length(target)-sample1.a);
    float trust=sample1.a>0?(1-smoothstep(.45,2+.15*t,error)):0;
    return lerp(fallback,sample1.rgb,trust);
}
float4 resolveVS(uint id:SV_VertexID):SV_Position{
    return float4(id==1?3:-1,id==2?3:-1,0,1);
}
struct Resolved {float4 value:SV_Target0;float4 next:SV_Target1;};
Resolved resolvePS(float4 pixel:SV_Position){
    int2 q=int2(pixel.xy);
    int2 p=q*2;
    Resolved o;
    o.value=rawLight.Load(int3(q,0));
    float z=o.value.a>0?zAt(p):0;
    [branch]if(z>0&&oldEye.w>0){
        float3 d=eye.xyz-oldEye.xyz+world(rayAt(p)*z);
        float3 v=float3(dot(d,oldRight.xyz),dot(d,oldUp.xyz),dot(d,oldForward.xyz));
        float2 uv=.5+float2(.5,-.5)*v.xy/(max(.01,v.z)*float2(oldRight.w,oldUp.w));
        if(v.z>.1&&all(uv>=0)&&all(uv<1)){
            float2 prev=(uv*size-.5)*.5;
            int2 base=int2(floor(prev));
            float3 sum=0;
            float w=0;
            [unroll]for(int j=0;j<4;j++){
                int2 h=base+int2(j&1,j>>1);
                float4 val=oldLight.Load(int3(h,0));
                float2 k=1-abs(prev-h);
                float a=k.x*k.y*(1-smoothstep(.009,.032,abs(val.a/v.z-1)));
                sum+=val.rgb*a;w+=a;
            }
            if(w>.05){
                float3 lo=o.value.rgb,hi=lo;
                [unroll]for(int k=0;k<4;k++){
                    int2 offset=int2(k&1,1-(k&1))*(k<2?1:-1);
                    float4 tap=rawLight.Load(int3(q+offset,0));
                    if(tap.a>0&&abs(zAt(p+offset*2)-z)<.045*z){
                        lo=min(lo,tap.rgb);hi=max(hi,tap.rgb);
                    }
                }
                float3 pad=.002+.08*(hi-lo);
                float3 history=clamp(sum/w,lo-pad,hi+pad);
                o.value.rgb=lerp(o.value.rgb,history,oldEye.w*saturate(w));
            }
        }
    }
    o.next=float4(o.value.rgb,z);
    return o;
}
