// Register samples to the virtual image of the tube, so a smooth camera
// turn is not counted as flicker. Stay between the scheduled power dips.
static void inspectVaultWater(Renderer& r){
    auto& w=r.weather;
    w.isolateAir=true;w.temporalRequested=true;
    FILE* raw=nullptr;
    check(!fopen_s(&raw,"vault-water.csv","w"),"water log");
    std::unique_ptr<FILE,decltype(&fclose)> log(raw,fclose);
    fprintf(raw,"view,luma,peak,secondRms,spikesPerMillion,updates,rtUpdates\n");
    for(int shot=0;shot<4;shot++){
        const bool distant=shot>=2,pan=shot&1;
        const char* name=distant?(pan?"far-pan":"far"):(pan?"near-pan":"near");
        Camera eye;eye.forest=false;eye.fly=true;
        eye.x=-74;eye.y=1.65f;eye.z=-769.6;
        eye.pitch=distant?-.36f:-.83f;eye.lens=distant?.38f:.54f;
        const float lightZ=distant?25.3f:14.f;
        const Vec target{0,-3.238f-eye.y,lightZ-10.4f};
        w.mirrorValid=w.historyValid=false;w.reset=true;
        r.update(eye,true);
        double error=0,light=0;
        UINT peak=0,spikes=0,count=0,updates=0,rtUpdates=0;
        constexpr int nx=160,ny=40;
        std::vector<double> prev(nx*ny),older(nx*ny);
        for(int frame=-16;frame<40;frame++){
            eye.yaw=pan?frame*.0011f:0;
            r.render(eye,2.5f+frame/100.f);
            if(frame<0)continue;
            if(frame==0){
                updates=w.mirrorBuilds;
                rtUpdates=r.rays?r.rays->reflections:0;
                r.snapshot((std::string("vault-")+name+".bmp").c_str());
            }
            const auto pixels=r.pixels(true);
            check(w.temporalActive,"water probe requires TAA");
            const auto& v=w.historyView;
            auto luminance=[&](int x,int y){
                const UINT c=pixels[y*r.width+x];
                return (54*(c&255)+183*((c>>8)&255)+19*((c>>16)&255))/256.;
            };
            for(int j=0;j<ny;++j)for(int i=0;i<nx;++i){
                Vec d=target+Vec{(i+.5f-nx*.5f)*1.8f/nx,(j+.5f-ny*.5f)*(distant?1.35f:.72f)/ny,0};
                float depth=d.dot(v.forward);
                float x=(1+d.dot(v.right)/(depth*v.tx))*r.width*.5f-.5f;
                float y=(1-d.dot(v.up)/(depth*v.ty))*r.height*.5f-.5f;
                check(x>=0&&x+1<r.width&&y>=0&&y+1<r.height,"lamp outside probe");
                int u=int(x),b=int(y);
                double sx=x-u,sy=y-b;
                double val=(1-sy)*((1-sx)*luminance(u,b)+sx*luminance(u+1,b))+
                    sy*((1-sx)*luminance(u,b+1)+sx*luminance(u+1,b+1));
                const int k=j*nx+i;
                if(frame>=2){
                    double delta=val-2*prev[k]+older[k];
                    error+=delta*delta;spikes+=std::abs(delta)>12;
                    ++count;light+=val;peak=std::max(peak,UINT(val));
                }
                older[k]=prev[k];prev[k]=val;
            }
        }
        fprintf(raw,"%s,%.2f,%u,%.4f,%.2f,%u,%u\n",name,light/count,peak,std::sqrt(error/count),
            1e6*spikes/count,w.mirrorBuilds-updates,r.rays?r.rays->reflections-rtUpdates:0);
        if(RayShadows::requested()){
            check(r.rays&&r.rays->traced,"DXR water fallback");
            if(r.rays->features&1)check(r.rays->reflections-rtUpdates==39,"missing RT water frames");
        }
    }
}

// Rain at midnight, viewed through the canopy. Count isolated dark lines
// against fog, separating nearby silhouettes from the more distant layers.
static void inspectNightCanopy(Renderer& r){
    auto& w=r.weather;
    FILE* log=nullptr;
    check(!fopen_s(&log,"canopy.csv","wb"),"canopy report");
    fprintf(log,"view,pass,isolated,nearby,mid,farther,sky,mean,pinholes,combineMs\n");
    for(int shot=0;shot<3;shot++){
        Camera eye;eye.y=1.78f;eye.yaw=shot==0?-.69f:shot==1?2.92f:1.45f;
        eye.pitch=shot==0?.47f:shot==1?.38f:.62f;
        if(shot==0)eye.x=-73.06;
        if(shot==2)eye.lens=.39f;
        tour=MarshTour{};tour.enabled=true;tour.hour=0;tour.choice=3;tour.mix[0]=0;tour.mix[3]=1;
        w.effectLevel=shot==1?2:0;
        r.update(eye,true);
        for(int mode=0;mode<3;++mode){
            w.reset=true;w.isolateAir=mode==2;walkAutoFocus=mode==0;
            w.historyValid=w.mirrorValid=false;w.wetStamp=-1;
            double combine=0;
            UINT samples=0;
            for(int k=0;k<24;++k){
                r.render(eye,16+k/90.f);
                if(mode||k<18)continue;
                auto read=[&](ID3D11Query* query,void* out,UINT bytes){
                    HRESULT hr;
                    do{hr=r.context->GetData(query,out,bytes,0);if(hr==S_FALSE)Sleep(1);}while(hr==S_FALSE);
                    dx(hr);
                };
                D3D11_QUERY_DATA_TIMESTAMP_DISJOINT clock{};
                read(w.disjoint.Get(),&clock,sizeof clock);
                if(clock.Disjoint||!clock.Frequency)continue;
                UINT64 a,b;
                read(w.volumeEnd.Get(),&a,sizeof a);
                read(w.temporalStart.Get(),&b,sizeof b);
                combine+=1000.*(b-a)/clock.Frequency;++samples;
            }
            auto image=r.pixels(true),depth=r.pixels();
            if(!mode)r.snapshot(("canopy-"+std::to_string(shot)+".bmp").c_str(),false);
            auto green=[&](UINT id){return int((image[id]>>8)&255);};
            UINT bins[4]{},count=0,pinholes=0;
            double total=0;
            for(UINT y=4;y<r.height-4;y++)for(UINT x=4;x<r.width-4;x++){
                UINT p=y*r.width+x;
                int g=green(p);total+=g;
                int line=std::max(std::min(green(p-3),green(p+3)),std::min(green(p-3*r.width),green(p+3*r.width)));
                if(g+16>=line||g>27)continue;
                int clear=0;
                for(int dy=-2;dy<=2;dy++)for(int dx=-2;dx<=2;dx++)
                    clear+=green(p+dy*r.width+dx)>g+12;
                pinholes+=clear>=20;
                float z;memcpy(&z,&depth[p],4);
                ++bins[z<=0?3:z>.15f/4?0:z>.15f/16?1:2];++count;
            }
            fprintf(log,"%d,%d,%u,%u,%u,%u,%u,%.4f,%u,%.4f\n",shot,mode,count,bins[0],bins[1],bins[2],bins[3],total/image.size(),pinholes,
                samples?combine/samples:-1.);
            fflush(log);
        }
    }
    fclose(log);
}

