// [INPUT]: 读取当前会话、WinMM 端点和窗口客户区。
// [OUTPUT]: 分开录音条拖动、切麦与滑块。松手后保存位置。超过八行后自动跟随。滚轮和拖动共用首行位置。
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
static bool canDragBar(RECT box, POINT point) {
    auto device = deviceRect(box), track = captionTrack(box);
    return !PtInRect(&device,point) && !PtInRect(&track,point);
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
// ==== 单次听写共用左上角。屏幕移除后回到当前屏幕 ====
struct RecordingPosition {
    int session = -1;
    POINT top{}, press{}, offset{};
    bool tracking = false, moved = false;
};
static RecordingPosition barPosition;
static constexpr wchar_t recordingKey[] = L"Software\\Qiaomu\\Voco";
static POINT fitRecording(POINT top, RECT area, LONG width, LONG height) {
    return {clamp(top.x,area.left,max(area.left,area.right-width)),
            clamp(top.y,area.top,max(area.top,area.bottom-height))};
}
static POINT recordingOrigin(POINT at) {
    auto& bar = barPosition;
    if (bar.session!=current.id) {
        bar = {};
        bar.session=current.id;
        DWORD size=sizeof(POINT);
        if (RegGetValueW(HKEY_CURRENT_USER,recordingKey,L"RecordingTop",RRF_RT_REG_BINARY,
                         nullptr,&bar.top,&size)!=ERROR_SUCCESS || size!=sizeof(POINT))
            bar.session=-1;
    }
    if (bar.session<0 || !MonitorFromPoint(bar.top,MONITOR_DEFAULTTONULL)) {
        MONITORINFO mi{sizeof(mi)};
        GetMonitorInfoW(MonitorFromPoint(at,MONITOR_DEFAULTTONEAREST),&mi);
        auto a=mi.rcWork;
        bar.session=current.id;
        bar.top={max(a.left,(a.left+a.right-460)/2),max(a.top,a.bottom-390)};
    }
    return bar.top;
}
static void moveRecordingBar(POINT point) {
    auto& bar=barPosition;
    if (!bar.tracking || bar.session!=current.id) return;
    if (!bar.moved && abs(point.x-bar.press.x)<3 && abs(point.y-bar.press.y)<3) return;
    RECT frame{};
    MONITORINFO mi{sizeof(mi)};
    if (!GetWindowRect(hud,&frame) || !GetMonitorInfoW(MonitorFromPoint(point,MONITOR_DEFAULTTONEAREST),&mi)) return;
    bar.moved=true;
    bar.top=fitRecording({point.x-bar.offset.x,point.y-bar.offset.y},mi.rcWork,
                         frame.right-frame.left,frame.bottom-frame.top);
    if (bar.top.x!=frame.left || bar.top.y!=frame.top)
        SetWindowPos(hud,nullptr,bar.top.x,bar.top.y,0,0,SWP_NOACTIVATE|SWP_NOSIZE|SWP_NOZORDER);
}
static void endBarDrag(bool save) {
    auto& bar=barPosition;
    if (save && bar.tracking && bar.moved && bar.session==current.id)
        RegSetKeyValueW(HKEY_CURRENT_USER,recordingKey,L"RecordingTop",REG_BINARY,&bar.top,sizeof(POINT));
    bar.tracking=bar.moved=current.draggingScroll=false;
    if (hud && GetCapture()==hud) ReleaseCapture();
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
