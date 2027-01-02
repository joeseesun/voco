// [INPUT]: 读取当前会话、WinMM 端点和窗口客户区。
// [OUTPUT]: 保留回看原文，绘制已判断的词对。显示实时收音故障。录音条只绑定起录应用的场景。菜单回执核对录音编号。分开录音条拖动、切麦与滑块。松手后保存位置。超过八行后自动跟随。滚轮和拖动共用首行位置。
// [POS]: 仅录音阶段由 desktop.hpp 转发窗口消息。正文不进入窗口标题。
// [PROTOCOL]: Update this header on change, then check AGENTS.md
static int captionLines;
static bool choosingInput;
static bool hasScene() {
    return current.phase==Session::Recording && !current.mark && !current.collect && !current.translation &&
           current.selection.empty() && !current.bundle.empty();
}
static RECT sceneRect(RECT box) {
    if (!hasScene()) return {};
    return {box.right-240,box.top,box.right-148,box.top+28};
}
static RECT deviceRect(RECT box) {
    return {box.right-(hasScene() ? 144 : 193),box.top,box.right,box.top+28};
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
    auto scene=sceneRect(box);
    return !PtInRect(&scene,point) && !PtInRect(&device,point) && !PtInRect(&track,point);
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
static void chooseScene(int id,int index) {
    if (!hasScene() || id!=current.id || index<0 || index>3 || current.scene==index) return;
    current.scene=index;
    auto app=fs::path(wide(current.bundle));
    auto path=executable(current.target);
    if (path.filename()==app) cacheRuleIcon(path);
    emit(VOCO_EV_SCENE,current.bundle,utf(app.stem().wstring()),index);
    if (hud) InvalidateRect(hud,nullptr,FALSE);
}
static void scenePopup(HWND window,RECT rect) {
    if (choosingInput || !hasScene()) return;
    int id=current.id;
    HMENU menu=CreatePopupMenu();
    if (!menu) return;
    auto title=fs::path(wide(current.bundle)).stem().wstring()+L" · 记住这次选择";
    AppendMenuW(menu,MF_STRING|MF_GRAYED,0,title.c_str());
    const wchar_t* choices[]={L"自动判断",L"聊天　短句省略句号",L"文档　保留句末标点",L"代码　跳过自动精校"};
    for (int i=0;i<4;++i) AppendMenuW(menu,MF_STRING|(i==current.scene ? MF_CHECKED : 0),i+1,choices[i]);
    POINT at{rect.left,rect.bottom};
    ClientToScreen(window,&at);
    choosingInput=true;
    int cmd=TrackPopupMenu(menu,TPM_RETURNCMD|TPM_NONOTIFY,at.x,at.y,0,window,nullptr);
    DestroyMenu(menu);
    choosingInput=false;
    if (cmd) chooseScene(id,cmd-1);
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
    auto body = livePreview ? wide(current.displayCaption.empty() || current.caption.empty() ? current.caption : current.displayCaption) : wstring{};
    RECT rect{box.left,device.bottom+5,box.right,device.bottom+5};
    int flags = DT_NOPREFIX | DT_WORDBREAK | DT_EDITCONTROL;
    int total = body.empty() ? 0 : DrawTextW(dc,body.c_str(),-1,&rect,flags|DT_CALCRECT);
    followCaption((total+line-1)/line);
    int height = min(total,8*line);
    if (paint) {
        UINT label = DT_SINGLELINE | DT_VCENTER | DT_END_ELLIPSIS | DT_NOPREFIX;
        RECT scene=sceneRect(box);
        RECT title{box.left,box.top,hasScene() ? scene.left-3 : device.left,device.bottom};
        if (hasScene()) {
            HBRUSH bg=CreateSolidBrush(RGB(57,57,60));
            auto old=SelectObject(dc,bg);
            auto pen=SelectObject(dc,GetStockObject(NULL_PEN));
            RoundRect(dc,scene.left,scene.top,scene.right,scene.bottom,12,12);
            SelectObject(dc,pen);
            SelectObject(dc,old);
            DeleteObject(bg);
            const wchar_t* names[]={L"自动",L"聊天",L"文档",L"代码"};
            DrawTextW(dc,names[current.scene],-1,&scene,label|DT_CENTER);
            LONG x=scene.left+15, y=scene.top+14;
            auto stroke=CreatePen(PS_SOLID,1,GetTextColor(dc));
            pen=SelectObject(dc,stroke);
            old=SelectObject(dc,GetStockObject(NULL_BRUSH));
            if (current.scene==0) {
                for (LONG i=-1;i<=1;i++) {
                    MoveToEx(dc,x-6,y+i*5,nullptr); LineTo(dc,x+7,y+i*5);
                    LONG knob=x+(i ? -2 : 2);
                    Ellipse(dc,knob-2,y+i*5-2,knob+3,y+i*5+3);
                }
            } else if (current.scene==1) {
                RoundRect(dc,x-7,y-6,x+8,y+5,5,5);
                MoveToEx(dc,x-4,y+4,nullptr); LineTo(dc,x-4,y+8); LineTo(dc,x,y+4);
            } else if (current.scene==2) {
                Rectangle(dc,x-5,y-7,x+6,y+8);
                for (LONG i=-1;i<=1;i++) { MoveToEx(dc,x-3,y+i*3,nullptr); LineTo(dc,x+3,y+i*3); }
            } else {
                for (LONG i : {-1,1}) {
                    POINT arm[]={{x+i*4,y-4},{x+i*8,y},{x+i*4,y+4}};
                    Polyline(dc,arm,3);
                }
                MoveToEx(dc,x-2,y+7,nullptr); LineTo(dc,x+2,y-7);
            }
            POINT arrow[]={{scene.right-19,y-2},{scene.right-15,y+2},{scene.right-11,y-2}};
            Polyline(dc,arrow,3);
            SelectObject(dc,old);
            SelectObject(dc,pen);
            DeleteObject(stroke);
        }
        auto message = warming ? L"正在切换…" : current.inputErrorUntil ? L"未切换 · 继续录音" : wide(current.health.empty() ? current.recordingTitle : current.health);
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
