struct GammaMemoryMonitor {
    ComPtr<IDXGIAdapter3> adapter;
    GammaHeadroom policy;
    UINT64 used=0,limit=0,freeRam=0,freeCommit=0;
    ULONGLONG next=0;
    bool tried=false;
    void update(ID3D11Device* device){
        const auto now=GetTickCount64();
        if(now<next)return;
        next=now+500;
        if(!tried){
            tried=true;
            ComPtr<IDXGIDevice> dxgi;
            ComPtr<IDXGIAdapter> base;
            if(SUCCEEDED(device->QueryInterface(IID_PPV_ARGS(&dxgi)))&&SUCCEEDED(dxgi->GetAdapter(&base)))
                base.As(&adapter);
        }
        DXGI_QUERY_VIDEO_MEMORY_INFO info{};
        if(adapter&&SUCCEEDED(adapter->QueryVideoMemoryInfo(0,DXGI_MEMORY_SEGMENT_GROUP_LOCAL,&info))){
            used=info.CurrentUsage;limit=info.Budget;
        }
        MEMORYSTATUSEX mem{sizeof mem};
        if(GlobalMemoryStatusEx(&mem)){
            freeRam=mem.ullAvailPhys;freeCommit=mem.ullAvailPageFile;
            policy.sample(limit,used,freeRam,freeCommit);
        }
    }
};
