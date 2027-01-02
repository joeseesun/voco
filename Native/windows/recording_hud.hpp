// [INPUT]: 读取当前会话、WinMM 端点和窗口客户区。
// [OUTPUT]: 顶栏折叠。自动长至八行，主动收起后显示三行。回看时显示回到最新。
// [POS]: 仅录音阶段由 desktop.hpp 转发窗口消息。正文不进入窗口标题。
// [PROTOCOL]: Update this header on change, then check AGENTS.md
static int captionLines;
static bool choosingInput;
static RECT deviceRect(RECT box) {
    return {box.right-193,box.top,box.right,box.top+28};
}
static RECT expandRect(RECT box) {
    return {box.right-249,box.top,box.right-193,box.top+28};
}
static RECT followRect(RECT box) {
    auto fold = expandRect(box);
    return {fold.left-92,box.top,fold.left,fold.bottom};
}
static void followCaption(int count) {
    captionLines = count;
    int bottom = max(0,count-(current.collapsed ? 3 : 8));
    if (current.collapsed || current.firstLine >= bottom) current.reviewing = false;
    if (!current.reviewing) current.firstLine = bottom;
}
static bool hudHit(RECT box, POINT point) {
    auto device = deviceRect(box), expand = expandRect(box), follow = followRect(box);
    return (current.reviewing && PtInRect(&follow,point)) || PtInRect(&device,point) || (captionLines>3 && PtInRect(&expand,point)) ||
           (!current.collapsed && captionLines>8 && point.y >= device.bottom && PtInRect(&box,point));
}
// ==== HTTRANSPARENT 只保证同线程穿透。跨应用时按命中区域切换分层窗口样式 ====
static void refreshRecordingHit() {
    if (!hud) return;
    bool pass = false;
    if (current.phase == Session::Recording && !choosingInput) {
        POINT point{};
        RECT box{};
        GetCursorPos(&point);
        ScreenToClient(hud,&point);
        GetClientRect(hud,&box);
        InflateRect(&box,-12,-8);
        pass = !hudHit(box,point);
    }
    auto style = GetWindowLongPtrW(hud,GWL_EXSTYLE);
    if (pass == bool(style & WS_EX_TRANSPARENT)) return;
    LONG_PTR bits = WS_EX_LAYERED | WS_EX_TRANSPARENT;
    SetWindowLongPtrW(hud,GWL_EXSTYLE,pass ? style|bits : style&~bits);
    if (pass) SetLayeredWindowAttributes(hud,0,255,LWA_ALPHA);
}
static void inputPopup(HWND window, RECT device) {
    if (choosingInput || warming) return;
    int id = current.id;
    auto inputs = inputDevices();
    HMENU menu = inputMenu(inputs);
    POINT at{device.left, device.bottom};
    ClientToScreen(window,&at);
    choosingInput = true;
    UINT command = TrackPopupMenu(menu,TPM_RETURNCMD|TPM_NONOTIFY,at.x,at.y,0,window,nullptr);
    DestroyMenu(menu);
    choosingInput = false;
    if (command == inputBase)
        switchRecordingInput({WAVE_MAPPER,"",""},id);
    else if (command > inputBase && command-inputBase <= inputs.size())
        switchRecordingInput(inputs[command-inputBase-1],id);
}
static void recordingClick(HWND window, RECT box, POINT point) {
    auto device = deviceRect(box), expand = expandRect(box), follow = followRect(box);
    if (PtInRect(&device,point)) { inputPopup(window,device); return; }
    if (captionLines>3 && PtInRect(&expand,point))
        current.collapsed = !current.collapsed;
    else if (!current.reviewing || !PtInRect(&follow,point)) return;
    current.reviewing = false;
    current.wheel = 0;
    toast(current.recordingTitle,0);
}
static void recordingWheel(int amount) {
    current.wheel += amount;
    int lines = current.wheel / WHEEL_DELTA;
    current.wheel %= WHEEL_DELTA;
    if (!lines) return;
    current.reviewing = true;
    current.firstLine = max(0,current.firstLine-lines*2);
    followCaption(captionLines);
    if (hud) InvalidateRect(hud,nullptr,FALSE);
}
static int recordingText(HDC dc, RECT box, bool paint) {
    TEXTMETRICW metrics{};
    GetTextMetricsW(dc, &metrics);
    int line = max(1,int(metrics.tmHeight));
    auto device = deviceRect(box), expand = expandRect(box);
    auto body = livePreview ? wide(current.caption) : wstring{};
    RECT rect{box.left,device.bottom+5,box.right,device.bottom+5};
    int flags = DT_NOPREFIX | DT_WORDBREAK | DT_EDITCONTROL;
    int total = body.empty() ? 0 : DrawTextW(dc,body.c_str(),-1,&rect,flags|DT_CALCRECT);
    followCaption((total+line-1)/line);
    int height = min(total,(current.collapsed ? 3 : 8)*line);
    if (paint) {
        UINT label = DT_SINGLELINE | DT_VCENTER | DT_END_ELLIPSIS | DT_NOPREFIX;
        RECT title{box.left,box.top,captionLines>3 ? expand.left : device.left,device.bottom};
        if (current.reviewing) title.right = followRect(box).left;
        auto message = warming ? L"正在切换…" : current.inputErrorUntil ? L"未切换 · 继续录音"
                     : wide(current.recordingTitle.substr(0,captionLines>3 ? current.recordingTitle.find(" · ") : string::npos));
        DrawTextW(dc,message.c_str(),-1,&title,label);
        SetTextColor(dc,RGB(198,198,202));
        if (captionLines>3) {
            auto pen = CreatePen(PS_SOLID,2,GetTextColor(dc));
            auto previous = SelectObject(dc,pen);
            LONG x = (expand.left+expand.right)/2, sign = current.collapsed ? 1 : -1;
            for (LONG y : {expand.top+11,expand.top+17}) {
                POINT arrow[] = {{x-5,y-sign*2},{x,y+sign*2},{x+5,y-sign*2}};
                Polyline(dc,arrow,3);
            }
            SelectObject(dc,previous);
            DeleteObject(pen);
            if (current.reviewing) {
                auto follow = followRect(box);
                DrawTextW(dc,L"回到最新 ↓",-1,&follow,label|DT_CENTER);
            }
        }
        DrawTextW(dc,L"⌄",-1,&device,label|DT_RIGHT);
        device.right -= 21;
        DrawTextW(dc,wide(activeMic).c_str(),-1,&device,label|DT_RIGHT);
        rect.right = box.right;
        IntersectClipRect(dc,rect.left,rect.top,rect.right,rect.top+height);
        OffsetRect(&rect,0,-current.firstLine*line);
        SetTextColor(dc,RGB(250,250,250));
        DrawTextW(dc,body.c_str(),-1,&rect,flags);
    }
    return height ? height+6 : 0;
}
