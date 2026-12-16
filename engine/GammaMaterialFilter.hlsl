// Blend unresolved procedural bands to their mean. Avoid evaluating
// their lattice hashes altogether once the band is subpixel.
float terrainBand(float2 xz,float frequency,float footprint,float fade){
    float blend=max(fade,smoothstep(.23,.85,frequency*footprint));
    float value=.5;
    [branch]if(blend<1)value=lerp(noise(xz*frequency),.5,blend);
    return value;
}
// Integrate a stripe or repeating road marking across one pixel.
// Evaluate widths before frac/abs to keep derivatives continuous.
float stripeCoverage(float offset,float radius,float width){
    float w=max(width,.00001);
    float a=max(offset-.5*w,-radius);
    float b=min(offset+.5*w,radius);
    return saturate((b-a)/w);
}
float dashPrimitive(float p,float duty){
    return floor(p)*duty+min(frac(p),duty);
}
float dashCoverage(float p,float duty,float width){
    float w=max(width,.0001);
    // Reduce precision loss at large world coordinates.
    float t=frac(p);
    return saturate((dashPrimitive(t+w*.5,duty)-dashPrimitive(t-w*.5,duty))/w);
}
