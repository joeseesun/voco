// [INPUT]: 测试进程接收合成音频、私有剪贴板和固定的网络响应。
// [OUTPUT]: 区分学词与普通请求时限。验证右 Option 停顿续句、同段回改、全文回传和预览即时纠错。使用模拟工作区验证导出操作。验证两种协议的输出上限。合成首尾弱信号并区分静音和断流。验证录音条场景命中、会话和菜单回执。核对录音条拖动与位置恢复。核对八行跟随、换行与拖动回看。拆分中文流，核对停顿音、标点和拒绝改写。验证追加、回改、回看与降级。校验引擎聚合设备的输入成员。离屏验证上翻暂停、回到底部和三种采样率接续。离屏核对麦克风菜单、重复名称、断开、短字幕和隐藏预览。验证纠错提取和暂停学习。覆盖右 Option 听写浮窗与本机字幕。验证音频隔离、外部引擎失败与清理、事件顺序、剪贴板版本及异步回执。
// [POS]: shelf.m 在独立进程内调用。拦截窗口展示，不启动麦克风或发送全局按键。
// [PROTOCOL]: Update this header on change, then check AGENTS.md
static void skipFront(id window, SEL cmd) {}

// ==== 模拟系统仍将被遮挡的窗口标记为已显示 ====
@interface OccludedHUDPanel : NSPanel
@property(nonatomic) NSUInteger orders;
@property(nonatomic) BOOL pretendVisible;
@end
@implementation OccludedHUDPanel
- (BOOL)isVisible { return self.pretendVisible || [super isVisible]; }
- (BOOL)isOnActiveSpace { return YES; }
- (NSWindowOcclusionState)occlusionState { return 0; }
- (void)orderFrontRegardless { self.orders++; }
@end

static void testInputMenu(void) {
    NSArray *items = @[@{@"uid":@"a",@"name":@"USB Mic",@"id":@15},
                       @{@"uid":@"b",@"name":@"USB Mic",@"id":@18}];
    NSString *internal = @"CADefaultDeviceAggregate-18674-0";
    AudioDeviceID members[] = {90,18};
    assert(voco_resolve_input(99,internal,items,members,2,15)==18);
    assert(voco_resolve_input(99,internal,items,NULL,0,15)==15);
    assert(voco_resolve_input(99,@"录音棚聚合设备",items,members,2,15)==99);
    assert(voco_resolve_input(99,internal,items,NULL,0,0)==0);
    voco_sync_input("b","USB Mic",1);
    NSMenu *menu = voco_input_menu(items,15);
    assert([menu.itemArray.firstObject.title containsString:@"USB Mic"]);
    assert(menu.itemArray.lastObject.state == NSControlStateValueOn);
    assert(![menu.itemArray[2].title isEqual:menu.itemArray[3].title]);
    assert([voco_find_mic(items,@"b")[@"id"] intValue] == 18);
    assert(!voco_find_mic(@[],@"b") && !voco_bind_mic(nil,0));
    assert([voco_input_menu(@[],0).itemArray.lastObject.title containsString:@"未连接"]);
    [(VocoMicMenu *)menu chooseInput:menu.itemArray.firstObject];
    char a[32],b[32]; int32_t v;
    assert(voco_poll_event(a,32,b,32,&v) == VOCO_EV_INPUT && !a[0] && !b[0]);
    [(VocoMicMenu *)menu chooseInput:menu.itemArray.lastObject];
    assert(voco_poll_event(a,32,b,32,&v) == VOCO_EV_INPUT && !strcmp(a,"b") && !strcmp(b,"USB Mic"));
    voco_sync_input("","",1);
    NSArray *actual = voco_microphones();
    for (NSDictionary *item in actual) assert([item[@"uid"] length] && [item[@"name"] length]);
    printf("OK: %lu input devices, stable identity, system route, disconnected device\n",actual.count);
}

static void saveCaption(VocoBubbleView *view,NSString *name) {
    if (!getenv("VOCO_CAPTION_SHOTS")) return;
    NSBitmapImageRep *rep=[view bitmapImageRepForCachingDisplayInRect:view.bounds];
    [view cacheDisplayInRect:view.bounds toBitmapImageRep:rep];
    NSString *path=[@(getenv("VOCO_CAPTION_SHOTS")) stringByAppendingPathComponent:name];
    assert([[rep representationUsingType:NSBitmapImageFileTypePNG properties:@{}] writeToFile:path atomically:YES]);
}
static NSPoint captionCenter(NSRect r) { return NSMakePoint(NSMidX(r),NSMidY(r)); }
static void testCaptionReview(VocoNative *s) {
    VocoBubbleView *view=s.hud.bubble;
    view.microphone=@"Studio USB 麦克风";
    __block int picks=0;
    view.pickMicrophone=^{ picks++; };
    NSPoint body=NSMakePoint(50,47);
    assert([view canDragBarAt:body]);
    [view clickRecordingAt:body];
    assert(!view.canScroll && !picks);
    assert(![view canDragBarAt:captionCenter(view.microphoneRect)]);
    [view clickRecordingAt:captionCenter(view.microphoneRect)];
    assert(picks==1 && !view.canScroll);
    s.liveText=@"下周六我们早点出门，九点前到湖边。先沿着东岸慢慢走，路过木桥时停一停，看看水里的倒影。上次去的时候，岸边的樱花还没开，这次应该刚好。记得带上相机和那本新书。中午去南门外的面馆吃饭，下午如果下雨，就去街角的咖啡店坐一会儿。我已经订好了靠窗的位置，那里正对着一排梧桐树。傍晚如果天晴，再绕到西边的小山上看日落。回来时我们坐地铁，出站后走十分钟就能到家。周日早上我们可以把拍到的照片都整理一下，挑几张好看的洗出来，给朋友们寄明信片。要是天气好，下午再一起去打球。";
    [s showRecordingStatus];
    assert([view canDragBarAt:body] && view.captionLines.count==8 && view.allLines.count>8 && !view.reviewing);
    assert(NSHeight(view.bounds)==42+8*21 && !NSIsEmptyRect(view.scrollThumb));
    assert(!NSIntersectsRect(view.microphoneRect,view.scrollTrack));
    assert([view canDragBarAt:NSMakePoint(20,NSHeight(view.bounds)-18)]);
    NSPoint chip=NSMakePoint(184,NSHeight(view.bounds)-18);
    assert(![view canDragBarAt:chip] && [view canDragBarAt:NSMakePoint(90,chip.y)]);
    void (^picker)(void)=view.pickScene;
    view.pickScene=nil;
    assert([view canDragBarAt:chip]);
    view.pickScene=picker;
    assert(NSMinY(view.scrollThumb)==NSMinY(view.scrollTrack));
    assert(![view canDragBarAt:captionCenter(view.scrollThumb)]);
    [view clickRecordingAt:captionCenter(view.scrollThumb)];
    assert(view.draggingScroll);
    [view dragScrollTo:NSMaxY(view.scrollTrack)];
    view.draggingScroll=NO;
    assert(view.reviewing && view.firstLine==0);
    NSArray *frozen=view.captionLines;
    s.liveText=[s.liveText stringByAppendingString:@"还有一件事，别忘了给相机充电，顺手把备用电池也放进包里。"];
    [s showRecordingStatus];
    assert([view.captionLines isEqual:frozen] && view.reviewing);
    saveCaption(view,@"review.png");
    [view clickRecordingAt:NSMakePoint(NSMidX(view.scrollTrack),NSMinY(view.scrollTrack)+1)];
    view.draggingScroll=NO;
    assert(!view.reviewing && [view.captionLines.lastObject hasSuffix:@"包里。"]);
    g_dark_theme=NO;
    saveCaption(view,@"follow.png");
    [view scrollLines:3]; [view scrollLines:-20];
    assert(!view.reviewing);
    assert(view.captionLines.count==8 && [view canDragBarAt:body]);
    view.pickMicrophone=nil;
    VocoMicMenu *menu=voco_input_menu(@[],0);
    s.recordingMenu=menu;
    CGEventRef esc=CGEventCreateKeyboardEvent(NULL,kVK_Escape,true);
    assert([s handleEventType:kCGEventKeyDown event:esc] && s.capturing && !s.finishing);
    CFRelease(esc);
    s.recordingMenu=nil;
    [s switchRecordingInput:@{@"uid":@"gone"} session:s.sessionId-1];
    assert(!view.inputNotice && !s.warmingEngine);
    [s inputUnavailable];
    assert(view.inputNotice.length && s.capturing && !s.finishing && !s.warmingEngine);
    view.inputNotice=nil;
    puts("OK: microphone hit area, bar drag area, scroll lock, drag, resume");
}

