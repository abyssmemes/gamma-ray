// DXR 1.1. Pixels without an opaque prepass receiver never trace.
// Positive results retain receiver depth so a later draw cannot inherit a different surface's shadow.
RaytracingAccelerationStructure objects:register(t0);
Texture2D<float> cameraZ:register(t1);
RWTexture2D<float> blocker:register(u0);
cbuffer Frame:register(b0){
    float4 axisX,axisY,axisZ,eye,key;
    uint2 size;
    float2 sampling;
    float4 lamps[4],power[4];
}
[numthreads(8,8,1)]
void main(uint2 p:SV_DispatchThreadID){
    if(any(p>=size))return;
    float z=cameraZ[p];
    float shadow=0;
    if(z>.15/26){
        float2 ndc=(float2(p)+.5)/size*float2(2,-2)+float2(-1,1)+sampling;
        float3 delta=(axisZ.xyz+ndc.x*axisX.w*axisX.xyz+ndc.y*axisY.w*axisY.xyz)*(.15/z);
        if(dot(delta,delta)<26*26){
            RayDesc r;
            r.Origin=eye.xyz+delta;
            r.TMin=max(.007,.00075*length(delta));r.TMax=12;
            float encoded=z;
            if(key.w<0){
                // At most one local ray per receiver. Prefer the light with
                // the smallest fractional distance inside its influence sphere.
                float best=1;
                int id=-1;
                float3 toward=0;
                [unroll]for(int i=0;i<4;i++){
                    float3 d=lamps[i].xyz-r.Origin;
                    float score=dot(d,d)/max(.00001,lamps[i].w*lamps[i].w);
                    if(i<-key.w&&lamps[i].w>0&&score<best){
                        best=score;id=i;toward=d;
                    }
                }
                float reach=length(toward);
                if(id<0||reach<=r.TMin+.025){blocker[p]=0;return;}
                r.Direction=toward/reach;
                r.TMax=min(12,reach-.025);
                encoded=-(id+1+.5*z);
            }else r.Direction=normalize(key.xyz);
            RayQuery<RAY_FLAG_ACCEPT_FIRST_HIT_AND_END_SEARCH | RAY_FLAG_FORCE_OPAQUE> q;
            q.TraceRayInline(objects,0,255,r);
            while(q.Proceed()){}
            if(q.CommittedStatus()==COMMITTED_TRIANGLE_HIT)shadow=encoded;
        }
    }
    blocker[p]=shadow;
}

