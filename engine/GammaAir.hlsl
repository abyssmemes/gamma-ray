// Low-resolution, depth-aware integration of airborne mist and sun visibility.
Texture2D<float4> sceneColour:register(t11);
Texture2D<float4> integrated:register(t12);
Texture2D<float4> mirrorColour:register(t13);
SamplerState frameFilter:register(s2);
float4 roofVS(uint v:SV_VertexID,uint i:SV_InstanceID):SV_Position{
    return float4(lightSpace(landVS(v,i).delta),1);
}
float exposureAt(float3 d){
    if(focus.w==0)return 1;
    float3 p=lightSpace(d);
    float blend=nearShadowWeight(d),broad=1,fine=1;
    if(blend<1)broad=canopyZ.SampleCmpLevelZero(shadowFilter,p.xy*float2(.5,-.5)+.5,p.z+.00024);
    if(blend>0){
        p=sunProjection(d,true);
        fine=nearCanopy.SampleCmpLevelZero(shadowFilter,p.xy*float2(.5,-.5)+.5,p.z+.000053);
    }
    return lerp(broad,fine,blend);
}
// Gaussian cross-section about a finite axis. Integrate around the closest
// point of the viewing ray and the beam, clipping at the first visible surface.
float beamLight(float3 ray,float end){
    if(beamTint.w<=0)return 0;
    float3 offset=beam.xyz-camera.xzy;
    float3 axis=beamAxis.xyz;
    float h=dot(axis,ray),s2=max(1e-5,1-h*h);
    float along=clamp((dot(ray,offset)*h-dot(axis,offset))/s2,0,beamAxis.w);
    float3 center=offset+along*axis;
    float t=dot(center,ray);
    float3 diff=ray*t-center;
    float radius=beam.w*(.47+along/beamAxis.w);
    float separation=dot(diff,diff)/(radius*radius);
    if(separation>12||t<0)return 0;
    float reach=min(beamAxis.w,radius*rsqrt(s2));
    float vis=smoothstep(-reach,reach,end-t)*smoothstep(0,.19,along/beamAxis.w);
    float3 v=ray*t+camera.xzy;
    if(vis>0&&focus.w>0&&climate.w>=2&&dot(offset,offset)<170*170){
        float visibility=0;
        // Integrate the visibility of a finite light across the column of air.
        // Each point is in front of the receiver and uses a separate filter tap.
        [unroll]for(int i=0;i<16;i++){
            float u=(i+.5)/16;
            float path=clamp(t+(u-.5)*1.55*reach,0,end);
            float3 p=beamProjection(ray*path);
            float angle=i*2.399963;
            float2 tap=float2(cos(angle),sin(angle))*sqrt(frac(i*.618034));
            float spread=.001+.038*saturate(1-p.z);
            float2 uv=p.xy*float2(.5,-.5)+.5+tap*spread;
            visibility+=beamOccluder.SampleCmpLevelZero(shadowFilter,uv,p.z+.00016);
        }
        vis*=visibility/16;
    }
    float wind=noise((v.xz+v.y*.43-breeze.xy*camera.w*.24)*1.52);
    float3 perp=normalize(cross(axis,abs(axis.y)<.9?float3(0,1,0):float3(1,0,0)));
    float strand=dot(diff,perp)/radius;
    float filaments=.48+.52*noise(float2(strand*5,camera.w*.13));
    vis*=1-smoothstep(.68,1,along/beamAxis.w);
    return vis*(exp(-separation*2.8)+.44*exp(-separation*.30))*
        (.91-.58*along/beamAxis.w)*(.55+.77*wind)*filaments;
}
float4 airPS(Sky input):SV_Target{
    float2 pixel=input.clip.xy*clockAir.w;
    float3 ray=normalize(input.ray);
    float z=sceneZ.Load(int3(int2(pixel),0));
    float end=min(150,.15/max(.000001,z*dot(ray,forwardAxis.xyz)));
    if(z>0&&camera.z>0&&ray.y<0)end=min(end,camera.z/-ray.y);
    int steps=climate.w<1.5?6:climate.w<2.5?12:20;
    float light=0,total=0;
    float jitter=frac(dot(floor(input.clip.xy),float2(.75487767,.56984029)));
    [loop]for(int i=0;i<steps;i++){
        float f=(i+.2+.6*jitter)/steps;
        float3 d=ray*(end*f*f);
        float3 world=camera.xzy+d;
        float2 p=(world.xz-breeze.xy*camera.w*.52)*.025;
        float wisps=noise(p+world.y*.031)*.74+.26*noise(p*2.81-world.y*.07);
        float density=clamp(exp((fogLayer.z-world.y)/fogLayer.w),.03,2.6);
        float billow=noise(p*4.7+world.y*.16);
        float top=fogLayer.z+(billow-.5)*2.4;
        float bank=water.z*exp(-abs(world.y-top)*.84)*smoothstep(.15,.8,.63*wisps+.37*billow);
        float weight=2*f*(.09+density*lerp(.15,1.9,smoothstep(.14,.83,wisps))+2.8*bank);
        total+=weight;
        light+=weight*exposureAt(d);
    }
    return float4(total*end/steps,light*end/steps,beamLight(ray,end),end);
}
float3 airComposite(float3 rgb,float3 ray,float dist,bool sky,float2 uv){
    float nearEnd=min(150,dist);
    float3 sums=float3(.65*nearEnd,.65*nearEnd,0);
    if(climate.w>0){
        float2 coord=uv*viewport.xy/clockAir.w-.5;
        int2 cell=int2(floor(coord));
        float2 sub=frac(coord);
        float weights=0;sums=0;
        [unroll]for(int y=0;y<2;y++)[unroll]for(int x=0;x<2;x++){
            int2 pos=clamp(cell+int2(x,y),0,int2(viewport.xy/clockAir.w)-1);
            float4 v=integrated.Load(int3(pos,0));
            float k=(x?sub.x:1-sub.x)*(y?sub.y:1-sub.y);
            float diff=(v.w-nearEnd)/max(1,.09*nearEnd);
            k/=1+diff*diff;
            weights+=k;
            sums.xy+=v.xy*k*(nearEnd/max(.1,v.w));
            sums.z+=v.z*k;
        }
        sums/=max(weights,1e-7);
    }
    float tail=max(0,dist-150);
    float y0=camera.z+ray.y*150;
    float y1=camera.z+ray.y*dist;
    float a=clamp((fogLayer.z-y0)/fogLayer.w,-8,1);
    float b=clamp((fogLayer.z-y1)/fogLayer.w,-8,1);
    float density=abs(a-b)<.001?exp(a):(exp(a)-exp(b))/(a-b);
    float2 p=camera.xy+ray.xz*min(dist,850)-camera.w*breeze.xy*.31;
    float ribbons=.63+.68*noise(p*.004+float2(0,y1*.03));
    float optical=fogLayer.x*(sky?130:dist)+fogLayer.y*(sums.x+tail*density*ribbons);
    float low=fogLayer.z-1.1;
    // A cool, slowly advected layer between reeds and the water. Vary its
    // height so that banks at different distances do not form a flat stripe.
    float ripple=noise(p*.24+float2(.07*y1,.18*y1));
    float ribbon=exp(-abs(y1-low-.9*(ripple-.5))*.32)*smoothstep(3.75,15,dist);
    float pocket=exp(-abs(y1-low)*.17)*smoothstep(4,13,dist)*(1-smoothstep(22,65,dist));
    if(!sky)optical+=water.z*(.21*ribbon*(.36+noise(p*.12))+.29*pocket*(.5+ripple));
    float trans=exp(-optical*(sky?.38:1));
    float phase=pow(saturate(dot(ray,sun)),10);
    float3 scatter=lerp(mistRGB.rgb,haze(ray),.37)*(.72+.11*solar.w);
    float elevated=smoothstep(-.06,.27,ray.y);
    scatter=lerp(scatter,scatter.bgr*float3(.94,.78,1.12),water.y*elevated);
    float3 c=rgb*trans+scatter*(1-trans);
    if(!sky)c+=water.z*pocket*float3(.006,.011,.005);
    if(!sky)c+=water.z*ribbon*(.34+.66*saturate(sums.y/max(.01,sums.x)))*float3(.009,.016,.006);
    float nearLight=saturate(sums.y/max(.001,sums.x));
    c+=mistRGB.rgb*.064*water.z*nearLight*(1-trans);
    float shafts=(1-exp(-sums.y*fogLayer.y*2.45))*(.095+phase*.63);
    c=lerp(c,beamTint.rgb,saturate(beamTint.w*.295*sums.z));
    return c+shafts*mistRGB.w*sunlight()*exp(-sums.x*fogLayer.y*.42);
}
float2 ringWave(float2 pos){
    float2 cell=floor(pos);
    float seed=random2(cell);
    float2 delta=frac(pos)-.3-.4*float2(seed,random2(cell+15));
    float r=length(delta);
    float t=frac(camera.w*.82+seed*29);
    float strength=saturate(.21+rates.x+rates.y*.48);
    float phase=r-t*.34;
    return delta/max(.001,r)*sin(phase*149)*exp(-abs(phase)*26)*(1-t)*step(seed,strength);
}
float3 reflectedWater(float3 ray,float dist){
    float3 origin=ray*dist;
    float2 xz=origin.xz+camera.xy;
    float2 p=xz-breeze.xy*camera.w*.25;
    float2 wave=(float2(noise(p*float2(2,16)),noise(p*float2(5,32)))-.5)*.64;
    wave+=2.12*ringWave(xz*.97)+.68*ringWave(xz*1.63+8);
    wave*=water.w*lerp(.023,.004,smoothstep(5,80,dist));
    float3 n=normalize(float3(wave.x,1,wave.y));
    float3 r=reflect(ray,n);
    float3 colour=lerp(skyRadiance(r,0),mistRGB.rgb,.30)*.93;
    if(climate.w>=3){
        float4 p=project(origin);
        float2 uv=p.xy/p.w*float2(.5,-.5)+.5;
        float4 scene=mirrorColour.SampleLevel(frameFilter,uv+wave*float2(.54,-.85),0);
        colour=colour*(1-scene.a)+scene.rgb*.83;
    }
    float travel=dist*.038;
    int steps=(climate.w==0||climate.w>=3)?0:climate.w<2?9:18;
    [loop]for(int i=0;i<steps;++i){
        float3 hit=origin+r*travel;
        float4 clipPos=project(hit);
        if(clipPos.w<.15)break;
        float2 uv=clipPos.xy/clipPos.w*float2(.5,-.5)+.5;
        if(any(uv<=0)||any(uv>=1))break;
        float z=sceneZ.Load(int3(int2(uv*viewport.xy),0));
        float gap=clipPos.w-.15/max(1e-7,z);
        if(gap>0&&gap<.17+travel*.39){
            float3 reflected=sceneColour.SampleLevel(frameFilter,uv,0).rgb;
            colour=lerp(reflected,mistRGB.rgb,1-exp(-travel*fogLayer.y));
            break;
        }
        travel*=1.34;
    }
    float f=pow(1-saturate(dot(-ray,n)),4);
    float glint=abs(wave.y)*1.21+abs(wave.x)*.42;
    float rings=dot(ringWave(xz*.62),float2(.21,.13))*water.w;
    glint+=rings*(1-smoothstep(7,20,dist));
    float sunVis=focus.w>0?surfaceSun(origin,float3(0,1,0)):1;
    return lerp(float3(.064,.086,.057),colour,.7+.17*f)+glint*(.7+.3*sunVis)+
        sunlight()*pow(saturate(dot(r,sun)),190)*.49*sunVis*(1-.82*climate.z);
}
// Opposite depth samples cancel the slope of a flat surface. Reject distant
// layers so that silhouettes do not project dark halos onto the background.
float contactVisibility(int2 p,float z){
    float center=.15/max(z,1e-6);
    if(center>32||climate.w<2)return 1;
    float pixels=viewport.y/(2*upAxis.w*center);
    float occ=0;
    [unroll]for(int i=0;i<6;i++){
        float angle=i*2.39996323;
        float r=clamp(pixels*(.025+.025*i),2,29);
        int2 offset=int2(round(float2(cos(angle),sin(angle))*r));
        int2 limit=int2(viewport.xy)-1;
        float2 depths=float2(sceneZ.Load(int3(clamp(p-offset,0,limit),0)),
                             sceneZ.Load(int3(clamp(p+offset,0,limit),0)));
        float2 rise=center-.15/max(depths,1e-6);
        float radius=r/pixels;
        float2 slope=rise*rsqrt(radius*radius+rise*rise);
        float2 weight=1-smoothstep(.16,.49,abs(rise));
        float2 anglePair=slope*weight;
        occ+=saturate(anglePair.x+anglePair.y-.12);
    }
    return 1-.46*occ/6*(1-smoothstep(15,32,center));
}
float4 composePS(Sky input):SV_Target{
    int2 p=int2(input.clip.xy);
    float2 texel=1/viewport.xy;
    float2 uv=input.clip.xy*texel;
    float3 c=sceneColour.Load(int3(p,0)).rgb;
    if(viewport.z>0||forwardAxis.w>0)return float4(c,1);
    float z=sceneZ.Load(int3(p,0));
    float3 ray=normalize(input.ray);
    float d=z>0?min(17000,.15/(z*max(.01,dot(ray,forwardAxis.xyz)))):150;
    if(climate.w>=2){
        // Mild spatial edge filter to soften sub-pixel foliage and wire silhouettes.
        float3 a=sceneColour.SampleLevel(frameFilter,uv+texel*float2(-.62,-.62),0).rgb;
        float3 b=sceneColour.SampleLevel(frameFilter,uv+texel*float2(.62,-.62),0).rgb;
        float3 e=sceneColour.SampleLevel(frameFilter,uv+texel*float2(-.62,.62),0).rgb;
        float3 f=sceneColour.SampleLevel(frameFilter,uv+texel*float2(.62,.62),0).rgb;
        float3 avg=.25*(a+b+e+f);
        float contrast=length(c-avg);
        c=lerp(c,avg,.56*smoothstep(.045,.22,contrast));
    }
    if(z>0&&camera.z>0&&camera.z+ray.y*d<-.002){
        d=camera.z/-ray.y;
        c=reflectedWater(ray,d);
    }
    if(z>0&&camera.z+ray.y*d>.002)c*=contactVisibility(p,z);
    if(grade.w>0){
        float3 bloom=0;
        [unroll]for(int i=0;i<8;i++){
            float a=i*2.39996;
            float2 shift=float2(cos(a),sin(a))*(1.5+i*1.36);
            float3 sampleRgb=sceneColour.SampleLevel(frameFilter,uv+texel*shift,0).rgb;
            bloom+=max(0,sampleRgb-.72);
        }
        c+=grade.w*bloom*.19;
    }
    c=airComposite(c,ray,d,z==0,uv);
    c*=grade.x;
    float lum=dot(c,float3(.2126,.7152,.0722));
    c=lerp(lum.xxx,c,grade.z);
    c=(c-.39)*grade.y+.39;
    float2 edge=uv-.5;
    c*=1-.26*water.y*dot(edge,edge);
    float3 bright=max(c-.66,0);
    c=min(c,.66)+.34*bright/(.34+bright);
    return float4(saturate(c),1);
}