static void testCaptionLayout(VocoNative *s) {
    BOOL dark = g_dark_theme;
    VocoBubbleView *view = s.hud.bubble;
    view.microphone = @"MacBook Pro 麦克风";
    for (int i=0;i<7;i++) [s.hud pushLevel:0.004+0.052*pow(sin(i*1.2),2)];
    for (int i=0;i<3;i++) {
        g_dark_theme = i==1;
        if (i==1) view.microphone = @"Studio Pro USB Condenser Microphone · 外置";
        s.liveText = i==0 ? @"今天早上，我们去公园散步吧。" :
          @"这是一句比三行更长的测试，用来验证开头会自动移出视野，最末一行始终可见。前面的内容已经说完了。我们可以先沿着湖边散步，再从南门出发，去街角的咖啡店坐一会儿。对了，记得带上昨天刚收到的那本书。";
        if (i==2) voco_sync_input("","",0);
        [s showRecordingStatus];
        assert(view.captionLines.count == (i==0 ? 1 : i==1 ? view.allLines.count : 0));
        assert(view.bounds.size.height == (i==0 ? 63 : i==1 ? 42+21*view.allLines.count : 36));
        assert(NSEqualSizes(view.bounds.size,s.hud.panel.frame.size));
        if (i==1) {
            assert([view.captionLines.lastObject hasSuffix:@"书。"]);
            assert(!view.canScroll && [view.captionLines.firstObject hasPrefix:@"这是一句"]);
        }
        if (i==2) assert(!view.bodyText.length && s.liveText.length);
        saveCaption(view,@[@"light.png",@"dark.png",@"compact.png"][i]);
        if (i==1) {
            testCaptionReview(s);
            g_dark_theme=NO;
            view.microphone=@"MacBook Pro 麦克风";
            s.liveText=@"这是一个什么样的天气情况下发生的事情啊？我不知道未来会发生什么，但是我现在觉得我有点想用 Claude 做一个新的好玩的工具。今天早晨我们去散步，然后去看书。";
            [s showRecordingStatus];
            assert(view.captionLines.count==4 && NSHeight(view.bounds)==126 && NSIsEmptyRect(view.scrollTrack));
            assert([view canDragBarAt:NSMakePoint(20,30)]);
            saveCaption(view,@"four.png");
        }
    }
    [s.hud resetRecording];
    assert(!view.draggingScroll && !view.reviewing);
    voco_sync_input("","",1);
    g_dark_theme = dark;
}

// ==== 只向离屏窗口传递本地事件，偏好写入测试进程的私有目录 ====
static NSEvent *barMouse(VocoHUD *hud,NSEventType type,NSPoint point) {
    return [NSEvent mouseEventWithType:type location:point modifierFlags:0 timestamp:0
        windowNumber:hud.panel.windowNumber context:nil eventNumber:1 clickCount:1 pressure:1];
}
static void testRecordingDrag(VocoHUD *hud) {
    VocoBubbleView *view=hud.bubble;
    assert(!hud.panel.ignoresMouseEvents && !hud.panel.canBecomeKeyWindow);
    NSPoint local=NSMakePoint(42,18);
    NSRect original=hud.panel.frame;
    [view mouseDown:barMouse(hud,NSEventTypeLeftMouseDown,local)];
    assert(view.trackingBar);
    [view mouseDragged:barMouse(hud,NSEventTypeLeftMouseDragged,NSMakePoint(43,18))];
    [view mouseUp:barMouse(hud,NSEventTypeLeftMouseUp,local)];
    assert(!view.trackingBar && !view.barPosition && NSEqualRects(original,hud.panel.frame));
    NSRect area=NSInsetRect(NSScreen.mainScreen.visibleFrame,6,6);
    NSPoint top=NSMakePoint(NSMinX(area)+25,NSMaxY(area)-30);
    if (fabs(NSMinX(original)-top.x)<10) top.x+=20;
    NSPoint at=NSMakePoint(top.x+42,top.y-18);
    [view mouseDown:barMouse(hud,NSEventTypeLeftMouseDown,local)];
    [view mouseDragged:barMouse(hud,NSEventTypeLeftMouseDragged,[hud.panel convertPointFromScreen:at])];
    assert(view.movingBar && NSMinX(hud.panel.frame)==top.x && NSMaxY(hud.panel.frame)==top.y);
    [view mouseUp:barMouse(hud,NSEventTypeLeftMouseUp,local)];
    assert(!view.movingBar && !view.trackingBar);
    VocoHUD *next=[VocoHUD new];
    [next showMode:VocoBubbleRecord title:@"听写中" body:@"一段文字。\n第二段。" accent:nil];
    assert(NSMinX(next.panel.frame)==top.x && NSMaxY(next.panel.frame)==top.y);
    assert(NSHeight(next.panel.frame)>NSHeight(original));
    [next hide];
    assert(next.panel.ignoresMouseEvents);
    [NSUserDefaults.standardUserDefaults removeObjectForKey:vocoRecordingPositionKey];
    view.barPosition=nil;
    puts("OK: move recording bar, ignore jitter, restore top edge after resize and restart");
}

