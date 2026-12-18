static int studioViewLoop(Renderer& r,GammaView::Shared& channel){
    D3D11_TEXTURE2D_DESC desc{};
    r.color->GetDesc(&desc);
    check(desc.Width==GammaView::width&&desc.Height==GammaView::height,"Invalid editor surface");
    desc.Usage=D3D11_USAGE_STAGING;desc.BindFlags=0;desc.CPUAccessFlags=D3D11_CPU_ACCESS_READ;
    ComPtr<ID3D11Texture2D> staging;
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
        D3D11_MAPPED_SUBRESOURCE mapped{};
        dx(r.context->Map(staging.Get(),0,D3D11_MAP_READ,0,&mapped));
        for(unsigned y=0;y<desc.Height;++y){
            auto* row=reinterpret_cast<const DWORD*>(static_cast<const BYTE*>(mapped.pData)+y*mapped.RowPitch);
            for(unsigned x=0;x<desc.Width;++x)channel.pixels[y*desc.Width+x]=row[x]|0xff000000u;
        }
        r.context->Unmap(staging.Get(),0);
        InterlockedExchange(&channel.ready,1);
    }
    return 0;
}
