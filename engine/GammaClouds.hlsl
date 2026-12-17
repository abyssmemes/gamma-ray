// Periodic weather volume. Build the shape field once. During a frame the
// sky and its projected shadow trace the same advected field in world space.
RWTexture3D<float4> cloudSeedOut:register(u0);
Texture3D<float4> cloudSeed:register(t32);
RWTexture2D<float4> cloudDomeOut:register(u0);
RWTexture2D<float> cloudShadowOut:register(u0);

float vaporHash(uint3 id,uint3 period){
    uint3 p=id%period;
    uint v=p.x*1597334677u^p.y*3812015801u^p.z*2798796415u;
    v=(v^(v>>16))*2246822519u;
    return float(v^(v>>13))*(1./4294967296.);
}
float vaporNoise(float3 pos,uint3 period){
    float3 p=pos*period;
    uint3 cell=uint3(p);
    float3 t=frac(p);
    t=t*t*(3-2*t);
    float2 layer;
    [unroll]for(uint z=0;z<2;z++){
        uint3 a=cell+uint3(0,0,z);
        layer[z]=lerp(lerp(vaporHash(a,period),vaporHash(a+uint3(1,0,0),period),t.x),
                      lerp(vaporHash(a+uint3(0,1,0),period),vaporHash(a+uint3(1,1,0),period),t.x),t.y);
    }
    return lerp(layer.x,layer.y,t.z);
}
[numthreads(4,4,4)]
void cloudSeedCS(uint3 id:SV_DispatchThreadID){
    float3 uv=(id+.5)/float3(128,32,128);
    float a=vaporNoise(uv,uint3(4,2,4));
    float b=vaporNoise(uv,uint3(9,3,9));
    float c=vaporNoise(uv,uint3(19,5,19));
    float d=vaporNoise(uv,uint3(43,10,43));
    float e=vaporNoise(uv,uint3(61,14,61));
    cloudSeedOut[id]=float4(.49*a+.28*b+.16*c+.07*d,.6*c+.26*d+.14*e,b,e);
}
// Horizontal coordinates are fractions of the tile, y is fractional height.
float cloudMass(float3 p){
    float3 q=p;
    float drift=driftTime()*2.8;
#ifdef GAMMA_INTEGRATED_WIND
    q.xz-=(2.8*integrated+breeze.xy*12*(p.y-.5)*sin(drift*.013))/cloudPeriod;
#else
    q.xz-=breeze.xy*((drift+12*(p.y-.5)*sin(drift*.013))/cloudPeriod);
#endif
    float4 bulk=cloudSeed.SampleLevel(cloudWrap,q,0);
    float3 detailPos=q*float3(3,2,3);
#ifdef GAMMA_INTEGRATED_WIND
    detailPos.xz+=integrated.yx*float2(-1,1)*(.37/cloudPeriod);
#else
    detailPos.xz+=breeze.yx*float2(-1,1)*(driftTime()*.37/cloudPeriod);
#endif
    float4 detail=cloudSeed.SampleLevel(cloudWrap,detailPos,0);
    float shape=bulk.x+.19*(bulk.y-.5)+.17*(detail.y-.5)+.055*(detail.w-.5);
    // Scalloped bases and variable tops keep an overcast layer from
    // turning into a uniform ceiling when the weather front passes.
    float base=.025+.23*saturate(1.24-bulk.z-.55*bulk.x)+.047*(detail.z-.5);
    float profile=smoothstep(base,base+.14,p.y)*(1-smoothstep(.42+.3*bulk.z,.99,p.y));
    float vapor=shape+climate.z*.37-.657-.19*(1-profile);
    return profile*smoothstep(0,.29,vapor)*smoothstep(0,.18,climate.z);
}
float3 cloudStep(float3 direction){
    return float3(direction.x,0,direction.z)*(cloudDepth/cloudPeriod)/max(.06,direction.y)+float3(0,1,0);
}
float cloudExtinction(float elevation){
    return (3.4+2.6*climate.z)/max(.20,elevation);
}
// Anchor shadow texels to the cloud base, independent of camera movement.
[numthreads(8,8,1)]
void cloudShadowCS(uint3 id:SV_DispatchThreadID){
    float2 uv=(id.xy+.5)/256;
    float3 base=float3(uv.x,0,uv.y),stepDir=cloudStep(sun);
    float tau=0;
    [loop]for(int i=0;i<18;i++)tau+=cloudMass(base+stepDir*((i+.5)/18));
    cloudShadowOut[id.xy]=exp(-tau*cloudExtinction(sun.y)/18);
}
// Stereographic projection of the entire upper hemisphere. The lookup has
// no azimuth seam or camera rotation dependency. Cache lighting separately
// from opacity so the sky, water, and rough reflections share one march.
[numthreads(8,8,1)]
void cloudDomeCS(uint3 id:SV_DispatchThreadID){
    float2 disk=(id.xy+.5)/256-1;
    float r2=dot(disk,disk);
    float3 ray=float3(2*disk.x,1-r2,2*disk.y)/(1+r2);
    if(ray.y<=.025){cloudDomeOut[id.xy]=0;return;}
    float2 hit=camera.xy+ray.xz*((cloudBase-camera.z)/max(.06,ray.y));
    float3 p=float3(hit.x/cloudPeriod,0,hit.y/cloudPeriod);
    float3 stepDir=cloudStep(ray),lightDir=cloudStep(sun);
    float attenuation=cloudExtinction(ray.y)/18;
    float trans=1,ambient=0,direct=0;
    [loop]for(int j=0;j<18;j++){
        float3 at=p+stepDir*((j+.5)/18);
        float density=cloudMass(at);
        [branch]if(density>.001){
            float weight=trans*(1-exp(-density*attenuation));
            float optical=.10*cloudMass(at+lightDir*.06)+.21*cloudMass(at+lightDir*.21)+.34*cloudMass(at+lightDir*.49);
            float light=exp(-optical*cloudExtinction(sun.y));
            ambient+=weight*(.11+.78*at.y+.22*light+.16*(1-density));
            direct+=weight*light*(.65+.35*density);
            trans-=weight;
            if(trans<.008)break;
        }
    }
    cloudDomeOut[id.xy]=float4(ambient,direct,1-trans,0)*smoothstep(.035,.17,ray.y);
}
