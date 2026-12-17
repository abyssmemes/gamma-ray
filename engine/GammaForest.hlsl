// GPU visibility for an instanced forest. Defined after GammaHorizon.hlsl.
// Reverse depth: every covered pixel must be closer than the nearest
// possible point of a tree. A single sky pixel keeps the entire bin open.
Texture2D<float> sceneZ : register(t2);
RWStructuredBuffer<float> cellZ : register(u0);
StructuredBuffer<float> minZ : register(t3);
StructuredBuffer<uint> owners : register(t4);
AppendStructuredBuffer<float4> closeSet : register(u1);
AppendStructuredBuffer<float4> midSet : register(u2);
AppendStructuredBuffer<float4> farSet : register(u3);
StructuredBuffer<float4> trees : register(t5);
Texture2D<float> canopyZ : register(t6);
SamplerComparisonState shadowFilter : register(s0);
groupshared float block[64];
[numthreads(8,8,1)]
void depthCS(uint3 id:SV_DispatchThreadID,uint3 group:SV_GroupID,uint lane:SV_GroupIndex){
    uint w,h;
    sceneZ.GetDimensions(w,h);
    // Keep the allocation stride for both visibility consumers. Partial
    // tiles must replicate the last live texel, never stale pixels outside
    // the current viewport after a change of resolution.
    uint2 activeSize=clamp(uint2(viewport.xy),uint2(1,1),uint2(w,h));
    block[lane]=sceneZ.Load(int3(min(id.xy,activeSize-1),0));
    GroupMemoryBarrierWithGroupSync();
    [unroll]for(uint offset=32;offset>0;offset>>=1){
        if(lane<offset)block[lane]=min(block[lane],block[lane+offset]);
        GroupMemoryBarrierWithGroupSync();
    }
    if(lane==0)cellZ[group.y*((w+7)/8)+group.x]=block[0];
}

bool visibleVolume(float3 center,float3 halfBox,int maxSpan){
    float z=dot(center,forwardAxis.xyz);
    float dz=dot(halfBox,abs(forwardAxis.xyz));
    if(z+dz<.15)return false;
    float2 uv=float2(dot(center,rightAxis.xyz),-dot(center,upAxis.xyz));
    float2 spread=float2(dot(halfBox,abs(rightAxis.xyz)),dot(halfBox,abs(upAxis.xyz)));
    float2 tangent=float2(rightAxis.w,upAxis.w);
    // The last subpixel of an otherwise outside object can enter with TAA.
    if(any(abs(uv)-spread>(z+dz)*tangent*(1+abs(jitter.xy))))return false;
    if(z-dz<=.15)return true;
    float2 a=(uv-spread)/tangent,b=(uv+spread)/tangent;
    float2 lo=min(a/(z-dz),a/(z+dz));
    float2 hi=max(b/(z-dz),b/(z+dz));
    int2 size=int2(viewport.xy),last=(size-1)/8;
    int2 firstBin=clamp(int2(floor(((lo*.5+.5)*size-1)/8)),0,last);
    int2 lastBin=clamp(int2(floor(((hi*.5+.5)*size+1)/8)),0,last);
    if(any(lastBin-firstBin>maxSpan))return true;
    float nearest=.15/(z-dz)+.0000001;
    // A hole outside the projected box should not keep the tree alive.
    // Inspect only ambiguous border tiles with a small per-instance cap.
    // On exhaustion keep the instance, even for a single uncovered pixel.
    int2 firstPx=clamp(int2(floor((lo*.5+.5)*size-1)),0,size-1);
    int2 lastPx=clamp(int2(floor((hi*.5+.5)*size+1)),0,size-1);
    int budget=64;
    [loop]for(int j=firstBin.y;j<=lastBin.y;++j)
        [loop]for(int i=firstBin.x;i<=lastBin.x;++i){
            int stride=(int(max(frame.x,viewport.x))+7)/8;
            if(minZ[j*stride+i]>nearest)continue;
            int2 origin=int2(i,j)*8;
            int2 aPx=max(origin,firstPx),bPx=min(origin+7,lastPx);
            int2 span=bPx-aPx+1;
            int samples=span.x*span.y;
            if(samples>=64||samples>budget)return true;
            budget-=samples;
            [loop]for(int y=aPx.y;y<=bPx.y;++y)
                [loop]for(int x=aPx.x;x<=bPx.x;++x)
                    if(sceneZ.Load(int3(x,y,0))<=nearest)return true;
        }
    return false;
}

