// Low-resolution, depth-aware integration of airborne mist and sun visibility.
Texture2D<float4> sceneColour:register(t11);
Texture2D<float4> integrated:register(t12);
Texture2D<float4> mirrorColour:register(t13);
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
// The artist marks a volume of suspended droplets below a gap in the
// canopy. Its axis always follows the sun. Nothing here lights a surface.
float shaftDensity(float3 offset,float depth){
    float f=depth/shaft.x;
    float3 radial=offset+sun*depth;
    float r2=dot(radial,radial)/(beam.w*beam.w);
    return (exp(-r2*1.65)+.19*exp(-r2*.48))*smoothstep(0,.1,f)*(1-smoothstep(.65,1,f));
}
float beamLight(float3 ray,float end){
    if(shaft.y<=0||mistRGB.w<=0||daylight.w<=0)return 0;
    float3 axis=-sun,origin=camera.xzy-beam.xyz;
    float h=dot(ray,axis),z=dot(origin,axis);
    // Intersect the finite cylinder with the visible ray segment, including
    // views parallel to the shaft and views from inside the medium.
    float start=0,stop=end;
    if(abs(h)<1e-5){
        if(z<=0||z>=shaft.x)return 0;
    }else{
        float lo=-z/h,hi=(shaft.x-z)/h;
        start=max(start,min(lo,hi));stop=min(stop,max(lo,hi));
    }
    float3 o=origin-axis*z,v=ray-axis*h;
    float a=dot(v,v),b=dot(o,v),c=dot(o,o)-12*beam.w*beam.w;
    if(a>1e-6){
        float disc=b*b-a*c;
        if(disc<=0)return 0;
        float root=sqrt(disc);
        start=max(start,(-b-root)/a);stop=min(stop,(-b+root)/a);
    }else if(c>=0)return 0;
    if(stop<=start)return 0;
    int steps=climate.w>=3?16:climate.w>=2?10:6;
    float stride=(stop-start)/steps,sum=0;
    [loop]for(int i=0;i<steps;i++){
        float3 d=ray*(start+(i+.5)*stride);
        float3 world=d+camera.xzy;
        float density=shaftDensity(world-beam.xyz,dot(world-beam.xyz,axis));
        float billow=noise((world.xz+world.y*.47-airDrift(world.xz)*.13)*2.5);
        sum+=density*exposureAt(d)*(.24+.76*billow);
    }
    return sum*stride/beam.w;
}
float3 shaftScattering(float optical,float3 ray){
    float phase=.78+.74*pow(saturate(dot(ray,sun)),4);
    float medium=saturate((fogLayer.x+fogLayer.y)*160);
    return sunlight()*phase*mistRGB.w*(1-exp(-.28*shaft.y*medium*optical));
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
        float2 p=(world.xz-airDrift(world.xz)*.52)*.025;
        float wisps=noise(p+world.y*.031)*.74+.26*noise(p*2.81-world.y*.07);
        float density=clamp(exp((fogLayer.z-world.y)/fogLayer.w),.03,2.6);
        float billow=noise(p*4.7+world.y*.16);
        float top=fogLayer.z+(billow-.5)*2.4;
        float bank=water.z*exp(-abs(world.y-top)*.84)*smoothstep(.15,.8,.63*wisps+.37*billow);
        float weight=2*f*(.09+density*lerp(.15,1.9,smoothstep(.14,.83,wisps))+2.8*bank);
        total+=weight;
        light+=weight*exposureAt(d);
    }
    float transmission=cloudTransmission(ray*(end*.5));
    return float4(total*end/steps,light*end/steps*transmission,beamLight(ray,end)*transmission,end);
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
    float2 worldXZ=camera.xy+ray.xz*min(dist,850);
    float2 p=worldXZ-airDrift(worldXZ)*.42;
    float ribbons=.63+.68*noise(p*.004+float2(0,y1*.03));
    float optical=fogLayer.x*(sky?130:dist)+fogLayer.y*(sums.x+tail*density*ribbons);
    float low=fogLayer.z-1.1;
    // A cool, slowly advected layer between reeds and the water. Vary its
    // height so that banks at different distances do not form a flat stripe.
    float ripple=noise(p*.24+float2(.07*y1,.18*y1));
    float tendril=noise(p*.61+float2(.17*y1,.67*y1));
    float drift=noise(p*.071+float2(0,camera.w*.04));
    float ribbon=exp(-abs(y1-low-1.45*(drift-.5)-.75*(ripple-.5))*.68)*smoothstep(3.75,15,dist);
    float pocket=exp(-abs(y1-low)*.17)*smoothstep(4,13,dist)*(1-smoothstep(22,65,dist));
    pocket*=.28+1.44*smoothstep(.24,.77,.59*ripple+.41*tendril);
    if(!sky)optical+=water.z*(.14*ribbon*(.36+noise(p*.12))+.21*pocket*(.5+ripple));
    // Thin the veil at the camera and in the higher, clearer part of the air.
    float clearance=smoothstep(1,12,dist);
    optical*=lerp(.045,1,clearance)*(1-.44*smoothstep(.02,.22,ray.y));
    float trans=exp(-optical*(sky?.31:1));
    float phase=pow(saturate(dot(ray,sun)),10);
    float3 scatter=lerp(linearRGB(mistRGB.rgb),haze(ray),.08)*(.49+.10*solar.w);
    float elevated=smoothstep(-.06,.27,ray.y);
    scatter=lerp(scatter,scatter.bgr*float3(.94,.78,1.12),water.y*elevated);
    float3 c=rgb*trans+scatter*skyScale.rgb*(1-trans);
    // The low bank is denser near the water than above the treeline.
    if(!sky)c+=skyScale.rgb*water.z*float3(.004,.014,.007)*pocket*(.21+ripple);
    if(!sky)c+=skyScale.rgb*water.z*ribbon*(.34+.66*saturate(sums.y/max(.01,sums.x)))*float3(.009,.025,.013);
    float nearLight=saturate(sums.y/max(.001,sums.x));
    c+=skyScale.rgb*scatter*.085*water.z*nearLight*(1-trans);
    [loop]for(int lamp=0;lamp<int(cycle.z);lamp++){
        // Integrate the in-scattered light only over the part of the
        // sphere visible before the nearest receiver.
        float3 center=lampPos[lamp].xyz-camera.xzy;
        float along=dot(center,ray);
        float3 side=center-ray*along;
        float r2=dot(side,side);
        float halfSpan=sqrt(max(0,lampPos[lamp].w*lampPos[lamp].w-r2));
        float a=max(0,along-halfSpan),b=min(dist,along+halfSpan);
        if(b>a){
            float3 dir;
            float3 flux=0;
            [unroll]for(int j=0;j<6;j++)flux+=lampAt(lamp,ray*lerp(a,b,(j+.5)/6.),dir);
            c+=flux*((b-a)/6.)*(fogLayer.x+fogLayer.y)*.63;
            if(along>0&&along<dist)c+=lampRGB[lamp].rgb*lampRGB[lamp].w*exp(-r2*1250)*3*exp(-along*fogLayer.x);
        }
    }
    float shafts=(1-exp(-sums.y*fogLayer.y*2.45))*(.095+phase*.63)*lerp(.05,1,clearance);
    c+=shaftScattering(sums.z,ray);
    return c+shafts*mistRGB.w*sunlight()*.23*exp(-sums.x*fogLayer.y*.42);
}
float2 ringWave(float2 pos){
    float2 cell=floor(pos);
    float seed=random2(cell);
    float2 delta=frac(pos)-.3-.4*float2(seed,random2(cell+15));
    float r=length(delta);
    float t=frac(camera.w*.82+seed*29);
    float strength=saturate(rates.x+rates.y*.35);
    float phase=r-t*.34;
    return delta/max(.001,r)*sin(phase*149)*exp(-abs(phase)*26)*(1-t)*saturate(12*(strength-seed));
}
float3 reflectedWater(float3 ray,float dist){
    float3 origin=ray*dist;
    float2 xz=origin.xz+camera.xy;
    float2 p=xz-airDrift(xz)*.25;
    float2 wave=(float2(noise(p*float2(2,16)),noise(p*float2(5,32)))-.5)*.64;
    float nearWeight=climate.w>=2?1-smoothstep(5.6,7.85,length(xz-camera.xy)):0;
    float2 rings=0;
    [branch]if(nearWeight>0)rings=impactSlopes(xz)*nearWeight*1.57;
    [branch]if(nearWeight<1&&rates.x+rates.y>0)
        rings+=(1-nearWeight)*(1.35*ringWave(xz*.97)+.58*ringWave(xz*1.63+8));
    wave+=rings;
    wave*=water.w*lerp(.023,.004,smoothstep(5,80,dist));
    float3 n=normalize(float3(wave.x,1,wave.y));
    float3 r=reflect(ray,n);
    float3 colour=lerp(skyRadiance(r,0),linearRGB(mistRGB.rgb)*skyScale.rgb,.30)*.83;
    if(climate.w>=3){
        float4 p=project(origin);
        float2 uv=p.xy/p.w*float2(.5,-.5)+.5;
        float2 sampleUV=uv+wave*float2(.54,-.85);
        // Rough, wind-ruffled reflections spread horizontally. Filter
        // premultiplied colour and coverage together across the bank.
        float2 tap=float2(2.6,1.1)*water.w/viewport.xy;
        float4 scene=mirrorColour.SampleLevel(frameFilter,sampleUV,0)*.36;
        [unroll]for(int i=0;i<4;++i){
            float2 signUV=float2((i&1)?1:-1,(i&2)?1:-1);
            scene+=mirrorColour.SampleLevel(frameFilter,sampleUV+signUV*tap,0)*.16;
        }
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
            colour=lerp(reflected,linearRGB(mistRGB.rgb)*skyScale.rgb,1-exp(-travel*fogLayer.y));
            break;
        }
        travel*=1.34;
    }
    float f=pow(1-saturate(dot(-ray,n)),4);
    float glint=abs(wave.y)*1.09+abs(wave.x)*.42;
    glint+=dot(rings,float2(.082,.051))*water.w*(1-smoothstep(7,20,dist));
    float sunVis=cloudTransmission(origin)*(focus.w>0?surfaceSun(origin,float3(0,1,0)):1);
    float3 local=0;
    [loop]for(int k=0;k<int(cycle.z);k++){
        float3 lampDir;
        float3 lamp=lampAt(k,origin,lampDir);
        local+=lamp*pow(saturate(dot(r,lampDir)),74)*.78;
    }
    return local+lerp(skyScale.rgb*float3(.013,.022,.012),colour,.52+.40*f)+skyScale.rgb*glint*.22*(.7+.3*sunVis)+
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
// One screen-space colour transfer from nearby visible surfaces. Samples
// are taken from opaque linear HDR, never from the composited result.
float3 bounceLight(int2 pixel,float3 pos,float3 normal,float3 receiver){
    float range=length(pos);
    if(cycle.w<=0||climate.w<3||range>16||camera.z+pos.y<=.002)return 0;
    float radius=clamp(.65*viewport.y/(2*upAxis.w*range),3,58);
    float3 sum=0;
    [unroll]for(int i=0;i<8;i++){
        float a=i*2.39996323;
        int2 q=pixel+int2(round(float2(cos(a),sin(a))*radius*(.22+.11*i)));
        if(any(q<0)||any(q>=int2(viewport.xy)))continue;
        float z=sceneZ.Load(int3(q,0));
        if(z<=0)continue;
        float2 ndc=(q+.5)/viewport.xy*float2(2,-2)+float2(-1,1);
        float3 other=(forwardAxis.xyz+rightAxis.xyz*rightAxis.w*ndc.x+upAxis.xyz*upAxis.w*ndc.y)*(.15/z);
        float3 diff=other-pos;
        float r2=dot(diff,diff);
        if(r2>.9||other.y+camera.z<.002)continue;
        float facing=saturate(dot(normal,diff)*rsqrt(r2+.002)-.08);
        float3 source=min(sceneColour.Load(int3(q,0)).rgb,.8);
        sum+=source*facing*(1-smoothstep(.05,.9,r2));
    }
    return sum*(cycle.w*.085*(1-smoothstep(9,16,range)))*saturate(sqrt(max(0,receiver))*3+.12);
}
float4 composePS(Sky input):SV_Target{
    int2 p=int2(input.clip.xy);
    float2 texel=1/viewport.xy;
    float2 uv=input.clip.xy*texel;
    float3 c=sceneColour.Load(int3(p,0)).rgb;
    if(viewport.z==9){
        if(climate.w<=0)return float4(0,0,0,1);
        float integratedLight=integrated.SampleLevel(frameFilter,uv,0).z;
        return float4(displayRGB(shaftScattering(integratedLight,normalize(input.ray))),1);
    }
    if(viewport.z>0||forwardAxis.w>0)return float4(c,1);
    float z=sceneZ.Load(int3(p,0));
    float3 ray=normalize(input.ray);
    float d=z>0?min(17000,.15/(z*max(.01,dot(ray,forwardAxis.xyz)))):150;
    float3 pos=ray*d;
    float3 normal=cross(ddx(pos),ddy(pos));
    normal*=rsqrt(max(1e-16,dot(normal,normal)));
    if(dot(normal,ray)>0)normal=-normal;
    if(climate.w>=2){
        // Mild spatial edge filter to soften sub-pixel foliage and wire silhouettes.
        float3 a=sceneColour.SampleLevel(frameFilter,uv+texel*float2(-.62,-.62),0).rgb;
        float3 b=sceneColour.SampleLevel(frameFilter,uv+texel*float2(.62,-.62),0).rgb;
        float3 e=sceneColour.SampleLevel(frameFilter,uv+texel*float2(-.62,.62),0).rgb;
        float3 f=sceneColour.SampleLevel(frameFilter,uv+texel*float2(.62,.62),0).rgb;
        float3 avg=.25*(a+b+e+f);
        float contrast=length(sqrt(max(c,0))-sqrt(max(avg,0)));
        c=lerp(c,avg,.48*smoothstep(.045,.22,contrast));
    }
    if(z>0&&camera.z>0&&camera.z+ray.y*d<-.002){
        d=camera.z/-ray.y;
        c=reflectedWater(ray,d);
    }
    if(z>0&&camera.z+ray.y*d>.002)c=c*contactVisibility(p,z)+bounceLight(p,pos,normal,c);
    return float4(max(airComposite(c,ray,d,z==0,uv),0),1);
}
// One 32x32 stratified log-luminance meter. Limit the influence of very
// bright and very dark samples before reducing in a single thread group.
RWStructuredBuffer<float> adaptEV:register(u7);
StructuredBuffer<float> eyeEV:register(t17);
groupshared float meterLog[256];
[numthreads(16,16,1)]
void adaptCS(uint3 cell:SV_GroupThreadID,uint i:SV_GroupIndex){
    uint w,h;
    sceneColour.GetDimensions(w,h);
    float total=0;
    [unroll]for(uint k=0;k<4;k++){
        float2 uv=(cell.xy*2+float2(k&1,k>>1)+.5)/32;
        float3 rgb=sceneColour.Load(int3(int2(uv*float2(w,h)),0)).rgb;
        total+=log2(clamp(dot(rgb,float3(.2126,.7152,.0722)),.003,1.5));
    }
    meterLog[i]=total;
    GroupMemoryBarrierWithGroupSync();
    [unroll]for(uint stepSize=128;stepSize>0;stepSize>>=1){
        if(i<stepSize)meterLog[i]+=meterLog[i+stepSize];
        GroupMemoryBarrierWithGroupSync();
    }
    if(i==0){
        float target=clamp(log2(.075)-meterLog[0]/1024,-1.5,1.5);
        float previous=adaptEV[0];
        float rate=target<previous?3.2:.92;
        adaptEV[0]=lerp(previous,target,1-exp(-rate*clockAir.x));
    }
}
// Apply one exposure after transparent particles. Compress by peak RGB
// to keep the hue of the bright sky throughout the shoulder.
float3 filmic(float3 c){
    float lum=max(1e-6,dot(c,float3(.2126,.7152,.0722)));
    c=max(0,lerp(lum.xxx,c,grade.z))*pow(lum/.18,grade.y-1);
    float peak=max(c.r,max(c.g,c.b));
    const float knee=.34;
    float excess=max(0,peak-knee);
    float mapped=knee+(1-knee)*excess/(1-knee+excess);
    return c*min(1,mapped/max(peak,1e-6));
}
float4 developPS(Sky input):SV_Target{
    float2 texel=1/viewport.xy;
    float2 uv=input.clip.xy*texel;
    float3 c=sceneColour.Load(int3(int2(input.clip.xy),0)).rgb;
    if(grade.w>0){
        float3 bloom=0;
        [unroll]for(int i=0;i<8;i++){
            float a=i*2.39996;
            float2 shift=float2(cos(a),sin(a))*(1.5+i*1.36);
            float3 sampleRgb=sceneColour.SampleLevel(frameFilter,uv+texel*shift,0).rgb;
            float energy=dot(sampleRgb,float3(.2126,.7152,.0722));
            bloom+=sampleRgb*saturate(1-.53/max(energy,.001));
        }
        c+=grade.w*bloom*.125;
    }
    float2 edge=uv-.5;
    c*=grade.x*exp2(eyeEV[0])*(1-.45*water.y*dot(edge,edge));
    return float4(displayRGB(filmic(c)),1);
}
