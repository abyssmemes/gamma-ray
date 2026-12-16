// Offscreen regression route for the two-storey scene in tools/lighting-lab.mjs.
// Executed only by Marsh.exe --verify-light, never in an interactive frame.
static void inspectGallery(Renderer& r){
    auto& w=r.weather;
    auto ctx=r.context.Get();
    D3D11_BUFFER_DESC d{};
    d.ByteWidth=4;d.Usage=D3D11_USAGE_STAGING;d.CPUAccessFlags=D3D11_CPU_ACCESS_READ;
    ComPtr<ID3D11Buffer> staging;
    dx(r.device->CreateBuffer(&d,nullptr,&staging));
    auto readEV=[&](){
        ctx->CopyResource(staging.Get(),w.eye.Get());
        D3D11_MAPPED_SUBRESOURCE m{};
        dx(ctx->Map(staging.Get(),0,D3D11_MAP_READ,0,&m));
        float result=*static_cast<float*>(m.pData);
        ctx->Unmap(staging.Get(),0);
        return result;
    };
    float time=1;
    Camera eye=cam;
    auto frame=[&](float x,float y,float z,float yaw,float pitch,unsigned mode,const char* path=nullptr){
        eye.x=-74+x;eye.y=y;eye.z=-780+z;eye.yaw=yaw;eye.pitch=pitch;eye.materialMode=mode;
        time+=.05f;
        r.render(eye,time,false);
        if(path)r.snapshot(path,false);
    };
    auto centre=[&](){
        auto image=r.pixels(true);
        double sum=0;
        for(int y=390;y<420;y++)for(int x=705;x<735;x++){
            UINT c=image[x+y*r.width];
            sum+=.2126*(c&255)+.7152*((c>>8)&255)+.0722*((c>>16)&255);
        }
        return float(sum/900);
    };
    tour.enabled=false;
    showMist=false;showMirror=false;CloudLayer::enabled=false;
    // Measure the same matte worktop at normal incidence, from the back
    // of the room towards the window and then into the open.
    float sky[7]{};
    for(int k=0;k<7;k++){
        frame(-2.55f,1.72f,-4.6f+k,0,-1.5707f,Camera::skyAccessMode);
        sky[k]=centre();
    }
    frame(-2.55f,1.76f,-5.9f,0,-.19f,Camera::skyAccessMode,"sky-window.bmp");
    frame(0,1.76f,-5.8f,0,-.16f,0,"interior.bmp");
    check(readEV()==0,"nonzero manual exposure");
    // Isolate a single lamp below the slab and compare its contribution
    // at corresponding points on the lower and upper floors.
    auto lamp=[&](int power,float height,const char* path){
        w.values[Weather::LampX]=-765;w.values[Weather::LampY]=20;
        w.values[Weather::LampZ]=-7840;w.values[Weather::LampRange]=70;
        w.values[Weather::LampPower]=power;
        frame(-2.5f,height,-4,0,-1.5707f,Camera::probeMode,path);
        return centre();
    };
    float below=lamp(0,1.8f,nullptr),above=lamp(0,5,nullptr);
    float lower=lamp(200,1.8f,"lower-gi.bmp")-below,upper=lamp(200,5,"upper-gi.bmp")-above;
    w.values[Weather::LampPower]=0;
    // The meter sees identical neutral fields except for a 2% luminous
    // opening. Reset its state before each comparison.
    ComPtr<ID3D11Resource> hdr;
    w.lit->GetResource(&hdr);
    auto aperture=[&](bool lit){
        const float gray[]={.05f,.05f,.05f,1};
        ctx->ClearRenderTargetView(w.lit.Get(),gray);
        if(lit){
            const UINT white=(18u<<6)|(18u<<17)|(18u<<27); // R11G11B10F, 8.0 per channel
            std::vector<UINT> patch(160*144,white);
            D3D11_BOX area{640,333,0,800,477,1};
            ctx->UpdateSubresource(hdr.Get(),0,&area,patch.data(),160*4,0);
        }
        w.meter(ctx,false);w.meter(ctx,true);
        return readEV();
    };
    float neutral=aperture(false),opening=aperture(true);
    check(neutral>0&&std::abs(opening-neutral)<.001f,"small window changed exposure");
    w.meter(ctx,false);
    // Two matching beams above a single receiver. Count partial shadow
    // coverage on the receiver without including silhouettes of the beams.
    auto penumbra=[&](float z,const char* path){
        frame(-3,3.2f,z,0,-1.5707f,8,path);
        auto image=r.pixels(true);
        int partial=0;
        for(int y=380;y<=430;y++)for(int x=590;x<850;x++){
            UINT value=image[y*r.width+x]&255;
            partial+=value>10&&value<245;
        }
        return partial/260.f;
    };
    float contact=penumbra(.858f,"contact.bmp"),raised=penumbra(2.65f,"penumbra.bmp");
    float prev=0,maxJump=0;
    for(int i=0;i<=24;i++){
        frame(-3,7.7f+i*.21f,2.65f,0,-1.5707f,8);
        float current=centre();
        if(i)maxJump=std::max(maxJump,std::abs(current-prev));
        prev=current;
    }
    autoExposure=true;
    float previous=0,maxStep=0,dark=0,bright=0,back=0;
    for(int k=0;k<=138;k++){
        const float z=k<24?-5.8f:k<48?-5.8f+(k-24)*.4f:k<58?3.8f:k<82?3.8f-(k-58)*.4f:-5.8f;
        frame(0,1.76f,z,0,-.16f,0,k==23?"adapted.bmp":k==57?"outside.bmp":nullptr);
        float current=readEV();
        maxStep=std::max(maxStep,std::abs(current-previous));
        previous=current;
        if(k==23)dark=current;
        if(k==57)bright=current;
        if(k==138)back=current;
    }
    autoExposure=false;
    float stairMin=255,stairMax=0;
    for(int k=0;k<=24;k++){
        float u=k/24.f,z=6.3f-7.7f*u;
        float y=1.75f+3.2f*std::clamp(1-z/5.76f,0.f,1.f);
        frame(2.6f,y,z,3.14159f,-.4f,0,k==0?"stairs.bmp":k==24?"deck.bmp":nullptr);
        float value=centre();
        stairMin=std::min(stairMin,value);stairMax=std::max(stairMax,value);
    }
    // Move a rigid panel in front of the doorway. The old pose must
    // survive intermediate transform updates and expire after one draw.
    w.temporalRequested=true;
    auto panel=[&](){frame(0,1.65f,-5.5f,0,-.06f,0);};
    check(!r.scene.movePlacement(1,{-74,.2f,-999},0),"escaped local region");
    check(r.scene.movePlacement(1,{-74.5f,.2f,-783},0),"initial panel");
    panel();panel();
    check(r.scene.movePlacement(1,{-74.35f,.2f,-783},0)&&
          r.scene.movePlacement(1,{-74.25f,.2f,-783},0),"panel movement");
    panel();
    auto motionAtCentre=[&](){
        check(w.motionTarget!=nullptr,"object motion missing");
        ComPtr<ID3D11Resource> resource;
        w.motionTarget->GetResource(&resource);
        D3D11_TEXTURE2D_DESC desc{};
        desc.Width=desc.Height=desc.MipLevels=desc.ArraySize=desc.SampleDesc.Count=1;
        desc.Usage=D3D11_USAGE_STAGING;desc.Format=DXGI_FORMAT_R32_UINT;desc.CPUAccessFlags=D3D11_CPU_ACCESS_READ;
        ComPtr<ID3D11Texture2D> pixel;dx(r.device->CreateTexture2D(&desc,nullptr,&pixel));
        D3D11_BOX region{720,405,0,721,406,1};
        ctx->CopySubresourceRegion(pixel.Get(),0,0,0,0,resource.Get(),0,&region);
        D3D11_MAPPED_SUBRESOURCE map{};
        dx(ctx->Map(pixel.Get(),0,D3D11_MAP_READ,0,&map));
        UINT value=*static_cast<UINT*>(map.pData);ctx->Unmap(pixel.Get(),0);
        return value;
    };
    UINT code=motionAtCentre();
    const int q=int(code&1023)-1024;
    check((code>>30)==3&&std::abs(q+181)<=1,"incorrect previous pose");
    panel();check(!motionAtCentre(),"expired pose reused");
    check(w.historyView.jitter[3]>0,"missing temporal accumulation");
    w.values[Weather::Exposure]=-190;
    panel();check(w.historyView.jitter[3]==0,"exposure history");
    panel();check(w.historyView.jitter[3]>0,"missing exposure recovery");
    ++r.scene.lodRevision;
    panel();check(w.historyView.jitter[3]==0,"LOD history");
    FILE* f=nullptr;check(!fopen_s(&f,"gallery.json","wb"),"gallery report");
    fprintf(f,"{\"windowDeltaEV\":%.5f,",opening-neutral);
    fprintf(f,"\"contactPixels\":%.2f,\"raisedPixels\":%.2f,\"cascadeStep\":%.2f,",contact,raised,maxJump);
    fprintf(f,"\"sky\":[%.1f,%.1f,%.1f,%.1f,%.1f,%.1f,%.1f],\"lampBelow\":%.3f,\"lampAbove\":%.3f,"
        "\"insideEV\":%.3f,\"outsideEV\":%.3f,\"returnEV\":%.3f,\"maxStepEV\":%.4f,\"stairRange\":[%.1f,%.1f]}\n",
        sky[0],sky[1],sky[2],sky[3],sky[4],sky[5],sky[6],lower,upper,dark,bright,back,maxStep,stairMin,stairMax);
    check(!fclose(f),"gallery flush");
    check(contact>0&&raised>contact*1.12f&&maxJump<36,"penumbra or cascade discontinuity");
    check(sky[6]>sky[0]+80&&sky[4]>sky[0]+3,"sky under cover");
    check(lower>2&&std::abs(upper)<.1*lower+1,"light crossed floor");
    check(dark>bright+.3f&&back>bright+.3f&&std::abs(back-dark)<.25f&&maxStep<.35f,"entrance exposure");
    check(stairMin>2&&stairMax<254,"stair route");
}