bool visibleTree(float3 root,float height){
    return visibleVolume(root+float3(0,height*.5,0),height*float3(.245,.54,.245),7);
}
float3 groundSample(uint slot,uint2 ij,float2 origin,float stepM){
    SampleData s=terrain[slot*1089+ij.y*33+ij.x];
    float2 a=abs(origin+ij*stepM-camera.xy-focus.xy);
    return lerp(s.fine,s.coarse,smoothstep(3.12,3.88,max(a.x,a.y)/(32*stepM)));
}
float3 groundAt(float2 world){
    float2 pos=world+8192;
    uint2 cell=uint2(pos/64);
    uint owner=owners[cell.y*256+cell.x];
    float extent=float(owner>>16);
    uint slot=owner&65535;
    float2 origin=floor(pos/extent)*extent-8192;
    float stepM=extent/32;
    float2 p=clamp((world-origin)/stepM,0,31.99999);
    uint2 ij=uint2(p);
    float2 f=p-ij;
    float3 b=groundSample(slot,ij+uint2(1,0),origin,stepM);
    float3 c=groundSample(slot,ij+uint2(0,1),origin,stepM);
    if(f.x+f.y<=1)
        return groundSample(slot,ij,origin,stepM)*(1-f.x-f.y)+b*f.x+c*f.y;
    return groundSample(slot,ij+1,origin,stepM)*(f.x+f.y-1)+b*(1-f.y)+c*(1-f.x);
}
float standDensity(float2 p){
    return smoothstep(.30,.72,noise(p*.0035+11)*.65+noise(p*.018)*.35);
}
bool placePine(int2 cell,out float4 tree){
    tree=0;
    // Stable, jittered eight-metre lattice. No per-object CPU work.
    float2 pos=(cell+.12+.76*float2(random2(cell+19),random2(cell-91)))*8;
    if(any(abs(pos)>=8192))return false;
    float2 delta=pos-camera.xy;
    float r2=dot(delta,delta);
    if(r2>1376*1376)return false;
    float seed=random2(cell+304);
    float density=standDensity(pos);
    if(random2(cell+108)>.88*density) return false;
    float3 ground=groundAt(pos);
    if(ground.x<2.5+seed*5||ground.x>505+seed*145||dot(ground.yz,ground.yz)>1.12)return false;
    // The cached list and a freshly dispatched list must agree down to
    // the last bit, even when the driver specializes uniform expressions.
    precise float relativeHeight=ground.x-camera.z;
    precise float rootY=relativeHeight-.42;
    tree=float4(delta.x,rootY,delta.y,seed);
    return true;
}
// An overlap fits the original append capacities, including both
// representations of every tree in the transition. No CPU fade state.
float2 pineThresholds(float seed){return float2(140,455)+float2(48,105)*seed;}
static const float2 pineBand=float2(8,24);
float pineLimit(float seed){
    // CS uses strict arithmetic and VS may fuse multiply-adds. Avoid
    // reconstructing a lattice hash from floating-point world positions.
    uint bits=asuint(seed);
    bits^=bits>>16;bits*=0x7feb352du;bits^=bits>>15;
    return float(1170u+(((bits&65535u)*207u)>>16));
}
void appendPine(float4 tree,float distanceM){
    if(distanceM>=pineLimit(tree.w))return;
    float2 limits=pineThresholds(tree.w);
    if(distanceM<limits.x+pineBand.x)closeSet.Append(tree);
    if(distanceM>=limits.x-pineBand.x&&distanceM<limits.y+pineBand.y)midSet.Append(tree);
    if(distanceM>=limits.y-pineBand.y)farSet.Append(tree);
}
[numthreads(8,8,1)]
void forestCS(uint3 id:SV_DispatchThreadID){
    int2 cell=int2(floor(camera.xy/8))+int2(id.xy)-176;
    float4 tree;
    if(!placePine(cell,tree))return;
    float seed=tree.w;
    float distanceM=length(tree.xyz);
    float h=8+seed*14;
    if(focus.z>0&&!visibleTree(tree.xyz,h))return;
    appendPine(tree,distanceM);
}