static void testCaptionContinuity(VocoNative *s) {
    VocoBubbleView *view=s.hud.bubble;
    s.inputHealth=@"";
    VocoCaptionStream *stream=[VocoCaptionStream new];
    s.captionStream=stream;
    s.liveText=@"";
    [s acceptCaption:@"明天见" session:s.sessionId];
    [stream resumeAfter:0.8];
    [s acceptCaption:@"带上伞" session:s.sessionId];
    assert([view.bodyText isEqual:@"明天见\n带上伞"] && view.captionLines.count==2);
    [s acceptCaption:@"带上雨伞" session:s.sessionId];
    assert([view.bodyText isEqual:@"明天见\n带上雨伞"]);
    [stream resumeAfter:1.0];
    [s acceptCaption:@"别迟到" session:s.sessionId];
    assert(view.captionLines.count==3);
    [s acceptCaption:@"明天见，带上雨伞。别迟到。" session:s.sessionId];
    assert([view.bodyText isEqual:@"明天见，带上雨伞。别迟到。"]);
    assert(!s.liveText.length);

    s.captionStream=stream=[VocoCaptionStream new];
    for (int i=1; i<=9; i++) {
        [stream resumeAfter:0.85];
        [s acceptCaption:[NSString stringWithFormat:@"第%d句",i] session:s.sessionId];
        assert(view.captionLines.count==MIN(i,8) && view.canScroll==(i>8));
    }
    assert([view.captionLines.firstObject isEqual:@"第2句"]);
    [view scrollToLine:0];
    assert([view.captionLines.firstObject isEqual:@"第1句"]);
    [view scrollToLine:1];
    assert([view.captionLines.lastObject isEqual:@"第9句"] && !view.reviewing);
    s.captionStream=stream=[VocoCaptionStream new];
    [stream accept:@"我们明天去公园" start:0.1 end:2.0];
    [stream resumeAfter:0.7];
    [stream accept:@"再去附近喝咖啡" start:2.7 end:4.4];
    [s showRecordingStatus];
    assert([view.bodyText isEqual:@"我们明天去公园\n再去附近喝咖啡"]);
    [stream accept:@"再去附近喝奶茶" start:2.7 end:4.6];
    assert([stream.text isEqual:@"我们明天去公园\n再去附近喝奶茶"]);
    [stream accept:@"我们明天去公园，再去附近喝奶茶。" start:0.1 end:4.8];
    assert(!stream.prefix.length);
    [stream accept:@"我们明天去公园，再去附近喝奶茶。" start:5.8 end:9];
    assert(stream.prefix.length);

    s.captionStream=stream=[VocoCaptionStream new];
    NSArray *old=g_learned;
    BOOL learn=g_auto_learn;
    const char *rules="{\"entries\":[{\"wrong\":\"cloud\",\"right\":\"claude\",\"manual\":true},{\"wrong\":\"维可\",\"right\":\"Voco\"}]}";
    voco_set_learning(YES,rules);
    [s acceptCaption:@"打开 cloud" session:s.sessionId];
    assert([view.bodyText isEqual:@"打开 claude"] && [s.previewCaption isEqual:@"打开 cloud"]);
    [stream resumeAfter:0.9];
    [s acceptCaption:@"再打开维可" session:s.sessionId];
    assert([view.bodyText isEqual:@"打开 claude\n再打开Voco"]);
    assert([stream.text isEqual:@"打开 cloud\n再打开维可"] && !s.liveText.length);
    saveCaption(view,@"continuity.png");
    voco_set_learning(NO,rules);
    [s showRecordingStatus];
    assert([view.bodyText isEqual:@"打开 claude\n再打开维可"]);
    s.plan=[VocoOutputPlan new];
    s.plan.verbatim=YES;
    [s showRecordingStatus];
    assert([view.bodyText isEqual:stream.text]);
    s.plan=nil;
    s.captionStream=nil;
    s.previewCaption=nil;
    s.liveText=@"cloud cloud.com /cloud cloudTools";
    [s showRecordingStatus];
    assert([view.bodyText isEqual:@"claude cloud.com /cloud cloudTools"]);
    assert([s.liveText hasPrefix:@"cloud "]);
    [s showProcessing:@"识别中"];
    assert([view.bodyText hasPrefix:@"claude "]);
    s.pendingSelection=@"选中文字";
    assert([[s displayDictation:@"cloud"] isEqual:@"cloud"]);
    s.pendingSelection=nil;
    g_learned=old;
    g_auto_learn=learn;
    s.liveText=@"";
    [s showRecordingStatus];
    puts("OK: pause, short and equal sentences, revisions, cumulative result, live dictionary and raw isolation");
}

