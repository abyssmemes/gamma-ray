// One cached GDI frame per input change. The simulation, world streaming
// and the GPU frame timer stay idle until the player resumes.
namespace GammaVideo {
struct Menu {
    enum Page { Closed, Pause, Options, Confirm } page=Closed;
    enum { Profile=Count,Maximum,Apply,Cancel,Rows=(Count+2)/2,Pitch=43 };
    Settings current,draft;
    bool dirty=true,commit=false,finish=false,restore=false,notice=false;
    bool vault=false,connected=false;
    bool rayReady=false,rayFailed=false;
    bool dx12=false,unavailable=false,profileAllowed=true;
    const wchar_t* scaleHint()const{
        if(draft.v[Shadows]==2&&!rayReady){
            if(rayFailed)return L"DXR недоступен. Сохранены обычные тени.";
            return L"Для DXR сохраните и перезапустите с DX12.";
        }
        if(draft.v[Shadows]==2&&draft.v[RayReflection]&&draft.v[Reflections]!=2)
            return L"Для RT-отражений выберите «Гибрид».";
        if(draft.v[Dynamic]<IntelXeSS)return L"";
        if(!draft.v[Taa])return L"Включите временное сглаживание.";
        if(unavailable)return L"Режим недоступен. Используется исходное разрешение.";
        if(!dx12)return L"Сохраните настройки и перезапустите с DX12.";
        if(!profileAllowed)return L"Требуется максимальный профиль погоды.";
        return L"Реконструкция заменяет TAA и использует фиксированный масштаб.";
    }
    int selected=0,seconds=0;
    ULONGLONG deadline=0;
    bool rollback=false;
    void preview(ULONGLONG now){
        page=Confirm;seconds=15;deadline=now+15000;
        selected=0;commit=rollback=false;dirty=true;
    }
    void tick(ULONGLONG now){
        if(page!=Confirm)return;
        if(now>=deadline){rollback=true;commit=false;return;}
        int remaining=int((deadline-now+999)/1000);
        if(remaining!=seconds){seconds=remaining;dirty=true;}
    }
    unsigned screenW=0,screenH=0;
    std::wstring path;
    void load(){
        wchar_t dir[MAX_PATH]{};
        if(FAILED(SHGetFolderPathW(nullptr,CSIDL_LOCAL_APPDATA|CSIDL_FLAG_CREATE,nullptr,0,dir)))return;
        path=std::wstring(dir)+L"\\Gamma-Ray";
        CreateDirectoryW(path.c_str(),nullptr);
        path+=connected?L"\\Descent.ini":vault?L"\\Vault.ini":L"\\Marsh.ini";
        for(int i=0;i<Count;i++)current.set(i,int(GetPrivateProfileIntW(L"Video",keys[i],current.v[i],path.c_str())));
        current.normalizeScale();
    }
    bool save()const{
        std::wstring data;
        for(int i=0;i<Count;i++){
            data+=keys[i];data+=L"=";data+=std::to_wstring(current.v[i]);data+=wchar_t(0);
        }
        return !path.empty()&&WritePrivateProfileSectionW(L"Video",data.c_str(),path.c_str());
    }
    void open(const Settings& live){
        current=draft=live;selected=0;page=Pause;notice=false;dirty=true;
    }
    int hit(int x,int y)const{
        if(page==Confirm){
            if(y<384||y>=442)return -1;
            return x>=94&&x<344?0:x>=362&&x<612?1:-1;
        }
        if(page==Pause){
            if(x<94||x>=574||y<304||y>=508||(y-304)%68>=58)return -1;
            return (y-304)/68;
        }
        if(y>=612&&y<664){
            if(x>=86&&x<442)return Maximum;
            if(x>=740&&x<933)return Cancel;
            if(x>=954&&x<1194)return Apply;
        }
        if(y<177||y>=177+Pitch*Rows||(y-177)%Pitch>=38)return -1;
        int row=(y-177)/Pitch;
        if(x>=86&&x<622)return row;
        if(x>=658&&x<1194&&row+Rows<=Profile)return row+Rows;
        return -1;
    }
    void action(int dir=1){
        dirty=true;
        if(page==Confirm){commit=selected==0;rollback=!commit;return;}
        if(page==Pause){
            if(selected==0)restore=true;
            if(selected==1){draft=current;page=Options;selected=0;notice=false;}
            if(selected==2)finish=true;
        }else if(selected==Profile){
            int tier=draft.profile();
            draft.preset(tier?1+(tier-1+dir+4)%4:(dir<0?Settings::Ultra:Settings::Low));
        }else if(selected==Apply)commit=true;
        else if(selected==Maximum)draft.maximum();
        else if(selected==Cancel){page=Pause;selected=1;}
        else if(selected>=RayReflection&&selected<=RayFog&&draft.v[Shadows]!=2&&draft.v[selected]){
            draft.v[Shadows]=2;
            if(selected==RayReflection)draft.v[Reflections]=2;
        }else draft.change(selected,dir);
    }
    void key(UINT code){
        dirty=true;
        if(page==Confirm){
            if(code==VK_ESCAPE){rollback=true;commit=false;}
            if(code==VK_RETURN||code==VK_SPACE)action();
            if(code==VK_LEFT||code==VK_RIGHT||code==VK_TAB)selected=1-selected;
            return;
        }
        if(code==VK_ESCAPE){
            if(page==Options){page=Pause;selected=1;}else restore=true;
        }else if(code==VK_RETURN||code==VK_SPACE)action();
        else if(code==VK_UP||code==VK_DOWN||code==VK_TAB){
            const int n=page==Pause?3:Cancel+1;
            selected=(selected+n+(code==VK_UP?-1:1))%n;
        }else if(page==Options&&(code==VK_LEFT||code==VK_RIGHT)){
            if(selected<=Profile)action(code==VK_LEFT?-1:1);
            else selected=Maximum+(selected-Maximum+(code==VK_LEFT?2:1))%3;
        }
    }
    void pointer(int x,int y,bool click,bool back){
        int row=hit(x,y);
        if(row<0)return;
        if(row!=selected){dirty=true;selected=row;}
        if(click){
            int left=row<Rows?86:658;
            bool minus=page==Options&&row<=Profile&&x>=left+275&&x<left+335;
            action(back||minus?-1:1);
        }
    }
    std::wstring value(int row)const{
        if(row==Profile){
            static const wchar_t* names[]={L"Свои",L"Низкие",L"Средние",L"Высокие",L"Ультра"};
            return names[draft.profile()];
        }
        int n=draft.v[row];
        static const wchar_t* quality[]={L"Авто",L"Максимум",L"Средние",L"Низкие"};
        static const wchar_t* reflect[]={L"Выкл",L"Зеркало",L"Гибрид"};
        switch(row){
        case Resolution:return std::to_wstring(draft.height()*16/9)+L" × "+std::to_wstring(draft.height());
        case Fullscreen:return n?L"Без рамки":L"Окно";
        case Dynamic:return scaleName(n);
        case Limit:return std::to_wstring(draft.cap())+L" FPS";
        case Effects:return quality[n];
        case Reflections:return reflect[n];
        case RayReflection:case RayGI:case RayFog:
            return !n?L"Выкл":draft.v[Shadows]!=2?L"Нужен DXR":
                row==RayReflection&&draft.v[Reflections]!=2?L"Нужен гибрид":L"Вкл";
        case Shadows:return n==2?L"Фонарь + DXR":n?L"Фонарь":L"Выкл";
        case Volume:return std::to_wstring(n*10)+L"%";
        default:return n?L"Вкл":L"Выкл";
        }
    }
    std::vector<UINT> pixels,background;
    void draw(unsigned w,unsigned h){
        constexpr COLORREF white=RGB(233,239,231),sub=RGB(165,186,174),mint=RGB(185,225,162),
            ink=RGB(17,31,26),panel=RGB(27,43,39),muted=RGB(59,80,71);
        float scale=h/720.f;
        auto px=[&](int n){return int(n*scale+.5f);};
        if(screenW!=w||screenH!=h){
            screenW=w;screenH=h;background.resize(size_t(w)*h);
            // Contour lines and survey grid, generated once per output size.
            for(unsigned y=0;y<h;y++)for(unsigned x=0;x<w;x++){
                float u=x/scale,v=y/scale;
                float a=u+54*std::sin(.009f*v+.003f*u)+21*std::cos(.016f*v);
                float b=v+55*std::sin(.007f*u)+24*std::cos(.014f*u+.002f*v);
                float r=std::hypot((a-1000)*.81f,b-329);
                float line=std::max(0.f,1-std::abs(std::remainder(r,17.f)));
                float glow=std::max(0.f,1-r/650);
                int k=int(glow*(20+line*24)+(x%px(60)==0||y%px(60)==0?3:0));
                background[y*w+x]=0xff000000u|((12+k/2)<<16)|((22+k)<<8)|(21+3*k/4);
            }
        }
        BITMAPINFO info{};auto& hdr=info.bmiHeader;
        hdr.biSize=sizeof(hdr);hdr.biWidth=w;hdr.biHeight=-int(h);hdr.biPlanes=1;hdr.biBitCount=32;
        void* bits=nullptr;
        HDC dc=CreateCompatibleDC(nullptr);
        HBITMAP dib=CreateDIBSection(dc,&info,DIB_RGB_COLORS,&bits,nullptr,0);
        if(!dc||!dib||!bits){if(dc)DeleteDC(dc);if(dib)DeleteObject(dib);throw std::runtime_error("Pause canvas");}
        auto prior=SelectObject(dc,dib);
        memcpy(bits,background.data(),background.size()*4);
        SetBkMode(dc,TRANSPARENT);
        auto box=[&](int x,int y,int width,int height,COLORREF colour){
            RECT rect{px(x),px(y),px(x+width),px(y+height)};
            SetDCBrushColor(dc,colour);FillRect(dc,&rect,(HBRUSH)GetStockObject(DC_BRUSH));
        };
        auto label=[&](int x,int y,const std::wstring& s,int size,COLORREF color,int weight=500,UINT align=TA_LEFT){
            auto f=CreateFontW(-px(size),0,0,0,weight,FALSE,FALSE,FALSE,DEFAULT_CHARSET,OUT_DEFAULT_PRECIS,
                CLIP_DEFAULT_PRECIS,ANTIALIASED_QUALITY,DEFAULT_PITCH,L"Segoe UI");
            auto old=SelectObject(dc,f);
            SetTextColor(dc,color);SetTextAlign(dc,TA_TOP|align);
            TextOutW(dc,px(x),px(y),s.c_str(),int(s.size()));
            SelectObject(dc,old);DeleteObject(f);
        };
        auto button=[&](int id,int x,int y,int width,int height,const wchar_t* s){
            bool active=id==selected;
            box(x,y,width,height,active?mint:panel);
            if(id==Apply&&!active)box(x,y,4,height,mint);
            label(x+21,y+(height-24)/2,s,19,active?ink:white,600);
            if(active)label(x+width-25,y+(height-28)/2,L"›",23,ink,700,TA_RIGHT);
        };
        auto icon=(HICON)LoadImageW(GetModuleHandleW(nullptr),MAKEINTRESOURCEW(1),IMAGE_ICON,px(34),px(34),LR_SHARED);
        if(icon)DrawIconEx(dc,px(86),px(37),icon,px(34),px(34),0,nullptr,DI_NORMAL);
        label(134,42,vault?L"GAMMA-RAY    /    ГРИБНЫЕ ПОДЗЕМЕЛЬЯ":L"GAMMA-RAY    /    ТОПЬ",18,mint,700);
        label(1194,42,L"ПАУЗА",16,sub,600,TA_RIGHT);
        box(86,85,1108,1,muted);
        if(page==Confirm){
            label(94,172,L"Сохранить режим экрана?",42,white,700);
            label(94,246,value(Resolution)+L"    /    "+value(Fullscreen),24,mint);
            label(94,301,L"Прежний режим вернётся через "+std::to_wstring(seconds)+L" с",20,sub);
            box(94,349,518,3,muted);box(94,349,518*seconds/15,3,mint);
            button(0,94,384,250,58,L"Сохранить");
            button(1,362,384,250,58,L"Вернуть");
            label(94,626,L"Esc   Вернуть прежний режим",17,sub);
        }else if(page==Pause){
            label(91,161,vault?L"Грибные подземелья":L"Топь",vault?56:80,white,700);
            label(96,252,connected?(vault?L"Лестница за насосной ведёт к выходу в Топь":L"Вход в насосную за спиной у причала"):L"Технологическая демонстрация",20,sub);
            button(0,94,304,480,58,L"Продолжить");
            button(1,94,372,480,58,L"Настройки");
            button(2,94,440,480,58,L"Выйти из демо");
            label(94,626,L"Esc   Вернуться к прогулке",17,sub);
#ifdef GAMMA_DLSS_SDK
            if(connected)label(1194,626,L"NVIDIA RTX™    /    NVIDIA DLSS SDK",16,sub,500,TA_RIGHT);
#endif
            if(notice)label(94,534,L"Не удалось сохранить настройки на диске",18,mint);
        }else{
            label(86,99,L"Настройки",42,white,700);
            label(1194,119,L"←  →   Изменить       Enter   Выбрать       Esc   Назад",16,sub,500,TA_RIGHT);
            static const wchar_t* names[]={L"Разрешение",L"Режим экрана",L"Предел кадров",L"Вертикальная синхр.",
                L"Масштабирование",L"Туман и затенение",L"Отражения",L"Объёмные облака",
                L"Дополнительные тени",L"Контактный свет GTAO",L"Сглаживание TAA",L"Автофокус",L"Громкость",L"Многократное рассеяние",
                L"RT-отражения",L"Непрямой свет RTGI",L"Тени в тумане RT",L"Профиль графики"};
            for(int i=0;i<=Profile;i++){
                int x=i<Rows?86:658,y=177+(i%Rows)*Pitch;
                bool hot=i==selected;
                box(x,y,536,38,hot?mint:panel);
                label(x+16,y+7,names[i],18,hot?ink:white,500);
                label(x+304,y+2,L"‹",23,hot?ink:sub,600,TA_CENTER);
                label(x+409,y+7,value(i),18,hot?ink:mint,600,TA_CENTER);
                label(x+514,y+2,L"›",23,hot?ink:sub,600,TA_CENTER);
            }
            label(1194,568,L"Для смены экрана потребуется подтверждение.",16,sub,500,TA_RIGHT);
            if(notice)label(86,568,L"Не удалось сменить разрешение. Выберите другой режим.",17,mint);
            else label(86,568,scaleHint(),16,sub);
            box(86,588,1108,1,muted);
            button(Maximum,86,612,356,52,L"Максимум графики");
            button(Cancel,740,612,193,52,L"Отмена");
            button(Apply,954,612,240,52,L"Применить");
        }
        GdiFlush();
        pixels.resize(background.size());
        auto src=static_cast<const UINT*>(bits);
        for(size_t i=0;i<pixels.size();++i){
            UINT c=src[i];pixels[i]=0xff000000u|((c&255)<<16)|(c&0xff00)|((c>>16)&255);
        }
        SelectObject(dc,prior);DeleteObject(dib);DeleteDC(dc);
        dirty=false;
    }
    void release(){
        page=Closed;restore=commit=finish=rollback=false;
        std::vector<UINT>().swap(pixels);std::vector<UINT>().swap(background);
        screenW=screenH=0;
    }
};
}