// Read back the lens only on this diagnostic route. Compare matching
// clock samples without airborne particles crossing the measurement area.
static void inspectAutofocus(Renderer& r){
    auto& w=r.weather;auto ctx=r.context.Get();
    w.effectLevel=2;w.isolateAir=true;w.temporalRequested=false;
    tour=MarshTour{};tour.enabled=true;tour.hour=11.f;
    D3D11_TEXTURE2D_DESC d{};w.lensState->GetDesc(&d);
    d.BindFlags=0;d.Usage=D3D11_USAGE_STAGING;d.CPUAccessFlags=D3D11_CPU_ACCESS_READ;
    ComPtr<ID3D11Texture2D> copy;
    dx(r.device->CreateTexture2D(&d,nullptr,&copy));
    auto read=[&](){
        ctx->CopyResource(copy.Get(),w.lensState.Get());
        D3D11_MAPPED_SUBRESOURCE map{};
        dx(ctx->Map(copy.Get(),0,D3D11_MAP_READ,0,&map));
        Weather::Row state;memcpy(&state,map.pData,sizeof state);ctx->Unmap(copy.Get(),0);
        return state;
    };
    auto pose=[](float u,float v,float yaw,float pitch){
        Camera eye;eye.x+=u*std::cos(.14)+v*std::sin(.14);eye.z+=v*std::cos(.14)-u*std::sin(.14);
        eye.y=1.78f;eye.yaw=.14f+yaw;eye.pitch=pitch;return eye;
    };
    FILE* log=nullptr;
    check(!fopen_s(&log,"autofocus.csv","wb"),"focus report");
    fprintf(log,"view,metres,radius,subjectContrast,backgroundContrast,released\n");
    float time=10;
    for(int shot=0;shot<2;shot++){
        const char* name=underground?(shot?"sign-zoom":"sign"):(shot?"birch":"rail");
        Camera eye=shot?pose(3.15f,.23f,.022f,.015f):pose(-2.026f,-.22f,0,-.42f);
        if(underground){
            eye.forest=false;eye.x=-74.34;eye.y=1.6f;eye.z=shot?-769.6:-765.4;
            eye.yaw=0;eye.pitch=std::atan2(1.27f,float(-762.07-eye.z));
            eye.lens=shot?.39f:.66f;
        }
        r.update(eye,true);
        walkAutoFocus=true;
        for(int i=0;i<32;i++)r.render(eye,time+=1.f/60);
        check(w.tracking,"autofocus disabled");
        auto lens=read();
        const std::string path="autofocus-"+std::string(name);
        r.snapshot((path+".bmp").c_str());
        auto result=r.pixels(true),z=r.pixels();
        walkAutoFocus=false;
        r.render(eye,time);
        check(!w.focused,"autofocus did not switch off");
        auto sharp=r.pixels(true);
        r.snapshot((path+"-off.bmp").c_str());
        double sharpEdges[2]{},autoEdges[2]{};
        for(UINT y=10;y<r.height-10;y++)for(UINT x=10;x<r.width-10;x++){
            UINT k=y*r.width+x;
            auto distance=[&](UINT id){float v;memcpy(&v,&z[id],4);return .15f/std::max(v,1e-7f);};
            bool subject=std::abs(distance(k)*lens.x-1)<.07f&&std::abs(distance(k+2)*lens.x-1)<.07f;
            if(!subject&&(distance(k)*lens.x<2||distance(k+2)*lens.x<2))continue;
            auto edge=[&](const std::vector<UINT>& image){
                return std::abs(int((image[k]>>8)&255)-int((image[k+2]>>8)&255));
            };
            sharpEdges[subject]+=edge(sharp);autoEdges[subject]+=edge(result);
        }
        walkAutoFocus=true;
        for(int i=0;i<16;++i)r.render(eye,time+=1.f/60);
        auto vista=pose(0,0,0,.04f);
        if(underground){vista=eye;vista.pitch=0;vista.lens=.66f;}
        r.update(vista,true);
        for(int i=0;i<3;++i)r.render(vista,time+=1.f/60);
        check(read().y>(underground?lens.y*.9f:8.f),"focus dropped on a momentary interruption");
        for(int i=3;i<36;++i)r.render(vista,time+=1.f/60);
        auto released=read();
        fprintf(log,"%s,%.4f,%.4f,%.4f,%.4f,%.4f\n",name,1/std::max(.001f,lens.x),lens.y,
            autoEdges[1]/std::max(1.,sharpEdges[1]),autoEdges[0]/std::max(1.,sharpEdges[0]),released.y);
        fflush(log);
    }
    check(!fclose(log),"focus report flush");
    if(underground){
        check(!fopen_s(&log,"walk-focus.csv","wb"),"walk focus report");
        fprintf(log,"seconds,metres,radius\n");
        w.neonTake=true;
        for(float seconds:{0.f,3.f,10.f,15.8f,21.6f,27.9f}){
            Camera eye;
            MarshTour::walkBay(eye,seconds);
            r.update(eye,true);
            for(int i=0;i<48;i++)r.render(eye,time+=1.f/30);
            check(w.tracking,"missing autofocus on walk");
            auto lens=read();
            fprintf(log,"%.1f,%.4f,%.4f\n",seconds,lens.x>0?1/lens.x:0,lens.y);
        }
        w.neonTake=false;
        check(!fclose(log),"walk focus report flush");
    }
}

