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
    const Shot shots[]={{"morning",17},{"storm",85},{"rain",94},{"lantern",132}};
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
        check(w.data.climate.w==3&&w.temporalActive&&w.motionTarget&&w.surfaceTarget&&w.data.optics.w>0&&
              r.forestReady&&r.probes.ready,"benchmark quality downgrade");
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
        const double seconds=std::chrono::duration<double>(Clock::now()-begin).count();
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
