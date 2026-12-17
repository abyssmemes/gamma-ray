// Offscreen regression route for the two-storey scene in tools/lighting-lab.mjs.
// Executed only by Marsh.exe --verify-light, never in an interactive frame.
static void inspectGallery(Renderer& r){
    auto& w=r.weather;
    auto ctx=r.context.Get();
    D3D11_TEXTURE2D_DESC d{};w.eye->GetDesc(&d);
    d.BindFlags=0;d.Usage=D3D11_USAGE_STAGING;d.CPUAccessFlags=D3D11_CPU_ACCESS_READ;
    ComPtr<ID3D11Texture2D> staging;
    dx(r.device->CreateTexture2D(&d,nullptr,&staging));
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
    // Compare the display transform on an identical frame. It must not
    // affect the history, material channels or exposure.
    r.render(eye,time,false);
    const auto native=r.pixels(true);
    r.render(eye,time,false);
    check(native==r.pixels(true),"unstable LUT source");
    unsigned short table[32]{};
    for(int i=0;i<8;i++)for(int k=0;k<4;k++)table[4*i+k]=k==3||(i&(1<<k))?65535:0;
    const auto beforeLut=w.owner.snapshot().live.video;
    check(w.uploadLut(r.device.Get(),2,100,table),"identity LUT upload");
    r.render(eye,time,false);
    auto lutOutput=r.pixels(true);
    unsigned maxError=0;
    for(size_t i=0;i<native.size();i++)for(int shift:{0,8,16}){
        int diff=int((native[i]>>shift)&255)-int((lutOutput[i]>>shift)&255);
        maxError=std::max(maxError,unsigned(std::abs(diff)));
    }
    check(maxError==0,"identity LUT changed display");
    std::fill_n(table,32,0);
    check(w.uploadLut(r.device.Get(),2,100,table),"black LUT upload");
    r.render(eye,time,false);
    check(centre()<1.f,"LUT missing from display");
    w.lutStrength=0;
    r.render(eye,time,false);
    check(native==r.pixels(true),"disabled LUT changed display");
    w.clearLut();
    check(w.owner.snapshot().live.video==beforeLut,"LUT memory leak");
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
    auto motionPixel=[&](UINT x,UINT y){
        check(w.motionTarget!=nullptr,"object motion missing");
        ComPtr<ID3D11Resource> resource;
        w.motionTarget->GetResource(&resource);
        D3D11_TEXTURE2D_DESC desc{};
        desc.Width=desc.Height=desc.MipLevels=desc.ArraySize=desc.SampleDesc.Count=1;
        desc.Usage=D3D11_USAGE_STAGING;desc.Format=DXGI_FORMAT_R32_UINT;desc.CPUAccessFlags=D3D11_CPU_ACCESS_READ;
        ComPtr<ID3D11Texture2D> pixel;dx(r.device->CreateTexture2D(&desc,nullptr,&pixel));
        D3D11_BOX region{x,y,0,x+1,y+1,1};
        ctx->CopySubresourceRegion(pixel.Get(),0,0,0,0,resource.Get(),0,&region);
        D3D11_MAPPED_SUBRESOURCE map{};
        dx(ctx->Map(pixel.Get(),0,D3D11_MAP_READ,0,&map));
        UINT value=*static_cast<UINT*>(map.pData);ctx->Unmap(pixel.Get(),0);
        return value;
    };
    UINT code=motionPixel(720,405);
    const int q=int(code&1023)-1024;
    check((code>>30)==3&&std::abs(q+181)<=1,"incorrect previous pose");
    panel();check(!motionPixel(720,405),"expired pose reused");
    check(w.historyView.jitter[3]>0,"missing temporal accumulation");
    w.values[Weather::Exposure]=-190;
    panel();check(w.historyView.jitter[3]==0,"exposure history");
    panel();check(w.historyView.jitter[3]>0,"missing exposure recovery");
    ++r.scene.lodRevision;
    panel();check(w.historyView.jitter[3]==0,"LOD history");
    // Move a forearm about the elbow with fixed root and camera. Bind
    // weights against packed vertex order, including the blended elbow.
    auto& scene=r.scene;
    const auto& mesh=scene.cells[scene.placements.at(2).mesh];
    std::vector<StaticScene::Mapped> vertices(mesh.index.count[0]);
    FILE* src=nullptr;
    check(!fopen_s(&src,"scenes/marsh.grm","rb"),"fixture mesh");
    bool loaded=!_fseeki64(src,mesh.offset,SEEK_SET)&&
        fread(vertices.data(),sizeof(vertices[0]),vertices.size(),src)==vertices.size();
    fclose(src);check(loaded,"fixture weights");
    std::vector<StaticScene::SkinWeight> weights(vertices.size());
    for(size_t i=0;i<vertices.size();i++){
        auto p=vertices[i].v.p;
        auto k=static_cast<unsigned char>(p.x<-.09f?0:255*std::clamp((p.y-.85f)/.14f,0.f,1.f));
        weights[i]={{0,1,0,0},{static_cast<unsigned char>(255-k),k,0,0}};
    }
    const auto staticBytes=scene.groupOwner.snapshot().live.video;
    check(!scene.bindSkin(r.device.Get(),2,weights.data(),UINT(weights.size()),1),"bad joint accepted");
    check(scene.bindSkin(r.device.Get(),2,weights.data(),UINT(weights.size()),2),"bind test skin");
    auto bend=[&](float angle){
        float c=std::cos(angle),s=std::sin(angle);
        StaticScene::Joint pose[2]={{{{1,0,0,0},{0,1,0,0},{0,0,1,0}}},
                                    {{{c,s,0,-.92f*s},{-s,c,0,.92f*(1-c)},{0,0,1,0}}}};
        check(scene.poseSkin(pose,2),"arm pose");
    };
    w.values[Weather::Exposure]=0;
    auto puppet=[&](const char* path=nullptr){frame(2,1.52f,-5.5f,0,0,0,path);};
    puppet();puppet("arm-rest.bmp");
    const auto hidden=centre();
    bend(.2f);bend(.65f);
    puppet("arm-move.bmp");
    const auto revealed=centre();
    const UINT hand=motionPixel(797,405);
    const int armQ=int(hand&1023)-1024;
    check(w.historyView.jitter[3]>0&&hand>>30==3&&std::abs(armQ+199)<10,"joint motion");
    check(!motionPixel(720,405)&&!motionPixel(599,435),"background or torso moved");
    puppet();
    check(!motionPixel(797,405),"joint history not expired");
    w.historyValid=false;puppet("arm-open.bmp");
    const auto background=centre();
    check(std::abs(hidden-background)>5&&std::abs(revealed-background)<2,"disocclusion trail");
    // Repeat the exact same subpixel pan, replacing only previous
    // normals with +X. The previous depth and colour are unchanged.
    const float edgeTime=time;
    auto edgePan=[&](bool replaceNormals){
        time=edgeTime;
        w.historyValid=false;puppet();
        check(w.hadSurface&&w.priorSurfaceRead,"TAA surface history");
        if(replaceNormals){
            ComPtr<ID3D11Resource> surface;
            w.priorSurfaceRead->GetResource(&surface);
            std::vector<UINT> rotated(r.width*r.height,0x80ff);
            ctx->UpdateSubresource(surface.Get(),0,nullptr,rotated.data(),4*r.width,0);
        }
        frame(2.003f,1.52f,-5.5f,0,0,0);
        return r.pixels(true);
    };
    auto normal=edgePan(false),rotated=edgePan(true);
    UINT normChange=0;
    for(UINT y=300;y<510;y++)for(UINT x=520;x<850;x++)
        normChange+=normal[y*r.width+x]!=rotated[y*r.width+x];
    auto repeat=edgePan(false);
    UINT changedAgain=0;
    for(UINT y=300;y<510;y++)for(UINT x=520;x<850;x++)
        changedAgain+=normal[y*r.width+x]!=repeat[y*r.width+x];
    check(normChange>15,"normal history ignored");
    check(changedAgain==0,"normal history unstable");
    // Read the front of the lamp cube, independently of exposure/TAA.
    w.values[Weather::LampX]=-720;w.values[Weather::LampY]=15;
    w.values[Weather::LampZ]=-7850;w.values[Weather::LampPower]=150;
    auto armDepth=[&](){
        puppet();
        check(w.data.localShadow[0]>0,"arm test lamp");
        ComPtr<ID3D11Resource> source;
        r.lamps.faces[4]->GetResource(&source);
        constexpr UINT n=LampShadows::side;
        D3D11_TEXTURE2D_DESC td{};
        td.Width=td.Height=n;td.ArraySize=td.MipLevels=td.SampleDesc.Count=1;
        td.Format=DXGI_FORMAT_R16_TYPELESS;td.Usage=D3D11_USAGE_STAGING;
        td.CPUAccessFlags=D3D11_CPU_ACCESS_READ;
        ComPtr<ID3D11Texture2D> temp;
        dx(r.device->CreateTexture2D(&td,nullptr,&temp));
        ctx->CopySubresourceRegion(temp.Get(),0,0,0,0,source.Get(),4,nullptr);
        D3D11_MAPPED_SUBRESOURCE m{};
        dx(ctx->Map(temp.Get(),0,D3D11_MAP_READ,0,&m));
        std::vector<unsigned short> out(n*n);
        for(UINT y=0;y<n;y++)memcpy(out.data()+y*n,static_cast<unsigned char*>(m.pData)+y*m.RowPitch,n*2);
        ctx->Unmap(temp.Get(),0);
        return out;
    };
    auto bentDepth=armDepth();
    bend(0);
    auto restDepth=armDepth();
    UINT armShadowPixels=0;
    for(UINT i=0;i<restDepth.size();++i)armShadowPixels+=restDepth[i]!=bentDepth[i];
    check(armShadowPixels>60&&restDepth==armDepth(),"lamp ignored arm motion");
    w.values[Weather::LampPower]=0;
    scene.unbindSkin();
    check(scene.groupOwner.snapshot().live.video==staticBytes,"skin memory leak");
    // The same water input reaches four different roughness/metal pairs.
    // Diagnostic channels are water load, surface film and roughness.
    w.values[Weather::Wet]=50;
    time+=1;
    auto wetSample=[&](float x,float z){
        frame(x,1.78f,z,0,-1.5707f,Camera::wetMode);
        return r.pixels(true)[405*r.width+720];
    };
    UINT coupon[4]{};
    for(int i=0;i<4;i++)coupon[i]=wetSample(-3.f+i*2,9);
    UINT protectedFloor=wetSample(0,-4);
    auto film=[](UINT colour){return (colour>>8)&255;};
    check(film(coupon[3])>film(coupon[0])&&film(coupon[0])>film(coupon[2])&&
          film(coupon[2])>film(coupon[1]),"surface film response");
    check((protectedFloor&255)<(coupon[0]&255)*.65,"sheltered wetness");
    // Move the wet grid one strip, keeping the same sample in the overlap.
    w.values[Weather::Wet]=0;
    wetSample(-3,9);
    wetSample(3,9);
    UINT overlap=wetSample(-3,9);
    check((overlap&255)>110,"wet history seam");
    time+=1;
    check((wetSample(-3,9)&255)==0,"expired moisture");
    // Compare the same receiver with one plume, accumulated emissions,
    // the local lamp off, and a source hidden behind the wall.
    w.temporalRequested=false;showMist=true;w.values[Weather::Exposure]=0;
    auto room=[&](const char* path){
        frame(-1.5f,1.65f,-5.5f,0,0,0,path);
        return centre();
    };
    auto& air=w.localAir;
    air.lo={-77.85f,.2f,-786.85f};air.hi={-70.15f,3.2f,-780.14f};
    const Vec plume{-75.5f,1.62f,-783.2f};
    w.values[Weather::LampX]=-755;w.values[Weather::LampY]=21;
    w.values[Weather::LampZ]=-7830;w.values[Weather::LampPower]=160;
    float clearRoom=room("air-clear.bmp");
    air.spawn(plume,LocalAir::Smoke,.14f);
    float single=room("air-single.bmp");
    for(int k=0;k<5;k++)air.spawn(plume,LocalAir::Smoke,.18f);
    float dense=room("air-dense.bmp");
    w.values[Weather::LampPower]=0;
    float noLamp=room("air-dark.bmp");
    check(w.data.airMin.w==1&&air.clouds[0].mass>.8f,"smoke accumulation");
    float initial=air.clouds[0].p.x;
    w.impulse({-76.3f,1.62f,-783.2f},14);
    room(nullptr);
    for(int k=0;k<9;k++)room(nullptr);
    check(air.clouds[0].p.x>initial+.3f,"smoke impulse");
    air.spawn({-75.5f,.35f,-783},LocalAir::Dust,.3f);
    air.spawn({-75,.42f,-783},LocalAir::Sand,.3f);
    room("air-impulse.bmp");
    check(w.data.airMin.w==3,"local suspension");
    for(int k=0;k<45;k++)air.step(air.last+.08f,{1,0,0},0);
    check(air.clouds[0].mass>.3f&&air.clouds[1].mass<.05f&&air.clouds[2].mass==0,"air lifetimes");
    air={};
    float baseline=room(nullptr);
    air.spawn({-75.5f,1.65f,-779},LocalAir::Smoke,2);
    check(std::abs(room(nullptr)-baseline)<.01f,"smoke visible through wall");
    air={};
    // A virtual partition in the existing lab. No map or scene changes.
    // Exchange alone must conserve mass independently of normal decay.
    air.lo={-77.85f,.2f,-786.85f};air.hi={-70.15f,3.2f,-783.2f};
    unsigned next=air.addRoom({-77.85f,.2f,-783.2f},{-70.15f,3.2f,-780.14f});
    unsigned airDoor=air.connect(0,next,2,{-76,.25f,-783.2f},{-75,2.5f,-783.2f},0,2);
    air.spawn({-75.5f,1.62f,-783.28f},LocalAir::Smoke,1);
    auto mass=[&](unsigned id){
        float m=0;
        for(auto& p:air.clouds)if(p.room==id)m+=p.mass;
        return m;
    };
    air.exchange(.05f);
    check(mass(next)==0,"closed door smoke transfer");
    air.doors[airDoor].open=1;
    air.clouds[0].p.x=-74;
    air.exchange(.05f);
    check(mass(next)==0,"smoke crossed solid wall");
    air.clouds[0].p.x=-75.5f;
    air.exchange(.05f);
    const float sent=mass(next);
    check(sent>.15f&&std::abs(mass(0)+sent-1)<1e-6f,"air mass balance");
    air.doors[airDoor].speed=-5;
    air.exchange(.05f);
    check(mass(next)<sent&&std::abs(mass(0)+mass(next)-1)<1e-6f,"reverse air flow");
    air.doors[airDoor].open=0;
    room(nullptr);
    check(w.data.airMin.w==2&&w.data.airMedium[1].w==1,"air room bounds upload");
    air={};
    // Cross a 256 m boundary with a world-owned time, independent of
    // the camera clock. Sample the same wet front and then switch to night.
    w.values[Weather::FrontSeconds]=360;
    w.setWorldClock(108,12);
    auto boundary=[&](float z){
        eye.z=z;eye.x=-74;eye.y=2;
        r.update(eye,true,false);
        r.render(eye,time+=.05f,false);
        return w.data;
    };
    auto left=boundary(-768.25f),right=boundary(-767.75f);
    check(left.rates.x>.5f&&left.rates.x==right.rates.x&&left.climate.z==right.climate.z&&
        left.sunDir.y==right.sunDir.y&&w.hour==12,"weather front at boundary");
    w.setWorldClock(360,0);
    check(boundary(-768.5f).skyScale.w==1&&w.data.rates.x==0,"world clock restore");
    FILE* f=nullptr;check(!fopen_s(&f,"gallery.json","wb"),"gallery report");
    fprintf(f,"{\"film\":[%u,%u,%u,%u],\"covered\":%u,\"overlap\":%u,",film(coupon[0]),film(coupon[1]),film(coupon[2]),film(coupon[3]),protectedFloor&255,overlap&255);
    fprintf(f,"\"lutMaxError\":%u,",maxError);
    fprintf(f,"\"armShadowPixels\":%u,\"smokeTransfer\":%.4f,",armShadowPixels,sent);
    fprintf(f,"\"clear\":%.2f,\"smoke\":%.2f,\"dense\":%.2f,\"lampOff\":%.2f,",clearRoom,single,dense,noLamp);
    fprintf(f,"\"normalChanges\":%u,",normChange);
    fprintf(f,"\"armQ\":%d,\"uncovered\":[%.2f,%.2f,%.2f],",armQ,hidden,revealed,background);
    fprintf(f,"\"windowDeltaEV\":%.5f,",opening-neutral);
    fprintf(f,"\"contactPixels\":%.2f,\"raisedPixels\":%.2f,\"cascadeStep\":%.2f,",contact,raised,maxJump);
    fprintf(f,"\"sky\":[%.1f,%.1f,%.1f,%.1f,%.1f,%.1f,%.1f],\"lampBelow\":%.3f,\"lampAbove\":%.3f,"
        "\"insideEV\":%.3f,\"outsideEV\":%.3f,\"returnEV\":%.3f,\"maxStepEV\":%.4f,\"stairRange\":[%.1f,%.1f]}\n",
        sky[0],sky[1],sky[2],sky[3],sky[4],sky[5],sky[6],lower,upper,dark,bright,back,maxStep,stairMin,stairMax);
    check(!fclose(f),"gallery flush");
    check(std::abs(clearRoom-single)>1&&std::abs(dense-single)>1&&std::abs(dense-noLamp)>5,"local air light response");
    check(contact>0&&raised>contact*1.12f&&maxJump<36,"penumbra or cascade discontinuity");
    check(sky[6]>sky[0]+80&&sky[4]>sky[0]+3,"sky under cover");
    check(lower>2&&std::abs(upper)<.1*lower+1,"light crossed floor");
    check(dark>bright+.3f&&back>bright+.3f&&std::abs(back-dark)<.25f&&maxStep<.35f,"entrance exposure");
    check(stairMin>2&&stairMax<254,"stair route");
}