// Light-space visibility is independent of camera-space visibility.
[numthreads(8,8,1)]
void shadowCS(uint3 id:SV_DispatchThreadID){
    int2 cell=int2(floor(camera.xy/8))+int2(id.xy)-44;
    float4 tree;
    if(placePine(cell,tree)&&length(tree.xyz)<334)closeSet.Append(tree);
}
// Local lights use their own offscreen list. The SDK limits the radius
// to 100 m. A 32 x 32 lattice covers the radius plus crown and wind.
[numthreads(8,8,1)]
void lampForestCS(uint3 id:SV_DispatchThreadID){
    uint lamp=(uint(clockAir.z)-3)/6;
    float4 source=lampPos[lamp];
    int2 cell=int2(floor(source.xz/8))+int2(id.xy)-16;
    float2 centre=(float2(cell)+.5)*8;
    if(any(abs(centre-source.xz)>source.w+11))return;
    float4 tree;
    if(!placePine(cell,tree))return;
    float3 d=source.xyz-camera.xzy-tree.xyz;
    float h=8+14*tree.w;
    d.y-=clamp(d.y,0,h);
    float extent=source.w+.21*h+1;
    if(dot(d,d)<=extent*extent)closeSet.Append(tree);
}
Texture2D<float> nearCanopy : register(t15);