static void testRecordingHUD(void) {
    int32_t key = g_hotkey_mode, annotation = g_annotation_hotkey;
    BOOL single = g_hotkey_single_tap, enabled = g_enabled;
    g_hotkey_mode=0; g_annotation_hotkey=1; g_hotkey_single_tap=YES; g_enabled=YES;
    AnnotationDictation *s=[AnnotationDictation alloc];
    s.hud=[VocoHUD new];
    assert(!s.hud.panel.canHide && !s.hud.panel.canBecomeKeyWindow);
    assert(!s.hud.panel.hidesOnDeactivate && s.hud.panel.ignoresMouseEvents);
    modifier(s,61,kCGEventFlagMaskAlternate,NSZeroPoint);
    modifier(s,61,0,NSZeroPoint);
    assert(s.capturing && s.locked && s.activeTrigger==2);
    assert(s.hud.active && s.hud.bubble.mode==VocoBubbleRecord && s.hud.bubble.titleText.length);
    assert(s.hud.panel.frame.size.height==36 && s.hud.panel.frame.size.width>100);
    assert(!s.hud.panel.isVisible);
    testRecordingDrag(s.hud);
    testCaptionContinuity(s);
    s.liveText=@"";
    [s acceptCaption:@"过期" session:s.sessionId-1];
    assert(!s.hud.bubble.bodyText.length);
    [s acceptCaption:@"本地临时字幕" session:s.sessionId];
    assert(!s.liveText.length && [s.hud.bubble.bodyText isEqual:@"本地临时字幕"]);
    s.lastFrontBundleId=@"demo.chat";
    s.recordingAppName=@"示例应用";
    s.plan=voco_output_plan(s.lastFrontBundleId,NO);
    VocoBubbleView *bubble=s.hud.bubble;
    __block NSInteger opened=0;
    bubble.pickScene=^{ opened++; };
    bubble.microphone=@"USB Mic";
    NSPoint scenePoint=captionCenter(bubble.sceneRect);
    assert(![bubble canDragBarAt:scenePoint] && !NSIntersectsRect(bubble.sceneRect,bubble.microphoneRect));
    [bubble clickRecordingAt:scenePoint];
    assert(opened==1);
    NSMenu *sceneMenu=[s recordingSceneChoices];
    NSMenuItem *chat=[sceneMenu itemWithTag:1];
    assert(chat && [sceneMenu itemWithTag:0].state==NSControlStateValueOn);
    [s selectRecordingScene:chat];
    assert(s.capturing && !s.finishing && bubble.scene==1 && s.plan.scene==1);
    char bid[128],app[128]; int32_t sceneId;
    assert(voco_poll_event(bid,128,app,128,&sceneId)==VOCO_EV_SCENE && sceneId==1);
    assert(!strcmp(bid,"demo.chat") && !strcmp(app,"示例应用"));
    NSMenuItem *stale=[sceneMenu itemWithTag:2];
    stale.representedObject=@(s.sessionId+1);
    [s selectRecordingScene:stale];
    assert(s.plan.scene==1 && !voco_events_pending());
    testCaptionLayout(s);
    assert(NSIsEmptyRect(bubble.sceneRect));
    puts("OK: scene menu changes active recording only, binds original app, ignores stale choice");
    s.liveText=@"系统实时字幕";
    [s showRecordingStatus];
    [s acceptCaption:@"迟到" session:s.sessionId];
    assert([s.hud.bubble.bodyText isEqual:s.liveText]);
    s.appleFinished=YES;
    [s acceptCaption:@"新一段预览" session:s.sessionId];
    assert([s.hud.bubble.bodyText isEqual:@"新一段预览"] && [s.liveText isEqual:@"系统实时字幕"]);
    s.finishing=YES; s.liveText=@"";
    [s acceptCaption:@"停录" session:s.sessionId];
    assert([s.hud.bubble.bodyText isEqual:@"新一段预览"]);
    NSRect screens[]={NSMakeRect(-1920,80,1920,980),NSMakeRect(1512,-98,1920,1080)};
    for (int i=0;i<2;i++) {
        NSRect box=screens[i];
        NSPoint p=NSMakePoint(NSMaxX(box)-1,NSMinY(box)+1);
        NSRect frame=voco_bubble_rect(p,box,NSMakeSize(440,36),NSZeroRect);
        assert(NSContainsRect(box,frame));
        assert(NSContainsRect(box,voco_recording_frame(p,box,NSMakeSize(368,210))));
        assert(NSContainsRect(box,voco_bubble_rect(p,box,NSMakeSize(440,36),screens[1-i])));
    }
    OccludedHUDPanel *occluded=[[OccludedHUDPanel alloc] initWithContentRect:s.hud.panel.frame
        styleMask:NSWindowStyleMaskNonactivatingPanel backing:NSBackingStoreBuffered defer:YES];
    occluded.pretendVisible=YES;
    s.hud.panel=occluded;
    s.hud.nextVisibilityCheck=0;
    [s.hud moveNearCursor];
    assert(occluded.orders==1);
    [s.hud moveNearCursor];
    assert(occluded.orders==1);
    occluded.pretendVisible=NO;
    assert(!occluded.visible);
    s.hud.panel=nil;
    g_hotkey_mode=key; g_annotation_hotkey=annotation; g_hotkey_single_tap=single; g_enabled=enabled;
    puts("OK: right Option HUD before audio, visibility recovery, dual displays, fallback isolation");
}

@interface CaptionSpeechProbe : NSObject
@property NSUInteger frames, ended;
@end
@implementation CaptionSpeechProbe
- (void)appendAudioPCMBuffer:(AVAudioPCMBuffer *)buffer {
    assert(buffer.format.sampleRate==16000 && buffer.format.channelCount==1);
    self.frames+=buffer.frameLength;
}
- (void)endAudio { self.ended++; }
@end

