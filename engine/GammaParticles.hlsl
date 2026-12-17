// Persistent world-space particles. The clock is bounded by the host.
struct Speck {float3 p;float age;float3 v;float kind;};
RWStructuredBuffer<Speck> moving:register(u6);
StructuredBuffer<Speck> visibleSpecks:register(t13);
float roofAt(float2 world){
    float2 uv=(world-cover.xz)*float2(.5,-.5)/cover.w+.5;
    float h=shelter.Load(int3(clamp(int2(uv*512),0,511),0));
    return max(0,cover.y+(h-.5)*512);
}
float pick(uint id,float k){return random2(float2(id%257+(id/257)*.527,k+id/257));}
[numthreads(64,1,1)]
void moveAir(uint id:SV_DispatchThreadID){
    uint slot=id%16;
    uint impact=(id/16)*11+slot;
    if(clockAir.y>0&&slot<11)recordHit[impact]=0;
    // Small swarms over the channel. Reuse the existing airborne pool.
    // Anchors are fixed in world space and survive camera turns.
    if(marsh.x>0&&slot==15){
        Speck insect=(Speck)0;
        uint group=(id/16)%13;
        insect.kind=-1;
        float seed=pick(id,161);
        // A few insects gather around a lit fixture at dusk. Keep their
        // trajectories in world space and fade them down in precipitation.
        if(group==12&&cycle.z>0&&seed<marsh.z*.31){
            float phase=pick(id,48)*64+camera.w*(1.76+seed*4);
            float reach=.18+.35*pick(id,8);
            insect.p=lampPos[0].xyz+float3(sin(phase)*reach,.12+.22*cos(phase*1.61),cos(phase)*reach);
            insect.p+=float3(.036,.052,.041)*sin(phase*float3(3.3,2.5,5.1));
            insect.kind=6;insect.v.y=1;
        }else if(group!=12&&seed<marsh.z*.22){
            float3 centre=float3(-74+pick(group,28)*4.4-1.6,.38+pick(group,45)*.93,-779.1+pick(group,61)*5.6);
            float t=camera.w*(2.9+seed*9)+pick(id,48)*64;
            float3 flight=float3(sin(t*.53)+.26*cos(t*2.2),.48*sin(t*1.4),cos(t*.81)+.23*sin(t*2.76));
            float2 drift=windAt(centre)*.095;
            insect.p=centre+.32*flight+float3(drift.x,.12*sin(camera.w+group),drift.y);
            insect.kind=6;
        }
        moving[id]=insect;
        return;
    }
    int kind=slot<8?0:slot<11?1:slot==11?2:slot<14?3:4;
#ifdef GAMMA_VAULT
    if(slot>=8)kind=3;
#endif
    float intensity=kind==0?rates.x:kind==1?rates.y:kind==2?rates.z:kind==3?rates.w:climate.x;
    float seed=pick(id,91);
    Speck s=moving[id];
    if(intensity<=0||seed>=intensity){
        s.kind=-1;moving[id]=s;return;
    }
    float dt=clockAir.x;
    float3 eye=camera.xzy;
    // Concentrate one eighth of the drizzle near the viewer. Reuse
    // existing slots and world-space collisions for larger falling drops.
    bool drop=kind==1&&slot==10&&pick(id,108)<.375&&climate.w>=2;
    float radius=drop?6:kind<2?19:kind==2?16:kind==3?4.5:8;
    float range=drop?4.8:kind<2?13:kind==2?9:4;
    float3 d=s.p-eye;
    float3 extent=float3(radius,range,radius);
    bool reset=clockAir.y>0||s.kind<0;
    float lifetime=13+21*pick(id,88);
    if(reset||any(abs(d)>extent)||s.age>lifetime){
        float key=reset?0:floor(camera.w*37);
        float3 r=float3(pick(id,key+1),pick(id,key+17),pick(id,key+39));
        if(reset||s.age>lifetime)d=(r*2-1)*extent;
        else{
            d=frac(d/(2*extent)+.5)*(2*extent)-extent;
            if(s.p.y-eye.y< -range||s.kind==5)d=float3((r.x*2-1)*radius,range-r.y*.2,(r.z*2-1)*radius);
        }
        s.p=eye+d;s.age=reset?pick(id,73)*lifetime:0;s.kind=kind;
        s.v=0;
    }
    if(s.kind==5){
        s.age+=dt;
        if(s.age>.14)s.p.y=eye.y-range-1;
        moving[id]=s;return;
    }
    float2 w=windAt(s.p);
    float flutter=camera.w*(2+seed*3)+seed*74+s.p.z*.63;
    float3 target=float3(w.x,0,w.y);
    if(kind<2){
        target*=kind==0?.74:.91;
        target.y=kind==0?-14-7*seed:drop?-6-2*seed:-3-3*seed;
    }else if(kind==2){
        target*=.74;
        target.y=.61*smoothstep(2,7,length(w));
        target+=float3(sin(flutter),-1.31+.59*cos(flutter*.63),cos(flutter))*(.7+seed*.56);
    }else{
        target*=kind==3?.22:.52;
        target.y=-.057+.32*smoothstep(2,7,length(w));
        target+=float3(cos(flutter*.46),sin(flutter*.53),cos(flutter*.75))*breeze.w*.23;
    }
    if(reset)s.v=target;
    if(pulse.w>0){
        float3 delta=s.p-pulse.xyz;
        float r=length(delta);
        float power=saturate(1-r/4.5);
        s.v+=delta/max(r,.05)*power*power*pulse.w*(kind<2?.24:1);
    }
    float drag=kind<2?5:kind==2?2.6:1.63;
    float retention=exp(-drag*dt);
    float3 previous=s.p;
    s.p+=target*dt+(s.v-target)*((1-retention)/drag);
    s.v=lerp(target,s.v,retention);
    s.age+=dt;
    if(kind<=2&&s.p.y<=roofAt(s.p.xz)){
        float surface=roofAt(s.p.xz);
        if(kind<2&&previous.y>=surface&&previous.y>s.p.y&&dt>0){
            // Intersect the last flight segment instead of stamping at the
            // overshot endpoint. Check the bank again at the crossing.
            float f=saturate((previous.y-surface)/(previous.y-s.p.y));
            float2 xz=lerp(previous.xz,s.p.xz,f);
            float top=roofAt(xz);
            if(top>surface+.01&&previous.y>=top){
                surface=top;
                f=saturate((previous.y-top)/(previous.y-s.p.y));
                xz=lerp(previous.xz,s.p.xz,f);
            }
            float strength=kind==0?lerp(.65,1.12,seed):drop?.86:.23;
            float age=dt*(1-f);
            bool openWater=surface<.002&&roofAt(xz)<.002;
            recordHit[impact]=float4(xz,camera.w-age,openWater?strength:-strength);
            s.kind=5;s.p=float3(xz.x,surface+.006,xz.y);s.age=age;
            s.v=float3(strength,openWater?1:0,0);
        }else s.p.y=eye.y-range-1;
    }
    moving[id]=s;
}
struct AirPixel {
    float4 clip:SV_Position;
    float2 coord:TEXCOORD0;
    nointerpolation float4 data:TEXCOORD1;
    nointerpolation float3 delta:TEXCOORD2;
    nointerpolation float4 spray:TEXCOORD3;
    nointerpolation float defocus:TEXCOORD4;
};
#ifdef GAMMA_VAULT
// Analytic trajectories use world time. The same packet of metal droplets
// follows the arc on every frame, even during a camera pan or a pause.
AirPixel dischargeVS(uint v,uint id){
    AirPixel o=(AirPixel)0;
    o.clip=float4(-3,-3,0,1);
    uint sampleID=id+53*uint(floor(camera.w-arcSource.w+.5));
    float seed=pick(sampleID,4);
    float age=arcSource.w-(id%3==1?.102:0)-.036*pick(sampleID,8);
    float life=.31+.52*pick(sampleID,3);
    if(id==0){age=arcSource.w;life=.19;}
    if(age<0||age>=life)return o;
    float theta=6.283185*pick(sampleID,9);
    float speed=.43+1.53*seed;
    float3 velocity=float3(cos(theta)*speed,-1.82+2.96*pick(sampleID,5),sin(theta)*speed-.41);
    if(id==0)velocity=0;
    float3 d=arcSource.xyz-camera.xzy+age*velocity;
    if(id!=0){d.y-=4.905*age*age;velocity.y-=9.81*age;}
    float z=dot(d,forwardAxis.xyz);
    if(z<.18||d.y+camera.z<.105||z>19)return o;
    float2 q=float2(v==1||v==4||v==5?1:-1,v==2||v==3||v==5?1:-1);
    float2 projected=float2(dot(velocity,rightAxis.xyz),dot(velocity,upAxis.xyz));
    float2 tangent=normalize(projected+float2(.00001,0));
    float w=max(.004,.00145*upAxis.w*z);
    float len=w+length(projected)*.009;
    if(id==0){w=.135;len=.135;}
    float2 xy=tangent*q.y*len+float2(tangent.y,-tangent.x)*q.x*w;
    o.clip=project(d+rightAxis.xyz*xy.x+upAxis.xyz*xy.y);
    o.clip.xy+=jitter.xy*o.clip.w;
    o.coord=q;o.delta=d;o.data=float4(id==0?7:6,age,1-age/life,z);
    return o;
}
#endif
AirPixel speckVS(uint v:SV_VertexID,uint id:SV_InstanceID){
#ifdef GAMMA_VAULT
    if(id<42&&arcSource.w<.98)return dischargeVS(v,id);
#endif
    Speck s=visibleSpecks[id];
    AirPixel o=(AirPixel)0;
    o.clip=float4(-3,-3,0,1);
    float3 d=s.p-camera.xzy;
    float z=dot(d,forwardAxis.xyz);
    if(s.kind<0||z<.28||z>27||abs(dot(d,rightAxis.xyz))>z*rightAxis.w+1||
        abs(dot(d,upAxis.xyz))>z*upAxis.w+1)return o;
    float seed=pick(id,12);
    float2 q=float2(v==1||v==4||v==5?1:-1,v==2||v==3||v==5?1:-1);
    int kind=int(s.kind);
    if(kind<2&&reflectionControl.y==1)return o;
    float coverY=roofAt(s.p.xz);
    float alpha=smoothstep(.3,1,z);
    if(kind<=2&&s.p.y<coverY)return o;
    if(kind==3)alpha*=s.p.y<coverY?1:.30*(1-rates.x);
    if(kind==2||kind==4){
        float density=focus.w*max(standDensity(s.p.xz),.74*standDensity(s.p.xz-breeze.xy*3));
        // Also account for placed groves on otherwise bare terrain.
        float2 upstream=s.p.xz-clamp(breeze.xy*1.6,-4,4);
        float canopy=0;
        [unroll]for(int j=0;j<8;j++){
            float3 gap=float3(upstream.x,s.p.y,upstream.y)-crowns[j].xyz;
            gap.y*=.45;
            float radius2=crowns[j].w*crowns[j].w;
            canopy=max(canopy,saturate((radius2-dot(gap,gap))/max(.01,radius2)));
        }
        alpha*=max(canopy,smoothstep(.015,.24,density))*(1-smoothstep(10,26,s.p.y-coverY));
        if(kind==4){
            // Wind carries pollen under crowns too. A low ceiling and rain
            // reduce its contribution. Reject particles below the water.
            float below=1-smoothstep(.15,1.4,coverY-s.p.y);
            float source=max(below,.72*canopy*smoothstep(2,5,coverY));
            alpha*=(1-rates.x)*(1-.93*rates.y)*source*smoothstep(.03,.45,s.p.y);
        }
    }
    float2 axis=float2(0,1);
    float width=.01,height=.01;
    if(kind<2){
        float2 lineDir=float2(dot(s.v,rightAxis.xyz),dot(s.v,upAxis.xyz));
        axis=normalize(lineDir+float2(.0001,0));
        width=max(.002,z*.0011)*(kind==0?1:.74);
        height=max(width,min(z*.041,length(lineDir)*(kind==0?.007:.0058)));
        alpha*=kind==0?.48:.43;
    }else if(kind==2){
        float angle=seed*77+camera.w*(1.8+seed*3)+.28*dot(s.v,rightAxis.xyz);
        axis=float2(cos(angle),sin(angle));
        width=(.038+.036*seed)*(.29+.71*abs(cos(angle*1.7)));
        height=.057+.062*seed;
        // Post-TAA leaves can cross an entire patch of sky in a frame.
        // Fade by projected size (also covers zoom), and soften the edge
        // by the projected shutter travel without changing the trajectory.
        float span=height/max(.001,z*upAxis.w);
        alpha*=.94*(1-smoothstep(.045,.14,span));
        float3 transverse=s.v-d*(dot(s.v,forwardAxis.xyz)/z);
        o.defocus=saturate(.004*length(transverse)/max(width,.01)+smoothstep(.04,.13,span)*.4);
    }else if(kind==6){
        width=max(.006+.003*seed,z*.0021);height=width*.74;
        if(s.v.y>0)alpha*=smoothstep(0,.42,lampRGB[0].w);
        float angle=seed*52+camera.w*6;
        axis=float2(cos(angle),sin(angle));
        alpha*=.84*(1-smoothstep(5,9,z))*(.78+.22*sin(camera.w*39+seed*91));
    }else if(kind==5){
        // Short ballistic spray. Solid impacts spread more laterally.
        float t=s.age,energy=s.v.x;
        float speed=(.55+.27*s.v.y)*sqrt(energy);
        float fall=4.905*t*t;
        float reach=(.52-.24*s.v.y)*energy*t;
        float rise=t*speed;
        float centre=rise*.84-fall;
        d.y+=centre;
        width=max(z*.0015,.006+reach);
        height=max(z*.0012,.005+rise*.35);
        // Three droplets with different launch angles share one quad.
        // Store offsets relative to the ballistic centre in quad units.
        o.spray=float4(reach/width,rise*upAxis.y/height,
            max(.0017,z*.00074)/float2(width,height));
        alpha*=.48*energy*(1-smoothstep(.021,.121,t));
    }else{
        width=height=max(.002+seed*.006,z*.0025);
        alpha*=kind==3?.78:.87;
#ifdef GAMMA_VAULT
        width=height=max(.0014+seed*.0031,z*.00118);
#endif
    }
    // A particle has its own depth. Spread its footprint with the lens
    // and conserve the integrated opacity of small points of light.
    if(optics.y!=0&&(kind==2||kind==3||kind==4||kind==6)){
        float radius=abs(signedBlur(z))*z*(2*upAxis.w/viewport.y);
        float2 size=float2(width,height);
        float2 enlarged=sqrt(size*size+radius*radius);
        o.defocus=max(o.defocus,smoothstep(.08,1.25,radius/width));
        alpha*=width*height/(enlarged.x*enlarged.y);
        width=enlarged.x;height=enlarged.y;
    }
    if(alpha<.007)return o;
    float2 ext=axis*q.y*height+float2(axis.y,-axis.x)*q.x*width;
    o.clip=project(d+rightAxis.xyz*ext.x+upAxis.xyz*ext.y);
    // Transparent particles are drawn on the resolved pixel grid.
    o.clip.xy+=jitter.xy*o.clip.w;
    o.coord=q;o.data=float4(kind,seed,alpha,z);o.delta=d;
    return o;
}
float4 speckPS(AirPixel p,out float4 coverage:SV_Target1):SV_Target0{
    float z=sceneZ.Load(int3(int2(p.clip.xy),0));
    float mask=saturate((.15/max(1e-7,z)-p.data.w)*9);
    clip(mask-.001);
    int kind=int(p.data.x);
    float2 q=p.coord;
    float a=mask*p.data.z;
    float seed=p.data.y;
#ifdef GAMMA_VAULT
    if(kind>=6){
        float t=p.data.y;
        float3 intensity=lerp(float3(7.3,3.2,.71),float3(1.5,.16,.008),saturate(2.4*t));
        a*=exp2(-4*q.x*q.x-2*q.y*q.y);
        if(kind==7){
            float r2=dot(q,q);
            float spark=exp(-t*29)+.76*exp(-abs(t-.102)*55);
            a=mask*spark*(exp(-r2*83)+.26*exp(-r2*5));
            intensity=float3(3.5,5.7,9.5);
        }
        a*=exp(-.077*p.data.w);
        coverage=float4(1,0,0,saturate(a));
        return float4(intensity,saturate(a));
    }
#endif
    float light=exposureAt(p.delta)*cloudTransmission(p.delta);
    float back=pow(saturate(dot(normalize(p.delta),sun)),5);
    float3 colour;
    if(kind==5){
        float drops=0;
        [unroll]for(int j=0;j<3;j++){
            float u=frac(seed*17+j*.39);
            float2 centre=float2((j-1)*(.44+.44*u)+.18*(u-.5),.51*(frac(u*7.1)-.5));
            float2 offset=(q-centre*p.spray.xy)/p.spray.zw;
            offset.y*=.72;
            drops+=exp2(-dot(offset,offset)*1.35)*(.63+.37*u);
        }
        a*=saturate(drops);
        colour=linearRGB(mistRGB.rgb)*skyScale.rgb*.82+.38*sunlight()*light;
    }else if(kind<2){
        a*=saturate(1-abs(q.x))*saturate(1-q.y*q.y);
        // No emissive floor. Overcast night rain receives very little
        // skylight, with a stronger highlight only towards a lit opening.
        float3 ambient=linearRGB(mistRGB.rgb)*skyScale.rgb*(.48+.35*cycle.x);
        colour=ambient+skyScale.rgb*(.15*cycle.x)+sunlight()*light*(.17+.53*back);
    }else if(kind==6){
        float body=saturate(1-dot(q*float2(1.6,2.4),q*float2(1.6,2.4)));
        float2 wing=float2(q.x-.18,abs(q.y)-.46);
        float wings=saturate(1-dot(wing*float2(2.8,2.6),wing*float2(2.8,2.6)));
        float glint=.35+.65*pow(abs(sin(camera.w*33+seed*67)),4);
        a*=lerp(saturate(body+.78*wings),.56*saturate(1-dot(q,q)),p.defocus);
        colour=float3(.012,.008,.005)+sunlight()*light*(.018+glint*wings*(.44+back));
    }else if(kind==2){
        float vein=abs(q.x+.13*sin(q.y*3));
        float edge=1-q.y*q.y-vein*(1.25+.21*sin(15*q.y));
        float pixel=max(.001,fwidth(edge)+p.defocus);
        a*=saturate(.5+edge/pixel);
        float ridge=1-smoothstep(.018,.054+fwidth(vein),vein);
        float veinMap=abs(frac(q.y*3.6-vein*1.75+seed)-.5);
        float ribs=(1-smoothstep(.01,.095,veinMap))*(1-smoothstep(.028,.092,fwidth(q.y)));
        colour=linearRGB(lerp(float3(.59,.186,.042),float3(1,.68,.12),seed));
        colour*=(.25*solar.w+sunlight()*light*(.85+.44*back))*(.84+.18*ridge+.12*ribs);
    }else{
        float g=saturate(1-dot(q,q));
        float density=mistRGB.w*(.23+.55*mistPocket(p.delta+camera.xzy))*light;
        float3 lit=light*sunlight();
        a*=g*g*(.09+dot(lit,float3(.2126,.7152,.0722))*(.55+.85*back+.76*density));
        colour=kind==3?float3(1,.83,.55):float3(1,.66,.13);
        colour*=.58+lit*(.32+1.32*density);
        if(kind==4){
            float golden=cycle.x*(.17+.83*light)*(.65+.35*sin(seed*57+camera.w*2));
            a+=mask*p.data.z*g*g*golden*(.49+1.9*density);
            colour+=float3(1,.79,.31)*golden*.84;
        }
    }
#ifdef GAMMA_VAULT
    if(kind==3){colour=.024;a=mask*p.data.z*pow(saturate(1-dot(q,q)),2)*(.28+.54*seed);}
#endif
    float3 lampDirection;
    colour*=lerp(float3(.35,.47,.70),float3(1,1,1),cycle.x);
    float lampEnergy=0;
    uint2 nearby=lightCandidates(camera.xzy+p.delta);
    [loop]for(int i=0;i<int(cycle.z)||any(nearby);i++){
        float scatter=kind==6?lerp(.055,.23,smoothstep(.07,.49,abs(q.y))):.23;
        float3 flux;
        if(i<int(cycle.z))flux=lampAt(i,p.delta,lampDirection);
        else flux=nextLight(nearby,camera.xzy+p.delta,lampDirection);
        if(kind<2){
            if(reflectionControl.y==2)continue;
            float alignment=saturate(dot(normalize(p.delta),lampDirection));
            lampEnergy+=dot(flux,float3(.28,.58,.14));
            scatter=(.37+.62*alignment*alignment)/(1+.24*lampEnergy);
        }
#ifdef GAMMA_VAULT
        if(kind==3)scatter=.51+.67*saturate(dot(normalize(p.delta),lampDirection));
#endif
        colour+=flux*scatter;
    }
    if(kind<2){
        float local=smoothstep(.003,.17,lampEnergy);
        float natural=saturate(cycle.x+marsh.y+.22*light*(1-climate.z));
        a*=lerp(.12+.86*natural,1,local);
    }
    // Scene fog was resolved before drawing transparent particles. Apply
    // only the fraction in front of this particle, not the whole column.
    if(climate.w>0&&kind==2){
        float4 air=resolveAir(p.clip.xy/viewport.xy,min(150,length(p.delta)),false);
        colour=colour*exp(-air.w)+air.rgb;
    }else if(climate.w>0){
        float2 dims=floor(viewport.xy/clockAir.w);
        int2 cell=min(int2(dims)-1,int2(p.clip.xy*dims/viewport.xy));
        float4 air=integrated.Load(int3(cell,0));
        float end=airEnd((float2(cell)+.5)*(viewport.xy/dims));
        float ratio=saturate(length(p.delta)/max(.1,end));
        float trans=exp(-air.w*ratio);
        float weight=air.w<.001?ratio:(1-trans)/max(.0001,1-exp(-air.w));
        colour=colour*trans+air.rgb*weight;
    }
    // SRC_ALPHA / INV_SRC_ALPHA accumulates the union of visible layers.
    coverage=float4(1,0,0,saturate(a));
    return float4(colour,saturate(a));
}
