// [INPUT]: 读取 Win32 前台焦点、已配置的修饰键和写作组合键、托盘和计时器。
// [OUTPUT]: 识别终端与内嵌终端，分流粘贴。开始录音清空上次语境结论。开始提示音交由首帧触发。全局按键切换收纳浮窗。退出时注销。标注落点和截图共用窗口定位。在起录和翻译选区时绑定应用，分发独立的场景点击。托盘可暂停和恢复听写与标注。录音时分开处理浮窗移动与字幕滚动。按录音条命中区域转发设备选择和回看。设置与托盘复用设备菜单。录音浮窗分行绘制设备和字幕。按配置分发单按、长按、双击与标注截图。托盘提供重启更新。连接收纳篮、标注和播放控制。改写只接受当前选文，预览选文翻译。
// [POS]: 只在用户启动操作后读取选区。焦点改变时保留终稿。
// [PROTOCOL]: Update this header on change, then check AGENTS.md
static UINT trayMessage = WM_APP + 300, taskbarCreated;
static HFONT uiFont;
static HANDLE instanceLock;
static bool down(int key) {
    return key && (GetAsyncKeyState(key) & 0x8000) != 0;
}
static HWND focusOf(HWND w) {
    if (!w)
        return nullptr;
    GUITHREADINFO info{sizeof(info)};
    return GetGUIThreadInfo(GetWindowThreadProcessId(w, nullptr), &info) ? info.hwndFocus : nullptr;
}
static bool validTarget(HWND w, HWND focus) {
    if (!w || !focus || w == mainWindow || GetForegroundWindow() != w || focusOf(w) != focus)
        return false;
    wchar_t name[128]{};
    GetClassNameW(focus, name, 128);
    if ((_wcsicmp(name, L"Edit") == 0 || _wcsnicmp(name, L"RichEdit", 8) == 0) &&
        (GetWindowLongPtrW(focus, GWL_STYLE) & ES_PASSWORD))
        return false;
    return true;
}
static string selected() {
    HWND target = GetForegroundWindow();
    if (!validTarget(target, focusOf(target)))
        return {};
    ComPtr<IUIAutomation> automation;
    ComPtr<IUIAutomationElement> element;
    ComPtr<IUIAutomationTextPattern> pattern;
    ComPtr<IUIAutomationTextRangeArray> ranges;
    ComPtr<IUIAutomationTextRange> range;
    BOOL password = TRUE;
    BSTR text = nullptr;
    if (FAILED(CoCreateInstance(CLSID_CUIAutomation, nullptr, CLSCTX_INPROC_SERVER,
                                IID_PPV_ARGS(&automation))) ||
        FAILED(automation->GetFocusedElement(&element)) || !element ||
        FAILED(element->get_CurrentIsPassword(&password)) || password ||
        FAILED(element->GetCurrentPatternAs(UIA_TextPatternId, IID_PPV_ARGS(&pattern))) || !pattern ||
        FAILED(pattern->GetSelection(&ranges)) || !ranges || FAILED(ranges->GetElement(0, &range)) ||
        !range || FAILED(range->GetText(16385, &text)) || !text)
        return {};
    string value = SysStringLen(text) <= 16384 && target == GetForegroundWindow() ? utf(text) : "";
    SysFreeString(text);
    return value;
}
#include "revision.hpp"
#include "terminal.hpp"
static bool paste(const string& text) {
    if (!validTarget(current.target, current.focus) || down(VK_MENU) || down(VK_CONTROL) || down(VK_LWIN) ||
        down(VK_RWIN))
        return false;
    if (!current.selection.empty() && selected() != current.selection)
        return false;
    // 原生编辑框直接替换当前选区，避免输入法重解释 Unicode 按键。
    wchar_t name[128]{};
    GetClassNameW(current.focus, name, 128);
    if (_wcsicmp(name, L"Edit") == 0 || _wcsnicmp(name, L"RichEdit", 8) == 0) {
        if (GetWindowLongPtrW(current.focus, GWL_STYLE) & ES_READONLY)
            return false;
        wstring input;
        for (wchar_t ch : wide(text)) {
            if (ch == 13)
                continue;
            if (ch == 10)
                input += wchar_t(13);
            input += ch;
        }
        if (!validTarget(current.target, current.focus))
            return false;
        return replaceEdit(input);
    }
    recent = {};
    auto route = terminal::destination(current.target);
    if (route == terminal::Route::Blocked) return false;
    if (route != terminal::Route::Other) return terminal::deliver(text,route);
    vector<INPUT> actions;
    for (auto ch : wide(text)) {
        if (ch == L'\r')
            continue;
        INPUT item{};
        item.type = INPUT_KEYBOARD;
        item.ki.wScan = ch;
        item.ki.dwFlags = KEYEVENTF_UNICODE;
        actions.push_back(item);
        item.ki.dwFlags |= KEYEVENTF_KEYUP;
        actions.push_back(item);
    }
    if (actions.empty() || actions.size() > 100000 || !validTarget(current.target, current.focus))
        return false;
    return SendInput(UINT(actions.size()), actions.data(), sizeof(INPUT)) == actions.size();
}
#include "annotations.hpp"
#include "recording_hud.hpp"
static LRESULT CALLBACK panelProc(HWND w, UINT msg, WPARAM wp, LPARAM lp) {
    if (w == hud && msg==WM_CAPTURECHANGED)
        barPosition.tracking=barPosition.moved=current.draggingScroll=false;
    if (w == hud && current.phase == Session::Recording) {
        RECT box{};
        GetClientRect(w,&box);
        InflateRect(&box,-12,-8);
        POINT p{GET_X_LPARAM(lp),GET_Y_LPARAM(lp)};
        if (msg==WM_SETCURSOR && LOWORD(lp)==HTCLIENT) {
            GetCursorPos(&p);
            ScreenToClient(w,&p);
            SetCursor(LoadCursorW(nullptr,canDragBar(box,p) ? IDC_SIZEALL : IDC_HAND));
            return TRUE;
        }
        static bool devicePressed;
        static int scenePressed = -1;
        if (msg==WM_LBUTTONDOWN) {
            devicePressed=false;
            scenePressed=-1;
            auto scene=sceneRect(box);
            auto track=captionTrack(box);
            if (PtInRect(&track,p)) {
                auto thumb=captionThumb(box);
                current.draggingScroll=true;
                current.wheel=0;
                current.thumbOffset=p.y>=thumb.top && p.y<thumb.bottom ? p.y-thumb.top : (thumb.bottom-thumb.top)/2;
                SetCapture(w);
                dragCaption(box,p.y);
            } else if (PtInRect(&scene,p)) scenePressed=current.id;
            else if (canDragBar(box,p)) {
                barPosition.offset=p;
                ClientToScreen(w,&p);
                barPosition.press=p;
                barPosition.tracking=true;
                barPosition.moved=false;
                SetCapture(w);
            } else devicePressed=true;
            return 0;
        }
        if (msg==WM_MOUSEMOVE && barPosition.tracking) {
            ClientToScreen(w,&p);
            moveRecordingBar(p);
            return 0;
        }
        if (msg==WM_MOUSEMOVE && current.draggingScroll) {
            dragCaption(box,p.y);
            return 0;
        }
        if (msg==WM_LBUTTONUP) {
            auto device=deviceRect(box), scene=sceneRect(box);
            if (current.draggingScroll || barPosition.tracking) endBarDrag(true);
            else if (scenePressed==current.id && PtInRect(&scene,p)) scenePopup(w,scene);
            else if (devicePressed && PtInRect(&device,p)) inputPopup(w,device);
            scenePressed=-1;
            devicePressed=false;
            return 0;
        }
        if (msg==WM_MOUSEWHEEL && captionLines>8) {
            recordingWheel(GET_WHEEL_DELTA_WPARAM(wp));
            return 0;
        }
    }
    if (w == hud && speaking) {
        if (msg == WM_LBUTTONUP) {
            paused = !paused.load();
            toast(paused ? "已暂停 · 单击继续" : "正在朗读 · 单击暂停 · 右键切换段落", 0);
            return 0;
        }
        if (msg == WM_RBUTTONUP) {
            auto m = CreatePopupMenu();
            AppendMenuW(m, MF_STRING, 1, L"上一段");
            AppendMenuW(m, MF_STRING, 2, L"下一段");
            AppendMenuW(m, MF_STRING, 3, L"停止朗读");
            POINT p;
            GetCursorPos(&p);
            int a = TrackPopupMenu(m, TPM_RETURNCMD | TPM_RIGHTBUTTON, p.x, p.y, 0, w, nullptr);
            DestroyMenu(m);
            if (a == 3)
                voco_tts_stop();
            else if (a) {
                jump = a == 1 ? -1 : 1;
                paused = false;
            }
            return 0;
        }
    }
    if (msg == WM_MOUSEACTIVATE)
        return MA_NOACTIVATE;
    if (msg == WM_NCHITTEST && w != hud)
        return HTCAPTION;
    if (msg == WM_TIMER) {
        KillTimer(w, wp);
        ShowWindow(w, SW_HIDE);
        return 0;
    }
    if (notes.count(w)) {
        if (msg == WM_NCRBUTTONUP) {
            noteMenu(w, {GET_X_LPARAM(lp), GET_Y_LPARAM(lp)});
            return 0;
        }
        if (msg == WM_NCLBUTTONDBLCLK) {
            editNote(w, false, {GET_X_LPARAM(lp), GET_Y_LPARAM(lp)});
            return 0;
        }
        if (msg == WM_WINDOWPOSCHANGED)
            updateArrow(w);
    }
    if (msg == WM_PAINT) {
        PAINTSTRUCT ps;
        auto dc = BeginPaint(w, &ps);
        RECT r;
        GetClientRect(w, &r);
        if (notes.count(w)) {
            drawNote(dc, r, windowText(w), notes.at(w).color, uiFont);
            EndPaint(w, &ps);
            return 0;
        }
        auto brush = CreateSolidBrush(RGB(26, 27, 30));
        FillRect(dc, &r, brush);
        DeleteObject(brush);
        SetBkMode(dc, TRANSPARENT);
        SetTextColor(dc, w == hud ? RGB(250, 250, 250) : RGB(31, 31, 31));
        auto old = SelectObject(dc, uiFont);
        wstring s(GetWindowTextLengthW(w) + 1, 0);
        GetWindowTextW(w, s.data(), int(s.size()));
        InflateRect(&r, -12, -8);
        if (w == hud && current.phase == Session::Recording)
            recordingText(dc, r, true);
        else
            DrawTextW(dc, s.c_str(), -1, &r,
                  DT_NOPREFIX | (w == hud ? DT_SINGLELINE | DT_CENTER | DT_VCENTER | DT_END_ELLIPSIS
                                          : DT_WORDBREAK | DT_EDITCONTROL));
        SelectObject(dc, old);
        EndPaint(w, &ps);
        return 0;
    }
    return DefWindowProcW(w, msg, wp, lp);
}
static HWND panel() {
    return CreateWindowExW(WS_EX_NOACTIVATE | WS_EX_TOOLWINDOW | WS_EX_TOPMOST, L"Voco.Float", L"", WS_POPUP,
                           0, 0, 1, 1, nullptr, nullptr, GetModuleHandleW(nullptr), nullptr);
}
static void displayPanel(HWND w, const string& text, POINT at) {
    if (!w)
        return;
    auto value = wide(text);
    SetWindowTextW(w, value.c_str());
    bool recording = w == hud && current.phase == Session::Recording;
    if (recording) at=recordingOrigin(at);
    MONITORINFO mi{sizeof(mi)};
    GetMonitorInfoW(MonitorFromPoint(at, MONITOR_DEFAULTTONEAREST), &mi);
    auto a = mi.rcWork;
    RECT rect{0, 0, 340, 0};
    HDC dc = GetDC(w);
    auto old = SelectObject(dc, uiFont);
    DrawTextW(dc, value.c_str(), -1, &rect,
              DT_CALCRECT | DT_NOPREFIX | (w == hud ? DT_SINGLELINE : DT_WORDBREAK));
    LONG recordingWidth = min(460L, a.right - a.left);
    int extra = recording ? recordingText(dc, {12,8,recordingWidth-12,36}, false) : 0;
    SelectObject(dc, old);
    ReleaseDC(w, dc);
    auto width = recording ? recordingWidth : clamp(rect.right + 38, 132L, min(580L, a.right - a.left));
    auto height = w == hud ? 44L+extra : clamp(rect.bottom + 20, 42L, min(500L, a.bottom - a.top));
    int x = w == hud ? (a.left + a.right - width) / 2 : clamp(at.x, a.left, a.right - width);
    int y = w == hud ? a.bottom - height - 68 : clamp(at.y, a.top, a.bottom - height);
    if (recording) {
        POINT top=fitRecording(at,a,width,height);
        x=top.x;
        y=top.y;
    }
    SetWindowRgn(w, CreateRoundRectRgn(0, 0, width + 1, height + 1, 18, 18), FALSE);
    SetWindowPos(w, HWND_TOPMOST, x, y, width, height, SWP_SHOWWINDOW | SWP_NOACTIVATE);
    InvalidateRect(w, nullptr, FALSE);
}
static void toast(const string& msg, int ms) {
    if (!hud)
        return;
    POINT at;
    GetCursorPos(&at);
    displayPanel(hud, msg, at);
    KillTimer(hud, 1);
    if (ms)
        SetTimer(hud, 1, ms, nullptr);
}
static void annotate(const string& text) {
    HWND w = panel();
    if (!w)
        return;
    notes.emplace(w, Note{current.point, current.markWindow});
    displayPanel(w, text, {current.point.x + 32, current.point.y + 26});
    updateArrow(w);
}
static int menuChoice(HMENU menu) {
    POINT pt;
    GetCursorPos(&pt);
    SetForegroundWindow(mainWindow);
    int choice = TrackPopupMenu(menu, TPM_RETURNCMD | TPM_RIGHTBUTTON, pt.x, pt.y, 0, mainWindow, nullptr);
    DestroyMenu(menu);
    PostMessageW(mainWindow, WM_NULL, 0, 0);
    return choice;
}
#include "shelf.hpp"
static void trayMenu() {
    auto menu = CreatePopupMenu();
    AppendMenuW(menu, MF_STRING, 1, L"打开 Voco 设置");
    AppendMenuW(menu, MF_STRING, 2, cfg.enabled ? L"暂停语音输入和标注" : L"恢复语音输入和标注");
    auto inputs = inputDevices();
    AppendMenuW(menu, MF_POPUP, UINT_PTR(inputMenu(inputs)), L"麦克风");
    AppendMenuW(menu, MF_STRING, 3, L"收纳篮");
    AppendMenuW(menu, lastFinal.empty() ? MF_GRAYED : MF_STRING, 4, L"复制上一句");
    AppendMenuW(menu, MF_SEPARATOR, 0, nullptr);
    if (updates::state.phase == updates::Ready)
        AppendMenuW(menu, MF_STRING, 6, L"重启并更新");
    AppendMenuW(menu, MF_STRING, 5, L"退出 Voco");
    auto command = menuChoice(menu);
    selectInput(inputs, command);
    switch (command) {
    case 1:
        voco_show_main_window();
        break;
    case 2:
        emit(VOCO_EV_TOGGLE_ENABLED);
        break;
    case 3:
        showShelf();
        break;
    case 4:
        voco_clipboard_set(lastFinal.c_str());
        break;
    case 6:
        updates::command(5);
        break;
    case 5:
        voco_request_quit();
        break;
    }
}
static void installTray() {
    tray.hWnd = mainWindow;
    tray.uID = 1;
    tray.uFlags = NIF_ICON | NIF_TIP | NIF_MESSAGE;
    tray.uCallbackMessage = trayMessage;
    if (!tray.hIcon)
        tray.hIcon = LoadIconW(nullptr, IDI_APPLICATION);
    wcscpy_s(tray.szTip, L"Voco · 语音输入");
    trayVisible = Shell_NotifyIconW(NIM_ADD, &tray) != FALSE;
}
static bool appPaused(const string& bundle) {
    if (bundle.empty() || !cfg.writing.contains("rules")) return false;
    for (const auto& r:cfg.writing["rules"])
        if (r.contains("kind") && r["kind"]==1 && r.contains("paused") && r["paused"]==true &&
            !_wcsicmp(wide(field(r,"value")).c_str(),wide(bundle).c_str())) return true;
    return false;
}
static void beginRecording(bool mark, bool locked, bool rewrite = false, bool translation = false) {
    if (!cfg.enabled || current.phase != Session::Idle)
        return;
    if (cfg.localOnly && (rewrite || translation)) { toast("仅本机处理，未调用文本服务"); return; }
    Session start;
    start.id = ++generation;
    start.target = GetForegroundWindow();
    start.focus = focusOf(start.target);
    start.bundle = utf(executable(start.target).filename());
    if (appPaused(start.bundle)) return;
    if (rewrite) {
        start.selection = selected();
        if (start.selection.empty()) {
            toast("请先选中要改写的文字");
            return;
        }
    }
    start.mark = mark;
    start.locked = locked;
    start.collect = cfg.collect && !mark && !rewrite;
    start.translation = translation;
    bindAppRule(start);
    voco_tts_stop();
    retryPath.clear();
    if (!startMic()) {
        if (!micUID.empty()) {
            toast("所选麦克风不可用，请在托盘菜单重新选择");
            return;
        }
        micError = true;
        toast("无法录音，请检查麦克风和系统隐私设置");
        return;
    }
    micError = false;
    start.phase = Session::Recording;
    start.began = GetTickCount64();
    voco_context_clear();
    current = move(start);

    current.recordingTitle = mark ? "正在标注 · 再按一次定位"
          : rewrite     ? "说出改写要求 · 再按一次结束"
          : translation ? "翻译输入 · 再按一次结束"
                        : "正在听写 · Esc 取消";
    toast(current.recordingTitle, 0);
}
static void translateSelection() {
    if (cfg.localOnly) { toast("仅本机处理，未翻译"); return; }
    if (current.phase != Session::Idle)
        return;
    Session s;
    s.target = GetForegroundWindow();
    s.focus = focusOf(s.target);
    s.bundle = utf(executable(s.target).filename());
    s.selection = selected();
    if (s.selection.empty()) {
        toast("请在支持读取选区的应用中选中文字");
        return;
    }
    s.translation = true;
    s.preview = true;
    bindAppRule(s);
    s.phase = Session::Waiting;
    s.id = ++generation;
    s.began = GetTickCount64();
    s.deadline = s.began + 45000;
    voco_tts_stop();
    current = move(s);
    toast("正在翻译选文…", 0);
    emit(VOCO_EV_RENDER, current.selection, renderInstruction(), current.id);
}
static void previewTranslation(const string& text) {
    current.deadline = 0;
    auto msg = wide(text + "\n\n选择“是”替换原选文，选择“否”复制译文。");
    int action =
        MessageBoxW(nullptr, msg.c_str(), L"Voco · 译文预览", MB_YESNOCANCEL | MB_DEFBUTTON2 | MB_TOPMOST);
    ShowWindow(hud, SW_HIDE);
    if (action == IDNO)
        voco_clipboard_set(text.c_str());
    if (action == IDYES && !paste(text)) {
        if (MessageBoxW(nullptr, L"原选区已变化或无法核验。复制译文？", L"Voco", MB_OKCANCEL | MB_TOPMOST) ==
            IDOK)
            voco_clipboard_set(text.c_str());
    }
    current = {};
}
#include "mark_shot.hpp"
static bool locateMark() {
    if (!GetCursorPos(&current.point)) return false;
    current.markWindow = shotWindowAt(current.point);
    return true;
}
#include "modifier_keys.hpp"
#include "modifier_input.hpp"
struct Gesture {
    bool mouse = false, left = false, tab = false, esc = false;
    bool hold = false, drag = false;
    POINT anchor{};
    ULONGLONG leftAt = 0;
};
static Gesture gesture;
static void writingHotkeys() {
    if (!mainWindow)
        return;
    const char* names[] = {"edit", "voice", "paste", "selection"};
    const char keys[] = "ETVY";
    for (int i = 0; i < 4; i++) {
        UnregisterHotKey(mainWindow, 43 + i);
        if (cfg.writing.contains(names[i]) && cfg.writing[names[i]] == true &&
            !RegisterHotKey(mainWindow, 43 + i, MOD_CONTROL | MOD_ALT | MOD_NOREPEAT, keys[i]))
            toast(string("快捷键已被占用  Ctrl + Alt + ") + keys[i]);
    }
}
static void tick() {
    // 非激活浮窗在指针越界时收不到部分鼠标消息。
    if (barPosition.tracking || current.draggingScroll) {
        if (current.phase!=Session::Recording || !down(VK_LBUTTON))
            endBarDrag(current.phase==Session::Recording);
        else if (barPosition.tracking) {
            POINT cursor{};
            if (GetCursorPos(&cursor)) moveRecordingBar(cursor);
        }
    }
    audioTick();
    previewAudio();
    ULONGLONG now = GetTickCount64();
    terminal::restore(now);
    updates::tick(now);
    observeEdit(now);
    if (current.deadline && now >= current.deadline) {
        if (current.phase == Session::Ready) {
            current = Session{};
            ShowWindow(hud, SW_HIDE);
        } else
            fail("请求超时，请重试");
    }
    if (choosingInput) {
        gesture.esc = down(VK_ESCAPE);
        return;
    }
    if (capturingKey || editor) {
        modifiers.interrupt();
        gesture = {};
        return;
    }
    Gesture& g = gesture;
    bool mouse = down(cfg.mouse == 0   ? VK_XBUTTON1
                      : cfg.mouse == 1 ? VK_MBUTTON
                                       : 0);
    bool left = down(VK_LBUTTON), tab = current.phase != Session::Idle && down(VK_TAB),
         esc = (speaking || current.phase != Session::Idle) && down(VK_ESCAPE);
    POINT pos{};
    GetCursorPos(&pos);
    shelfTick(pos, now, left, shelf.open && down(VK_ESCAPE));
    if (barPosition.tracking || current.draggingScroll || shelf.hit >= 0 || shelf.busy || WindowFromPoint(pos) == shelf.window ||
        notes.count(WindowFromPoint(pos)) || WindowFromPoint(pos) == hud) {
        left = false;
        g.leftAt = now;
    }
    if (esc && !g.esc && speaking)
        voco_tts_stop();
    if (cfg.enabled) {
        modifiers.tick(now);
        if (esc && !g.esc && current.phase != Session::Idle)
            cancel();
        else if (tab && !g.tab && !current.mark && current.phase != Session::Idle) {
            if (current.phase == Session::Ready) {
                emit(VOCO_EV_SHELF_ADD, lastFinal);
                current = Session{};
            } else {
                discardCheckpoint();
                current.collect = true;
                current.selection.clear();
                if (current.phase == Session::Recording)
                    submit();
                else
                    toast("本句将存入收纳篮", 0);
            }
        } else if (current.phase == Session::Ready) {
            if (!left && g.left) {
                current.target = GetForegroundWindow();
                current.focus = focusOf(current.target);
                if (paste(lastFinal))
                    ShowWindow(hud, SW_HIDE);
                else
                    toast("未能输入，请从最近输入复制");
                current = Session{};
            }
        }
        if (mouse && !g.mouse && current.phase == Session::Idle)
            beginRecording(false, false);
        if (!mouse && g.mouse && current.phase == Session::Recording && !current.locked)
            submit();
        if (left && !g.left) {
            g.leftAt = now;
            g.anchor = pos;
            g.drag = false;
        }
        if (left && (abs(pos.x - g.anchor.x) > 6 || abs(pos.y - g.anchor.y) > 6))
            g.drag = true;
        if (cfg.hold && left && !g.drag && !g.hold && now - g.leftAt >= UINT(cfg.hold) &&
            current.phase == Session::Idle) {
            g.hold = true;
            beginRecording(false, false);
        }
        if (!left && g.hold) {
            g.hold = false;
            if (current.phase == Session::Recording && !current.locked)
                submit();
        }
    }
    g.mouse = mouse;
    g.left = left;
    g.tab = tab;
    g.esc = esc;
}
static LRESULT CALLBACK handleWindow(HWND w, UINT msg, WPARAM wp, LPARAM lp, UINT_PTR, DWORD_PTR) {
    if (msg == pickInputMessage) {
        auto inputs = inputDevices();
        selectInput(inputs, menuChoice(inputMenu(inputs)));
        return 0;
    }
    if (msg == WM_INPUT)
        modifierInput(lp);
    if ((msg == WM_KEYDOWN || msg == WM_SYSKEYDOWN) && captureKey(wp, lp))
        return 0;
    if (msg == WM_KILLFOCUS && capturingKey)
        emit(VOCO_EV_READ_KEY);
    if (msg == WM_CLOSE && trayVisible && !quit) {
        voco_hide_main_window();
        return 0;
    }
    if (msg == WM_HOTKEY && (editor || capturingKey))
        return 0;
    if (msg == WM_TIMER && wp == 8652) {
        tick();
        return 0;
    }
    if (msg == taskbarCreated) {
        installTray();
        return 0;
    }
    if (msg == trayMessage) {
        if (lp == WM_LBUTTONUP)
            voco_show_main_window();
        if (lp == WM_RBUTTONUP)
            trayMenu();
        return 0;
    }
    if (msg == WM_HOTKEY && wp == shelfKeyId) {
        modifiers.interrupt();
        if (!shelf.busy && shelf.hit < 0) {
            if (shelf.open) closeShelf(); else showShelf();
        }
        return 0;
    }
    if (msg == WM_HOTKEY && wp >= 42 && wp <= 46) {
        modifiers.interrupt();
        if (wp == 42)
            readHotkey();
        if (!cfg.enabled)
            return 0;
        if (wp == 43 || wp == 44) {
            if (current.phase == Session::Recording && current.locked)
                submit();
            else
                beginRecording(false, true, wp == 43, wp == 44);
        }
        if (wp == 46)
            translateSelection();
        if (wp == 45 && !lastFinal.empty() && current.phase == Session::Idle) {
            current.target = GetForegroundWindow();
            current.focus = focusOf(current.target);
            current.phase = Session::Ready;
            current.deadline = GetTickCount64() + 15000;
            toast("点击输入框粘贴上一句", 0);
        }
        return 0;
    }
    return DefSubclassProc(w, msg, wp, lp);
}
static void initDesktop() {
    instanceLock = CreateMutexW(nullptr, FALSE, L"Local\\ai.qiaomu.voco");
    if (instanceLock && GetLastError() == ERROR_ALREADY_EXISTS) {
        HWND other = nullptr;
        while ((other = FindWindowExW(nullptr, other, nullptr, L"Voco"))) {
            if (other != mainWindow && executable(other) == executable()) {
                ShowWindowAsync(other, SW_RESTORE);
                SetForegroundWindow(other);
                break;
            }
        }
        quit = true;
        return;
    }
    WNDCLASSW wc{};
    wc.style = CS_DBLCLKS;
    wc.lpfnWndProc = panelProc;
    wc.lpszClassName = L"Voco.Float";
    wc.hInstance = GetModuleHandleW(nullptr);
    wc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
    RegisterClassW(&wc);
    uiFont = CreateFontW(-18, 0, 0, 0, FW_MEDIUM, 0, 0, 0, DEFAULT_CHARSET, 0, 0, CLEARTYPE_QUALITY, 0,
                         L"Microsoft YaHei UI");
    hud = panel();
    initShelf();
    taskbarCreated = RegisterWindowMessageW(L"TaskbarCreated");
    SetWindowSubclass(mainWindow, handleWindow, 1, 0);
    if (!registerModifiers(mainWindow))
        toast("无法监听修饰键，请重新启动 Voco");
    installTray();
    updates::init();
    SetTimer(mainWindow, 8652, 16, nullptr);
    if (wcsstr(GetCommandLineW(), L" --tray"))
        voco_hide_main_window();
}
static void shutdownDesktop() {
    endMic();
    if (mainWindow) {
        registerModifiers(nullptr);
        KillTimer(mainWindow, 8652);
        for (int i = 42; i <= shelfKeyId; i++)
            UnregisterHotKey(mainWindow, i);
        RemoveWindowSubclass(mainWindow, handleWindow, 1);
    }
    if (trayVisible)
        Shell_NotifyIconW(NIM_DELETE, &tray);
    if (appIcon)
        DestroyIcon(appIcon);
    clearNotes();
    if (shelf.window)
        DestroyWindow(shelf.window);
    if (hud)
        DestroyWindow(hud);
    if (uiFont)
        DeleteObject(uiFont);
    if (instanceLock)
        CloseHandle(instanceLock);
}