// Move through a frozen scene so wind and airborne particles do not mask
// sampling errors. Compare the cached mirror to a fresh render of each pose.
static void inspectMarshMotion(Renderer& r){
    auto& w=r.weather;
    w.effectLevel=2;w.isolateAir=true;
    struct Stats{
        double variation=0,contrast=0,error=0;
        UINT count=0,spikes=0;
    };
    FILE* log=nullptr;
    check(!fopen_s(&log,"motion.csv","wb"),"motion report");
    fprintf(log,"shot,layer,variation,contrast,cacheRms,outliers,samples,builds\n");
    auto luma=[](UINT c){return int((54*(c&255)+183*((c>>8)&255)+19*((c>>16)&255)+128)>>8);};
    for(int shot=0;shot<4;++shot){
        constexpr int frames=24;
        std::vector<unsigned char> reference;
        Stats stats[2];
        for(int cached=0;cached<2;++cached){
            Camera eye;eye.y=1.78f;
            if(shot!=1){
                eye.x=-75.03;eye.z=-777.91;eye.y=1.83f;
                eye.yaw=.665f;eye.pitch=-.084f;eye.lens=.41f;
            }
            if(shot==3){eye.yaw=1.13f;eye.pitch=-.14f;eye.lens=.43f;}
            tour=MarshTour{};tour.enabled=tour.showcase=true;tour.hour=shot==2?17.41f:11.f;
            w.cacheMirror=cached!=0;w.historyValid=w.mirrorValid=false;
            w.reset=true;w.wetStamp=-1;
            r.update(eye,true);
            for(int i=0;i<24;++i)r.render(eye,18.f);
            const auto start=w.mirrorBuilds;
            size_t index=0;
            std::vector<UINT> older,prev;
            for(int i=0;i<frames;++i){
                if(shot==1)eye.yaw+=.00026f;
                if(shot==2){eye.x+=.016;eye.z-=.009;eye.yaw+=.0033f;eye.pitch+=.0006f;}
                if(shot==3)eye.yaw-=.005f;
                r.render(eye,18.f);
                auto rgb=r.pixels(true);
                if(i>=2){
                    const auto& v=w.historyView;
                    const auto depth=cached?r.pixels():std::vector<UINT>{};
                    for(UINT y=8;y<r.height-8;y+=4)for(UINT x=8;x<r.width-8;x+=4){
                        UINT k=y*r.width+x;
                        int c=luma(rgb[k]);
                        if(!cached){reference.push_back(static_cast<unsigned char>(c));continue;}
                        int diff=c-reference[index++];
                        float z;memcpy(&z,&depth[k],sizeof z);
                        if(z<=0)continue;
                        if(shot==3&&x>r.width/10&&x<r.width*9/10)continue;
                        float dy=v.forward.y+v.up.y*v.ty*(1-(2*y+1.f)/r.height+v.jitter[1]);
                        bool pond=dy*.15f<-(v.alt+.002f)*z;
                        if(!pond&&z>.15f/32)continue;
                        auto& a=stats[pond?1:0];
                        ++a.count;a.error+=diff*diff;a.spikes+=std::abs(diff)>8;
                        a.variation+=std::abs(c-2*luma(prev[k])+luma(older[k]));
                        a.contrast+=.5*(std::abs(c-luma(rgb[k+4]))+std::abs(c-luma(rgb[k+4*r.width])));
                    }
                }
                older.swap(prev);prev.swap(rgb);
            }
            if(!cached){
                check(w.mirrorBuilds-start==frames,"missing fresh mirror");
                continue;
            }
            check(index==reference.size()&&w.mirrorBuilds>start&&w.mirrorBuilds-start<frames,"mirror cache not exercised");
            if(shot==1||shot==2)r.snapshot(shot==1?"motion-pan.bmp":"motion-walk.bmp");
            for(int j=0;j<2;++j){
                const auto& a=stats[j];
                if(shot==3&&j==0)continue;
                check(a.count>10000,"empty motion sample");
                fprintf(log,"%s,%s,%.5f,%.5f,%.5f,%u,%u,%u\n",shot==0?"still":shot==1?"pan":shot==2?"walk":"edge",
                    j?"water":"far",a.variation/a.count,a.contrast/a.count,std::sqrt(a.error/a.count),
                    a.spikes,a.count,UINT(w.mirrorBuilds-start));
            }
        }
    }
    check(!fclose(log),"motion report flush");
}

// Compare identical clock samples. Mask 1 hides airborne precipitation,
// 2 removes lamp flux only from the drops, 3 suppresses the sunset glint.
// Wet surfaces, splashes, fog and the rest of the lighting stay live.
static void inspectSunset(Renderer& r){
    auto& w=r.weather;
    w.effectLevel=2;
    struct Shot {const char* name;float hour,yaw,pitch,lens;int weather;};
    const Shot shots[]={
        {"landing",17.60f,.14f,-.115f,.66f,0},
        {"channel",17.60f,.77f,-.135f,.56f,0},
        {"gold",17.26f,.69f,-.07f,.42f,1},
        {"honey",17.41f,.665f,-.06f,.41f,0},
        {"low",17.49f,.665f,-.06f,.41f,1},
        {"rose",17.9f,.64f,-.115f,.55f,0},
        {"after",18.1f,.64f,-.115f,.55f,0},
        {"night",0,.46f,-.085f,.6f,3},
        {"lantern",0,-.41f,-.09f,.55f,3},
        {"day",11,.46f,-.085f,.6f,3}
    };
    FILE* log=nullptr;
    check(!fopen_s(&log,"dusk.csv","wb"),"dusk output");
    fprintf(log,"name,bright,peak,energy,unlitBright\n");
    for(const auto& s:shots){
        Camera eye;eye.y=1.78f;eye.yaw=s.yaw;eye.pitch=s.pitch;eye.lens=s.lens;
        if(s.hour>17&&s.yaw>.5f){eye.x=-75.03;eye.z=-777.91;eye.y=1.83f;}
        if(s.hour==17.49f)eye.y=1.27f;
        tour=MarshTour{};tour.enabled=tour.showcase=true;tour.hour=s.hour;tour.choice=s.weather;
        for(int j=0;j<6;++j)tour.mix[j]=j==s.weather?1.f:0.f;
        w.temporalRequested=s.weather!=3;w.historyValid=w.mirrorValid=false;
        w.reset=true;w.wetStamp=-1;
        r.update(eye,true);
        for(int k=0;k<20;++k)r.render(eye,12+k/60.f);
        r.render(eye,12.34f);
        r.snapshot(("dusk-"+std::string(s.name)+".bmp").c_str());
        w.temporalRequested=false;
        r.render(eye,12.34f);
        const auto wet=r.pixels(true);
        w.compareDusk=s.weather==3?1:3;
        r.render(eye,12.34f);
        const auto dry=r.pixels(true);
        std::vector<UINT> unlit;
        if(s.weather==3){
            w.compareDusk=2;
            r.render(eye,12.34f);
            unlit=r.pixels(true);
        }
        w.compareDusk=0;
        unsigned bright=0,peak=0,noLamp=0;
        double energy=0;
        for(size_t i=0;i<wet.size();++i){
            auto luma=[](UINT v){return int((54*(v&255)+183*((v>>8)&255)+19*((v>>16)&255)+128)>>8);};
            unsigned delta=unsigned(std::max(0,luma(wet[i])-luma(dry[i])));
            if(!unlit.empty())noLamp+=luma(unlit[i])-luma(dry[i])>=10;
            bright+=delta>=10;peak=std::max(peak,delta);energy+=delta;
        }
        fprintf(log,"%s,%u,%u,%.0f,%u\n",s.name,bright,peak,energy,noLamp);
    }
    fclose(log);
}