// One record per opaque triangle. The instance ID is the start of the
// cell's records. Instance transforms are uniform scale and yaw.
StructuredBuffer<uint4> surfaces:register(t2);
RWTexture2D<float4> reflected:register(u1);
RWTexture2D<float4> irradiance:register(u2);
RWTexture2D<float> distances:register(u3);
static const uint side=384;
float2 foldOct(float2 v){
    return (1-abs(v.yx))*float2(v.x>=0?1:-1,v.y>=0?1:-1);
}
uint2 octPixel(float3 d,uint i){
    d/=max(1e-6,dot(abs(d),1));
    float2 uv=d.z<0?foldOct(d.xy):d.xy;
    return min(uint2((uv*.5+.5)*side),side-1)+uint2(0,i*side);
}
float nearest(float3 origin,float3 dir,float start,float stop){
    RayDesc r={origin,start,dir,stop};
    RayQuery<RAY_FLAG_FORCE_OPAQUE> q;
    q.TraceRayInline(objects,0,255,r);
    while(q.Proceed()){}
    return q.CommittedStatus()==COMMITTED_TRIANGLE_HIT?q.CommittedRayT():stop;
}
// Radial depth in metres, stable as the eye moves through the air.
[numthreads(8,8,1)]
void lampDepth(uint3 p:SV_DispatchThreadID){
    if(((uint)eye.w&(1u<<p.z))!=0)return; // unchanged atlas layer
    float2 uv=(p.xy+.5)*(2./side)-1;
    float3 d=float3(uv,1-abs(uv.x)-abs(uv.y));
    if(d.z<0)d.xy=foldOct(uv);
    if(p.z==4){
        float3 toward=normalize(key.xyz);
        float3 u=normalize(cross(abs(toward.y)>.97?float3(1,0,0):float3(0,1,0),toward));
        float3 center=floor(eye.xyz)+toward*20;
        float3 origin=center+16*(u*uv.x+cross(toward,u)*uv.y);
        distances[p.xy+uint2(0,4*side)]=nearest(origin,-toward,.01,38);
        return;
    }
    if(p.z>=uint(axisZ.w))return;
    float4 lamp=lamps[p.z];
    distances[p.xy+uint2(0,p.z*side)]=nearest(lamp.xyz,normalize(d),.14,max(.15,lamp.w));
}
float3 unpack(uint c){return float3(c&255,(c>>8)&255,(c>>16)&255)/255.;}
float3 radiance(float3 origin,float3 dir,float reach,out float travel){
    RayDesc r={origin,.018,dir,reach};
    RayQuery<RAY_FLAG_FORCE_OPAQUE> q;
    q.TraceRayInline(objects,0,255,r);
    while(q.Proceed()){}
    travel=reach;
    if(q.CommittedStatus()!=COMMITTED_TRIANGLE_HIT)return 0;
    travel=q.CommittedRayT();
    uint4 s=surfaces[q.CommittedInstanceID()+q.CommittedPrimitiveIndex()];
    float3 n=normalize(mul((float3x3)q.CommittedObjectToWorld3x4(),unpack(s.x)*2-1));
    if(dot(n,dir)>0)n=-n;
    float3 p=origin+dir*travel;
    float3 base=unpack(s.y);
    float3 emission=unpack(s.z)*asfloat(s.w);
    if(key.w<0&&emission.g>3.5&&p.z< -760&&axisZ.w>=1)
        emission*=saturate(power[0].w/1.95);
    float3 energy=key.w>0?.11:.021;
    if(key.w>0){
        float nl=saturate(dot(n,key.xyz));
        if(nl>0&&nearest(p+n*.014,key.xyz,.01,10)>=10)energy+=nl*min(2,key.w);
    }
    [loop]for(uint i=0;i<(uint)axisZ.w;i++){
        float3 v=p-lamps[i].xyz;
        float ds=dot(v,v),edge=saturate(1-ds/max(.01,lamps[i].w*lamps[i].w));
        float nl=saturate(-dot(v,n)*rsqrt(max(.001,ds)));
        if(edge*nl>0){
            float d=distances[octPixel(v,i)];
            float occ=saturate((d-sqrt(ds)+.07)*18);
            energy+=power[i].rgb*(power[i].w*edge*edge*nl*occ/(.16+ds));
        }
    }
    return base*base*energy+emission;
}
float3 offsetAt(uint2 pixel,float z){
    float2 ndc=(pixel+.5)/size*float2(2,-2)+float2(-1,1)+sampling;
    return (axisZ.xyz+ndc.x*axisX.w*axisX.xyz+ndc.y*axisY.w*axisY.xyz)*(.15/max(1e-6,z));
}
// One ray per 2x2 block. Positive alpha stores the receiver depth for
// rejecting unrelated material hits. Water uses negative alpha.
[numthreads(8,8,1)]
void reflectScene(uint2 p:SV_DispatchThreadID){
    uint2 a=p*2;
    if(any(a>=size))return;
    float z=cameraZ[a];
    float3 pos=offsetAt(a,z);
    bool water=eye.y>0&&eye.y+pos.y<-.002;
    float4 result=0;
    if(water){
        // The water plane does not move with TAA's solid-depth sample.
        // Trace from the stable centre of the half-resolution texel.
        float2 ndc=(a+1.)/size*float2(2,-2)+float2(-1,1);
        if(key.w<0)ndc+=float2(-.5,.5)/size;
        pos=axisZ.xyz+ndc.x*axisX.w*axisX.xyz+ndc.y*axisY.w*axisY.xyz;
        pos*=-eye.y/min(-.0001,pos.y);
    }
    if(z>0&&dot(pos,pos)<26*26){
        float3 n=float3(0,1,0);
        if(!water){
            uint2 b=min(a+uint2(1,0),size-1),c=min(a+uint2(0,1),size-1);
            float3 u=offsetAt(b,cameraZ[b])-pos,v=offsetAt(c,cameraZ[c])-pos;
            n=cross(u,v);
            n*=rsqrt(max(dot(n,n),1e-20));
            if(dot(n,pos)>0)n=-n;
        }
        if(dot(n,n)>.9){
            float travel;
            float3 reflectedRay=reflect(normalize(pos),n);
            float3 L=radiance(eye.xyz+pos+.012*n,reflectedRay,16,travel);
            L*=exp(-travel*(key.w>0?.022:.076));
            L/=1+.48*max(L.r,max(L.g,L.b));
            if(water&&key.w<0){
                // A diagonal pair samples both edges of an emissive grille.
                float3 d=pos+(axisX.xyz*axisX.w/size.x-axisY.xyz*axisY.w/size.y)*dot(pos,axisZ.xyz);
                d*=-eye.y/min(-.0001,d.y);
                float t;
                float3 second=radiance(eye.xyz+d+.012*n,reflect(normalize(d),n),16,t);
                second*=exp(-t*.076);
                L=.5*(L+second/(1+.48*max(second.r,max(second.g,second.b))));
                L/=1+.22*max(L.r,max(L.g,L.b));
                travel=min(travel,t);
            }
            if(travel<16)result=float4(L,water?(-1-travel/16):z);
        }
    }
    reflected[p]=result;
}
// World-locked single-bounce diffuse field. Equal solid angle quadrature,
// capped incoming radiance for emitters much smaller than a probe.
groupshared float3 samples[32];
[numthreads(32,1,1)]
void bounceGrid(uint3 cell:SV_GroupID,uint i:SV_GroupIndex){
    float3 p=floor(eye.xyz)-float3(12,4,12)+cell+.5;
    float h=(i+.5)/16-1,s=sqrt(1-h*h);
    float3 dir=float3(cos(i*2.399963)*s,h,sin(i*2.399963)*s);
    float travel;
    float3 L=radiance(p,dir,7,travel);
    samples[i]=min(L,1.65)*saturate(1-travel/7);
    GroupMemoryBarrierWithGroupSync();
    [unroll]for(uint j=16;j>0;j/=2){
        if(i<j)samples[i]+=samples[i+j];
        GroupMemoryBarrierWithGroupSync();
    }
    if(i==0)irradiance[uint2(cell.x,cell.y*24+cell.z)]=float4(samples[0]/32,1);
}
