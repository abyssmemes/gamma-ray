// DXR 1.1. Pixels without an opaque prepass receiver never trace.
// Positive results retain receiver depth so a later draw cannot inherit a different surface's shadow.
RaytracingAccelerationStructure objects:register(t0);
Texture2D<float> cameraZ:register(t1);
RWTexture2D<float> blocker:register(u0);
cbuffer Frame:register(b0){
    float4 axisX,axisY,axisZ,eye,key;
    uint2 size;
    float2 sampling;
    float4 lamps[4];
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