static void testInputHandoff(void) {
    CaptionSpeechProbe *speech = [CaptionSpeechProbe new];
    VocoCaptureBuffer *active=nil;
    AVAudioPCMBuffer *last=nil;
    for (NSNumber *rate in @[@48000,@44100,@16000]) {
        AVAudioFormat *format=[[AVAudioFormat alloc] initStandardFormatWithSampleRate:rate.doubleValue channels:1];
        VocoCaptureBuffer *next=[[VocoCaptureBuffer alloc] initWithInput:format speech:active ? nil : (id)speech];
        AVAudioPCMBuffer *chunk=[[AVAudioPCMBuffer alloc] initWithPCMFormat:format frameCapacity:rate.intValue/10];
        chunk.frameLength=chunk.frameCapacity;
        for (int i=0;i<chunk.frameLength;i++) chunk.floatChannelData[0][i]=rate.intValue==44100 ? -0.3 : 0.3;
        if (active) {
            assert(![next takeOver:active]);
            assert([active consume:last]>0.2);
            NSUInteger previous=active.byteCount;
            assert([next consume:chunk]>0.2 && [next takeOver:active]);
            assert(next.byteCount==previous && !speech.ended && [active consume:last]<0 && ![active close]);
        }
        active=next; last=chunk;
        for (int i=0;i<30;i++) assert([active consume:chunk]>0.2);
    }
    assert([active previewFrom:0].length==6*32000 && [active previewFrom:6*32000].length>3*32000);
    NSData *pcm=[active close];
    assert(speech.ended==1 && speech.frames==pcm.length/2);
    const int16_t *data=pcm.bytes;
    assert(data[16000]>0 && data[64000]<0 && data[128000]>0);
    assert(fabs(pcm.length/32000.0-9.2)<0.02);
    puts("OK: 48/44.1/16 kHz handoff preserves one PCM and one speech request, rejects cold and late input");
}
static void testCapture(void) {
    testInputHandoff();
    assert(strstr(voco_input_status(11,10,0,0),"连接"));
    assert(strstr(voco_input_status(13,10,0,0),"未收到"));
    assert(strstr(voco_input_status(16,10,15,0),"静音"));
    assert(strstr(voco_input_status(17,10,14,14),"中断"));
    assert(!*voco_input_status(17,10,17,17));
    int16_t samples[16000] = {0};
    assert(!voco_has_samples(samples,16000));
    samples[4000]=samples[12000]=20000;
    samples[0]=samples[15999]=1;
    NSData *edges = [NSData dataWithBytes:samples length:sizeof samples];
    assert(voco_has_samples(samples,16000) && [voco_trim_silence_pcm16(edges) isEqual:edges]);
    for (NSNumber *rate in @[@16000,@44100,@48000]) {
        AVAudioFormat *format = [[AVAudioFormat alloc] initStandardFormatWithSampleRate:rate.doubleValue channels:1];
        VocoCaptureBuffer *capture = [[VocoCaptureBuffer alloc] initWithInput:format speech:nil];
        AVAudioPCMBuffer *chunk = [[AVAudioPCMBuffer alloc] initWithPCMFormat:format frameCapacity:2048];
        NSUInteger frames = 0;
        for (int j=0; j<100; j++) {
            chunk.frameLength = j%2 ? 2048 : 512;
            for (int i=0;i<chunk.frameLength;i++) chunk.floatChannelData[0][i] = 0.25*sin(2*M_PI*440*(frames+i)/rate.doubleValue);
            frames += chunk.frameLength;
            double level = [capture consume:chunk];
            assert(level>0.12 && level<0.22);
        }
        NSUInteger offset=capture.byteCount>6*32000 ? capture.byteCount-6*32000 : 0;
        NSData *preview = [capture previewFrom:offset];
        NSData *pcm = [capture close];
        assert(preview.length && preview.length <= 6*32000 && ![capture previewFrom:0]);
        assert([preview isEqual:[pcm subdataWithRange:NSMakeRange(pcm.length-preview.length,preview.length)]]);
        assert(fabs(pcm.length/2.0 - frames*16000.0/rate.doubleValue)<100);
        assert([capture consume:chunk]<0 && ![capture close]);
    }
    puts("OK: PCM 16/44.1/48 kHz, 300 variable batches, late input ignored");
}

static void testExternal(void) {
    NSFileManager *fm = NSFileManager.defaultManager;
    NSString *root = [NSTemporaryDirectory() stringByAppendingPathComponent:NSUUID.UUID.UUIDString];
    assert([fm createDirectoryAtPath:root withIntermediateDirectories:NO attributes:nil error:nil]);
    NSString *exe = [root stringByAppendingPathComponent:@"fake"];
    NSString *script = @"#!/bin/sh\nset -eu\nwhile [ $# -gt 0 ]; do\n"
        "case $1 in -m) model=$2;; -f) input=$2;; -of) output=$2;; esac\nshift\ndone\n"
        "[ -s \"$input\" ] && [ \"$(stat -f %Lp \"$input\")\" = 600 ] || exit 10\n"
        "echo \"$input\" >> \"$0.paths\"\n"
        "case $model in whisper) echo 文本;; cancel) exec /bin/sleep 8;; stale) exit 0;; "
        "bad) echo partial > \"$output.json\"; exit 2;; good) echo sample > \"$output.json\";; esac\n";
    assert([script writeToFile:exe atomically:YES encoding:NSUTF8StringEncoding error:nil]);
    assert(!chmod(exe.fileSystemRepresentation,0700));
    NSData *wav = voco_make_wav([NSMutableData dataWithLength:6400]);
    for (NSString *model in @[@"good",@"stale",@"bad",@"whisper",@"cancel"]) {
        NSProgress *job = [NSProgress discreteProgressWithTotalUnitCount:1];
        NSString *engine = [model isEqual:@"whisper"] ? @"whisper" : @"qwen3";
        if ([model isEqual:@"cancel"]) dispatch_after(dispatch_time(DISPATCH_TIME_NOW,300*NSEC_PER_MSEC),
            dispatch_get_global_queue(QOS_CLASS_DEFAULT,0), ^{ [job cancel]; });
        NSString *error = nil;
        double t = CACurrentMediaTime();
        NSString *result = voco_external_asr(engine,exe,model,@"zh",@"",wav,job,&error);
        if ([model isEqual:@"good"]) assert([result isEqual:@"sample"]);
        else if ([model isEqual:@"whisper"]) assert([result isEqual:@"文本"]);
        else assert(!result && error.length);
        assert(CACurrentMediaTime()-t<3);
    }
    NSString *log = [NSString stringWithContentsOfFile:[exe stringByAppendingString:@".paths"] encoding:NSUTF8StringEncoding error:nil];
    NSArray *paths = [[log stringByTrimmingCharactersInSet:NSCharacterSet.newlineCharacterSet] componentsSeparatedByString:@"\n"];
    assert(paths.count==5 && [NSSet setWithArray:paths].count==5);
    for (NSString *file in paths) assert(![fm fileExistsAtPath:file.stringByDeletingLastPathComponent]);
    assert([fm removeItemAtPath:root error:nil]);
    puts("OK: separate private WAVs, success, missing output, nonzero exit, cancel, cleanup");
}

