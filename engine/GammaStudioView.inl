static GammaVideo::Settings studioSettings(const std::wstring& studioDir,bool shot,bool viewport){
    using namespace GammaVideo;
    FILE* file=nullptr;
    _wfopen_s(&file,(studioDir+L"video.grv").c_str(),L"rb");
    check(file!=nullptr,"Missing studio video profile");
    unsigned magic=0;
    Settings s;
    bool valid=fread(&magic,4,1,file)==1&&magic==0x31565247&&
        fread(s.v,4,Count,file)==Count&&fgetc(file)==EOF&&!ferror(file);
    fclose(file);
    for(int i=0;i<Count;++i)valid=valid&&s.v[i]>=0&&s.v[i]<=maxima[i];
    check(valid,"Invalid GRV1 profile");
    s.normalizeScale();
    if(shot)s.v[Fullscreen]=0;
    if(viewport)s.rows(GammaView::height);
    menu.current=s;menu.path=studioDir+L"preview.ini";
    return s;
}
static void studioReport(Renderer& r,const std::wstring& studioDir){
    FILE* report=nullptr;
    _wfopen_s(&report,(studioDir+L"render.json").c_str(),L"wb");
    check(report!=nullptr,"Cannot write studio results");
    auto* ray=r.rays.get();
    fprintf(report,R"({"backend":%u,"width":%u,"height":%u,"traced":%u,"reflections":%u,"gi":%u,"fog":%u,"weather":[)",
        r.native?12u:11u,r.outputWidth,r.outputHeight,ray?ray->traced:0u,ray?ray->reflections:0u,
        ray?ray->bounces:0u,ray?ray->fogBuilds:0u);
    for(int k=0;k<WeatherProfile::Count;++k)fprintf(report,"%s%d",k?",":"",r.weather.values[k]);
    fprintf(report,"],\"video\":[");
    for(int k=0;k<GammaVideo::Count;++k)fprintf(report,"%s%d",k?",":"",menu.current.v[k]);
    fprintf(report,"],\"paintUploads\":%u,\"layers\":%u,\"placements\":%u",r.paintUploads,r.stream.source.layers(),UINT(r.scene.placements.size()));
    const auto io=r.stream.source.ioCounts();
    fprintf(report,",\"transforms\":%u,\"terrainReads\":%u,\"terrainRequests\":%u}",r.scene.studioChanges,io[0],io[1]);
    check(fclose(report)==0,"Cannot close studio results");
}
// Only the built-in runtime can request a matched depth plane. Leave the
// legacy shared-memory layout and colour-only editor path unchanged.
struct StudioDepth {
    volatile LONG requested=0;
    unsigned width=0,height=0;
    float pixels[GammaView::width*GammaView::height];
};
static int studioViewLoop(Renderer& r,GammaView::Shared& channel,StudioDepth* plane=nullptr){
    D3D11_TEXTURE2D_DESC desc{};
    r.color->GetDesc(&desc);
    check(desc.Width==GammaView::width&&desc.Height==GammaView::height,"Invalid editor surface");
    desc.Usage=D3D11_USAGE_STAGING;desc.BindFlags=0;desc.CPUAccessFlags=D3D11_CPU_ACCESS_READ;
    ComPtr<ID3D11Texture2D> staging,zStaging;
    dx(r.device->CreateTexture2D(&desc,nullptr,&staging));
    using Clock=std::chrono::steady_clock;
    const auto start=Clock::now();
    GammaFramePacer limiter;
    cam.fly=true;
    while(channel.alive()){
        limiter.wait(30);
        const auto now=Clock::now();
        if(InterlockedCompareExchange(&channel.ready,0,0)||!channel.lock())continue;
        const auto pose=channel.pose;
        channel.unlock();
        if(!pose.valid())return 1;
        if(std::abs(pose.x-cam.x)+std::abs(pose.y-cam.y)+std::abs(pose.z-cam.z)>2||
           std::abs(pose.yaw-cam.yaw)+std::abs(pose.pitch-cam.pitch)+std::abs(pose.roll-cam.roll)>.35f||
           std::abs(pose.lens-cam.lens)>.04f){
            r.weather.historyValid=r.weather.mirrorValid=r.weather.tracking=false;
            ++historyRevision;
        }
        cam.x=pose.x;cam.y=pose.y;cam.z=pose.z;
        cam.yaw=pose.yaw;cam.pitch=pose.pitch;cam.roll=pose.roll;cam.lens=pose.lens;
        r.update(cam,false);
        r.render(cam,6.f+std::chrono::duration<float>(now-start).count());
        r.context->CopyResource(staging.Get(),r.color.Get());
        const bool withDepth=plane&&InterlockedCompareExchange(&plane->requested,0,0);
        if(withDepth){
            if(!zStaging){
                D3D11_TEXTURE2D_DESC zDesc{};
                r.depth->GetDesc(&zDesc);
                check(zDesc.Width<=GammaView::width&&zDesc.Height<=GammaView::height&&
                    zDesc.Format==DXGI_FORMAT_R32_TYPELESS,"Invalid Horizon depth buffer");
                zDesc.Usage=D3D11_USAGE_STAGING;zDesc.BindFlags=0;zDesc.CPUAccessFlags=D3D11_CPU_ACCESS_READ;
                dx(r.device->CreateTexture2D(&zDesc,nullptr,&zStaging));
            }
            r.context->CopyResource(zStaging.Get(),r.depth.Get());
        }
        D3D11_MAPPED_SUBRESOURCE mapped{};
        dx(r.context->Map(staging.Get(),0,D3D11_MAP_READ,0,&mapped));
        for(unsigned y=0;y<desc.Height;++y){
            auto* row=reinterpret_cast<const DWORD*>(static_cast<const BYTE*>(mapped.pData)+y*mapped.RowPitch);
            for(unsigned x=0;x<desc.Width;++x)channel.pixels[y*desc.Width+x]=row[x]|0xff000000u;
        }
        r.context->Unmap(staging.Get(),0);
        if(plane)plane->width=0;
        if(withDepth){
            plane->width=r.weather.drawW;
            plane->height=r.weather.drawH;
            check(plane->width<=r.width&&plane->height<=r.height,"Invalid active depth rectangle");
            dx(r.context->Map(zStaging.Get(),0,D3D11_MAP_READ,0,&mapped));
            for(unsigned y=0;y<plane->height;++y)
                memcpy(plane->pixels+y*plane->width,static_cast<const BYTE*>(mapped.pData)+y*mapped.RowPitch,plane->width*sizeof(float));
            r.context->Unmap(zStaging.Get(),0);
        }
        InterlockedExchange(&channel.ready,1);
    }
    return 0;
}