// Sample the same motion vectors that TAA consumes. The upward view
// excludes reeds; the shoreline view measures only rooted grass (tag 1).
static void inspectTreeMotion(Renderer& r){
    auto& w=r.weather;
    auto ctx=r.context.Get();
    D3D11_TEXTURE2D_DESC d{};
    d.Width=r.width;d.Height=r.height;d.ArraySize=d.MipLevels=d.SampleDesc.Count=1;
    d.Usage=D3D11_USAGE_STAGING;d.Format=DXGI_FORMAT_R32_UINT;d.CPUAccessFlags=D3D11_CPU_ACCESS_READ;
    ComPtr<ID3D11Texture2D> copy;
    dx(r.device->CreateTexture2D(&d,nullptr,&copy));
    auto component=[](UINT v){
        int q=int(v&1023);if(q>511)q-=1024;
        return q*q*(2./(511*511));
    };
    auto run=[&](bool tree,int preset,bool calm=false,bool contact=false){
        // Wind and the spring responding to the stationary player's shoulder
        // have independent inputs. Measure one source of motion at a time.
        Camera eye;eye.y=1.78f;eye.fly=!contact;
        if(tree){eye.x=-73.06;eye.yaw=-.69f;eye.pitch=.83f;}
        else{eye.x=-72.54;eye.z=-779.1;eye.yaw=.68f;eye.pitch=-.07f;eye.lens=.354f;}
        tour=MarshTour{};tour.enabled=tour.showcase=true;tour.hour=11.5f;
        tour.choice=preset;tour.showTime=83;
        tour.mix[0]=0;tour.mix[preset]=1;
        w.historyValid=false;w.reset=true;w.grassTime=w.lastTime=-1;
        r.update(eye,true);
        double square=0;
        UINT64 samples=0;
        for(int i=-10;i<=40;++i){
            r.render(eye,14+std::min(i,39)*.05f);
            if(i<0)continue;
            check(w.motionTarget&&w.historyView.plantMotion>0,"missing tree motion field");
            ComPtr<ID3D11Resource> source;
            w.motionTarget->GetResource(&source);
            ctx->CopyResource(copy.Get(),source.Get());
            D3D11_MAPPED_SUBRESOURCE map{};
            dx(ctx->Map(copy.Get(),0,D3D11_MAP_READ,0,&map));
            UINT moved=0;
            for(UINT y=0;y<(tree?r.height*2/3:r.height);y+=2){
                auto row=reinterpret_cast<const UINT*>(static_cast<const char*>(map.pData)+y*map.RowPitch);
                for(UINT x=0;x<r.width;x+=2){
                    UINT v=row[x];
                    if((v>>30)!=(tree?2u:1u))continue;
                    const double a=component(v),b=component(v>>10),c=component(v>>20);
                    square+=a*a+b*b+c*c;
                    ++moved;
                }
            }
            ctx->Unmap(copy.Get(),0);
            if(i==40)check(!moved,"motion at stopped clock");
            if(contact&&i>=30)check(!moved,"limb did not settle under static contact");
            samples+=moved;
        }
        if(contact){check(samples>0,"missing limb contact");return double(samples);}
        if(calm){check(!samples,"canopy moves in still air");return 0.;}
        check(samples>2000,"insufficient tree or grass samples");
        return 20*std::sqrt(square/samples);
    };
    double crown=run(true,0),storm=run(true,5),grass=run(false,0),rush=run(false,5);
    const int speed=w.values[Weather::Speed];
    w.values[Weather::Speed]=0;
    run(true,0,true);
    const double touched=run(true,0,true,true);
    w.values[Weather::Speed]=speed;
    check(crown>.002&&crown<grass*.4&&storm>crown*1.1&&storm<rush*.6,"tree response outside expected range");
    FILE* f=nullptr;
    check(!fopen_s(&f,"tree-motion.json","wb"),"tree motion output");
    fprintf(f,"{\"crown\":%.6f,\"stormCrown\":%.6f,\"grass\":%.6f,\"stormGrass\":%.6f,\"contactSamples\":%.0f}\n",crown,storm,grass,rush,touched);
    fclose(f);
}

// Sample the half-float air buffer directly. Exclude changes in solid
// coverage and measure the second difference to reject steady light drift.
static double airFlicker(Renderer& r,Camera eye,float hour){
    auto& w=r.weather;
    tour=MarshTour{};tour.enabled=true;tour.hour=hour;
    w.historyValid=w.mirrorValid=false;w.reset=true;w.wetStamp=-1;
    r.update(eye,true);
    for(int i=-14;i<0;++i)r.render(eye,40+i/90.f);
    const unsigned nx=r.width/w.scale,ny=r.height/w.scale;
    D3D11_TEXTURE2D_DESC d{};d.Width=nx;d.Height=ny;
    d.MipLevels=d.ArraySize=d.SampleDesc.Count=1;
    d.Usage=D3D11_USAGE_STAGING;d.Format=DXGI_FORMAT_R16G16B16A16_FLOAT;d.CPUAccessFlags=D3D11_CPU_ACCESS_READ;
    ComPtr<ID3D11Texture2D> copy;
    dx(r.device->CreateTexture2D(&d,nullptr,&copy));
    D3D11_BOX box{0,0,0,nx,ny,1};
    struct Sample {float g,t;};
    std::vector<Sample> old(nx*ny),prev(nx*ny);
    auto decode=[](unsigned v){
        return v<1024?float(v)/16777216.f:std::ldexp(float(1024+(v&1023)),int(v>>10)-25);
    };
    double square=0;UINT count=0;
    for(int i=0;i<34;++i){
        r.render(eye,40+i/90.f);
        ComPtr<ID3D11Resource> field;
        w.volume->GetResource(&field);
        r.context->CopySubresourceRegion(copy.Get(),0,0,0,0,field.Get(),0,&box);
        D3D11_MAPPED_SUBRESOURCE mapped{};
        dx(r.context->Map(copy.Get(),0,D3D11_MAP_READ,0,&mapped));
        for(UINT y=ny/6;y<ny*5/6;++y){
            auto row=reinterpret_cast<const unsigned short*>(static_cast<const char*>(mapped.pData)+y*mapped.RowPitch);
            for(UINT x=nx/6;x<nx*5/6;++x){
                const auto id=y*nx+x;
                const Sample a=old[id],b=prev[id],c{decode(row[4*x+1]),decode(row[4*x+3])};
                old[id]=b;prev[id]=c;
                if(i<2||b.t<.01f||std::max(std::abs(a.t-b.t),std::abs(c.t-b.t))>.04f*b.t)continue;
                double dd=(a.g+c.g-2*b.g)/(.025+b.g);
                square+=dd*dd;++count;
            }
        }
        r.context->Unmap(copy.Get(),0);
    }
    check(count>nx*ny,"no stable volume samples");
    return std::sqrt(square/count);
}

