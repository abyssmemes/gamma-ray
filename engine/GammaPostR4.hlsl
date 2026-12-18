// R4 supplies a display-referred frame and view-space position.z in metres.
// Render after flares and before HUD. All composition and histories stay on GPU.
cbuffer Parameters:register(b0) {
    float4 viewport; // width, height, inverse width and height
    float4 grade;    // exp2(EV), contrast, saturation, bloom
    float4 optics;   // focus m, manual radius or -1, limit, bounce
    float4 clockAir; // seconds elapsed, history weight, quality, mask
    float4 rightAxis,upAxis,forwardAxis,oldRight,oldUp,oldForward,eyeStep;
    float4 focusMode; // profile, ADS, movement, has viewmodel mask
}
#define quality clockAir.z
#define GRE_R4_LENS 1
Texture2D<float> weaponMask:register(t8);
Texture2D<float4> rawImage:register(t0);
Texture2D<float4> positions:register(t1);
Texture2D<float4> contact:register(t2);
Texture2D<float4> prior:register(t3);
Texture2D<float4> sceneColour:register(t4);
Texture2D<float4> mirrorColour:register(t6);
Texture2D<float4> glare:register(t7);
SamplerState frameFilter:register(s0);
struct Sky {float4 clip:SV_Position;};
Sky fullscreenVS(uint i:SV_VertexID){
    Sky v; v.clip=float4(float2((i<<1)&2,i&2)*float2(2,-2)+float2(-1,1),0,1);
    return v;
}
bool enabled(uint flag){return (uint(clockAir.w)&flag)!=0;}
int2 limitPixel(int2 p){return clamp(p,0,int2(viewport.xy)-1);}
float weaponPS(Sky input):SV_Target{return 1;}
bool viewmodel(float2 uv){
    return focusMode.w>0 && focusMode.x<2 && weaponMask.Load(int3(limitPixel(int2(uv*viewport.xy)),0))>.5;
}
float2 frameUV(float2 uv){return saturate(uv);}
float2 halfUV(float2 uv){return uv*viewport.xy/(2*ceil(viewport.xy*.5));}
float depthAt(int2 p){
    float z=positions.Load(int3(p,0)).z;
    return z>.02 && z<4000?z:4000;
}
float focusDepth(float2 uv){return depthAt(limitPixel(int2(uv*viewport.xy)));}
float3 linearRGB(float3 c){return pow(max(c,0),2.2);}
float3 rayAt(float2 uv){
    float2 s=(uv*2-1)*float2(rightAxis.w,-upAxis.w);
    return float3(s,1);
}
// SHARED_CONTACT
// SHARED_OPTICS
// SHARED_FILMIC

