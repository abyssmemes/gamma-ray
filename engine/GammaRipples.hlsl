// One last impact per precipitation slot. The rain simulation is the sole
// writer. A negative strength marks a solid surface, not an open water hit.
RWStructuredBuffer<float4> recordHit:register(u5);
StructuredBuffer<float4> recentHits:register(t21);
Texture2D<float2> rippleField:register(t22);

// 16 metres, 1024 texels. Snap to a texel, so the phase stays fixed as
// the viewer moves. XZ grow with texture UV, including on the negative bank.
float2 rippleCentre(){return round(camera.xy*64)/64;}
struct RingPixel {
    float4 clip:SV_Position;
    float2 radial:TEXCOORD0;
    nointerpolation float2 ageStrength:TEXCOORD1;
};
RingPixel ringVertex(uint v,float4 hit){
    RingPixel o=(RingPixel)0;
    o.clip=float4(-3,-3,0,1);
    float age=camera.w-hit.z;
    float2 centre=hit.xy-rippleCentre();
    if(hit.w<=0||age<0||age>=.84||any(abs(centre)>8.5))return o;
    float2 corner=float2(v==1||v==4||v==5?1:-1,v==2||v==3||v==5?1:-1);
    o.radial=corner*(age*.46+.12);
    o.clip=float4((centre+o.radial)*float2(.125,-.125),0,1);
    o.ageStrength=float2(age,hit.w);
    return o;
}
RingPixel ringVS(uint v:SV_VertexID,uint id:SV_InstanceID){return ringVertex(v,recentHits[id]);}
RingPixel footVS(uint v:SV_VertexID,uint id:SV_InstanceID){return ringVertex(v,footsteps[id]);}
float2 ringPS(RingPixel i):SV_Target{
    float t=i.ageStrength.x;
    float r=length(i.radial);
    float front=r-t*.46;
    // A slower trailing crest separates from the front as the ring spreads.
    float envelope=exp2(-front*front*520)*(1-smoothstep(.07,.115,abs(front)));
    float wake=r-t*.29;
    float trailing=sin(wake*78)*exp2(-wake*wake*475)*smoothstep(.14,.54,t)*(1-smoothstep(.075,.115,abs(wake)));
    float decay=(1-smoothstep(.23,.84,t))/(1+2*t);
    float slope=(sin(front*90)*envelope+.62*trailing)*decay*i.ageStrength.y;
    return i.radial*(slope/max(.019,r));
}
float2 impactSlopes(float2 xz){
    return rippleField.SampleLevel(frameFilter,(xz-rippleCentre())/16+.5,0);
}