float3 sunProjection(float3 d,bool detail){
    // Cached depth is always sampled in the basis in which it was drawn.
    bool cached=!detail&&broadLight.w>0;
    bool useNear=detail&&nearLight.w>0;
    float3 axis=cached?broadLight.xyz:useNear?nearLight.xyz:sun;
    float3 eye=cached?broadEye.xyz:useNear?nearEye.xyz:camera.xzy;
    d+=camera.xzy-eye;
    float3 x=normalize(float3(axis.z,0,-axis.x)),y=cross(axis,x);
    float2 origin=float2(dot(eye,x),dot(eye,y));
    float pitch=detail?24./1024.:.25;
    float2 snapped=round(origin/pitch)*pitch;
    return float3((float2(dot(d,x),dot(d,y))+origin-snapped)/(detail?12.:160.),
                  .5+dot(d,axis)/(detail?384.:768.));
}
float3 lightSpace(float3 d){
    if(clockAir.z==1){
        float3 p=d+camera.xzy-cover.xyz;
        return float3(p.xz/cover.w,.5+p.y/512);
    }
    return sunProjection(d,clockAir.z==2);
}
float4 shadowClip(float3 d){
    if(clockAir.z<3)return float4(lightSpace(d),1);
    uint slice=uint(clockAir.z)-3,face=slice%6;
    float3 p=d-(lampPos[slice/6].xyz-camera.xzy);
    float3 q;
    if(face==0)q=float3(-p.z,p.y,p.x);
    else if(face==1)q=float3(p.z,p.y,-p.x);
    else if(face==2)q=float3(p.x,-p.z,p.y);
    else if(face==3)q=float3(p.x,p.z,-p.y);
    else if(face==4)q=p;
    else q=float3(-p.x,p.y,-p.z);
    return float4(q.xy,lampNear,q.z);
}
float nearShadowWeight(float3 d){
    return climate.w<2?0:1-smoothstep(8,11.9,length(d));
}
// Offset each comparison along the receiver plane in sun space. An uncorrected
// kernel compares a sloping plane against itself, producing a grid of dark cells.
float3 receiverPlane(float3 n){
    float3 x=normalize(float3(sun.z,0,-sun.x)),y=cross(sun,x);
    float facing=dot(n,sun);
    float2 slope=float2(-dot(n,x),dot(n,y))/(facing<0?-max(.21,-facing):max(.21,facing));
    return float3(slope,.68*(abs(slope.x)+abs(slope.y)));
}
// Search in the snapped light grid. Reconstruct the receiver depth at
// the actual texel centre so a sloping floor does not count as a blocker.
float softSun(Texture2D<float> map,float3 p,float3 plane,bool detail){
    float side=detail?1024:1280,pitch=detail?24./1024.:.25;
    float span=detail?384:768;
    float2 uv=p.xy*float2(.5,-.5)+.5;
    float2 pixel=uv*side;
    float bias=detail?.008:.022;
    float angular=.016+.034*climate.z;
    float search=detail?3.6:1.8;
    float sum=0,weight=0;
    [unroll]for(int k=0;k<9;k++){
        float a=k*2.399963;
        float2 o=float2(cos(a),sin(a))*sqrt(k/8.)*search;
        int2 coord=int2(floor(pixel+o));
        float z=map.Load(int3(coord,0));
        float2 delta=float2(coord)+.5-pixel;
        float gap=(z-p.z)*span-pitch*dot(plane.xy,delta);
        float valid=smoothstep(bias,bias*2+.001,gap);
        sum+=min(max(0,gap),20)*valid;
        weight+=valid;
    }
    float separation=sum/max(1,weight);
    float radius=clamp(separation*angular/pitch,detail?.55:.45,detail?4.2:2.4);
    float value=0;
    [unroll]for(int i=0;i<12;i++){
        float phi=i*2.399963;
        float2 offset=float2(cos(phi),sin(phi))*sqrt((i+.5)/12)*radius;
        float receiver=p.z+(bias+pitch*(plane.z+dot(plane.xy,offset)))/span;
        value+=map.SampleCmpLevelZero(shadowFilter,uv+offset/side,receiver);
    }
    return value/12;
}
float surfaceSun(float3 delta,float3 normal){
    float fade=smoothstep(112,158,length(delta));
    if(fade>=1)return 1;
    float blend=nearShadowWeight(delta);
    float broad=0,fine=0;
    float3 plane=receiverPlane(normal);
    if(blend<1){
        float3 p=sunProjection(delta,false);
        if(simulation.y>1)broad=canopyZ.SampleCmpLevelZero(shadowFilter,p.xy*float2(.5,-.5)+.5,p.z+.00028);
        else if(climate.w>=3)broad=softSun(canopyZ,p,plane,false);
        else{
            float2 uv=p.xy*float2(.5,-.5)+.5;
            [unroll]for(int j=-1;j<=1;++j)[unroll]for(int i=-1;i<=1;++i)
                broad+=canopyZ.SampleCmpLevelZero(shadowFilter,uv+float2(i,j)/1280,p.z+(.022+.25*(plane.z+dot(plane.xy,float2(i,j))))/768)/9;
        }
    }
    if(blend>0){
        float3 p=sunProjection(delta,true);
        if(simulation.y>1){
            float2 at=p.xy*float2(.5,-.5)+.5;
            [unroll]for(int i=0;i<4;i++){
                float2 tap=float2(i&1,i>>1)*1.5-.75;
                fine+=.25*nearCanopy.SampleCmpLevelZero(shadowFilter,at+tap/1024,p.z+(.008+(24./1024.)*(plane.z+dot(plane.xy,tap)))/384);
            }
        }else if(climate.w>=3)fine=softSun(nearCanopy,p,plane,true);
        else{
            float2 uv=p.xy*float2(.5,-.5)+.5;
            [unroll]for(int j=-1;j<=1;++j)[unroll]for(int i=-1;i<=1;++i){
                float bias=plane.z+dot(plane.xy,float2(i,j));
                fine+=nearCanopy.SampleCmpLevelZero(shadowFilter,uv+float2(i,j)/1024,p.z+(.008+(24./1024.)*bias)/384)/9;
            }
        }
    }
    return lerp(lerp(broad,fine,blend),1,fade);
}