// Use the more continuous side for each depth derivative at silhouettes.
float3 differential(int2 p,int2 off,float3 ray,float z){
    float plus=depthAt(p+off),minus=depthAt(p-off);
    bool positive=abs(plus-z)<=abs(minus-z);
    float other=positive?plus:minus;
    return ray*((other-z)*(positive?1:-1))+float3(float2(off)*float2(1,-1)*(2*upAxis.w*other/viewport.y),0);
}
float4 contactPS(Sky input):SV_Target{
    int2 p=int2(input.clip.xy)*2;
    float z=depthAt(p);
    float3 ray=rayAt((p+.5)*viewport.zw);
    float range=z*length(ray);
    if(range>=32)return float4(0,0,0,1);
    float3 n=cross(differential(p,int2(1,0),ray,z),differential(p,int2(0,1),ray,z));
    float3 view=-normalize(ray);
    n*=rsqrt(max(dot(n,n),1e-16));
    if(dot(n,view)<0)n=-n;
    float nv=max(.002,dot(n,view));
    float pixelSize=2*upAxis.w/viewport.y;
    float radius=.62;
    float maxPixels=clamp(radius/(z*pixelSize),3,64);
    float seed=frac(dot(float2(p),float2(.75487767,.56984029)));
    float occluded=0,full=0;
    float3 bounce=0;
    int directions=quality>=3?4:quality>=1?3:2;
    [loop] for(int i=0;i<directions;i++){
        float angle=(i+seed)*(3.14159265/directions);
        float2 axis=float2(cos(angle),sin(angle));
        float3 along=float3(axis.x,-axis.y,0);
        float3 tangent=normalize(along-view*dot(view,along));
        float nt=dot(n,tangent),projected=sqrt(nv*nv+nt*nt);
        full+=projected;
        [unroll] for(int s=0;s<2;s++){
            float signSide=s?1:-1,slope=nt*signSide;
            float openCos=clamp(-slope/projected,-1,1),horizon=openCos;
            int2 hit=p;
            [unroll] for(int j=0;j<4;j++){
                float f=j==0?0:(j-.52+.92*frac(3.17*seed+i*.37+s*.51))/3.;
                int2 off=int2(round(axis*(signSide*(1.5+(maxPixels-1.5)*f*f))));
                float other=depthAt(p+off);
                float3 delta=ray*(other-z)+float3(off.x,-off.y,0)*(pixelSize*other);
                float r2=dot(delta,delta);
                if(r2>=radius*radius)continue;
                float3 toward=delta*rsqrt(max(1e-9,r2));
                float weight=smoothstep(.025,.16,dot(n,toward))*(1-smoothstep(.04,1,r2/(radius*radius)));
                float candidate=lerp(openCos,dot(view,toward),weight);
                if(candidate>horizon){horizon=candidate;hit=p+off;}
            }
            float loss=max(0,sideIntegral(nv,slope,openCos)-sideIntegral(nv,slope,horizon));
            occluded+=loss;
            if(optics.w>0&&range<16&&loss>0)
                bounce+=loss*min(.48,linearRGB(rawImage.Load(int3(hit,0)).rgb));
        }
    }
    float norm=rcp(max(.001,full));
    return float4(bounce*(optics.w*norm*(1-smoothstep(9,16,range))),
        1-.68*saturate(occluded*norm)*(1-smoothstep(16,32,range)));
}
float4 contactAt(int2 p,float z){
    float4 total=0;float sum=0;
    int2 start=(p-1)>>1;
    [unroll]for(int i=0;i<4;i++){
        int2 q=clamp(start+int2(i&1,i>>1),0,(int2(viewport.xy)-1)>>1);
        float2 offset=float2(q*2-p);
        float w=(1-smoothstep(.012,.045,abs(depthAt(q*2)/z-1)))/(1+dot(offset,offset));
        total+=w*contact.Load(int3(q,0));sum+=w;
    }
    return sum>.001?total/sum:float4(0,0,0,1);
}
float4 resolvePS(Sky input):SV_Target{
    int2 p=int2(input.clip.xy);
    float2 uv=input.clip.xy*viewport.zw;
    float z=depthAt(p);
    float3 c=linearRGB(rawImage.Load(int3(p,0)).rgb);
    float3 factor=1;
    if(enabled(8)&&z<32){
        float4 ao=contactAt(p,z);
        factor=ao.a+ao.rgb;
        c*=factor;
    }
    if(!enabled(16)||clockAir.y==0||viewmodel(uv))return float4(c,z);
    float3 ray=rayAt(uv);
    float3 v=(forwardAxis.xyz+rightAxis.xyz*ray.x+upAxis.xyz*ray.y)*z;
    if(z<4000)v+=eyeStep.xyz;
    float f=dot(v,oldForward.xyz);
    float2 back=.5+float2(dot(v,oldRight.xyz)/oldRight.w,-dot(v,oldUp.xyz)/oldUp.w)*(.5/max(.001,f));
    if(f<=0||any(back<=0)||any(back>=1))return float4(c,z);
    float4 before=prior.SampleLevel(frameFilter,back,0);
    if(z<4000?abs(before.a-f)>.025*f:before.a<3999)return float4(c,z);
    float3 lo=c,hi=c;
    [unroll] for(int i=0;i<4;i++){
        int2 q=limitPixel(p+(i<2?int2(i*2-1,0):int2(0,i*2-5)));
        float3 sampleRGB=linearRGB(rawImage.Load(int3(q,0)).rgb)*factor;
        lo=min(lo,sampleRGB);hi=max(hi,sampleRGB);
    }
    float rejection=smoothstep(.035,.24,length(c-before.rgb));
    float keep=clockAir.y*(1-rejection)*saturate(1-length(uv-back)*6);
    return float4(lerp(c,clamp(before.rgb,lo-.002,hi+.002),keep),z);
}
float4 bloomPS(Sky input):SV_Target{
    float3 sum=0;
    [unroll]for(int y=-1;y<=1;y+=2)[unroll]for(int x=-1;x<=1;x+=2){
        float3 c=sceneColour.SampleLevel(frameFilter,(input.clip.xy*4+float2(x,y))*viewport.zw,0).rgb;
        sum+=c*smoothstep(.38,.92,max(c.r,max(c.g,c.b)));
    }
    return float4(sum*.25,1);
}
float4 finishPS(Sky input):SV_Target{
    int2 p=int2(input.clip.xy);
    float3 c=enabled(4)?lensPS(input).rgb:sceneColour.Load(int3(p,0)).rgb;
    if(enabled(2)){
        float2 uv=input.clip.xy*viewport.zw;
        float3 sum=0;
        [unroll]for(int i=0;i<12;i++){
            float a=i*2.399963;
            sum+=glare.SampleLevel(frameFilter,uv+float2(cos(a),sin(a))*sqrt((i+.5)/12)*17*viewport.zw,0).rgb;
        }
        c+=sum*(grade.w*.028);
    }
    if(enabled(1)){
        // Invert Horizon's highlight knee first. A neutral grade should not
        // tone-map an already display-referred R4 frame a second time.
        float peak=min(.995,max(c.r,max(c.g,c.b)));
        c*=1+max(0,peak-.34)*max(0,peak-.34)/max(1e-5,(1-peak)*peak);
        c=filmic(c*grade.x);
    }
    return float4(pow(saturate(c),1/2.2),rawImage.Load(int3(p,0)).a);
}
