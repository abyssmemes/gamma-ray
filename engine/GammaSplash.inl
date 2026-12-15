// Included in xrEngine/x_ray.cpp, after the resource stream helper.
// Gamma-Ray uses an opaque photographic splash. Neither PNG path requires alpha.
static bool GammaLoadSplash(CImage& image, bool embeddedOnly, bool& usedFile)
{
    usedFile = false;
    if (!embeddedOnly)
    {
        char path[MAX_PATH];
        const DWORD n = GetModuleFileNameA(nullptr, path, MAX_PATH);
        if (n && n < MAX_PATH)
        {
            char* slash = strrchr(path, '\\');
            if (slash && size_t(slash - path + 1) + sizeof("splash.png") <= sizeof(path))
            {
                memcpy(slash + 1, "splash.png", sizeof("splash.png"));
                usedFile = SUCCEEDED(image.Load(path)) && !image.IsNull();
                if (usedFile) return true;
                if (!image.IsNull()) image.Destroy();
            }
        }
    }
    IStream* stream = CreateStreamOnResource(MAKEINTRESOURCE(IDB_PNG1), _T("PNG"));
    if (!stream) return false;
    const HRESULT result = image.Load(stream);
    stream->Release();
    return SUCCEEDED(result) && !image.IsNull();
}

static HWND GammaShowSplash(HINSTANCE instance, bool visible, bool embeddedOnly, bool& usedFile)
{
    CImage source;
    if (!GammaLoadSplash(source, embeddedOnly, usedFile)) return nullptr;
    const int width = source.GetWidth(), height = source.GetHeight();
    if (width <= 0 || height <= 0) return nullptr;

    RECT work{};
    if (!SystemParametersInfo(SPI_GETWORKAREA, 0, &work, 0)) return nullptr;
    const int availableX = work.right - work.left, availableY = work.bottom - work.top;
    int w = (std::min)(width, (std::min)(960, availableX * 4 / 5));
    int h = MulDiv(w, height, width);
    if (h > availableY * 4 / 5)
    {
        h = availableY * 4 / 5;
        w = MulDiv(h, width, height);
    }
    if (w < 1 || h < 1) return nullptr;

    CImage surface;
    if (!surface.Create(w, -h, 32)) return nullptr;
    HDC dst = surface.GetDC();
    HDC src = source.GetDC();
    SetStretchBltMode(dst, HALFTONE);
    SetBrushOrgEx(dst, 0, 0, nullptr);
    const BOOL copied = StretchBlt(dst, 0, 0, w, h, src, 0, 0, width, height, SRCCOPY);
    source.ReleaseDC();
    if (!copied)
    {
        surface.ReleaseDC();
        return nullptr;
    }
    POINT position{work.left + (availableX - w) / 2, work.top + (availableY - h) / 2};
    POINT origin{};
    SIZE size{w, h};
    HWND window = CreateWindowEx(WS_EX_LAYERED | WS_EX_TOOLWINDOW | WS_EX_NOACTIVATE,
        c_szSplashClass, nullptr, WS_POPUP, 0, 0, w, h, nullptr, nullptr, instance, nullptr);
    const BOOL painted = window && UpdateLayeredWindow(window, nullptr, &position, &size,
        dst, &origin, 0, nullptr, ULW_OPAQUE);
    surface.ReleaseDC();
    if (!painted)
    {
        if (window) DestroyWindow(window);
        return nullptr;
    }
    if (visible) ShowWindow(window, SW_SHOWNOACTIVATE);
    return window;
}

static int GammaSplashProbe(HINSTANCE instance, bool embeddedOnly)
{
    RegisterWindowClass(instance);
    bool usedFile = false;
    HWND window = GammaShowSplash(instance, false, embeddedOnly, usedFile);
    if (!window) return 21;
    RECT area{};
    const BOOL sized = GetWindowRect(window, &area);
    DestroyWindow(window);
    if (!sized || area.right <= area.left || area.right - area.left > 960 ||
        area.bottom <= area.top) return 22;
    if (usedFile == embeddedOnly) return 23;
    return 0;
}
