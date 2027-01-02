// [INPUT]: 读取当前桌面的可见标注、箭头窗口和显示器矩形。
// [OUTPUT]: 按物理位置拼接有标注的整屏。剪贴板版本一致时写入 DIB。
// [POS]: 只由用户双击截图键触发。空白间隔不采集，不写文件。
// [PROTOCOL]: Update this header on change, then check AGENTS.md
static bool visibleMark(HWND w) {
    DWORD cloaked = 0;
    return w && IsWindowVisible(w) && !IsIconic(w) &&
           SUCCEEDED(DwmGetWindowAttribute(w, DWMWA_CLOAKED, &cloaked, sizeof(cloaked))) && !cloaked;
}

static bool hasVisibleMark() {
    for (const auto& item : notes)
        if (visibleMark(item.first))
            return true;
    return false;
}

static BOOL CALLBACK markedMonitor(HMONITOR, HDC, LPRECT screen, LPARAM context) {
    for (const auto& item : notes) {
        if (!visibleMark(item.first))
            continue;
        for (HWND w : {item.first, item.second.arrow}) {
            RECT box{}, intersection{};
            if (visibleMark(w) && GetWindowRect(w, &box) && IntersectRect(&intersection, screen, &box)) {
                reinterpret_cast<vector<RECT>*>(context)->push_back(*screen);
                return TRUE;
            }
        }
    }
    return TRUE;
}

// ==== 位图使用正高度，首行在底部。先完整读回，再打开剪贴板。 ====
static HGLOBAL markedDib(HDC screen, const vector<RECT>& monitors) {
    if (!screen || monitors.empty())
        return nullptr;
    RECT area = monitors.front();
    for (const auto& r : monitors)
        UnionRect(&area, &area, &r);
    int width = area.right - area.left, height = area.bottom - area.top;
    if (width <= 0 || height <= 0 || 1LL * width * height > 64000000)
        return nullptr;
    HDC dc = CreateCompatibleDC(screen);
    if (!dc)
        return nullptr;
    BITMAPINFO info{};
    auto& h = info.bmiHeader;
    h.biSize = sizeof(h);
    h.biWidth = width;
    h.biHeight = height;
    h.biPlanes = 1;
    h.biBitCount = 32;
    h.biCompression = BI_RGB;
    h.biSizeImage = DWORD(width * height * 4);
    void* pixels = nullptr;
    auto bitmap = CreateDIBSection(screen, &info, DIB_RGB_COLORS, &pixels, nullptr, 0);
    auto old = bitmap ? SelectObject(dc, bitmap) : nullptr;
    bool ok = old && pixels && PatBlt(dc, 0, 0, width, height, BLACKNESS);
    for (const auto& r : monitors)
        ok = ok && BitBlt(dc, r.left - area.left, r.top - area.top, r.right - r.left, r.bottom - r.top,
                          screen, r.left, r.top, SRCCOPY | CAPTUREBLT);
    if (old)
        SelectObject(dc, old);
    HGLOBAL data = nullptr;
    if (ok && GdiFlush()) {
        data = GlobalAlloc(GMEM_MOVEABLE, sizeof(h) + h.biSizeImage);
        auto dest = data ? static_cast<BYTE*>(GlobalLock(data)) : nullptr;
        if (dest) {
            memcpy(dest, &h, sizeof(h));
            memcpy(dest + sizeof(h), pixels, h.biSizeImage);
            GlobalUnlock(data);
        } else if (data) {
            GlobalFree(data);
            data = nullptr;
        }
    }
    if (bitmap)
        DeleteObject(bitmap);
    DeleteDC(dc);
    return data;
}

static void copyMarkedScreens() {
    DWORD before = GetClipboardSequenceNumber();
    vector<RECT> monitors;
    if (!EnumDisplayMonitors(nullptr, nullptr, markedMonitor, reinterpret_cast<LPARAM>(&monitors)) ||
        monitors.empty()) {
        toast("当前桌面没有可见的标注");
        return;
    }
    auto screen = GetDC(nullptr);
    HGLOBAL data = markedDib(screen, monitors);
    if (screen)
        ReleaseDC(nullptr, screen);
    if (!data) {
        toast("无法截取标注所在的屏幕");
        return;
    }
    bool ok = false;
    if (OpenClipboard(mainWindow)) {
        ok = before == GetClipboardSequenceNumber() && EmptyClipboard() && SetClipboardData(CF_DIB, data);
        CloseClipboard();
    }
    if (!ok)
        GlobalFree(data);
    toast(ok ? "已复制标注截图 · Ctrl + V 粘贴" : "剪贴板有变化或正忙，请重试");
}