// Reproduce the branch crossing the sun in the marsh at 11:30.
static void inspectBacklight(Renderer& r){
    auto& w=r.weather;w.effectLevel=2;
    FILE* log=nullptr;
    check(!fopen_s(&log,"backlight.csv","wb"),"backlight output");
    fprintf(log,"shot,x,z,sunX,sunY,blocked,trunk,opening,air\n");
    const double offsets[]={.84,.94,.94,0.,.94,-.84};
    for(unsigned i=0;i<6;++i){
        Camera eye;eye.y=1.78f;eye.yaw=-.69f;eye.pitch=.83f;
        eye.x+=offsets[i];
        if(i==5)eye.z-=1.6f;
        if(i==2){eye.yaw=-1.55f;eye.pitch=.17f;}
        tour=MarshTour{};tour.enabled=tour.showcase=true;tour.hour=i==2?7.55f:i==4?23.5f:11.5f;
        w.historyValid=w.mirrorValid=false;w.reset=true;w.wetStamp=-1;
        r.update(eye,true);
        for(int n=0;n<12;++n)r.render(eye,12.f);
        const auto& h=w.historyView;
        const Vec sun{w.data.sunDir.x,w.data.sunDir.y,w.data.sunDir.z};
        int x=int(.5f*r.width*(1+h.right.dot(sun)/(h.tx*h.forward.dot(sun))));
        int y=int(.5f*r.height*(1-h.up.dot(sun)/(h.ty*h.forward.dot(sun))));
        check(x>240&&y>240&&x+240<int(r.width)&&y+240<int(r.height),"sun off screen");
        auto z=r.pixels(),rgb=r.pixels(true);
        auto name="backlight-"+std::to_string(i);
        r.snapshot((name+".bmp").c_str());
        eye.materialMode=9;
        r.render(eye,12.f);
        auto direct=r.pixels(true);
        if(i==1)r.snapshot("backlight-direct.bmp",false);
        unsigned disk=0,blocked=0,solid=0,sky=0;
        double trunk=0,opening=0,air=0;
        for(int j=-240;j<=240;++j)for(int k=-240;k<=240;++k){
            const auto id=(y+j)*r.width+x+k;
            const int radius=j*j+k*k;
            if(radius<=16*16){++disk;blocked+=z[id]!=0;}
            if(radius>240*240)continue;
            const auto value=(rgb[id]>>8)&255;
            if(z[id]){trunk+=value;++solid;}
            else{opening+=value;air+=(direct[id]>>8)&255;++sky;}
        }
        fprintf(log,"%u,%.3f,%.3f,%d,%d,%.4f,%.2f,%.2f,%.2f\n",i,eye.x,eye.z,x,y,
            double(blocked)/disk,trunk/std::max(1u,solid),opening/std::max(1u,sky),air/std::max(1u,sky));
    }
    fclose(log);
    Camera eye;eye.x=-73.06;eye.y=1.78f;eye.yaw=-.69f;eye.pitch=.83f;
    double sky=airFlicker(r,eye,11.5f);
    eye.x=-75.88;eye.z=-782.8;eye.yaw=-.035f;eye.pitch=-.10f;
    double bank=airFlicker(r,eye,9.6f);
    check(!fopen_s(&log,"backlight-motion.json","wb"),"air output");
    fprintf(log,"{\"sun\":%.6f,\"bank\":%.6f}\n",sky,bank);
    fclose(log);
}

// Keep branches, fog and water moving. Hold distant shadows, then both
// cascades. Only the last capture includes post-TAA airborne particles.
static void inspectWindLight(Renderer& r){
    auto& f=*r.forest;
    auto& w=r.weather;
    w.effectLevel=2;
    Camera eye;
    eye.x=-75.88;eye.z=-782.8;eye.y=1.78f;eye.yaw=-.035f;eye.pitch=-.10f;
    r.update(eye,true);
    std::string report="{\"views\":[";
    const char* names[]={"live","fixedFar","fixedBoth","particles"};
    for(unsigned mode=0;mode<4;++mode){
        w.isolateAir=mode!=3;
        tour=MarshTour{};tour.enabled=tour.showcase=true;tour.hour=9.6f;
        w.historyValid=w.mirrorValid=false;w.reset=true;w.wetStamp=-1;
        f.broadStamp=-1;f.holdCascades=0;
        constexpr UINT block=16,frames=40;
        const UINT nx=r.width/block,ny=r.height/block;
        std::vector<float> prev(nx*ny),cur(nx*ny);
        std::vector<float> energy(nx*ny);
        double total[3]{},peaks[3]{},clipped=0;
        const UINT priorUses=w.airReuses;
        unsigned peakX=0,peakY=0,peakFrame=0;
        unsigned counts[3]{},updates=0;
        for(int i=-32;i<=int(frames);++i){
            if(i==0)f.holdCascades=mode%3;
            const auto builds=f.broadBuilds;
            r.render(eye,15+i/90.f);
            if(i<0)continue;
            const bool rebuilt=f.broadBuilds!=builds;
            if(i&&rebuilt)++updates;
            auto img=r.pixels(true);
            if(i==0&&!mode)r.snapshot("wind-light.bmp");
            if(mode==3&&i==7)r.snapshot("wind-leaves.bmp");
            for(UINT y=0;y<ny;++y)for(UINT x=0;x<nx;++x){
                unsigned luma=0;
                for(UINT j=0;j<block;++j)for(UINT k=0;k<block;++k){
                    const UINT c=img[(y*block+j)*r.width+x*block+k];
                    luma+=54*(c&255)+183*((c>>8)&255)+19*((c>>16)&255);
                }
                const auto id=y*nx+x;
                cur[id]=float(luma)/(256*block*block);
                if(!i||y<ny/4||y>ny*3/4)continue;
                double delta=cur[id]-prev[id];
                if(std::abs(delta)>peaks[0]){peakX=x;peakY=y;peakFrame=i;}
                clipped+=std::min(4.,delta*delta);
                energy[id]+=float(delta*delta);
                for(unsigned group:{0u,rebuilt?1u:2u}){
                    total[group]+=delta*delta;
                    peaks[group]=std::max(peaks[group],std::abs(delta));
                    ++counts[group];
                }
            }
            cur.swap(prev);
        }
        FILE* map=nullptr;
        auto file=std::string("wind-")+names[mode]+".pgm";
        check(!fopen_s(&map,file.c_str(),"wb"),"wind map");
        fprintf(map,"P5\n%u %u\n255\n",nx,ny);
        for(float e:energy)fputc(int(std::min(255.f,100.f*std::sqrt(e/frames))),map);
        fclose(map);
        auto rms=[&](unsigned group){return std::to_string(std::sqrt(total[group]/std::max(1u,counts[group])));};
        check(w.temporalActive&&w.historyView.jitter[3]>.85f&&(mode%3==0?updates>0:updates==0),"wind shadow controls");
        check(w.airReuses-priorUses>=frames,"mist history was not used");
        if(mode)report+=",";
        report+="{\"mode\":\""+std::string(names[mode])+"\",\"updates\":"+std::to_string(updates)+
            ",\"rms\":"+rms(0)+",\"peak\":"+std::to_string(peaks[0])+
            ",\"peakX\":"+std::to_string(peakX*block)+",\"peakY\":"+std::to_string(peakY*block)+",\"peakFrame\":"+std::to_string(peakFrame)+
            ",\"limited\":"+std::to_string(std::sqrt(clipped/counts[0]))+",\"onRefresh\":"+rms(1)+",\"between\":"+rms(2)+"}";
    }
    f.holdCascades=0;
    tour.showcase=false;
    auto step=[&](int frame){
        r.update(eye,true);r.render(eye,16+frame/90.f);
    };
    step(0);
    const UINT start=w.airReuses;
    for(int i=1;i<=24;++i){
        eye.z+=.018;eye.yaw+=.0012f;
        step(i);
    }
    check(w.airReuses==start+24,"short walk lost history");
    const auto walking=w.airReuses;
    eye.yaw+=1.3f;step(25);
    eye.lens=.39f;step(26);
    w.effectLevel=0;step(27);
    check(w.airReuses==walking,"stale history after turn, zoom or grid change");
    step(28);
    check(w.airReuses==walking+1,"mist history did not resume");
    w.temporalRequested=false;step(29);
    check(!w.priorAirRead&&!w.priorAir&&!w.airScale,"mist history leaked after TAA off");
    report+="],\"walkFrames\":24,\"resetChecks\":true}\n";
    FILE* out=nullptr;
    check(!fopen_s(&out,"wind-light.json","wb"),"wind output");
    const auto n=fwrite(report.data(),1,report.size(),out);
    check(!fclose(out)&&n==report.size(),"wind flush");
}