@interface TestHttp : NSURLProtocol
@end
@implementation TestHttp
+ (BOOL)canInitWithRequest:(NSURLRequest *)request { return YES; }
+ (NSURLRequest *)canonicalRequestForRequest:(NSURLRequest *)request { return request; }
- (void)startLoading {
    assert([self.request.URL.host isEqual:@"voco.invalid"]);
    if ([self.request.URL.path isEqual:@"/live"]) {
        assert([[self.request valueForHTTPHeaderField:@"Accept"] isEqual:@"text/event-stream"]);
        NSData *body = self.request.HTTPBody;
        if (!body) {
            NSInputStream *input = self.request.HTTPBodyStream;
            [input open];
            uint8_t bytes[1024];
            NSInteger count = [input read:bytes maxLength:sizeof(bytes)];
            assert(count>0);
            body = [NSData dataWithBytes:bytes length:count];
            [input close];
        }
        assert([[NSJSONSerialization JSONObjectWithData:body options:0 error:nil][@"stream"] boolValue]);
        NSHTTPURLResponse *reply = [[NSHTTPURLResponse alloc] initWithURL:self.request.URL statusCode:200 HTTPVersion:nil
            headerFields:@{@"Content-Type":@"text/event-stream"}];
        [self.client URLProtocol:self didReceiveResponse:reply cacheStoragePolicy:NSURLCacheStorageNotAllowed];
        NSString *first = @": keepalive\r\n\r\ndata: {\"choices\":[{\"delta\":{\"reasoning_content\":\"保密\"}}]}\n\n"
            @"data: {\"choices\":[{\"delta\":{\"content\":\"今天早晨，\"}}]}\r\n\r\n";
        NSData *chunk = [first dataUsingEncoding:NSUTF8StringEncoding];
        NSRange han = [chunk rangeOfData:[@"今天" dataUsingEncoding:NSUTF8StringEncoding] options:0 range:NSMakeRange(0,chunk.length)];
        NSUInteger split = han.location+1;
        [self.client URLProtocol:self didLoadData:[chunk subdataWithRange:NSMakeRange(0,split)]];
        [self.client URLProtocol:self didLoadData:[chunk subdataWithRange:NSMakeRange(split,chunk.length-split)]];
        [NSThread sleepForTimeInterval:0.2];
        NSString *second = @"data: {\"choices\":[{\"delta\":{\"content\":\"我们去散步。\"}}]}\n\ndata: [DONE]\n\n";
        [self.client URLProtocol:self didLoadData:[second dataUsingEncoding:NSUTF8StringEncoding]];
        [self.client URLProtocolDidFinishLoading:self];
        return;
    }
    assert([[self.request valueForHTTPHeaderField:@"Accept"] isEqual:@"application/json"]);
    assert(self.request.timeoutInterval == ([self.request.HTTPMethod isEqual:@"POST"] ? 60 : 15));
    [NSThread sleepForTimeInterval:0.15];
    NSHTTPURLResponse *res = [[NSHTTPURLResponse alloc] initWithURL:self.request.URL statusCode:200 HTTPVersion:nil headerFields:nil];
    [self.client URLProtocol:self didReceiveResponse:res cacheStoragePolicy:NSURLCacheStorageNotAllowed];
    [self.client URLProtocol:self didLoadData:[self.request.HTTPMethod dataUsingEncoding:NSUTF8StringEncoding]];
    [self.client URLProtocolDidFinishLoading:self];
}
- (void)stopLoading {}
@end
static IMP originalConfig;
static NSURLSessionConfiguration *fakeConfig(id cls, SEL cmd) {
    NSURLSessionConfiguration *cfg = ((id(*)(id,SEL))originalConfig)(cls,cmd);
    cfg.protocolClasses = @[TestHttp.class];
    return cfg;
}

