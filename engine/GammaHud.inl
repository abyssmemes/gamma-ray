// Two small cached strips, drawn after tone mapping. No UI in captures or benchmarks.
#pragma comment(lib,"gdi32.lib")
struct MarshHud {
    static inline unsigned mode=0; // full, status only, hidden
    static constexpr COLORREF paper=RGB(239,242,228),mint=RGB(180,225,175);
    static constexpr COLORREF muted=RGB(167,184,174),line=RGB(71,87,79);
    struct Strip {
        HDC dc=nullptr;
        HBITMAP dib=nullptr;
        HFONT font=nullptr;
        UINT* pixels=nullptr;
        int width=0,height=0,used=0;
        float scale=1;
        ComPtr<ID3D11Texture2D> texture;
        ComPtr<ID3D11ShaderResourceView> view;
        ~Strip(){clear();}
        void clear(){
            if(dc)DeleteDC(dc);
            if(font)DeleteObject(font);
            dc=nullptr;dib=nullptr;font=nullptr;pixels=nullptr;texture.Reset();view.Reset();used=0;
            if(dib)DeleteObject(dib);
        }
        int px(int x)const{return int(x*scale+.5f);}
        void init(ID3D11Device* dev,int span,UINT rows){
            clear();scale=std::max(.9f,rows/1080.f);
            width=px(span);height=px(42);
            dc=CreateCompatibleDC(nullptr);
            check(dc!=nullptr,"HUD device context");
            BITMAPINFO info{};
            info.bmiHeader.biSize=sizeof(BITMAPINFOHEADER);
            info.bmiHeader.biWidth=width;info.bmiHeader.biHeight=-height;
            info.bmiHeader.biPlanes=1;info.bmiHeader.biBitCount=32;
            void* bits=nullptr;
            dib=CreateDIBSection(dc,&info,DIB_RGB_COLORS,&bits,nullptr,0);
            font=CreateFontW(-px(17),0,0,0,600,FALSE,FALSE,FALSE,DEFAULT_CHARSET,
                OUT_DEFAULT_PRECIS,CLIP_DEFAULT_PRECIS,ANTIALIASED_QUALITY,DEFAULT_PITCH,L"Segoe UI");
            check(dib&&bits&&font,"HUD text resources");
            pixels=static_cast<UINT*>(bits);
            SelectObject(dc,dib);SelectObject(dc,font);SetBkMode(dc,TRANSPARENT);
            D3D11_TEXTURE2D_DESC d{};
            d.Width=width;d.Height=height;d.MipLevels=d.ArraySize=d.SampleDesc.Count=1;
            d.Format=DXGI_FORMAT_B8G8R8A8_UNORM;d.BindFlags=D3D11_BIND_SHADER_RESOURCE;
            dx(dev->CreateTexture2D(&d,nullptr,&texture));
            dx(dev->CreateShaderResourceView(texture.Get(),nullptr,&view));
        }
        void rect(int x,int y,int w,int h,COLORREF colour){
            RECT r{x,y,x+w,y+h};
            SetDCBrushColor(dc,colour);
            FillRect(dc,&r,static_cast<HBRUSH>(GetStockObject(DC_BRUSH)));
        }
        void begin(){
            rect(0,0,width,height,RGB(11,20,19));
            rect(0,0,px(3),height,mint);
            used=px(15);
        }
        void label(const wchar_t* value,COLORREF ink,int minWidth=0){
            SIZE size{};
            const int length=int(wcslen(value));
            GetTextExtentPoint32W(dc,value,length,&size);
            SetTextColor(dc,ink);
            TextOutW(dc,used,(height-size.cy)/2,value,length);
            used+=std::max(LONG(px(minWidth)),size.cx);
        }
        void divider(){
            used+=px(12);
            rect(used,px(12),1,height-2*px(12),line);
            used+=px(13);
        }
        void key(const wchar_t* code,const wchar_t* text,bool active=false){
            SIZE size{};
            GetTextExtentPoint32W(dc,code,int(wcslen(code)),&size);
            const int box=std::max(px(26),int(size.cx)+px(4));
            rect(used,px(9),box,height-2*px(9),active?mint:RGB(47,65,57));
            const int end=used+box;
            used+=(box-size.cx)/2;
            label(code,active?RGB(15,26,22):mint);
            used=end+px(6);label(text,active?mint:paper);used+=px(14);
        }
        void upload(ID3D11DeviceContext* ctx){
            GdiFlush();
            check(used<=width,"HUD strip overflow");
            for(int i=0;i<width*height;i++){
                UINT c=pixels[i]&0xffffff;
                pixels[i]=c|((c==0x0b1413?201u:255u)<<24);
            }
            ctx->UpdateSubresource(texture.Get(),0,nullptr,pixels,width*4,0);
        }
        void draw(ID3D11DeviceContext* ctx,int x,int y){
            D3D11_VIEWPORT vp{float(x),float(y),float(used),float(height),0,1};
            ctx->RSSetViewports(1,&vp);
            ctx->PSSetShaderResources(39,1,view.GetAddressOf());
            ctx->Draw(3,0);
        }
    } status,keys;
    ComPtr<ID3D11PixelShader> shader;
    using Clock=std::chrono::steady_clock;
    Clock::time_point last{};
    UINT64 lastCpu=0;
    unsigned frames=0;
    double fps=0,cpu=-1;
    int lastChoice=-1,lastMinute=-1,lastClock=-1;
    bool lastFront=false,lastSun=false,lastShafts=false,lastRain=false;
    int lastSunset=0,lastFocus=-1,lastHint=-1;
    static UINT64 ticks(){
        FILETIME creation,exit,kernel,user;
        if(!GetProcessTimes(GetCurrentProcess(),&creation,&exit,&kernel,&user))return 0;
        auto value=[](FILETIME t){return (UINT64(t.dwHighDateTime)<<32)|t.dwLowDateTime;};
        return value(kernel)+value(user);
    }
    void reset(){
        frames=0;fps=0;cpu=-1;lastMinute=-1;
    }
    void update(ID3D11DeviceContext* ctx,float hour,bool shafts){
        const auto now=Clock::now();
        const double elapsed=std::chrono::duration<double>(now-last).count();
        const bool refresh=!frames||elapsed>=.5;
        if(refresh){
            const UINT64 time=ticks();
            if(frames&&elapsed>0){
                fps=frames/elapsed;
                const DWORD threads=GetActiveProcessorCount(ALL_PROCESSOR_GROUPS);
                cpu=threads&&lastCpu&&time>=lastCpu?
                    std::clamp(double(time-lastCpu)/(elapsed*100000.*threads),0.,100.):-1.;
            }
            last=now;lastCpu=time;frames=0;
        }
        ++frames;
        int minute=int(hour*60)%1440;
        const bool changed=lastHint!=Passage::hint||lastChoice!=tour.choice||lastFront!=tour.fastFront||lastClock!=tour.clock||
            lastSun!=tour.holdSun||lastShafts!=shafts||lastRain!=tour.rainView||lastSunset!=tour.sunset;
        if(changed){
            lastHint=Passage::hint;
            keys.begin();
            if(Passage::enabled){
                keys.key(L"WASD",L"Идти");keys.key(L"Shift",L"Бег");keys.key(L"Ctrl",L"Присесть");
                if(underground){keys.key(L"ЛКМ",L"Выстрел");keys.key(L"U",L"Дым");}
                else{keys.key(L"0–5",L"Погода");keys.key(L"T",L"Время");}
                keys.key(L"Esc",L"Меню");
                keys.divider();
                const wchar_t* hint[]={L"Вход на берегу напротив причала",L"По стрелкам к лестнице",L"Вниз к насосной",L"Выход наверху по лестнице"};
                keys.label(hint[Passage::hint],mint);
                keys.divider();lastRain=tour.rainView;lastSunset=tour.sunset;
            }else if(underground){
                keys.key(L"ЛКМ",L"Выстрел");keys.key(L"B",L"Импульс");keys.key(L"U",L"Дым");
                keys.key(L"Z",L"Пыль");keys.key(L"N",L"Песок");keys.key(L"L",L"Тени");keys.key(L"R",L"Сначала");
            }else{
            for(int i=0;i<6;i++){
                wchar_t key[]={wchar_t(L'0'+i),0};
                keys.key(key,MarshTour::names[i],!tour.fastFront&&tour.choice==i);
            }
            keys.divider();
            keys.key(L"Y",L"Фронт",tour.fastFront);
            keys.key(L"T",L"Время",tour.clock!=0);
            keys.key(L"F4",L"Фонарь",tour.rainView);
            keys.key(L"F5",L"Закат",tour.sunset!=0);
            keys.key(L"F8",L"Солнце",tour.holdSun&&!tour.rainView&&!tour.sunset);
            lastRain=tour.rainView;lastSunset=tour.sunset;
            keys.key(L"F9",L"Лучи",shafts);
            }
            keys.key(L"F1",L"HUD");
            lastSun=tour.holdSun;lastShafts=shafts;
            keys.upload(ctx);
            lastChoice=tour.choice;lastFront=tour.fastFront;lastClock=tour.clock;
        }
        int focusMode=tour.lampFocus?2:walkAutoFocus?1:0;
        if(refresh||changed||minute!=lastMinute||lastFocus!=focusMode){
            lastFocus=focusMode;
            wchar_t text[48];
            status.begin();
            status.label(L"FPS  ",muted);
            if(fps>0)swprintf_s(text,L"%.1f",fps);
            status.label(fps>0?text:L"—",mint,46);
            status.divider();status.label(L"CPU  ",muted);
            if(cpu>=0)swprintf_s(text,L"%.1f %%",cpu);
            status.label(cpu>=0?text:L"—",paper,58);
            status.divider();swprintf_s(text,L"%02d:%02d",minute/60,minute%60);
            status.label(text,paper,54);
            status.label(underground?L"Насосная":tour.fastFront?L"Фронт":MarshTour::names[tour.choice],mint);
            status.divider();
            if(tour.lampFocus)status.key(L"F",L"Фонарь",true);
            else status.key(L"F2",L"Автофокус",walkAutoFocus);
            status.upload(ctx);
            lastMinute=minute;
        }
    }
    void draw(ID3D11DeviceContext* ctx,Weather& weather,ID3D11VertexShader* sky,bool shafts){
        if(!shader)return;
        if(mode==2){reset();return;}
        update(ctx,weather.hour,shafts);
        ctx->OMSetRenderTargets(1,weather.finalView.GetAddressOf(),nullptr);
        ctx->OMSetBlendState(weather.blend.Get(),nullptr,UINT_MAX);
        ctx->VSSetShader(sky,nullptr,0);ctx->PSSetShader(shader.Get(),nullptr,0);
        int margin=status.px(22);
        status.draw(ctx,margin,margin);
        if(mode==0)keys.draw(ctx,margin,int(weather.displayH)-margin-keys.height);
        ID3D11ShaderResourceView* none=nullptr;
        ctx->PSSetShaderResources(39,1,&none);
        ctx->OMSetBlendState(nullptr,nullptr,0xffffffff);
        weather.viewport(ctx,weather.drawW,weather.drawH);
    }
};
