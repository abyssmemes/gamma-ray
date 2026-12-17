// Two instance streams use the same first 32 bytes. The input also carries
// world bounds and command ranges, the compacted stream only transforms.
struct PlacementInput {
    float4 originScale:INSTANCE0;
    float2 rotation:INSTANCE1;
    uint params:INSTANCE2;
};
cbuffer InstanceHistory:register(b5){float4 previousPose[512];}
float3 rotatePlacement(float3 p,PlacementInput t){
    float2 r=t.rotation;
    return float3(r.x*p.x+r.y*p.z,t.originScale.w*p.y,r.x*p.z-r.y*p.x);
}
// Two damped springs per 25 cm patch. Each thread owns its wrapped cell,
// including when the window moves. No neighbour reads until the VS pass.
// Woody growth has a separate, slower restoring spring. Its horizontal
// displacement and velocity share the same 16 m toroidal patch grid.
struct GrassState {float4 pose;float4 velocity;float4 limb;};
RWStructuredBuffer<GrassState> grassWrite:register(u0);
StructuredBuffer<GrassState> grassRead:register(t18);
StructuredBuffer<GrassState> previousGrass:register(t26);
uint grassIndex(int2 cell){return (cell.x&63)+64*(cell.y&63);}
float marginOutsideView(float2 d,bool prior){
    // Horizontal frustum widened for the vertical span of the plants.
    float4 front=prior?oldForward:forwardAxis,side=prior?oldRight:rightAxis;
    float z=dot(d,front.xz)+abs(front.y)*2.5;
    return max(-z,abs(dot(d,side.xz))-side.w*max(0,z));
}
float2 grassBend(float2 p,bool prior){
    float time=prior?oldForward.w:camera.w;
    float4 wind=prior?oldBreeze:breeze;
    float phase=dot(p,float2(.81,1.43));
    float delay=.07+.055*sin(phase);
    float2 movement=windField(float3(p.x,0,p.y),time-delay,wind);
    float2 flutter=float2(sin(phase*2+time*4.1),cos(phase*1.73-time*3.55));
    movement+=flutter*.37*wind.w*saturate(length(wind.xy));
    return movement*(.32/sqrt(6.25+dot(movement,movement)));
}
[numthreads(8,8,1)]
void grassCS(uint3 id:SV_DispatchThreadID){
    int2 cell=int2(floor(camera.xy*4))+int2(id.xy)-32;
    int2 old=cell-int2(grassGrid.xy);
    uint address=grassIndex(cell);
    bool fresh=grassGrid.z>0||any(old< -32)||any(old>=32);
    GrassState s=(GrassState)0;
    if(!fresh)s=grassWrite[address];
    float2 p=cell*.25,d=p-camera.xy;
    float r2=dot(d,d);
    bool nearView=r2<7.5*7.5&&(r2<3*3||marginOutsideView(d,false)<2.5);
    float2 delta=p-grassBody.xz;
    bool recovering=dot(s.pose.zw,s.pose.zw)+.01*dot(s.velocity.zw,s.velocity.zw)>1e-7;
    bool returning=dot(s.limb.xy,s.limb.xy)+.01*dot(s.limb.zw,s.limb.zw)>1e-8;
    if(!recovering){s.pose.zw=0;s.velocity.zw=0;}
    if(!returning)s.limb=0;
    if(!nearView){
        s.pose.xy=0;s.velocity.xy=float2(1000,0); // initialise from wind on re-entry
        if(!recovering&&!returning){grassWrite[address]=s;return;}
    }
    float2 wind=0;
    if(nearView){
        wind=grassBend(p,false);
        if(fresh||s.velocity.x>999){s.pose.xy=wind;s.velocity.xy=0;}
    }
    float dt=clockAir.x*.25;
    float2 travel=grassTravel.xy;
    float2 direction=travel/max(.001,length(travel));
    float moving=saturate(length(travel)/max(.001,clockAir.x));
    [unroll]for(int i=0;i<4;++i){
        if(nearView){
            s.velocity.xy+=dt*(64*(wind-s.pose.xy)-9*s.velocity.xy);
            s.pose.xy+=dt*s.velocity.xy;
        }
        if(recovering||returning||dot(delta,delta)<6){
            // Sweep the moving body. Release behind the heel instead of
            // reversing the stalk as soon as the centre passes over it.
            float2 gap=delta+travel*(.75-.25*i);
            float radius=length(gap);
            bool touching=radius<grassBody.w&&dot(gap,direction)>lerp(-1.,-.08,moving);
            float2 push=0;
            if(touching){
                float2 outward=gap+direction*(.18*moving);
                push=.62*(1-smoothstep(.16,grassBody.w,radius))*outward/max(.08,length(outward));
            }
            float k=touching?26:8;
            s.velocity.zw+=dt*(k*k*(push-s.pose.zw)-(touching?40:8)*s.velocity.zw);
            s.pose.zw+=dt*s.velocity.zw;
            float2 wanted=push*.30;
            s.limb.zw+=dt*((touching?138:57)*(wanted-s.limb.xy)-10*s.limb.zw);
            s.limb.xy+=dt*s.limb.zw;
            s.limb.xy*=min(1,.20*rsqrt(max(1e-8,dot(s.limb.xy,s.limb.xy))));
        }
    }
    grassWrite[address]=s;
}
float4 poseAt(int2 cell,bool prior){
    uint index=grassIndex(cell);
    return prior?previousGrass[index].pose:grassRead[index].pose;
}
float4 sampleGrass(float2 p,bool prior){
    int2 c=int2(floor(p*4));
    float2 f=frac(p*4);
    float4 a=lerp(poseAt(c,prior),poseAt(c+int2(1,0),prior),f.x);
    float4 b=lerp(poseAt(c+int2(0,1),prior),poseAt(c+1,prior),f.x);
    return lerp(a,b,f.y);
}
float2 limbAt(int2 cell,bool prior){
    uint k=grassIndex(cell);
    return prior?previousGrass[k].limb.xy:grassRead[k].limb.xy;
}
float2 sampleLimb(float2 p,bool prior){
    int2 c=int2(floor(p*4));
    float2 f=frac(p*4);
    return lerp(lerp(limbAt(c,prior),limbAt(c+int2(1,0),prior),f.x),
                lerp(limbAt(c+int2(0,1),prior),limbAt(c+1,prior),f.x),f.y);
}
float3 swayingPosition(Building v,PlacementInput t,bool prior,out float2 tilt){
    float3 world=rotatePlacement(v.position,t)+t.originScale.xyz;
    tilt=0;
    if((response.x>0||response.y>0)&&climate.w>0){
        bool woody=response.y>0;
        float h=max(0,world.y-t.originScale.y);
        float flex=1,slope=0;
        // Resolve local flutter only while it is visible. A distant
        // clump shares a single gust phase at its root in all passes.
        float2 offset=t.originScale.xz-camera.xy+(prior?eyeStep.xz:0);
        float range2=dot(offset,offset);
        float2 bend=0;
        [branch]if(woody){
            bend=treeBend(t.originScale.xz,world-t.originScale.xyz,range2,response.x>0,prior,tilt);
        }else{
            float f=saturate(h/1.78);
            flex=f*f*(3-2*f);
            slope=6*f*(1-f)/1.78;
            float farWind=smoothstep(14*14,26*26,range2);
            [branch]if(farWind>0){
                float4 air=prior?oldBreeze:breeze;
                float phase=dot(t.originScale.xz,float2(.21,.17))-(prior?oldForward.w:camera.w)*1.44;
                bend=air.xy*((.65+.35*sin(phase))*rsqrt(12+dot(air.xy,air.xy))*.28);
                bend*=1-smoothstep(55*55,110*110,range2);
            }
            [branch]if(farWind<1)bend=lerp(grassBend(world.xz,prior),bend,farWind);
        }
        // Body contact must not follow camera bob, crouch or sideways lean.
        float4 actor=prior?previousBody:float4(grassBody.xyz,grassTravel.z);
        [branch]if(response.w>0&&grassGrid.w>0&&range2<14*14){
            float2 root=world.xz;
            if(v.normal.w>0){
                float2 pivot=(float2(v.normal.w,v.color.a)*255-128)*.01;
                root=t.originScale.xz+rotatePlacement(float3(pivot.x,0,pivot.y),t).xz;
            }
            float2 d=root-camera.xy+(prior?eyeStep.xz:0);
            float range=length(d);
            float weight=(1-smoothstep(4.5,7,range))*
                (1-smoothstep(1,1.9,marginOutsideView(d,prior))*smoothstep(1.6,2.5,range));
            [branch]if(weight>0){
                float4 state=sampleGrass(root,prior);
                float level=1-smoothstep(.4,1.1,abs(t.originScale.y-actor.y));
                float2 contact=state.zw*level;
                // Loaded shoots lean from the base and retain a sloping tip.
                float load=weight*smoothstep(.015,.32,length(contact));
                float gain=rcp(1+.44*h);
                flex=lerp(flex,min(1.22,h*gain),load);
                slope=lerp(slope,h*gain<1.22?gain*gain:0,load);
                float2 target=state.xy*(1-saturate(length(contact)*1.55))+contact;
                target*=min(1,.64*rsqrt(max(.0001,dot(target,target))));
                bend=lerp(bend,target,weight);
            }
        }
#ifndef GAMMA_RIGID_TIPS
        // Wood and leaves follow one spring. Lock the central trunk,
        // then increase the response towards the outer branch tips.
        [branch]if(woody&&grassGrid.w>0&&range2<14*14){
            float3 rel=world-actor.xyz;
            float shoulder=1.65-.56*actor.w;
            float height=smoothstep(.12,.65,rel.y)*(1-smoothstep(shoulder,shoulder+.5,rel.y));
            float tip=smoothstep(.48,1.14,length(world.xz-t.originScale.xz))*smoothstep(.18,.65,h);
            if(height*tip>0&&dot(rel.xz,rel.xz)<9){
                float2 push=sampleLimb(world.xz,prior);
                float2 flexTip=push*(height*tip*(1-smoothstep(2,3,length(rel.xz))));
                world.xz+=flexTip;
                world.y-=.38*dot(flexTip,flexTip);
                tilt+=flexTip*.56;
            }
        }
#endif
        world.xz+=bend*flex;
        // Lower the tip as the stalk bends and rotate the shading normal
        // with the local slope. The foot remains fixed even in strong wind.
        float horizontal2=dot(bend,bend)*flex*flex;
        world.y-=horizontal2/max(.01,h+sqrt(max(0,h*h-horizontal2)));
        tilt+=bend*slope;
    }
    return world-camera.xzy;
}
// Four byte-packed influences per vertex in the final, material-sorted
// vertex order. Both palettes transform the very same bind-pose point.
StructuredBuffer<uint2> jointWeights:register(t35);
cbuffer SkinPose:register(b6){float4 jointRow[384];}
void skinVertex(inout Building v,uint vertex,bool prior){
    uint2 packed=jointWeights[vertex];
    float4 a=0,b=0,c=0;
    [unroll]for(uint i=0;i<4;++i){
        uint k=3*((packed.x>>(8*i))&255)+(prior?192:0);
        float w=((packed.y>>(8*i))&255)/255.;
        a+=w*jointRow[k];b+=w*jointRow[k+1];c+=w*jointRow[k+2];
    }
    float4 p=float4(v.position,1);
    float3 n=v.normal.xyz*2-1;
    v.position=float3(dot(a,p),dot(b,p),dot(c,p));
    float3 rotated=float3(dot(a.xyz,n),dot(b.xyz,n),dot(c.xyz,n));
    v.normal.xyz=.5+.5*rotated*rsqrt(max(1e-8,dot(rotated,rotated)));
}
SurfacePixel instanceVS(Building v,float2 uv:TEXCOORD,PlacementInput t,uint vertex:SV_VertexID){
    Building rest=v;
    bool skinned=(t.params&0x8000)!=0;
    [branch]if(skinned)skinVertex(v,vertex,false);
    SurfacePixel o;
    float2 tilt;
    o.delta=swayingPosition(v,t,false,tilt);
    o.motion=0;
    o.lodBits=t.params;
    uint slot=t.params>>16;
    if((t.params&0x6000u)!=0)slot=(slot&512u)!=0?65535u:slot&511u;
    [branch]if(eyeStep.w>0&&viewport.w==0&&(skinned||slot!=0||response.x>0||response.y>0)){
        float2 ignored;
        PlacementInput old=t;
        [branch]if(slot!=0&&slot!=65535){
            old.originScale=previousPose[2*slot-2];
            old.rotation=previousPose[2*slot-1].xy;
        }
        [branch]if(skinned)skinVertex(rest,vertex,true);
        precise float3 oldPosition=swayingPosition(rest,old,true,ignored);
        precise float3 displacement=oldPosition-o.delta;
        o.motion=slot==65535?float3(4,0,0):displacement;
    }
    float3 projection=o.delta;
    if(viewport.w>0)projection.y=-projection.y-2*camera.z;
    // EQUAL shading uses this independently compiled depth pass. Both
    // programs must preserve the same floating point evaluation order.
    precise float4 rasterPosition=project(projection);
    o.clip=rasterPosition;
    o.normal=rotatePlacement(v.normal.xyz*2-1,t)/t.originScale.w;
    o.normal.y-=dot(o.normal.xz,tilt);
    o.albedo=v.color.rgb;
    o.rest=v.position*t.originScale.w;
    o.uv=uv;
    return o;
}
struct ShadowPoint {float4 pos:SV_Position;float2 uv:TEXCOORD0;nointerpolation uint lodBits:TEXCOORD2;};
ShadowPoint instanceShadowVS(Building v,float2 uv:TEXCOORD,PlacementInput t,uint vertex:SV_VertexID){
    [branch]if((t.params&0x8000)!=0)skinVertex(v,vertex,false);
    float2 tilt;
    float3 d=swayingPosition(v,t,false,tilt);
    ShadowPoint o;
    o.lodBits=t.params;
    o.pos=shadowClip(d);o.uv=float2(uv.x,1-uv.y);
    return o;
}
// Same clip position as instanceVS. No previous wind, motion or
// shading outputs in the depth pass. Only alpha needs an interpolator.
struct DepthPoint {float4 pos:SV_Position;float2 uv:TEXCOORD0;float waterline:TEXCOORD1;nointerpolation uint lodBits:TEXCOORD2;};
DepthPoint instanceDepthVS(Building v,float2 uv:TEXCOORD,PlacementInput t,uint vertex:SV_VertexID){
    [branch]if((t.params&0x8000)!=0)skinVertex(v,vertex,false);
    float2 tilt;
    float3 d=swayingPosition(v,t,false,tilt);
    DepthPoint o;
    o.lodBits=t.params;
    o.waterline=viewport.w>0?camera.z+d.y-.025:1;
    if(viewport.w>0)d.y=-d.y-2*camera.z;
    precise float4 rasterPosition=project(d);
    o.pos=rasterPosition;
    o.uv=uv;
    return o;
}
void cutoutDepthPS(DepthPoint p){
    detailClip(p.pos.xy,p.lodBits);
    clip(p.waterline);
    if(factors.z<0)discard;
    if(factors.z>1.5)clip(filteredBase(float2(p.uv.x,1-p.uv.y),p.pos.w).a-.38);
}
void cutoutShadowPS(ShadowPoint p){
    if(factors.z<0)discard;
    detailClip(p.pos.xy,p.lodBits);
    if(factors.z>1.5)clip(baseOcclusion.Sample(tiled,p.uv).a-.38);
}
ByteAddressBuffer inputRows:register(t10);
RWByteAddressBuffer survivors:register(u4);
RWByteAddressBuffer meshCommands:register(u5);
cbuffer MeshCount:register(b2){uint candidateCount,spreadCount;uint2 meshPad;}
[numthreads(64,1,1)]
void instanceCS(uint id:SV_DispatchThreadID){
    if(id>=candidateCount)return;
    uint src=id*64;
    uint4 mid=inputRows.Load4(src+32);
    float3 center=asfloat(mid.xyz)-camera.xzy;
    float3 halfBox=asfloat(inputRows.Load3(src+48));
    uint4 rot=inputRows.Load4(src+16);
    // A skinned pose can exceed the rest bounds.
    if(!(rot.w&0x8000u)&&!visibleVolume(center,halfBox,24))return;
    uint offset;
    meshCommands.InterlockedAdd(mid.w*20+4,1,offset);
    uint dest=(rot.z+offset)*32;
    survivors.Store4(dest,inputRows.Load4(src));
    survivors.Store4(dest+16,rot);
    if(!spreadCount){
        [loop]for(uint j=1;j<(rot.w&8191);++j)meshCommands.InterlockedAdd((mid.w+j)*20+4,1);
    }
}
// Resolve material counters once per command after compaction. Word four
// always identifies the first input instance, including for linear draws.
// The leader counter is read-only throughout this dispatch.
[numthreads(64,1,1)]
void spreadCountsCS(uint id:SV_DispatchThreadID){
    if(id>=spreadCount)return;
    uint first=meshCommands.Load(id*20+16);
    uint leader=inputRows.Load(first*64+44);
    if(id!=leader)meshCommands.Store(id*20+4,meshCommands.Load(leader*20+4));
}