static void testLivePolish(void) {
    NSArray *paragraphs = voco_caption_lines(@"换行是正文。\r\n• 下一条是例子\n• 保留原话",338);
    assert(paragraphs.count==3 && [paragraphs[0] isEqual:@"换行是正文。"] && [paragraphs[1] isEqual:@"• 下一条是例子"]);
    assert([voco_stream_content(@{@"delta":@{@"type":@"text_delta",@"text":@"正文"}}) isEqual:@"正文"]);
    assert(!voco_stream_content(@{@"delta":@{@"type":@"thinking_delta",@"thinking":@"内部"}}));
    assert([voco_live_words(@"嗯，呃，我觉得，嗯，那个文件可能还在") isEqual:@"我觉得，那个文件可能还在"]);
    assert([voco_live_words(@"Um, I think, uh, maybe") isEqual:@"I think, maybe"]);
    for (NSString *literal in @[@"嗯",@"那个，就是我要的",@"他说「嗯，没问题」",@"我觉得我觉得非常非常重要",@"周四，不对，周五"]) {
        assert([voco_live_words(literal) isEqual:literal]);
    }
    NSString *raw = @"我想周四不对周五见";
    assert([voco_live_checked(raw,@"我想周四，不对，周五见。",YES) isEqual:@"我想周四，不对，周五见。"]);
    assert([voco_live_checked(raw,@"我想，",NO) isEqual:@"我想，周四不对周五见"]);
    assert([voco_live_checked(raw,@"我想，",YES) isEqual:raw]);
    for (NSString *rewrite in @[@"我想周五见",@"我想周四对周五见",@"我想周四\n不对周五见",@"我想周四不对周五见。\n• 其他",@"我想周四不对周五见面"]) {
        assert([voco_live_checked(raw,rewrite,NO) isEqual:raw]);
        assert([voco_live_checked(raw,rewrite,YES) isEqual:raw]);
    }
    assert([voco_live_checked(@"买120个",@"买1.20个",YES) isEqual:@"买120个"]);
    assert([voco_live_checked(@"用Codex",@"用Co.dex",YES) isEqual:@"用Codex"]);
    assert([voco_live_checked(@"v1.2 不更新",@"v12 不更新",YES) isEqual:@"v1.2 不更新"]);
    assert([voco_live_checked(@" Hello world ",@" Hello, world! ",YES) isEqual:@" Hello, world! "]);
    VocoNative *oldNative = g_native;
    VocoNative *s = [VocoNative alloc];
    g_native = s;
    s.capturing = YES;
    s.locked = YES;
    s.hud = [VocoHUD new];
    s.hud.bubble.microphone = @"MacBook Pro 麦克风";
    s.liveText = @"今天早晨我们去散步";
    voco_sync_input("","",2);
    s.polish = [VocoLivePolish new];
    NSMutableArray *paint = [NSMutableArray array];
    __weak VocoNative *ws = s;
    s.polish.refresh = ^{
        [ws showRecordingStatus];
        [paint addObject:ws.hud.bubble.bodyText];
    };
    [s showRecordingStatus];
    double now = CACurrentMediaTime();
    [s.polish tick:now bundle:@"app"];
    assert(!voco_events_pending());
    [s.polish tick:now+1 bundle:@"app"];
    [s.polish tick:now+2 bundle:@"app"];
    char a[512],b[128];
    int32_t ticket;
    assert(voco_poll_event(a,512,b,128,&ticket)==VOCO_EV_LIVE_POLISH && !strcmp(a,"今天早晨我们去散步"));
    assert(!voco_events_pending());
    s.liveText = @"今天早晨我们去散步然后去看书";
    [s showRecordingStatus];
    voco_preview_http(ticket+1,"https://voco.invalid/live","","{}");
    assert(!s.polish.connection);
    voco_preview_http(ticket,"https://voco.invalid/live","","{}");
    for (int i=0; i<200 && s.polish.ticket; i++) pump(0.01);
    assert(!s.polish.ticket && !s.polish.unavailable);
    assert([paint containsObject:@"今天早晨，我们去散步然后去看书"]);
    assert([s.hud.bubble.bodyText isEqual:@"今天早晨，我们去散步。然后去看书"]);
    assert([s.liveText isEqual:@"今天早晨我们去散步然后去看书"] && !s.previewCaption);
    saveCaption(s.hud.bubble,@"polish.png");
    s.liveText = [s.liveText stringByAppendingString:@"然后回家"];
    [s showRecordingStatus];
    [s.polish tick:now+2 bundle:@"app"];
    assert(!voco_events_pending());
    [s.polish tick:now+5 bundle:@"app"];
    assert(voco_poll_event(a,512,b,128,&ticket)==VOCO_EV_LIVE_POLISH && !strcmp(a,"今天早晨我们去散步然后去看书然后回家"));
    assert([[s.polish display:s.liveText] isEqual:@"今天早晨，我们去散步。然后去看书然后回家"]);
    s.polish.part = @"今天早晨，我们去散步。\n• 然后去看书\n• 然后回家";
    [s.polish complete];
    assert([s.hud.bubble.bodyText isEqual:s.liveText] && !s.polish.unavailable);
    s.liveText = [s.liveText stringByAppendingString:@"接着我们一起去吃饭"];
    [s showRecordingStatus];
    [s.polish tick:now+8 bundle:@"app"];
    assert(voco_poll_event(a,512,b,128,&ticket)==VOCO_EV_LIVE_POLISH);
    s.liveText = @"识别器回改前文后原片段失效";
    [s showRecordingStatus];
    assert(!s.polish.ticket && [s.hud.bubble.bodyText isEqual:s.liveText]);
    voco_preview_http(ticket,"https://voco.invalid/live","","{}");
    assert(!s.polish.connection);
    [s.polish tick:now+12 bundle:@"app"];
    assert(voco_poll_event(a,512,b,128,&ticket)==VOCO_EV_LIVE_POLISH);
    voco_preview_http(ticket,"","","");
    assert(s.polish.unavailable && [s.hud.bubble.bodyText isEqual:s.liveText]);
    voco_sync_input("","",1);
    assert(!s.polish && !vocoLivePolish);
    s.polish = [VocoLivePolish new];
    s.hud.bubble.resumePreview = ^{ [ws showRecordingStatus]; };
    s.liveText = @"这周先把录音体验打磨好。\n1. 显示实际使用的麦克风。\n2. 长段落自动换行，列举时分点。\n3. 上翻时保留阅读位置。\n周五给大家试用，收集反馈。";
    s.polish.source = s.liveText;
    s.polish.edited = s.liveText;
    [s showRecordingStatus];
    assert(s.hud.bubble.captionLines.count==5);
    saveCaption(s.hud.bubble,@"layout.png");
    [s.hud.bubble clickRecordingAt:NSMakePoint(20,NSHeight(s.hud.bubble.bounds)-18)];
    assert(s.hud.bubble.captionLines.count==5 && !s.hud.bubble.canScroll);
    s.liveText = [@"早上我们在公园里走了很久，下午准备去咖啡店。" stringByPaddingToLength:360
        withString:@"这是用来检查回看位置的长句。" startingAtIndex:0];
    [s showRecordingStatus];
    VocoBubbleView *view = s.hud.bubble;
    assert(view.captionLines.count==8);
    [view scrollLines:10];
    assert(view.reviewing);
    NSArray *frozen = view.captionLines;
    s.liveText = [@"回改了开头。" stringByAppendingString:[s.liveText stringByAppendingString:@"继续录音。"]];
    [s showRecordingStatus];
    assert([view.captionLines isEqual:frozen]);
    [view clickRecordingAt:NSMakePoint(NSMidX(view.scrollTrack),NSMinY(view.scrollTrack)+1)];
    view.draggingScroll=NO;
    assert(!view.reviewing && [view.bodyText isEqual:s.liveText]);
    [s endPolish];
    VocoLivePolish *longForm = [VocoLivePolish new];
    NSString *prefix = [@"这是一段开始" stringByPaddingToLength:112 withString:@"连续口述" startingAtIndex:0];
    [longForm display:prefix];
    [longForm tick:now+20 bundle:@"app"];
    assert(voco_poll_event(a,512,b,128,&ticket)==VOCO_EV_LIVE_POLISH && [@(a) isEqual:prefix]);
    longForm.part = [prefix stringByAppendingString:@"。"];
    [longForm complete];
    NSString *more = [prefix stringByAppendingString:@"下一条这个词是正文"];
    [longForm display:more];
    [longForm tick:now+25 bundle:@"app"];
    assert(voco_poll_event(a,512,b,128,&ticket)==VOCO_EV_LIVE_POLISH && !strcmp(a,"下一条这个词是正文"));
    assert([[longForm display:more] hasSuffix:@"。下一条这个词是正文"]);
    [longForm cancel];
    VocoLivePolish *pause = [VocoLivePolish new];
    [pause display:@"嗯，我觉得可能不行"];
    [pause tick:now+30 bundle:@"app"];
    assert(voco_poll_event(a,512,b,128,&ticket)==VOCO_EV_LIVE_POLISH && !strcmp(a,"我觉得可能不行"));
    pause.part = @"我觉得，可能不行。";
    [pause complete];
    assert([[pause display:@"嗯，我觉得可能不行还得试"] isEqual:@"我觉得，可能不行。还得试"]);
    assert([pause.raw isEqual:@"嗯，我觉得可能不行还得试"]);
    [s.hud hide];
    g_native = oldNative;
    puts("OK: split UTF-8 SSE, hidden reasoning, incremental polish, appended speech, stale replies, fallback");
}