// A frozen world must remain stable across an entire eight-phase TAA cycle.
// Measure adjacent-frame changes in smooth areas and across the whole frame.
static void inspectMarshStability(Renderer& r){
    auto& w=r.weather;
    w.effectLevel=2;
    std::string report="{\"width\":"+std::to_string(r.width)+",\"height\":"+std::to_string(r.height)+",\"views\":[";
    struct Shot {const char* name;float yaw,lens;int weather;};
    const Shot views[]={{"water",1.13f,.43f,0},{"rail",-.96f,.55f,0},{"mist",.14f,.39f,4},
                        {"lantern",-.36f,.66f,5},{"zoom",-.31f,.39f,5}};
    for(const auto& shot:views){
        Camera cam;cam.y=1.78f;cam.yaw=shot.yaw;cam.pitch=-.06f;cam.lens=shot.lens;
        tour=MarshTour{};tour.enabled=tour.showcase=true;tour.hour=9.6f;
        if(shot.weather==5){
            tour.hour=0;tour.showTime=83;cam.pitch=.025f;
            if(shot.lens<.5f){
                cam.x-=.59;cam.z-=.12;cam.pitch=-.006f;
            }
        }
        tour.choice=shot.weather;
        for(int j=0;j<6;++j)tour.mix[j]=j==shot.weather?1.f:0.f;
        w.historyValid=false;w.reset=true;
        r.update(cam,true);
        for(int i=0;i<40;++i)r.render(cam,18.f);
        check(w.temporalActive&&w.historyView.jitter[3]>.85f,"unstable TAA warmup");
        auto prev=r.pixels(true);
        auto luma=[](UINT c){return int((54*(c&255)+183*((c>>8)&255)+19*((c>>16)&255)+128)>>8);};
        UINT64 flat=0,spikes=0,pixels=0;
        double noise=0,full=0,mean=0;
        for(int i=0;i<8;++i){
            r.render(cam,18.f);
            auto cur=r.pixels(true);
            for(UINT y=2;y<r.height-2;++y)for(UINT x=2;x<r.width-2;++x){
                UINT j=y*r.width+x;
                int c=luma(prev[j]),d=c-luma(cur[j]);
                full+=d*d;mean+=c;++pixels;
                if(std::abs(c-luma(prev[j-2]))>6||std::abs(c-luma(prev[j+2]))>6||
                   std::abs(c-luma(prev[j-2*r.width]))>6||std::abs(c-luma(prev[j+2*r.width]))>6)continue;
                noise+=d*d;++flat;spikes+=std::abs(d)>=4;
            }
            prev.swap(cur);
        }
        check(flat>pixels/10,"insufficient smooth pixels");
        r.snapshot(("stable-"+std::string(shot.name)+".bmp").c_str());
        if(shot.weather==5&&shot.lens<.5f){
            check(w.data.localShadow[0]>0,"lamp shadow unavailable");
            const auto shaded=r.pixels(true);
            LampShadows::enabled=false;w.historyValid=false;
            for(int j=0;j<16;++j)r.render(cam,18.f);
            r.snapshot("stable-unshadowed.bmp");
            const auto unshaded=r.pixels(true);
            unsigned dimmed=0;
            for(size_t i=0;i<shaded.size();++i)
                dimmed+=luma(unshaded[i])-luma(shaded[i])>=4;
            check(dimmed>shaded.size()/1000,"lamp shadow contrast lost");
            LampShadows::enabled=true;
        }
        if(&shot!=views)report+=",";
        report+="{\"name\":\""+std::string(shot.name)+"\",\"mean\":"+std::to_string(mean/pixels)+
            ",\"rms\":"+std::to_string(std::sqrt(full/pixels))+",\"smoothRms\":"+std::to_string(std::sqrt(noise/flat))+
            ",\"spikesPerMillion\":"+std::to_string(1000000.*spikes/flat)+"}";
    }
    report+="]}\n";
    FILE* out=nullptr;
    check(!fopen_s(&out,"stability.json","wb"),"stability output");
    const auto n=fwrite(report.data(),1,report.size(),out);
    check(!fclose(out)&&n==report.size(),"stability flush");
}

