// [INPUT]: 读取截图范围、可见标注、落点窗口和显示器矩形。
// [OUTPUT]: 独立绘制目标窗口和标注。智能模式找不到窗口时只取各落点附近。剪贴板版本一致时写入 DIB。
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
        if (cfg.shotScope != VOCO_SHOT_SCREEN && PtInRect(screen, item.second.anchor)) {
            reinterpret_cast<vector<RECT>*>(context)->push_back(*screen);
            return TRUE;
        }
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

// ==== 按 Z 序查找落点窗口，跳过 Voco 的浮窗和桌面 ====
static HWND shotWindowAt(POINT point) {
    struct Hit { POINT point; HWND window; } hit{point, nullptr};
    EnumWindows([](HWND w, LPARAM param) -> BOOL {
        auto& h = *reinterpret_cast<Hit*>(param);
        RECT box{};
        if (!GetWindowRect(w, &box) || !PtInRect(&box, h.point) || !visibleMark(w)) return TRUE;
        DWORD pid = 0;
        GetWindowThreadProcessId(w, &pid);
        if (pid == GetCurrentProcessId() && w != mainWindow) return TRUE;
        wchar_t name[64]{};
        GetClassNameW(w, name, 64);
        if (w != GetShellWindow() && wcscmp(name, L"Progman") && wcscmp(name, L"WorkerW") &&
            wcscmp(name, L"Shell_TrayWnd") && wcscmp(name, L"Shell_SecondaryTrayWnd"))
            h.window = w;
        return FALSE;
    }, reinterpret_cast<LPARAM>(&hit));
    return hit.window;
}

struct ShotWindow {
    HWND handle;
    RECT box;
};
struct ShotLabel {
    RECT box;
    wstring text;
    COLORREF color;
    shared_ptr<void> shape;
    shared_ptr<void> arrow;
};
struct ShotPlan {
    RECT area{};
    vector<RECT> crops, details;
    RECT fallback{};
    vector<ShotWindow> windows;
    vector<ShotLabel> labels;
    LOGFONTW font{};
};

// 保留原窗口的圆角和箭头轮廓。后台任务不访问标注窗口。
static shared_ptr<void> shotShape(HWND w, RECT box) {
    auto shape = CreateRectRgn(0, 0, 0, 0);
    if (!shape) return {};
    shared_ptr<void> owner(shape, [](void* p) { DeleteObject(static_cast<HRGN>(p)); });
    if (GetWindowRgn(w, shape) == ERROR || OffsetRgn(shape, box.left, box.top) == ERROR) return {};
    return owner;
}

static bool planShot(ShotPlan& plan, const vector<RECT>& monitors) {
    if (cfg.shotScope == VOCO_SHOT_SCREEN) {
        plan.crops = monitors;
    } else {
        bool smart = cfg.shotScope == VOCO_SHOT_SMART;
        bool resolved = smart || cfg.shotScope == VOCO_SHOT_WINDOW;
        const bool windowMode = resolved;
        RECT region{};
        for (const auto& [w, note] : notes) {
            if (!visibleMark(w)) continue;
            RECT box{}, arrow{};
            if (!GetWindowRect(w, &box)) return false;
            UnionRect(&region, &region, &box);
            auto p = note.anchor;
            RECT tip{p.x, p.y, p.x+1, p.y+1};
            UnionRect(&region, &region, &tip);
            if (visibleMark(note.arrow) && GetWindowRect(note.arrow, &arrow))
                UnionRect(&region, &region, &arrow);
            if (!windowMode) continue;
            ShotLabel label{box, windowText(w), note.color, shotShape(w, box), {}};
            if (!IsRectEmpty(&arrow)) label.arrow = shotShape(note.arrow, arrow);
            if (!label.shape || (!IsRectEmpty(&arrow) && !label.arrow)) return false;
            plan.labels.push_back(std::move(label));
            RECT detail{p.x-120, p.y-80, p.x+120, p.y+80};
            if (smart) for (const auto& monitor : monitors) {
                RECT crop{};
                if (PtInRect(&monitor, p) && IntersectRect(&crop, &monitor, &detail)) plan.details.push_back(crop);
            }
            if (!resolved) continue;
            HWND target = shotWindowAt(p);
            RECT frame{};
            if (!target || target != note.target || !GetWindowRect(target, &frame)) {
                resolved = false;
                continue;
            }
            if (none_of(plan.windows.begin(), plan.windows.end(), [target](auto& item) { return item.handle == target; }))
                plan.windows.push_back({target, frame});
        }
        if (windowMode && !GetObjectW(uiFont, sizeof(plan.font), &plan.font)) return false;
        plan.fallback = region;
        for (const auto& r : plan.details) UnionRect(&plan.fallback, &plan.fallback, &r);
        if (!resolved) {
            plan.windows.clear();
            if (!smart && cfg.shotScope != VOCO_SHOT_REGION) return false;
            if (smart) plan.crops = std::move(plan.details);
            else {
                InflateRect(&region, 48, 48);
                for (const auto& monitor : monitors) {
                    RECT crop{};
                    if (IntersectRect(&crop, &monitor, &region)) plan.crops.push_back(crop);
                }
            }
        } else {
            plan.area = region;
            if (smart && plan.windows.size() > 1) InflateRect(&plan.area, 48, 48);
            else for (const auto& window : plan.windows) UnionRect(&plan.area, &plan.area, &window.box);
            // 从后向前合成，避免较低的目标窗口覆盖前景。
            vector<HWND> order;
            EnumWindows([](HWND w, LPARAM ctx) -> BOOL {
                reinterpret_cast<vector<HWND>*>(ctx)->push_back(w);
                return TRUE;
            }, reinterpret_cast<LPARAM>(&order));
            sort(plan.windows.begin(), plan.windows.end(), [&](const auto& a, const auto& b) {
                return find(order.begin(), order.end(), a.handle) > find(order.begin(), order.end(), b.handle);
            });
        }
        if (smart && !resolved) plan.area = region;
    }
    for (const auto& r : plan.crops) UnionRect(&plan.area, &plan.area, &r);
    return !plan.crops.empty() || !plan.windows.empty();
}