static void testRuntimeQueue(void) {
    char a[128],b[128];
    int32_t ticket;
    assert(!(voco_get_status_code() & (1<<18)));
    NSData *limited = voco_cli_read([NSFileHandle fileHandleForReadingAtPath:@"/dev/null"],4);
    assert(limited && !limited.length);
    NSPipe *pipe = [NSPipe pipe];
    [pipe.fileHandleForWriting writeData:[NSMutableData dataWithLength:300]];
    [pipe.fileHandleForWriting closeFile];
    assert(voco_cli_read(pipe.fileHandleForReading,4).length == 5);
    for (int i=0;i<10000;i++) voco_push_event(VOCO_EV_DL_PROGRESS,"a","downloading",i);
    voco_push_event(VOCO_EV_DL_PROGRESS,"b",NULL,9);
    voco_push_event(VOCO_EV_DL_DONE,"b",NULL,1);
    voco_push_event(VOCO_EV_TRANSCRIPT,"hello","raw",7);
    voco_push_event(VOCO_EV_DL_PROGRESS,"a","later",1);
    assert(voco_get_status_code() & (1<<18));
    assert(voco_poll_event(a,128,b,128,&ticket)==VOCO_EV_DL_PROGRESS && ticket==9999 && !strcmp(a,"a"));
    assert(voco_poll_event(a,128,b,128,&ticket)==VOCO_EV_DL_PROGRESS && ticket==9 && !strcmp(a,"b"));
    assert(voco_poll_event(a,128,b,128,&ticket)==VOCO_EV_DL_DONE);
    assert(voco_poll_event(a,128,b,128,&ticket)==VOCO_EV_TRANSCRIPT && ticket==7);
    assert(voco_poll_event(a,128,b,128,&ticket)==VOCO_EV_DL_PROGRESS && ticket==1);
    assert(!(voco_get_status_code() & (1<<18)));
    assert(!voco_valid_endpoint([NSURL URLWithString:@"http://localhost.example.org/"]));
    assert(voco_valid_endpoint([NSURL URLWithString:@"http://localhost:1234/"]));
    Method m = class_getClassMethod(NSURLSessionConfiguration.class,@selector(ephemeralSessionConfiguration));
    originalConfig = method_setImplementation(m,(IMP)fakeConfig);
    for (NSString *proto in @[@"openai", @"anthropic"]) {
        NSDictionary *body = [proto isEqual:@"openai"]
            ? @{@"choices":@[@{@"finish_reason":@"length", @"message":@{@"content":@"半句"}}]}
            : @{@"stop_reason":@"max_tokens", @"content":@[@{@"text":@"半句"}]};
        NSString *error = nil;
        NSData *json = [NSJSONSerialization dataWithJSONObject:body options:0 error:nil];
        assert(!voco_extract_ai_reply(200,json,proto,&error) && [error containsString:@"长度限制"]);
    }
    testLivePolish();
    g_ai_active_sid = 321;
    voco_ui_http_async(123,"https://voco.invalid","Accept: application/json","",15);
    voco_ui_http_async(124,"https://voco.invalid","Accept: application/json","{}",60);
    assert(!voco_events_pending());
    method_setImplementation(m,originalConfig);
    BOOL get=NO,post=NO;
    for (int i=0;i<250 && !(get && post);i++) {
        int kind=voco_poll_event(a,128,b,128,&ticket);
        if (!kind) { pump(0.01); continue; }
        assert(kind==VOCO_EV_UI_HTTP && !strcmp(b,"200"));
        if (ticket==123) get=!strcmp(a,"GET");
        if (ticket==124) post=!strcmp(a,"POST");
    }
    assert(get && post && g_ai_active_sid==321);
    g_ai_active_sid=0;
    voco_ui_reply(11,[NSMutableData dataWithLength:524289],200,nil);
    assert(voco_poll_event(a,128,b,128,&ticket)==VOCO_EV_UI_HTTP && ticket==11 && !strcmp(b,"-2") && !*a);
    int32_t before = voco_clipboard_revision();
    assert(voco_copy_result("first",before) && !voco_copy_result("late",before));
    assert([[testBoard stringForType:NSPasteboardTypeString] isEqual:@"first"]);
    [testBoard clearContents];
    [testBoard setString:@"1" forType:@"com.microsoft.VSCode.CopiedFromEmptySelection"];
    assert(voco_line_copy(testBoard) && !voco_sensitive_clipboard(testBoard));
    [testBoard clearContents];
    [testBoard setString:@"1" forType:@"org.nspasteboard.ConcealedType"];
    assert(voco_sensitive_clipboard(testBoard));
    [testBoard clearContents];
    puts("OK: 10000 progress events, ordered completion, concurrent HTTP, isolated dictation, clipboard revision");
}

static void testRuntime(void) {
    method_setImplementation(class_getInstanceMethod(NSWindow.class,@selector(orderFrontRegardless)),(IMP)skipFront);
    testInputMenu(); testLearningRules(); testRecordingHUD(); testCapture(); testExternal(); testRuntimeQueue(); testCliProbe();
    testAsrProtocols(); testCleanup(); testDraftBridge(); testRecovery(); testQueueAndClipboard();
    testHistoryExport(); testExportNotice(); testSounds(); testInputRouting(); testTabRoutes(); testAnnotationKey(); testWriting(); testReading();
    for (NSWindow *w in NSApp.windows) assert(!w.visible);
}