// Fixed-time DX11 comparison. Submit the whole sequence before reading
// timestamps. No Present, frame cap, encoding or per-frame readback.
static void inspectMarshPerformance(Renderer& r){
    if(GetEnvironmentVariableW(L"GAMMA_CANOPY_CHECK",nullptr,0)){inspectNightCanopy(r);return;}
    if(GetEnvironmentVariableW(L"GAMMA_AUTOFOCUS",nullptr,0)){inspectAutofocus(r);return;}
    if(GetEnvironmentVariableW(L"GAMMA_MOTION_CHECK",nullptr,0)){inspectMarshMotion(r);return;}
    if(GetEnvironmentVariableW(L"GAMMA_DUSK",nullptr,0)){inspectSunset(r);return;}
    if(GetEnvironmentVariableW(L"GAMMA_TREE_MOTION",nullptr,0)){inspectTreeMotion(r);return;}
    if(GetEnvironmentVariableW(L"GAMMA_BACKLIGHT",nullptr,0)){inspectBacklight(r);return;}
    if(GetEnvironmentVariableW(L"GAMMA_WIND_LIGHT",nullptr,0)){inspectWindLight(r);return;}
    if(GetEnvironmentVariableW(L"GAMMA_STABILITY_CHECK",nullptr,0)){inspectMarshStability(r);return;}
    auto& w=r.weather;
    auto ctx=r.context.Get();
    auto read=[&](ID3D11Query* q,void* data,UINT bytes){
        HRESULT hr;
        do{hr=ctx->GetData(q,data,bytes,0);if(hr==S_FALSE)Sleep(1);}while(hr==S_FALSE);
        dx(hr);
    };
    // Identical timing points to the interactive weather profiler.
    // WRL overloads operator& to release the current query.
    ComPtr<ID3D11Query>* slots[]={std::addressof(w.timing[0]),std::addressof(w.clouds.start),std::addressof(w.clouds.finish),
        std::addressof(w.timing[1]),std::addressof(w.lampStart),std::addressof(w.lampEnd),std::addressof(w.mirrorStart),std::addressof(w.mirrorEnd),
        std::addressof(w.timing[2]),std::addressof(w.rippleEnd),std::addressof(w.volumeEnd),std::addressof(w.temporalStart),std::addressof(w.timing[3]),std::addressof(w.timing[5]),std::addressof(w.disjoint)};
    const char* labels[]={"weather","clouds","bindings","sunShadows","lampShadows","probesAndView",
        "reflection","opaque","particlesAndRings","volume","contactsAndCombine","taa","lensParticlesOutput"};
    constexpr unsigned frames=90,passes=sizeof(labels)/sizeof(labels[0]);
    static_assert(sizeof(slots)/sizeof(*slots)==passes+2,"timestamps");
    struct Sample {ComPtr<ID3D11Query> q[passes+2];};
    std::vector<Sample> batch(frames);
    for(auto& s:batch)for(unsigned j=0;j<passes+2;++j){
        check(slots[j]->Get()!=nullptr,"timing query absent");
        D3D11_QUERY_DESC d{};(*slots[j])->GetDesc(&d);
        dx(r.device->CreateQuery(&d,&s.q[j]));
    }
    // Exercise the same limiter as a lightweight interactive frame loop.
    // A legacy setting of 900 must still be clamped.
    LARGE_INTEGER freq;
    QueryPerformanceFrequency(&freq);
    GammaFramePacer pacer;
    auto start=pacer.wait(),previous=start;
    for(int i=0;i<72;i++){
        auto now=pacer.wait(i%2?900:144);
        check((now-previous)*144>=freq.QuadPart,"frame cap overshoot");
        previous=now;
    }
    double pace=72.*freq.QuadPart/(previous-start);
    D3D11_TEXTURE2D_DESC size{};
    r.color->GetDesc(&size);
    check(size.Width==r.width&&size.Height==r.height,"render dimensions");
    const std::string path="bench-"+std::to_string(r.height);
    std::string report="{\"width\":"+std::to_string(r.width)+",\"height\":"+std::to_string(r.height)+
        ",\"limiterFps\":"+std::to_string(pace)+",\"framesPerShot\":"+std::to_string(frames)+",\"shots\":[";
    struct Shot {const char* name;float second;};
    const bool mistCheck=GetEnvironmentVariableW(L"GAMMA_AIR_CHECK",nullptr,0)!=0;
    if(mistCheck)w.effectLevel=2;
    const bool replay=GetEnvironmentVariableW(L"GAMMA_MATERIAL_STATS",nullptr,0)!=0;
    if(replay){
        check(r.earlyDepth,"material stats require prepass");
        r.materialStats.init(r.device.Get());
    }
    const Shot shots[]={{underground?"fungi":"morning",17},{underground?"pump":"storm",85},
        {underground?"alarm":"rain",94},{underground?"burst":"lantern",underground?126.f:132.f}};
    constexpr const char* airNames[]={"wide","zoom","dense","moon"};
    for(const auto& shot:shots){
        tour=MarshTour{};tour.enabled=tour.showcase=true;
        w.historyValid=false;w.reset=true;w.wetStamp=-1;
        auto frame=[&](int i){
            float t=shot.second+i/60.f;
            if(mistCheck){
                // Same positions as a stationary walk plus right-button zoom.
                // Exercise the coarsest interactive grid, including moonlight.
                cam=Camera{};cam.y=1.78f;
                if(&shot!=shots){cam.yaw=.32f;cam.pitch=-.035f;cam.lens=.39f;}
                tour.hour=(&shot==shots+3?0.f:9.f);
                tour.choice=&shot==shots+2?4:0;
                for(int j=0;j<6;j++)tour.mix[j]=j==tour.choice?1.f:0.f;
            }else tour.direct(cam,t);
            r.update(cam,false);
            r.render(cam,6+t);
        };
        for(int i=-60;i<0;i++){
            r.materialStats.pending=replay&&i==-1;
            frame(i);
        }
        D3D11_QUERY_DATA_TIMESTAMP_DISJOINT clock{};
        read(w.disjoint.Get(),&clock,sizeof clock);
        UINT64 warm=0;
        read(w.timing[5].Get(),&warm,sizeof warm);
        check(w.data.climate.w==3&&w.temporalActive&&w.surfaceTarget&&r.probes.ready,"benchmark common quality");
        if(underground)check(!r.forestReady&&w.data.optics.w==0&&w.data.cycle.z>=3&&w.lights.count>=20&&
            w.localAir.count==4&&w.localAir.doorCount==2,"vault benchmark missing rooms or lights");
        else check(w.motionTarget&&w.data.optics.w>0&&r.forestReady,"marsh benchmark missing wind or sky");
        std::string material;
        if(replay){
            check(!clock.Disjoint,"material timestamp disjoint");
            material=r.materialStats.report(read,clock.Frequency);
            if(r.earlyCull&&r.scene.earlyCount){
                material+=",\"earlyCandidates\":"+std::to_string(r.scene.earlyCount)+",\"earlyRejected\":"+
                    std::to_string(r.scene.hiddenCount(r.device.Get(),ctx,StaticScene::Early));
            }
        }
        using Clock=std::chrono::steady_clock;
        const auto broad=r.forest->broadBuilds,mirrors=w.mirrorBuilds;
        const UINT traced=r.rays?r.rays->traced:0,refl=r.rays?r.rays->reflections:0;
        if(r.native)r.native->drain();
        const auto begin=Clock::now();
        for(unsigned i=0;i<frames;i++){
            auto& s=batch[i];
            for(unsigned j=0;j<passes+2;j++)slots[j]->Swap(s.q[j]);
            frame(i);
            for(unsigned j=0;j<passes+2;j++)slots[j]->Swap(s.q[j]);
        }
        read(batch.back().q[passes+1].Get(),&clock,sizeof clock);
        UINT64 complete=0;
        read(batch.back().q[passes].Get(),&complete,sizeof complete);
        if(r.native)r.native->drain();
        const double seconds=std::chrono::duration<double>(Clock::now()-begin).count();
        if(RayShadows::requested()){
            check(r.native&&r.rays&&r.rays->traced-traced==frames,"benchmark DXR fallback");
            if(r.rays->features&1)check(r.rays->reflections-refl==frames,"RT reflections inactive");
            if(r.rays->features&2)check(r.rays->bounces>0,"RTGI inactive");
            if((r.rays->features&4)&&underground)check(r.rays->fogBuilds>0,"RT fog inactive");
            material+=",\"rayFrames\":"+std::to_string(r.rays->traced-traced)+
                ",\"rayReflections\":"+std::to_string(r.rays->reflections-refl)+
                ",\"giBuildsTotal\":"+std::to_string(r.rays->bounces)+
                ",\"lampAtlasBuildsTotal\":"+std::to_string(r.rays->fogBuilds);
        }
        double totals[passes]{},sum=0;
        std::vector<double> times;
        for(auto& s:batch){
            read(s.q[passes+1].Get(),&clock,sizeof clock);
            if(clock.Disjoint||!clock.Frequency)continue;
            UINT64 stamps[passes+1]{};
            for(unsigned j=0;j<=passes;j++)read(s.q[j].Get(),&stamps[j],sizeof(UINT64));
            const double unit=1000./clock.Frequency;
            for(unsigned j=0;j<passes;j++)totals[j]+=(stamps[j+1]-stamps[j])*unit;
            times.push_back((stamps[passes]-stamps[0])*unit);
            sum+=times.back();
        }
        check(times.size()>=frames*9/10,"too many disjoint timestamps");
        std::sort(times.begin(),times.end());
        if(&shot!=shots)report+=",";
        report+="{\"name\":\""+std::string(mistCheck?airNames[&shot-shots]:shot.name)+"\",\"fps\":"+std::to_string(frames/seconds)+
            ",\"gpuMs\":"+std::to_string(sum/times.size())+",\"p95GpuMs\":"+
            std::to_string(times[(times.size()*95+99)/100-1])+",\"samples\":"+std::to_string(times.size())+
            ",\"ms\":{";
        for(unsigned j=0;j<passes;j++){
            if(j)report+=",";
            report+="\""+std::string(labels[j])+"\":"+std::to_string(totals[j]/times.size());
        }
        report+="},\"distantShadowUpdates\":"+std::to_string(r.forest->broadBuilds-broad)+
            ",\"mirrorUpdates\":"+std::to_string(w.mirrorBuilds-mirrors)+material+"}";
        if(&shot==shots)r.snapshot((path+".bmp").c_str());
        if(mistCheck){
            const std::string name="mist-"+std::to_string(&shot-shots);
            r.snapshot((name+".bmp").c_str());
            cam.materialMode=9;
            r.render(cam,6+shot.second+(frames-1)/60.f);
            r.snapshot((name+"-direct.bmp").c_str(),false);
            const auto direct=r.pixels(true);
            unsigned lit[2]{};
            for(unsigned j=0;j<direct.size();j++)
                if(((direct[j]>>8)&255)>10)++lit[(j%r.width)>=r.width/2];
            check(lit[0]>direct.size()/40&&lit[1]>direct.size()/40,"missing broad sky scattering");
            cam.materialMode=0;
        }
    }
    if(replay){
        // Freeze each wind phase twice. The comparison includes a turn,
        // zoom and an impulse in the near field. Never time the readback.
        w.temporalRequested=false;
        tour=MarshTour{};tour.enabled=true;tour.choice=5;tour.mix[0]=0;tour.mix[5]=1;
        cam=Camera{};cam.y=1.78f;
        unsigned rejected=0,candidates=0;
        for(unsigned i=0;i<4;i++){
            const float yaw[]={.14f,.48f,-.52f,3.28f};
            const float t=160+i*.31f;
            cam.yaw=yaw[i];cam.lens=i==1?.39f:.66f;
            r.update(cam,true);
            airBurst=true;
            r.render(cam,t-.04f);
            r.render(cam,t);
            r.render(cam,t);
            auto colour=r.pixels(true),depth=r.pixels();
            if(r.earlyCull){
                candidates+=r.scene.earlyCount;
                rejected+=r.scene.hiddenCount(r.device.Get(),ctx,StaticScene::Early);
            }
            r.render(cam,t,false);
            auto ref=r.pixels(true),z=r.pixels();
            unsigned dc=0,dz=0;
            for(size_t j=0;j<ref.size();j++){dc+=ref[j]!=colour[j];dz+=z[j]!=depth[j];}
            if(dc||dz)throw std::runtime_error("wind visibility "+std::to_string(i)+" colour "+
                std::to_string(dc)+" depth "+std::to_string(dz));
        }
        check(!r.earlyCull||rejected>0,"wind occlusion inactive");
        // Read back only in -MaterialCheck, outside all timed frames.
        auto& forest=*r.forest;
        auto shadow=[&](){
            constexpr UINT n=Forest::nearSize;
            D3D11_TEXTURE2D_DESC td{};
            td.Width=td.Height=n;td.ArraySize=td.MipLevels=td.SampleDesc.Count=1;
            td.Format=DXGI_FORMAT_R16_TYPELESS;td.Usage=D3D11_USAGE_STAGING;
            td.CPUAccessFlags=D3D11_CPU_ACCESS_READ;
            ComPtr<ID3D11Texture2D> temp;
            dx(r.device->CreateTexture2D(&td,nullptr,&temp));
            ctx->CopyResource(temp.Get(),forest.nearImage.Get());
            D3D11_MAPPED_SUBRESOURCE m{};
            dx(ctx->Map(temp.Get(),0,D3D11_MAP_READ,0,&m));
            std::vector<unsigned short> out(n*n);
            for(UINT y=0;y<n;++y)memcpy(out.data()+y*n,static_cast<unsigned char*>(m.pData)+y*m.RowPitch,n*2);
            ctx->Unmap(temp.Get(),0);
            return out;
        };
        tour.clock=2;tour.hour=12;
        const UINT hits=forest.cacheHits;
        // Let the previous views' mip tails age out (30 streaming frames).
        for(int i=0;i<36;++i)r.render(cam,170.f+.01f*i);
        const auto first=shadow();
        const auto prev=forest.previousKey;
        const UINT before=forest.cacheHits;
        r.render(cam,170.5f);
        const auto cached=shadow();
        if(forest.cacheHits!=before+1){
            auto key=forest.previousKey;
            throw std::runtime_error("stationary shadows: writes "+std::to_string(forest.cacheWrites)+
                " hits "+std::to_string(before)+" material changes "+std::to_string(key.materials-prev.materials)+
                " scene "+std::to_string(key.version-prev.version)+" LOD "+std::to_string(key.detail-prev.detail)+
                " axis "+std::to_string(key.axis.x-prev.axis.x));
        }
        unsigned motion=0;
        for(size_t j=0;j<first.size();++j)motion+=first[j]!=cached[j];
        check(motion>0,"wind shadows frozen");
        const UINT stationary=forest.cacheHits;
        tour.clock=3;
        r.render(cam,170.6f);
        check(stationary==forest.cacheHits,"stale sun shadow");
        tour.clock=2;tour.hour=12;
        for(int i=0;i<3;++i)r.render(cam,170.6f);
        const UINT afterSun=forest.cacheHits;
        check(afterSun>stationary,"sun cache did not recover");
        cam.x+=.5f;r.update(cam,true);r.render(cam,170.6f);
        check(forest.cacheHits==afterSun,"stale camera shadow");
        cam.x-=.5f;r.update(cam,true);
        for(int i=0;i<3;++i)r.render(cam,170.6f);
        check(forest.cacheHits>afterSun,"camera cache did not recover");
        const auto restored=shadow();
        forest.cacheEnabled=false;
        r.render(cam,170.6f);
        check(restored==shadow(),"cached D16 differs from full redraw");
        forest.cacheEnabled=true;
        report+="],\"windViews\":4,\"windCandidates\":"+std::to_string(candidates)+
            ",\"windRejected\":"+std::to_string(rejected)+
            ",\"shadowCacheHits\":"+std::to_string(forest.cacheHits-hits)+
            ",\"shadowWindTexels\":"+std::to_string(motion)+",\"shadowDepthEqual\":true";
    }else report+="]";
    auto stats=r.budget.snapshot();
    report+=",\"trackedPeakBytes\":"+std::to_string(stats.total.peak.video)+
        ",\"denied\":"+std::to_string(stats.denied)+"}\n";
    FILE* f=nullptr;
    check(!fopen_s(&f,(path+".json").c_str(),"wb"),"benchmark output");
    const auto written=fwrite(report.data(),1,report.size(),f);
    check(!fclose(f)&&written==report.size(),"benchmark flush");
}
