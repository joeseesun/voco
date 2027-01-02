// [INPUT]: 读取当前会话、WinMM 端点和窗口客户区。
// [OUTPUT]: 超过八行后自动跟随。滚轮和拖动共用首行位置。
// [POS]: 仅录音阶段由 desktop.hpp 转发窗口消息。正文不进入窗口标题。
// [PROTOCOL]: Update this header on change, then check AGENTS.md
static int captionLines;
static bool choosingInput;
static RECT deviceRect(RECT box) {
    return {box.right-193,box.top,box.right,box.top+28};
}
static void followCaption(int count) {
    captionLines = count;
    int bottom = max(0,count-8);
    if (current.firstLine>=bottom) current.reviewing = false;
    if (!current.reviewing) current.firstLine = bottom;
}
static RECT captionTrack(RECT box) {
    if (captionLines<=8) return {};
    return {box.right-3,box.top+33,box.right+10,box.bottom};
}
static RECT captionThumb(RECT box) {
    auto track = captionTrack(box);
    LONG height = track.bottom-track.top;
    if (height<=0) return {};
    LONG size = min(height,max(22L,height*8/captionLines));
    LONG top = track.top+MulDiv(current.firstLine,height-size,captionLines-8);
    return {track.left+5,top,track.left+9,top+size};
}
static bool hudHit(RECT box, POINT point) {
    auto device = deviceRect(box), track = captionTrack(box);
    return PtInRect(&device,point) || PtInRect(&track,point) ||
           (captionLines>8 && point.y>=device.bottom && PtInRect(&box,point));
}
static void dragCaption(RECT box, LONG y) {
    auto track = captionTrack(box), thumb = captionThumb(box);
    LONG travel = track.bottom-track.top-(thumb.bottom-thumb.top);
    if (travel<=0) return;
    LONG offset = clamp(y-track.top-current.thumbOffset,0L,travel);
    current.firstLine = MulDiv(offset,captionLines-8,travel);
    current.reviewing = true;
    followCaption(captionLines);
    if (hud) InvalidateRect(hud,nullptr,FALSE);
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
        pass = !current.draggingScroll && !hudHit(box,point);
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
    auto device = deviceRect(box);
    auto body = livePreview ? wide(current.caption) : wstring{};
    RECT rect{box.left,device.bottom+5,box.right,device.bottom+5};
    int flags = DT_NOPREFIX | DT_WORDBREAK | DT_EDITCONTROL;
    int total = body.empty() ? 0 : DrawTextW(dc,body.c_str(),-1,&rect,flags|DT_CALCRECT);
    followCaption((total+line-1)/line);
    int height = min(total,8*line);
    if (paint) {
        UINT label = DT_SINGLELINE | DT_VCENTER | DT_END_ELLIPSIS | DT_NOPREFIX;
        RECT title{box.left,box.top,device.left,device.bottom};
        auto message = warming ? L"正在切换…" : current.inputErrorUntil ? L"未切换 · 继续录音" : wide(current.recordingTitle);
        DrawTextW(dc,message.c_str(),-1,&title,label);
        SetTextColor(dc,RGB(198,198,202));
        if (captionLines>8) {
            RECT thumb = captionThumb(box);
            auto brush = CreateSolidBrush(current.reviewing ? RGB(176,176,180) : RGB(112,112,116));
            FillRect(dc,&thumb,brush);
            DeleteObject(brush);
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
