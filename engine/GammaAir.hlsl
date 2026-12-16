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
    return canopyZ.SampleCmpLevelZero(shadowFilter,p.xy*float2(.5,-.5)+.5,p.z+.00024);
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
    float wind=noise((v.xz+v.y*.43-breeze.xy*camera.w*.24)*1.52);
    float strand=dot(diff,normalize(cross(axis,float3(1,0,1))))/radius;
    float filaments=.78+.22*noise(float2(strand*6,camera.w*.31));
    return vis*(exp(-separation*2.4)+.26*exp(-separation*.31))*
        (.91-.58*along/beamAxis.w)*(.55+.77*wind)*filaments;
}
float4 airPS(Sky input):SV_Target{
    float2 pixel=input.clip.xy*clockAir.w;
    float3 ray=normalize(input.ray);
    float z=sceneZ.Load(int3(int2(pixel),0));
    float end=min(150,.15/max(.000001,z*dot(ray,forwardAxis.xyz)));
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
        float bank=water.z*exp(-abs(world.y-fogLayer.z)*1.42)*smoothstep(.22,.69,wisps);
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
    float ribbon=exp(-abs(y1-fogLayer.z)*.6)*smoothstep(3,28,dist);
    if(!sky)optical+=water.z*.76*ribbon*(.21+noise(p*.12));
    float trans=exp(-optical*(sky?.38:1));
    float phase=pow(saturate(dot(ray,sun)),10);
    float3 scatter=lerp(mistRGB.rgb,haze(ray),.53)*(.78+.11*solar.w);
    float3 c=rgb*trans+scatter*(1-trans);
    if(!sky)c+=water.z*ribbon*(.34+.66*saturate(sums.y/max(.01,sums.x)))*float3(.027,.043,.016);
    float nearLight=saturate(sums.y/max(.001,sums.x));
    c+=mistRGB.rgb*.13*water.z*nearLight*(1-trans);
    float shafts=(1-exp(-sums.y*fogLayer.y*2.45))*(.095+phase*.63);
    c=lerp(c,beamTint.rgb,saturate(beamTint.w*.32*sums.z));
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
    float3 colour=lerp(skyLight(r),mistRGB.rgb,.34)*.83;
    if(climate.w>=3){
        float4 p=project(origin);
        float2 uv=p.xy/p.w*float2(.5,-.5)+.5;
        float4 scene=mirrorColour.SampleLevel(frameFilter,uv+wave*float2(.54,-.85),0);
        colour=colour*(1-scene.a)+scene.rgb*.94;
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
    float glint=abs(wave.y)*1.36+abs(wave.x)*.48;
    float rings=dot(ringWave(xz*.62),float2(.21,.13))*water.w;
    glint+=rings*(1-smoothstep(7,20,dist));
    return lerp(float3(.077,.108,.079),colour,.57+.31*f)+glint+
        sunlight()*pow(saturate(dot(r,sun)),290)*.66;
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
    c*=1-.38*water.y*dot(edge,edge);
    float3 bright=max(c-.66,0);
    c=min(c,.66)+.34*bright/(.34+bright);
    return float4(saturate(c),1);
}