float canopyLight(float3 delta){return surfaceSun(delta,sun);}

// Each level owns a half-open interval in one 8x8 mask. The same root
// and seed produce the exact same cut for adjacent levels.
uint2 pineCoverage(float4 tree,uint level){
    float d=length(tree.xyz);
    float2 centre=pineThresholds(tree.w);
    uint2 cut=uint2(round(64*smoothstep(centre-pineBand,centre+pineBand,d)));
    if(level==0)return uint2(cut.x,64);
    if(level==1)return uint2(cut.y,cut.x);
    float limit=pineLimit(tree.w);
    return uint2(round(64*smoothstep(limit-64,limit,d)),cut.y);
}
struct TreePixel {
    float4 clip : SV_Position;
    float3 rgb : COLOR;
    float2 uv : TEXCOORD0;
    float3 delta : TEXCOORD1;
    nointerpolation float seed : TEXCOORD2;
    nointerpolation uint level : TEXCOORD3;
    float3 motion : TEXCOORD4;
    nointerpolation uint2 coverage : TEXCOORD5;
};
TreePixel pine(uint v,uint instance,uint level){
    float4 tree=trees[instance];
    float seed=tree.w,h=8+14*seed;
    float3 p=0,motion=0;
    float2 uv=0;
    float shade=1;
    float3 green=lerp(float3(.068,.142,.116),float3(.244,.305,.158),seed);
    float3 color=green;
    float angle=seed*6.2831853;
    if(level==2){
        float2 corner=float2((v==1||v==4||v==5)?1:-1,(v==2||v==3||v==5)?1:0);
        float2 side=normalize(float2(tree.z+.001,-tree.x));
        p=float3(side.x*corner.x*.214,corner.y,side.y*corner.x*.214);
        if(eyeStep.w>0){
            float2 prior=tree.xz+eyeStep.xz;
            float2 oldSide=normalize(float2(prior.y+.001,-prior.x));
            motion.xz=(oldSide-side)*corner.x*.214;
        }
        uv=corner;
        shade=.61+.4*corner.y;
    }else{
        uint count=level==0?20:5;
        uint rings=level==0?11:6;
        if(v<count*6){
            uint k=v%6;
            uint segment=v/6+((k==1||k==4||k==5)?1:0);
            float a=angle+segment*(6.2831853/count);
            p=float3(cos(a)*.012,(k==2||k==3||k==5)?.52:0,sin(a)*.012);
            uv.y=-1;
            color=float3(.17,.118,.079);
            shade=.54+.45*saturate(dot(float2(cos(a),sin(a)),sun.xz));
        }else{
            v-=count*6;
            uint ring=v/(count*3);
            uint sector=(v/3)%count;
            float t=float(ring)/(rings-1);
            uint k=v%3;
            float a=angle+ring*2.39996+(sector+(k==1?1:0))*(6.2831853/count);
            float radius=(.12+seed*.08)*(1-.84*t);
            float y=lerp(.117+.08*seed,.902,t);
            float r=random2(float2((sector+(k==1?1:0))%count,ring+seed));
            if(level==0&&((sector+(k==1?1:0))%2)==0){radius*=.68;y+=.045;}
            float2 axis=float2(cos(a),sin(a));
            p=float3(axis.x*radius*(.79+.21*r),y+r*.04,axis.y*radius*(.79+.21*r));
            if(k==2)p=float3(0,min(1,lerp(.117+.08*seed,.902,t)+.128+.15*(1-t)),0);
            uv=float2(k==2?.5:k,k==2?1:0);
            shade=(.66+.68*max(0,dot(axis,sun.xz))+.26*t)*(.78+.22*r);
            if(k==2)shade*=.51;
        }
    }
    // Billboard and distant geometry are beyond the wind fade. The
    // nearby shadow mesh uses level 1, so it shares the same root load.
    if(level!=2&&climate.w>0){
        float2 root=tree.xz+camera.xy,ignored;
        float2 delta=tree.xz;
        float2 sway=treeBend(root,p*h,dot(delta,delta),false,false,ignored);
        if(eyeStep.w>0){
            delta+=eyeStep.xz;
            float2 old=treeBend(root,p*h,dot(delta,delta),false,true,ignored);
            motion.xz+=(old-sway)/h;
        }
        p.xz+=sway/h;
    }
    TreePixel o;
    o.delta=tree.xyz+p*h;
    o.motion=motion*h;
    o.clip=project(o.delta);
    o.uv=uv;o.rgb=color*shade;o.seed=seed;o.level=level;
    o.coverage=pineCoverage(tree,level);
    return o;
}
TreePixel pineVS(uint v:SV_VertexID,uint instance:SV_InstanceID){return pine(v,instance,0);}
TreePixel spruceVS(uint v:SV_VertexID,uint instance:SV_InstanceID){return pine(v,instance,1);}
TreePixel distantVS(uint v:SV_VertexID,uint instance:SV_InstanceID){return pine(v,instance,2);}
TreePixel canopyVS(uint v:SV_VertexID,uint instance:SV_InstanceID){
    TreePixel p=pine(v,instance,1);
    p.clip=shadowClip(p.delta);
    p.coverage=uint2(0,64); // independent of the observer's LOD
    return p;
}
float4 pinePS(TreePixel p,out uint motion:SV_Target1,out uint surface:SV_Target2):SV_Target0{
    surface=0;
    motion=packPlantMotion(p.motion,3u);
    float3 plane=cross(ddx(p.delta),ddy(p.delta));
    if(p.level==2){
        float y=p.uv.y;
        float unresolved=smoothstep(.22,.9,9*fwidth(y));
        float tier=lerp(frac(y*9+p.seed),.5,unresolved);
        float r=(.53+.35*p.seed)*(1-y)*(.85+.24*tier);
        clip((y<.17?.064:r)-abs(p.uv.x));
    }
    float distanceM=length(p.delta);
    if(p.level==0&&p.uv.y>=0){
        float2 uv=p.uv*float2(14,19)+p.seed*74;
        float branch=noise(uv)+.45*noise(uv*2.6);
        clip(branch+.95*p.uv.y-.5);
        p.rgb*=.67+.51*branch;
    }
    if(p.coverage.x>0||p.coverage.y<64){
        uint rank=detailRank(uint2(p.clip.xy))^uint(p.seed*63);
        if(rank<p.coverage.x||rank>=p.coverage.y)discard;
    }
    float sunVisible=canopyLight(p.delta);
    if(viewport.z==8)return float4(sunVisible.xxx,1);
    sunVisible*=cloudTransmission(p.delta);
    p.rgb=linearRGB(p.rgb);
    float access=skyAccess(p.delta);
    float3 bounce=probeBounce(p.delta,float3(0,1,0),access);
    float3 window=windowLight(p.delta,float3(0,1,0),access,true)*.32;
    if(viewport.z==10)return float4(displayRGB(window),1);
    if(viewport.z==13)return float4(access.xxx,1);
    if(viewport.z==12)return float4(displayRGB(8*bounce),1);
    float3 ambient=bounce+float3(.56,.68,.79)*solar.w*access+window;
    float3 reflectance=p.rgb*(1-.19*climate.y);
    float3 rgb=reflectance*(ambient+lampDiffuse(p.delta,float3(0,1,0),true)+.47*sunlight()*sunVisible);
    rgb+=p.rgb*sunlight()*sunVisible*.72*pow(saturate(dot(p.delta/distanceM,sun)),9);
    if(forwardAxis.w>0||viewport.z>0)rgb=displayRGB(rgb);
    if(forwardAxis.w>0)rgb=lerp(rgb,p.level==0?float3(1,.52,.18):p.level==1?float3(.17,.88,.77):float3(.71,.73,1),.65);
    plane*=rsqrt(max(1e-18,dot(plane,plane)));
    return surfaceData(rgb,plane,p.delta,ambient*reflectance,reflectance,p.uv.y>=0,surface);
}
