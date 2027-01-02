// [INPUT]: Blood 的正序快照、各屏工作区、指针位置与按键。
// [OUTPUT]: 显示入口和可滚动的逆序列表，按原索引移除。复制与 OLE 拖出共用正序正文。
// [POS]: 入口与面板共用窗口。临时唤出不覆盖拖动位置。隐藏时撤窗。
// [PROTOCOL]: Update this header on change, then check AGENTS.md
struct ShelfState {
    HWND window = nullptr;
    bool open = false, pinned = false, temporary = false, busy = false, moved = false, waitExit = false;
    POINT home{}, anchor{}, press{}, candidate{}, origin{};
    ULONGLONG since = 0;
    int first = 0, hit = -1, revision = 0, pressedRevision = 0;
};
static ShelfState shelf;
static const int shelfRows = 6, rowHeight = 46;
static string shelfText(int index) {
    if (index >= 0)
        return index < int(basket.size()) ? basket[index] : "";
    string all;
    for (auto& entry : basket) {
        if (!all.empty())
            all += "\r\n\r\n";
        all += entry;
    }
    return all;
}
static int shelfIndex(int row) {
    int i = int(basket.size()) - shelf.first - row - 1;
    return row >= 0 && row < shelfRows && i >= 0 ? i : -1;
}
static ComPtr<IDataObject> textObject(const string& text) {
    ComPtr<IDataObject> data;
    if (text.empty() || FAILED(SHCreateDataObject(nullptr, 0, nullptr, nullptr, IID_PPV_ARGS(&data))))
        return {};
    auto str = wide(text);
    size_t bytes = (str.size() + 1) * sizeof(wchar_t);
    auto mem = GlobalAlloc(GMEM_MOVEABLE, bytes);
    auto buffer = GlobalLock(mem);
    if (!buffer) {
        GlobalFree(mem);
        return {};
    }
    memcpy(buffer, str.c_str(), bytes);
    GlobalUnlock(mem);
    FORMATETC fmt{CF_UNICODETEXT, nullptr, DVASPECT_CONTENT, -1, TYMED_HGLOBAL};
    STGMEDIUM medium{};
    medium.tymed = TYMED_HGLOBAL;
    medium.hGlobal = mem;
    if (FAILED(data->SetData(&fmt, &medium, TRUE))) {
        GlobalFree(mem);
        return {};
    }
    return data;
}
static void dragText(HWND w, const string& text) {
    auto data = textObject(text);
    DWORD effect = 0;
    if (!data || FAILED(SHDoDragDrop(w, data.Get(), nullptr, DROPEFFECT_COPY, &effect)))
        toast("拖出失败，请单击复制");
}
static void shelfPosition(bool save) {
    const wchar_t* key = L"Software\\Qiaomu\\Voco";
    DWORD len = sizeof(POINT);
    if (save)
        RegSetKeyValueW(HKEY_CURRENT_USER, key, L"ShelfCenter", REG_BINARY, &shelf.home, len);
    else if (RegGetValueW(HKEY_CURRENT_USER, key, L"ShelfCenter", RRF_RT_REG_BINARY, nullptr, &shelf.home,
                          &len) != ERROR_SUCCESS ||
             !MonitorFromPoint(shelf.home, MONITOR_DEFAULTTONULL))
        shelf.home = {GetSystemMetrics(SM_CXSCREEN) - 40, GetSystemMetrics(SM_CYSCREEN) / 2};
}
static RECT shelfBounds(POINT at, bool open) {
    MONITORINFO mi{sizeof(mi)};
    GetMonitorInfoW(MonitorFromPoint(at, MONITOR_DEFAULTTONEAREST), &mi);
    RECT r = mi.rcWork;
    long width = open ? 356 : 48, height = open ? 90 + shelfRows * rowHeight : 48;
    auto x = clamp(at.x - width / 2, r.left + 8, max(r.left + 8, r.right - width - 8));
    auto y = clamp(at.y - height / 2, r.top + 8, max(r.top + 8, r.bottom - height - 8));
    return {x, y, x + width, y + height};
}
static void layoutShelf() {
    auto w = shelf.window;
    if (!w)
        return;
    if (!shelf.open && !shelf.temporary && cfg.hide) {
        ShowWindow(w, SW_HIDE);
        return;
    }
    RECT r = shelfBounds(shelf.temporary ? shelf.anchor : shelf.home, shelf.open);
    int width = r.right - r.left, height = r.bottom - r.top;
    SetWindowRgn(w, CreateRoundRectRgn(0, 0, width + 1, height + 1, 18, 18), FALSE);
    SetWindowPos(w, HWND_TOPMOST, r.left, r.top, width, height, SWP_NOACTIVATE | SWP_SHOWWINDOW);
    InvalidateRect(w, nullptr, FALSE);
}
static void refreshShelf() {
    ++shelf.revision;
    shelf.first = clamp(shelf.first, 0, max(0, int(basket.size()) - shelfRows));
    if (shelf.window)
        InvalidateRect(shelf.window, nullptr, FALSE);
}
static void showShelf() {
    shelf.open = true;
    layoutShelf();
}
static void closeShelf() {
    shelf.open = false;
    shelf.temporary = false;
    shelf.since = 0;
    shelf.waitExit = true;
    layoutShelf();
}
static void shelfMenu() {
    auto menu = CreatePopupMenu();
    AppendMenuW(menu, MF_STRING | (cfg.collect ? MF_CHECKED : 0), 1, L"连续收纳");
    AppendMenuW(menu, MF_STRING, 2, cfg.hide ? L"取消自动隐藏" : L"隐藏收纳篮");
    AppendMenuW(menu, basket.empty() ? MF_GRAYED : MF_STRING, 3, L"清空收纳篮");
    POINT pt;
    GetCursorPos(&pt);
    shelf.busy = true;
    int choice = TrackPopupMenu(menu, TPM_RETURNCMD | TPM_RIGHTBUTTON, pt.x, pt.y, 0, shelf.window, nullptr);
    DestroyMenu(menu);
    if (choice == 1)
        emit(VOCO_EV_SHELF_TOGGLE);
    if (choice == 2) {
        cfg.hide = !cfg.hide;
        emit(VOCO_EV_SHELF_AUTO_HIDE, "", "", cfg.hide);
        closeShelf();
    }
    if (choice == 3) {
        int count = int(basket.size());
        if (MessageBoxW(shelf.window, L"清空所有收纳内容？", L"Voco", MB_OKCANCEL | MB_ICONQUESTION) == IDOK)
            emit(VOCO_EV_SHELF_CLEAR, "", "", count);
    }
    shelf.busy = false;
}
static bool atRight(RECT screen, POINT pos, int width) {
    return PtInRect(&screen, pos) && pos.x >= screen.right - width;
}
static void shelfTick(POINT p, ULONGLONG now, bool left, bool esc) {
    auto& s = shelf;
    HWND w = s.window;
    if (!w || s.busy || s.hit >= 0)
        return;
    RECT r{};
    GetWindowRect(w, &r);
    if (s.open) {
        if (esc || (!s.pinned && left && !PtInRect(&r, p)))
            closeShelf();
        return;
    }
    if (IsWindowVisible(w) && PtInRect(&r, p)) {
        s.since = 0;
        return;
    }
    static HMONITOR last = nullptr;
    static MONITORINFO mi{sizeof(mi)};
    auto screen = MonitorFromPoint(p, MONITOR_DEFAULTTONEAREST);
    if (last != screen || !last || !PtInRect(&mi.rcMonitor, p)) {
        GetMonitorInfoW(screen, &mi);
        last = screen;
        s.since = 0;
    }
    auto home = shelfBounds(s.home, false);
    InflateRect(&home, 20, 22);
    auto strip = MulDiv(36, GetDpiForWindow(w), 96);
    bool edge = atRight(mi.rcMonitor, p, strip);
    bool nearHome = PtInRect(&home, p) != 0;
    bool inside = edge || nearHome;
    if (!inside)
        s.waitExit = false;
    if (left || down(VK_RBUTTON) || s.waitExit) {
        if (inside)
            s.waitExit = true;
        s.since = 0;
        return;
    }
    if (!inside && !s.temporary) {
        s.since = 0;
        return;
    }
    if (!s.since || (inside && (abs(s.candidate.x - p.x) > 12 || abs(s.candidate.y - p.y) > 12))) {
        s.candidate = p;
        s.since = now;
        return;
    }
    if (now - s.since < (inside ? 90 : 450))
        return;
    s.since = 0;
    if (inside) {
        POINT at = edge ? POINT{mi.rcWork.right - 32, p.y} : s.home;
        if (s.temporary && abs(at.y - s.anchor.y) <= 12 && at.x == s.anchor.x)
            return;
        s.anchor = at;
    }
    s.temporary = inside;
    layoutShelf();
}
static void paintShelf(HWND w) {
    PAINTSTRUCT ps{};
    auto dc = BeginPaint(w, &ps);
    RECT r;
    GetClientRect(w, &r);
    auto brush = CreateSolidBrush(RGB(35, 36, 39));
    FillRect(dc, &r, brush);
    DeleteObject(brush);
    SetBkMode(dc, TRANSPARENT);
    auto old = SelectObject(dc, uiFont);
    auto label = [&](wstring text, int x, int y, int width, int h, bool center = false, bool muted = false) {
        RECT box{x, y, x + width, y + h};
        SetTextColor(dc, muted ? RGB(189, 190, 195) : RGB(249, 249, 249));
        DrawTextW(dc, text.c_str(), -1, &box,
                  DT_NOPREFIX | DT_SINGLELINE | DT_VCENTER | DT_END_ELLIPSIS |
                      (center ? DT_CENTER : DT_LEFT));
    };
    if (!shelf.open) {
        auto pen = CreatePen(PS_SOLID, 2, RGB(250, 250, 250));
        auto prev = SelectObject(dc, pen);
        POINT points[] = {{10, 19}, {38, 19}, {34, 35}, {14, 35}, {10, 19}, {18, 10}};
        Polyline(dc, points, 6);
        MoveToEx(dc, 30, 10, nullptr);
        LineTo(dc, 38, 19);
        MoveToEx(dc, 21, 23, nullptr);
        LineTo(dc, 21, 31);
        MoveToEx(dc, 27, 23, nullptr);
        LineTo(dc, 27, 31);
        SelectObject(dc, prev);
        DeleteObject(pen);
    } else {
        label(L"收纳篮  " + to_wstring(basket.size()), 16, 0, 160, 44);
        label(shelf.pinned ? L"取消置顶" : L"置顶", 222, 0, 86, 44, true, !shelf.pinned);
        label(L"×", 310, 0, 46, 44, true);
        if (basket.empty())
            label(L"听写时按 Tab 收纳这一句", 0, 116, 356, 44, true, true);
        for (int i = 0; i < shelfRows; i++) {
            int idx = shelfIndex(i);
            if (idx < 0)
                break;
            int top = 44 + i * rowHeight;
            auto line = wide(basket[idx]);
            replace(line.begin(), line.end(), L'\n', L' ');
            label(line, 16, top, 290, rowHeight);
            label(L"×", 310, top, 46, rowHeight, true, true);
        }
        label(cfg.collect ? L"✓ 连续收纳" : L"连续收纳", 16, 320, 124, 46, false, !cfg.collect);
        if (basket.size() > shelfRows)
            label(to_wstring(shelf.first + 1) + L"–" + to_wstring(shelf.first + shelfRows), 133, 320, 92, 46,
                  true, true);
        label(L"全部复制", 228, 320, 120, 46, true, basket.empty());
    }
    SelectObject(dc, old);
    EndPaint(w, &ps);
}
// ==== 标题栏移动窗口。正文、全部复制发起拖放。按下与松开必须命中同一快照。 ====
static int hitShelf(int x, int y) {
    if (!shelf.open)
        return 0;
    if (y < 44)
        return x < 222 ? 0 : x < 310 ? 1 : 2;
    if (y >= 320)
        return x < 140 ? 3 : x >= 228 ? 4 : -1;
    int index = shelfIndex((y - 44) / rowHeight);
    return index < 0 ? -1 : 5 + 2 * index + (x >= 310);
}
static LRESULT CALLBACK shelfProc(HWND w, UINT msg, WPARAM wp, LPARAM lp) {
    auto& s = shelf;
    POINT p{};
    GetCursorPos(&p);
    int x = GET_X_LPARAM(lp), y = GET_Y_LPARAM(lp);
    switch (msg) {
    case WM_MOUSEACTIVATE:
        return MA_NOACTIVATE;
    case WM_PAINT:
        paintShelf(w);
        return 0;
    case WM_RBUTTONUP:
        shelfMenu();
        return 0;
    case WM_MOUSEWHEEL:
        if (s.hit < 0) {
            s.first -= GET_WHEEL_DELTA_WPARAM(wp) > 0 ? 1 : -1;
            refreshShelf();
        }
        return 0;
    case WM_LBUTTONDOWN: {
        s.hit = hitShelf(x, y);
        if (s.hit < 0)
            return 0;
        RECT r;
        GetWindowRect(w, &r);
        s.origin = {(r.left + r.right) / 2, (r.top + r.bottom) / 2};
        s.press = p;
        s.pressedRevision = s.revision;
        s.moved = false;
        SetCapture(w);
        return 0;
    }
    case WM_CAPTURECHANGED:
        s.hit = -1;
        return 0;
    case WM_MOUSEMOVE: {
        if (s.hit < 0 || !(wp & MK_LBUTTON) ||
            (!s.moved && abs(p.x - s.press.x) < 5 && abs(p.y - s.press.y) < 5))
            return 0;
        s.moved = true;
        if (!s.hit) {
            s.home = {s.origin.x + p.x - s.press.x, s.origin.y + p.y - s.press.y};
            s.temporary = false;
            layoutShelf();
        } else if ((s.hit == 4 || (s.hit >= 5 && s.hit % 2)) && s.pressedRevision == s.revision) {
            auto text = shelfText(s.hit == 4 ? -1 : (s.hit - 5) / 2);
            s.busy = true;
            s.hit = -1;
            ReleaseCapture();
            dragText(w, text);
            s.busy = false;
        }
        return 0;
    }
    case WM_LBUTTONUP: {
        int hit = s.hit;
        s.hit = -1;
        ReleaseCapture();
        if (hit < 0)
            return 0;
        if (s.moved) {
            if (!hit)
                shelfPosition(true);
            return 0;
        }
        if (s.pressedRevision != s.revision || hitShelf(x, y) != hit)
            return 0;
        if (!s.open)
            showShelf();
        else if (hit == 1) {
            s.pinned = !s.pinned;
            InvalidateRect(w, nullptr, FALSE);
        } else if (hit == 2)
            closeShelf();
        else if (hit == 3)
            emit(VOCO_EV_SHELF_TOGGLE);
        else if (hit == 4 || (hit >= 5 && hit % 2)) {
            auto text = shelfText(hit == 4 ? -1 : (hit - 5) / 2);
            if (!text.empty())
                voco_clipboard_set(text.c_str());
        } else if (hit >= 6)
            emit(VOCO_EV_SHELF_REMOVE, "", "", (hit - 5) / 2);
        return 0;
    }
    }
    return DefWindowProcW(w, msg, wp, lp);
}
static void initShelf() {
    WNDCLASSW wc{};
    wc.lpfnWndProc = shelfProc;
    wc.lpszClassName = L"Voco.Basket";
    wc.hInstance = GetModuleHandleW(nullptr);
    wc.hCursor = LoadCursorW(nullptr, IDC_HAND);
    RegisterClassW(&wc);
    shelfPosition(false);
    shelf.window =
        CreateWindowExW(WS_EX_TOOLWINDOW | WS_EX_TOPMOST | WS_EX_NOACTIVATE, wc.lpszClassName, L"Voco 收纳篮",
                        WS_POPUP, 0, 0, 1, 1, nullptr, nullptr, wc.hInstance, nullptr);
    layoutShelf();
}
