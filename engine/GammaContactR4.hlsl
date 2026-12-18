// Shared by the linear light pass and display-space fallback.
// The caller supplies a camera-facing unit normal, positive view Z and
// world-space pixel width at one metre. RGB is diffuse transfer, A visibility.
float4 gammaContact(int2 p,float3 ray,float z,float3 n,float pixelSize,float amount){
    float range=z*length(ray);
    if(range>=32)return float4(0,0,0,1);
    float3 view=-normalize(ray);
    float nv=max(.002,dot(n,view));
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
            if(amount>0&&range<16&&loss>0)
                bounce+=loss*min(.48,contactRadiance(hit));
        }
    }
    float norm=rcp(max(.001,full));
    return float4(bounce*(amount*norm*(1-smoothstep(9,16,range))),
        1-.68*saturate(occluded*norm)*(1-smoothstep(16,32,range)));
}
