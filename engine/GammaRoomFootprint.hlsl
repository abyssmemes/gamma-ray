bool roomFootprint(float3 grid,float3 base,float pitch,inout float3 sampleGrid){
    uint mask=uint(airWalls.x);
    float3 minimumCentre=-1e8,maximumCentre=1e8;
    [loop]while(mask){
        uint room=firstbitlow(mask);mask&=mask-1u;
        float3 low=roomMin[room].xyz/pitch-base;
        float3 high=roomMax[room].xyz/pitch-base;
        float3 first=ceil(low-.5)+.5,last=ceil(high-.5)-.5;
        // The interpolation footprint reaches one whole cell away from
        // the first/last interior centre if a wall sits off the lattice.
        // Probe normals and baked GRI2 barriers can move the lookup across
        // the edge while the unshifted receiver still lies outside.
        if(any(max(grid,sampleGrid)<first-1)||any(min(grid,sampleGrid)>last+1))continue;
        if(all(grid>=low)&&all(grid<high)){
            minimumCentre=max(minimumCentre,first);
            maximumCentre=min(maximumCentre,last);
        }else{
            maximumCentre=min(maximumCentre,(grid<low)?first-1:1e8);
            minimumCentre=max(minimumCentre,(grid>=high)?last+1:-1e8);
        }
    }
    // A narrow gap may have no sample centre. Do not pull illumination
    // from either neighbouring room or depend on room insertion order.
    if(any(minimumCentre>maximumCentre))return false;
    sampleGrid=clamp(sampleGrid,minimumCentre,maximumCentre);
    return true;
}
