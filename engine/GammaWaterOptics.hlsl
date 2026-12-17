float gammaWaterHash(float2 p){
    float3 q=frac(p.xyx*float3(.1031,.1030,.0973));
    q+=dot(q,q.yzx+33.33);
    return frac((q.x+q.y)*q.z);
}
float gammaWaterNoise(float2 p){
    float2 i=floor(p),u=frac(p);
    u=u*u*(3-2*u);
    return lerp(lerp(gammaWaterHash(i),gammaWaterHash(i+float2(1,0)),u.x),
                lerp(gammaWaterHash(i+float2(0,1)),gammaWaterHash(i+1),u.x),u.y);
}
float2 gammaRainRing(float2 pos,float time,float strength){
    float2 cell=floor(pos);
    float seed=gammaWaterHash(cell);
    float2 delta=frac(pos)-.3-.4*float2(seed,gammaWaterHash(cell+15));
    float r=length(delta);
    float t=frac(time*.82+seed*29);
    float phase=r-t*.34;
    return delta/max(.001,r)*sin(phase*149)*exp(-abs(phase)*26)*(1-t)*saturate(12*(strength-seed));
}
// The low sun lights a distribution of small wave facets. Integrate the
// unresolved slopes as the projected footprint grows towards the horizon.
float3 gammaSunPath(float3 reflected,float2 windUV,float2 slopes,float3 axis,float spread,
                    float footprint,float3 tone,float power){
    [branch]if(dot(reflected,axis)<.73||power<=0)return 0;
    float2 side=float2(axis.z,-axis.x);
    float detail=1-smoothstep(.03,.30,footprint);
    // Crossing capillary ripples split the long highlight into short
    // fragments. Filter the finer train before it aliases at grazing angles.
    float secondary=sin(dot(windUV,float2(3.5,29.))+1.9*slopes.x)+.55*sin(dot(windUV,float2(-6,44.))+slopes.y);
    float fine=1-smoothstep(.018,.105,footprint);
    float crossSlope=gammaWaterNoise(float2(dot(windUV,float2(24.,6.5)),windUV.y*3.3)+slopes*.75)-.5;
    float chop=spread*(detail*(secondary*.068+slopes.x*.46+slopes.y*.18)+fine*crossSlope*.49);
    float u=dot(reflected.xz,side)+chop*.25;
    float v=reflected.y-axis.y+chop;
    float width=.022+spread*(.029+.031*(1-detail));
    float height=.03+spread*(.049+.057*(1-detail));
    float lobe=exp2(-u*u/(width*width)-v*v/(height*height));
    float skirt=exp2(-u*u/.020-v*v/.063);
    float3 hue=lerp(tone,float3(1,.83,.62),lobe*.74);
    return hue*(lobe*(3.2+6*detail)+.21*skirt)*power;
}