static bool paintShot(HDC dc, HDC screen, const ShotPlan& plan) {
    const auto& area = plan.area;
    for (const auto& target : plan.windows) {
        RECT now{};
        if (!visibleMark(target.handle) || IsHungAppWindow(target.handle) ||
            !GetWindowRect(target.handle, &now) || !EqualRect(&now, &target.box)) return false;
        int width = now.right - now.left, height = now.bottom - now.top;
        if (width <= 0 || height <= 0 || 1LL * width * height > 64000000) return false;
        auto temp = CreateCompatibleDC(screen);
        if (!temp) return false;
        auto bitmap = CreateCompatibleBitmap(screen, width, height);
        auto old = bitmap ? SelectObject(temp, bitmap) : nullptr;
        bool ok = old && PatBlt(temp, 0, 0, width, height, WHITENESS) &&
                  PrintWindow(target.handle, temp, PW_RENDERFULLCONTENT) &&
                  BitBlt(dc, now.left-area.left, now.top-area.top, width, height, temp, 0, 0, SRCCOPY);
        if (old) SelectObject(temp, old);
        if (bitmap) DeleteObject(bitmap);
        DeleteDC(temp);
        if (!ok) return false;
    }
    if (plan.labels.empty()) return true;
    HFONT font = CreateFontIndirectW(&plan.font);
    if (!font) return false;
    for (const auto& label : plan.labels) {
        if (!label.arrow) continue;
        auto arrow = static_cast<HRGN>(label.arrow.get());
        OffsetRgn(arrow, -area.left, -area.top);
        FillRgn(dc, arrow, static_cast<HBRUSH>(GetStockObject(WHITE_BRUSH)));
    }
    for (const auto& label : plan.labels) {
        auto shape = static_cast<HRGN>(label.shape.get());
        OffsetRgn(shape, -area.left, -area.top);
        SelectClipRgn(dc, shape);
        RECT box = label.box;
        OffsetRect(&box, -area.left, -area.top);
        drawNote(dc, box, label.text, label.color, font);
    }
    SelectClipRgn(dc, nullptr);
    DeleteObject(font);
    return true;
}

// ==== 位图使用正高度，首行在底部。先完整读回，再打开剪贴板。 ====
static HGLOBAL markedDib(HDC screen, const ShotPlan& plan) {
    if (!screen) return nullptr;
    RECT area = plan.area;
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
    bool ok = old && pixels && PatBlt(dc, 0, 0, width, height, WHITENESS);
    for (const auto& r : plan.crops)
        ok = ok && BitBlt(dc, r.left - area.left, r.top - area.top, r.right - r.left, r.bottom - r.top,
                          screen, r.left, r.top, SRCCOPY | CAPTUREBLT);
    if (ok) ok = paintShot(dc, screen, plan);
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

static constexpr int SHOT_END = 105;
static bool takingShot = false;
static void copyMarkedScreens() {
    if (takingShot) return;
    DWORD before = GetClipboardSequenceNumber();
    vector<RECT> monitors;
    if (!EnumDisplayMonitors(nullptr, nullptr, markedMonitor, reinterpret_cast<LPARAM>(&monitors)) ||
        monitors.empty()) {
        toast("当前桌面没有可见的标注");
        return;
    }
    ShotPlan plan;
    if (!planShot(plan, monitors)) {
        toast("没有可截取的标注窗口");
        return;
    }
    takingShot = true;
    background([plan = std::move(plan), before, owner = mainWindow]() mutable {
        auto screen = GetDC(nullptr);
        HGLOBAL data = markedDib(screen, plan);
        if (!data && !plan.windows.empty() && !plan.details.empty()) {
            plan.windows.clear();
            plan.crops = std::move(plan.details);
            plan.area = plan.fallback;
            data = markedDib(screen, plan);
        }
        if (screen) ReleaseDC(nullptr, screen);
        if (!data) {
            emit(SHOT_END, "截图失败，请重试");
            return;
        }
        bool ok = false;
        if (OpenClipboard(owner)) {
            ok = before == GetClipboardSequenceNumber() && EmptyClipboard() && SetClipboardData(CF_DIB, data);
            CloseClipboard();
        }
        if (!ok) GlobalFree(data);
        emit(SHOT_END, ok ? "已复制标注截图 · Ctrl + V 粘贴" : "剪贴板有变化或正忙，请重试");
    });
}
