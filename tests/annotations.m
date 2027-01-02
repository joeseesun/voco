// [INPUT]: 复用 shelf.m 的私有粘贴板与模拟事件环境。
// [OUTPUT]: 核对关闭清屏后的按键复用。单独提供离屏标注键测试。隔离整理耗时。验证按键放行、选区改写、单按 Tab 收纳、置顶图片遮挡、标注编辑、菜单清屏及左 Option 连按。
// [POS]: 只调用原生事件处理函数，不向真实桌面发送点击。
// [PROTOCOL]: Update this header on change, then check AGENTS.md
static BOOL annotationMouse(VocoNative *native,CGEventType type,NSPoint point,double t) {
    CGEventRef event = CGEventCreateMouseEvent(NULL,type,voco_flip_screen_point(point),kCGMouseButtonLeft);
    CGEventSetTimestamp(event,(CGEventTimestamp)(t*1e9));
    BOOL passthrough = [native handleEventType:type event:event];
    CFRelease(event);
    return passthrough;
}
static BOOL tabEvent(VocoNative *native,NSPoint point,CGEventType type,CGEventFlags mods,BOOL repeat) {
    CGEventRef event = CGEventCreateKeyboardEvent(NULL,48,type==kCGEventKeyDown);
    CGEventSetLocation(event,voco_flip_screen_point(point));
    CGEventSetFlags(event,mods);
    CGEventSetIntegerValueField(event,kCGKeyboardEventAutorepeat,repeat);
    BOOL pass = [native handleEventType:type event:event];
    CFRelease(event);
    return pass;
}
static void pressTab(VocoNative *native,NSPoint point) {
    assert(!tabEvent(native,point,kCGEventKeyDown,0,NO));
    assert(!tabEvent(native,point,kCGEventKeyUp,0,NO) && !native.outputTabDown);
}
static void annotationCancel(VocoNative *native) {
    CGEventRef esc = CGEventCreateKeyboardEvent(NULL,53,true);
    assert(![native handleEventType:kCGEventKeyDown event:esc]);
    CFRelease(esc);
    assert(!VocoAnnotationBoard.shared.pending);
}
// ==== 让 AppKit 通过菜单项分发动作，验证目标与选择器 ====
static void checkClearMenu(VocoAnnotation *mark) {
    NSMenu *menu = mark.label.menu;
    [menu update];
    NSInteger remove = [menu indexOfItemWithTitle:@"移除这条标注"];
    NSInteger clear = [menu indexOfItemWithTitle:@"清空所有标注"];
    assert(remove >= 0 && clear == remove+2 && clear == menu.numberOfItems-1);
    assert([menu itemAtIndex:clear-1].isSeparatorItem);
    NSMenuItem *item = [menu itemAtIndex:clear];
    assert(item.isEnabled && item.target == VocoAnnotationBoard.shared && !item.keyEquivalent.length);
}
// ==== 标注落下后再次置顶图片。按窗口服务器的前后顺序检查遮挡 ====
static void checkPinnedImage(VocoAnnotation *mark) {
    NSPanel *image = [[NSPanel alloc] initWithContentRect:NSUnionRect(mark.frame, mark.linePanel.frame)
        styleMask:NSWindowStyleMaskNonactivatingPanel | NSWindowStyleMaskBorderless
        backing:NSBackingStoreBuffered defer:NO];
    image.contentView = [NSImageView imageViewWithImage:[NSImage imageNamed:NSImageNameApplicationIcon]];
    image.hidesOnDeactivate = NO;
    image.ignoresMouseEvents = YES;
    for (NSNumber *level in @[@(NSFloatingWindowLevel), @(NSFloatingWindowLevel + 2), @(NSStatusWindowLevel)]) {
        image.level = level.integerValue;
        [image orderFrontRegardless];
        pump(.05);
        NSArray *windows = CFBridgingRelease(CGWindowListCopyWindowInfo(kCGWindowListOptionOnScreenOnly,kCGNullWindowID));
        NSArray *ids = [windows valueForKey:(__bridge NSString *)kCGWindowNumber];
        NSUInteger label = [ids indexOfObject:@(mark.windowNumber)];
        NSUInteger arrow = [ids indexOfObject:@(mark.linePanel.windowNumber)];
        NSUInteger picture = [ids indexOfObject:@(image.windowNumber)];
        assert(picture != NSNotFound && label < arrow && arrow < picture);
        assert(mark.level < NSPopUpMenuWindowLevel && mark.linePanel.ignoresMouseEvents);
    }
    [image orderOut:nil];
}

static void markAt(VocoNative *native, NSPoint point) {
    native.capturing = native.finishing = YES;
    native.activeTrigger = VocoTriggerAnnotation;
    [native startOutputSession];
    [VocoAnnotationBoard.shared lockAt:point];
    [native showProcessing:@"识别中…"];
}
static void testAnnotations(void) {
    VocoAnnotationBoard *board = VocoAnnotationBoard.shared;
    VocoNative *native = [VocoNative alloc];
    g_output_mode = VOCO_OUTPUT_AUTO;
    g_collect = NO;
    NSRect area = NSScreen.screens.firstObject.visibleFrame;
    NSPoint center = NSMakePoint(NSMidX(area),NSMidY(area));
    NSPoint corner = NSMakePoint(NSMaxX(area)-2,NSMinY(area)+2);
    NSInteger before = testBoard.changeCount;
    NSString *text = @"这里的字体太小了";
    markAt(native,center);
    assert(native.annotationSession && !native.collectSession);
    assert(board.located && board.pending && board.preview.ignoresMouseEvents);
    capture(board.preview,@"place-preview");
    for (int i=0;i<2;i++) {
        assert(annotationMouse(native,kCGEventLeftMouseDown,corner,1+i*0.1));
        assert(annotationMouse(native,kCGEventLeftMouseUp,corner,1.02+i*0.1));
    }
    assert(tabEvent(native,corner,kCGEventKeyDown,0,NO));
    assert(!board.notes.count && !native.holdActive);
    assert(annotationMouse(native,kCGEventMouseMoved,corner,2));
    [native deliverFinalText:text fallback:nil];
    assert(board.notes.count == 1 && !board.pending && !board.preview.isVisible);
    VocoAnnotation *first = board.notes.firstObject;
    assert([first.label.text isEqual:text] && !first.canBecomeKeyWindow && !first.canBecomeMainWindow);
    assert(NSEqualPoints(center,first.anchor) && !NSPointInRect(center,first.frame));
    assert(first.linePanel.ignoresMouseEvents && first.linePanel.isVisible && first.label.colorIndex == 0);
    checkPinnedImage(first);
    [first setFrameOrigin:NSMakePoint(NSMinX(first.frame)+24,NSMinY(first.frame)+16)];
    [first redrawArrow];
    assert(NSEqualPoints(center,[first.linePanel convertPointToScreen:first.line.tip]));
    [first toggleArrow:nil];
    assert(!first.linePanel.isVisible);
    [first toggleArrow:nil];
    assert(first.linePanel.isVisible);
    checkPinnedImage(first);
    assert([board containsWindow:first.windowNumber]);
    assert(testBoard.changeCount == before);
    capture(first,@"place-light");
    [first chooseInk:[first.label.menu itemAtIndex:2]];
    assert(first.label.colorIndex==2 && first.line.colorIndex==2);
    capture(first,@"place-purple");
    markAt(native,corner);
    assert(board.pending && board.located && board.notes.count == 1);
    [native deliverFinalText:@"这一行去掉。\n这句话是什么意思？" fallback:nil];
    assert(!board.pending && board.notes.count == 2 && testBoard.changeCount == before);
    VocoAnnotation *second = board.notes.lastObject;
    assert(NSContainsRect(area,second.frame) && NSEqualPoints(second.anchor,corner) && second.label.colorIndex == 2);
    capture(second,@"place-lines");
    [second copyText:nil];
    assert([[testBoard stringForType:NSPasteboardTypeString] isEqual:second.label.text]);
    checkClearMenu(first);
    checkClearMenu(second);
    [second.label.menu performActionForItemAtIndex:[second.label.menu indexOfItemWithTitle:@"移除这条标注"]];
    assert(board.count == 1 && first.isVisible && first.linePanel.isVisible);
    assert(!second.isVisible && !second.linePanel.isVisible);
    markAt(native,corner);
    [native deliverFinalText:@"这句什么意思？" fallback:nil];
    VocoAnnotation *third = board.notes.lastObject;
    checkClearMenu(third);
    assert(board.count == 2 && third.isVisible && third.linePanel.isVisible);
    NSInteger unchanged = testBoard.changeCount;
    NSUInteger shelfCount = VocoShelfPanel.shared.count;
    [first.label.menu performActionForItemAtIndex:[first.label.menu indexOfItemWithTitle:@"清空所有标注"]];
    assert(!board.count && !first.isVisible && !third.isVisible);
    assert(!first.linePanel.isVisible && !third.linePanel.isVisible);
    assert(testBoard.changeCount == unchanged && VocoShelfPanel.shared.count == shelfCount);
    puts("OK: per-mark menu, single removal, clear all labels and arrows from an older mark");
    board.dark = NO;
    markAt(native,center);
    annotationCancel(native);
    assert(!board.notes.count && !board.preview.isVisible && !native.annotationSession);
    markAt(native,corner);
    [native deliverFinalText:@"" fallback:nil];
    assert(!board.pending && !board.notes.count);
    markAt(native,center);
    NSString *longText = [@"第一段。\n" stringByPaddingToLength:1100 withString:@"这是较长的语音输入，超出区域时要允许滚动。\n" startingAtIndex:0];
    [native deliverFinalText:longText fallback:nil];
    VocoAnnotation *longNote = board.notes.firstObject;
    assert(NSHeight(longNote.label.frame)>NSHeight(longNote.frame) && NSHeight(longNote.frame)<=280);
    capture(longNote,@"place-long");
    [longNote copyText:nil];
    assert([[testBoard stringForType:NSPasteboardTypeString] isEqual:longText]);
    checkClearMenu(longNote);
    [longNote.label.menu performActionForItemAtIndex:[longNote.label.menu indexOfItemWithTitle:@"清空所有标注"]];
    assert(!longNote.isVisible && !longNote.linePanel.isVisible && !board.count);
    g_collect = YES;
    [native startOutputSession];
    assert(!native.annotationSession && native.collectSession);
    g_collect = NO;
    g_output_mode = VOCO_OUTPUT_AUTO;
    [native startOutputSession];
    assert(!native.annotationSession && !native.collectSession && !board.pending);
    puts("OK: annotation placement, pre-ASR coordinates, click passthrough, fixed anchor, bounds, copy, cancel");
}

// ==== 不触碰真实输入框。仅在自动粘贴入口截取时间 ====
@interface TimedDictation : VocoNative
@property(nonatomic) double autoDelivered;
@end
@implementation TimedDictation
// 单独测量分流等待时间，词表回传在交付测试中验证。
- (void)prepareTranscript:(NSString *)text { [self deliverFinalText:text fallback:nil]; }
- (void)deliverFinalText:(NSString *)text fallback:(NSString *)fb {
    if (self.annotationSession || self.collectSession) {
        [super deliverFinalText:text fallback:fb];
    } else {
        self.autoDelivered = CACurrentMediaTime();
        self.capturing = self.finishing = NO;
        [self.hud hide];
    }
}
@end
static void stopped(TimedDictation *native, double age) {
    native.sessionId++;
    [native startOutputSession];
    native.capturing = native.finishing = YES;
    native.finishStartedAt = CACurrentMediaTime()-age;
    native.autoDelivered = 0;
    [native showProcessing:@"识别中…"];
}
static void checkDelivery(int32_t kind,NSString *expected) {
    char text[256];
    int32_t value;
    assert(voco_poll_event(text,sizeof(text),NULL,0,&value) == kind);
    if (expected) assert(!strcmp(text,expected.UTF8String));
    assert(voco_poll_event(text,sizeof(text),NULL,0,&value)==VOCO_EV_NONE);
}
static void testTabRoutes(void) {
    TimedDictation *native = [TimedDictation alloc];
    native.hud = [VocoHUD new];
    VocoAnnotationBoard *board = VocoAnnotationBoard.shared;
    NSInteger before = testBoard.changeCount;
    NSRect frame = NSScreen.screens.firstObject.visibleFrame;
    NSPoint target = NSMakePoint(NSMidX(frame),NSMidY(frame));
    NSPoint away = NSMakePoint(target.x+80,target.y+60);
    g_collect = NO;
    g_output_mode = VOCO_OUTPUT_AUTO;
    assert(tabEvent(native,target,kCGEventKeyDown,0,NO));
    stopped(native,0);
    [native finalizeTranscript:@"普通输入" fallback:nil];
    assert(!native.autoDelivered);
    pump(.41);
    double fast = native.autoDelivered-native.finishStartedAt;
    assert(fast >= .29 && fast < .41);
    stopped(native,.60);
    [native finalizeTranscript:@"慢识别" fallback:nil];
    assert(native.autoDelivered && native.autoDelivered-native.finishStartedAt < .65);
    printf("Fast ASR routed at %.1fms from stop. Slow ASR routed synchronously.\n",fast*1000);

    // 结果先到。选中文字不能触发改写，也不能落回原输入框。
    stopped(native,0);
    native.pendingSelection = @"原选区";
    [native finalizeTranscript:@"字体太小了" fallback:nil];
    for (NSNumber *flag in @[@(kCGEventFlagMaskShift),@(kCGEventFlagMaskAlternate),
            @(kCGEventFlagMaskCommand),@(kCGEventFlagMaskControl),@(kCGEventFlagMaskSecondaryFn)]) {
        assert(tabEvent(native,target,kCGEventKeyDown,flag.unsignedLongLongValue,NO));
    }
    assert(!native.annotationSession && !board.pending);
    pump(.10);
    assert(!tabEvent(native,target,kCGEventKeyDown,0,NO));
    assert(!tabEvent(native,away,kCGEventKeyDown,0,YES));
    assert(!tabEvent(native,away,kCGEventKeyDown,0,NO));
    assert(!native.annotationSession && native.collectSession && !board.pending && !native.pendingSelection);
    assert(!tabEvent(native,away,kCGEventKeyUp,0,NO));
    assert(annotationMouse(native,kCGEventMouseMoved,away,1));
    pump(.43);
    assert(!board.count && !native.autoDelivered && !native.ready && !board.pending);
    checkDelivery(VOCO_EV_SHELF_ADD,@"字体太小了");

    // 前一条等待粘贴的内容只能使用一次。
    native.ready = native.readyClickDown = YES;
    native.pendingReadyText = @"只收一句";
    NSUInteger previous = native.readyClickSeq;
    pressTab(native,target);
    assert(!native.ready && !native.pendingReadyText && !native.readyClickDown && previous != native.readyClickSeq);
    assert(!board.count && !board.pending);
    checkDelivery(VOCO_EV_SHELF_ADD,@"只收一句");
    assert(tabEvent(native,target,kCGEventKeyDown,0,NO));

    // 先按 Tab，再返回文字。收纳不等待第二次按键。
    stopped(native,.40);
    pressTab(native,target);
    [native finalizeTranscript:@"这行去掉" fallback:nil];
    assert(!board.count && !board.pending && !native.finishing && !native.autoDelivered);
    checkDelivery(VOCO_EV_SHELF_ADD,@"这行去掉");

    // 旧会话的异步返回必须丢弃。
    stopped(native,0);
    g_native = native;
    pressTab(native,target);
    assert(native.collectSession && !native.annotationSession && !board.pending);
    voco_complete_cloud_asr((int32_t)native.sessionId-1,"旧句",NULL);
    pump(.04);
    assert(native.finishing);
    voco_complete_cloud_asr((int32_t)native.sessionId,"收纳这一句",NULL);
    pump(.04);
    checkDelivery(VOCO_EV_SHELF_ADD,@"收纳这一句");
    assert(!native.finishing && !native.autoDelivered && !board.count);
    g_native = nil;

    // 持续输入中单按直接停录。使用 Apple 的延时回退，不开麦克风。
    native.liveText = @"持续输入";
    native.capturing = YES;
    native.locked = YES;
    native.sessionId++;
    [native startOutputSession];
    pressTab(native,target);
    assert(native.finishing && native.collectSession && !native.annotationSession && !board.pending);
    pump(.44);
    checkDelivery(VOCO_EV_SHELF_ADD,@"持续输入");
    assert(!board.pending && !board.count);
    native.liveText = @"";

    // 取消、改去向和下句相互独立。
    stopped(native,0);
    [native finalizeTranscript:@"取消后不应出现" fallback:nil];
    pressTab(native,target);
    annotationCancel(native);
    stopped(native,.5);
    pump(.4);
    checkDelivery(VOCO_EV_NONE,nil);
    [native finalizeTranscript:@"新句" fallback:nil];
    assert(native.autoDelivered && !board.count && !board.pending);
    assert(tabEvent(native,target,kCGEventKeyDown,0,NO));

    g_collect = YES;
    stopped(native,0);
    assert(tabEvent(native,target,kCGEventKeyDown,0,NO));
    [native finalizeTranscript:@"连续收纳" fallback:nil];
    checkDelivery(VOCO_EV_SHELF_ADD,@"连续收纳");
    g_collect = NO;
    assert(!native.annotationSession && !board.pending && g_output_mode == VOCO_OUTPUT_AUTO);
    assert(testBoard.changeCount == before);
    if (getenv("VOCO_SNAPSHOTS")) {
        native.liveText = @"这里的字体是不是太小了？请把这一段的说明文字放大。";
        stopped(native,.6);
        capture(native.hud.panel,@"tab-light");
        g_dark_theme = YES;
        native.liveText = @"";
        [native showProcessing:@"识别中…"];
        capture(native.hud.panel,@"tab-dark");
        g_dark_theme = NO;
        pressTab(native,target);
        capture(native.hud.panel,@"tab-collected");
        [native cancelSessionWithToast:nil];
    }
    puts("OK: one Tab collects without annotations, no key repeat, preserves modifiers, ignores stale ASR");
}

// ==== 只替代麦克风。走真实的按键、会话、停录和标注逻辑 ====
@interface AnnotationDictation : VocoNative
@end
@implementation AnnotationDictation
- (void)beginCaptureWithTrigger:(int32_t)trigger btn:(uint32_t)btn locked:(BOOL)locked allowCopy:(BOOL)allowCopy {
    if (trigger == VocoTriggerAnnotation) assert(locked && !allowCopy);
    [self prepareCaptureWithTrigger:trigger btn:btn locked:locked];
    self.liveText = @"这里需要加大字号";
}
@end
static void modifier(VocoNative *native, CGKeyCode code, CGEventFlags flags, NSPoint point) {
    CGEventRef event = CGEventCreateKeyboardEvent(NULL,code,flags!=0);
    CGEventSetType(event,kCGEventFlagsChanged);
    CGEventSetLocation(event,voco_flip_screen_point(point));
    CGEventSetFlags(event,flags);
    assert([native handleEventType:kCGEventFlagsChanged event:event]);
    CFRelease(event);
}
// ==== 已移除的组合键交还前台。移动鼠标不改变听写去向 ====
static void testInputRouting(void) {
    AnnotationDictation *native = [AnnotationDictation alloc];
    NSInteger before = testBoard.changeCount;
    for (NSNumber *key in @[@49, @17]) {
        CGEventRef event = CGEventCreateKeyboardEvent(NULL,key.intValue,true);
        CGEventSetFlags(event,kCGEventFlagMaskShift | (key.intValue == 49 ? kCGEventFlagMaskAlternate : kCGEventFlagMaskControl));
        assert([native handleEventType:kCGEventKeyDown event:event]);
        assert([native handleEventType:kCGEventKeyUp event:event]);
        CFRelease(event);
    }
    assert(!native.capturing && !native.sessionId);
    g_collect = NO;
    g_output_mode = VOCO_OUTPUT_AUTO;
    for (int trigger=0; trigger<3; trigger++) {
        [native beginCaptureWithTrigger:trigger btn:0 locked:NO allowCopy:YES];
        CGEventType drag = trigger==0 ? kCGEventLeftMouseDragged : trigger==1 ? kCGEventOtherMouseDragged : kCGEventMouseMoved;
        for (NSValue *point in @[[NSValue valueWithPoint:NSMakePoint(520,240)],
                                 [NSValue valueWithPoint:NSMakePoint(240,520)]]) {
            assert(annotationMouse(native,drag,point.pointValue,1));
            assert(native.capturing && !native.finishing && !native.annotationSession && !native.collectSession);
        }
        [native cancelSessionWithToast:nil];
    }
    // 长按左键或侧键说话，松开后按一次 Tab。下一句仍按正常听写处理。
    for (int trigger=0; trigger<2; trigger++) {
        [native beginCaptureWithTrigger:trigger btn:0 locked:NO allowCopy:YES];
        [native finishListening];
        assert(native.finishing && !native.annotationSession && !native.collectSession);
        pressTab(native,NSEvent.mouseLocation);
        [native finalizeTranscript:@"收下这句" fallback:nil];
        checkDelivery(VOCO_EV_SHELF_ADD,@"收下这句");
        assert(!VocoAnnotationBoard.shared.pending && !VocoAnnotationBoard.shared.count);
    }
    [native beginCaptureWithTrigger:2 btn:0 locked:YES allowCopy:YES];
    native.pendingSelection = @"这句话太长";
    [native finishListening];
    native.finishStartedAt -= .5; // 模拟识别耗时超过 Tab 的等待期。
    [native finalizeTranscript:@"缩短一下" fallback:nil];
    int32_t sid = 0;
    char instruction[64], selection[64];
    assert(voco_poll_event(instruction,sizeof(instruction),selection,sizeof(selection),&sid)==VOCO_EV_AI_REQUEST);
    assert(sid==native.sessionId && !strcmp(instruction,"缩短一下") && !strcmp(selection,"这句话太长"));
    [native cancelSessionWithToast:nil];
    checkDelivery(VOCO_EV_NONE,nil);
    assert(testBoard.changeCount==before);
    puts("OK: unused shortcuts pass through, pointer movement keeps dictation active, selection rewrite retains session");
}

// ==== 用真实面板核对清屏。探测双击期间不启动录音会话。 ====
static void tapLeftOption(VocoNative *native, NSPoint point) {
    modifier(native,58,kCGEventFlagMaskAlternate,point);
    modifier(native,58,0,point);
}
static void testDoubleOptionClear(void) {
    AnnotationDictation *native = [AnnotationDictation alloc];
    VocoAnnotationBoard *board = VocoAnnotationBoard.shared;
    NSRect area = NSScreen.screens.firstObject.visibleFrame;
    NSPoint p = NSMakePoint(NSMidX(area), NSMidY(area));
    NSPoint q = NSMakePoint(p.x + 100,p.y + 80);
    assert(g_enabled && g_hotkey_mode == 0 && g_annotation_hotkey == 1 && !board.count);
    NSInteger clipboard = testBoard.changeCount;
    NSUInteger shelf = VocoShelfPanel.shared.count;
    [board lockAt:p]; [board acceptText:@"第一条" onPlacement:nil];
    [board lockAt:q]; [board acceptText:@"第二条" onPlacement:nil];
    VocoAnnotation *first = board.notes.firstObject, *last = board.notes.lastObject;
    assert(board.count == 2 && first.linePanel.visible && last.linePanel.visible);

    // 第二次与其他键组合时，撤销第一次单按，不误清、不延迟开麦。
    tapLeftOption(native,p);
    modifier(native,58,kCGEventFlagMaskAlternate,p);
    assert(tabEvent(native,p,kCGEventKeyDown,kCGEventFlagMaskAlternate,NO));
    modifier(native,58,0,p);
    assert(!native.annotationTapTimer && board.count == 2 && !native.sessionId);
    tapLeftOption(native,p);
    assert(native.annotationTapTimer.valid && !native.capturing);
    assert(annotationMouse(native,kCGEventMouseMoved,q,2));
    tapLeftOption(native,q);
    assert(!board.count && !first.visible && !last.visible && !first.linePanel.visible && !last.linePanel.visible);
    pump(.42);
    assert(!native.sessionId && !native.capturing && !native.finishing && !board.pending);
    assert(clipboard == testBoard.changeCount && shelf == VocoShelfPanel.shared.count);
    checkDelivery(VOCO_EV_NONE,nil);

    // 两次按键间隔超过连按窗口，第二次按下仍取鼠标位置。
    [board lockAt:p]; [board acceptText:@"保留" onPlacement:nil];
    tapLeftOption(native,p);
    pump(.42);
    assert(native.capturing && native.annotationSession && board.count == 1);
    modifier(native,58,kCGEventFlagMaskAlternate,q);
    modifier(native,58,0,p);
    assert(native.finishing && board.located && NSEqualPoints(board.anchor,q) && board.count == 1);
    annotationCancel(native);
    // 关闭清屏后，左 Option 听写不再等待第二次按键。
    g_annotation_hotkey = 9;
    g_clear_hotkey = 7;
    g_hotkey_mode = 1;
    tapLeftOption(native,p);
    assert(native.capturing && !native.annotationSession && board.count == 1);
    annotationCancel(native);
    g_hotkey_mode = 0;
    g_clear_hotkey = 1;
    tapLeftOption(native,p);
    tapLeftOption(native,p);
    assert(!board.count && !native.capturing && !native.annotationTapTimer);
    g_annotation_hotkey = 1;
    puts("OK: double left Option clears only marks, preserves shelf and clipboard, no recording, chords and dictation safe");
}

static void testAnnotationKey(void) {
    AnnotationDictation *native = [AnnotationDictation alloc];
    VocoAnnotationBoard *board = VocoAnnotationBoard.shared;
    NSRect frame = NSScreen.screens.firstObject.visibleFrame;
    NSPoint target = NSMakePoint(NSMidX(frame),NSMidY(frame));
    NSPoint away = NSMakePoint(target.x+120,target.y+60);
    NSInteger before = testBoard.changeCount;
    CGEventFlags opt = kCGEventFlagMaskAlternate;
    assert(g_annotation_hotkey == 1 && g_hotkey_mode == 0);
    g_output_mode = VOCO_OUTPUT_AUTO;
    g_collect = YES;
    g_enabled = NO;
    modifier(native,58,opt,target);
    modifier(native,58,0,target);
    assert(!native.capturing);
    g_enabled = YES;
    // 组合键、带修饰键的点击和滚动不启动标注。
    modifier(native,58,opt,away);
    CGEventRef scroll = CGEventCreateScrollWheelEvent(NULL,kCGScrollEventUnitLine,1,1);
    assert([native handleEventType:kCGEventScrollWheel event:scroll]);
    CFRelease(scroll);
    modifier(native,58,0,away);
    modifier(native,58,opt,away);
    assert(tabEvent(native,away,kCGEventKeyDown,opt,NO));
    modifier(native,58,0,away);
    modifier(native,58,opt,away);
    modifier(native,56,opt | kCGEventFlagMaskShift,away);
    modifier(native,56,opt,away);
    modifier(native,58,0,away);
    modifier(native,58,opt,away);
    assert(annotationMouse(native,kCGEventLeftMouseDown,away,1));
    assert(annotationMouse(native,kCGEventLeftMouseUp,away,1.1));
    modifier(native,58,0,away);
    assert(!native.capturing && !native.sessionId);
    modifier(native,58,opt,away);
    modifier(native,58,0,away);
    assert(native.capturing && native.locked && native.annotationSession && !native.collectSession);
    assert(tabEvent(native,target,kCGEventKeyDown,0,NO) && !native.finishing);
    assert(annotationMouse(native,kCGEventMouseMoved,target,2));
    assert(native.capturing && !board.pending);
    modifier(native,58,opt,away);
    assert(tabEvent(native,away,kCGEventKeyDown,opt,NO));
    modifier(native,58,0,away);
    assert(!native.finishing && native.capturing);
    modifier(native,58,opt,target);
    modifier(native,58,0,away);
    assert(native.finishing && board.located && !board.count);
    assert(annotationMouse(native,kCGEventMouseMoved,away,3));
    [native finalizeTranscript:native.liveText fallback:nil];
    assert(board.count == 1 && NSEqualPoints(board.notes.firstObject.anchor,target));
    assert(!board.pending && !native.ready && !native.capturing && g_collect);
    checkDelivery(VOCO_EV_TRANSCRIPT,native.liveText);
    [board clearAll:nil];
    g_collect = NO;

    // 普通听写不被标注键打断。改键后禁用旧键。
    modifier(native,61,opt,target);
    modifier(native,61,0,target);
    assert(native.capturing && !native.annotationSession && native.locked);
    modifier(native,58,opt,target);
    modifier(native,58,0,target);
    assert(native.capturing && !native.annotationSession && !native.finishing);
    annotationCancel(native);
    g_annotation_hotkey = 9;
    modifier(native,58,opt,target);
    modifier(native,58,0,target);
    assert(!native.capturing);
    modifier(native,59,kCGEventFlagMaskControl,target);
    modifier(native,59,0,target);
    assert(native.capturing && native.annotationSession);
    annotationCancel(native);
    modifier(native,59,kCGEventFlagMaskControl,away);
    modifier(native,59,0,away);
    modifier(native,59,kCGEventFlagMaskControl,target);
    modifier(native,59,0,target);
    assert(board.located && native.finishing);
    annotationCancel(native);
    pump(.42);
    checkDelivery(VOCO_EV_NONE,nil);
    assert(!board.count && !native.capturing && testBoard.changeCount == before);
    g_annotation_hotkey = 1;
    puts("OK: voice annotation toggles, anchors on second press, ignores chords, isolates dictation and cancels");
}

// ==== 在测试进程内向真实标注窗口分发事件 ====
static void markMouse(NSWindow *window, NSEventType type, NSPoint point, NSInteger clicks) {
    [NSApp sendEvent:[NSEvent mouseEventWithType:type location:point modifierFlags:0
        timestamp:NSProcessInfo.processInfo.systemUptime windowNumber:window.windowNumber context:nil
        eventNumber:1 clickCount:clicks pressure:type == NSEventTypeLeftMouseUp ? 0 : 1]];
}
static void markKey(NSWindow *window, unsigned short code, NSString *text, NSEventModifierFlags mods) {
    [NSApp sendEvent:[NSEvent keyEventWithType:NSEventTypeKeyDown location:NSZeroPoint modifierFlags:mods
        timestamp:NSProcessInfo.processInfo.systemUptime windowNumber:window.windowNumber context:nil
        characters:text charactersIgnoringModifiers:text isARepeat:NO keyCode:code]];
}
static void testMarkEditing(void) {
    VocoAnnotationBoard *board = VocoAnnotationBoard.shared;
    NSRect area = NSScreen.screens.firstObject.visibleFrame;
    NSPoint anchor = NSMakePoint(NSMidX(area),NSMidY(area));
    __block int recorded = 0;
    NSInteger before = testBoard.changeCount;
    board.dark = NO;
    [board lockAt:anchor];
    [board acceptText:@"这里的字太小了" onPlacement:^{ recorded++; }];
    VocoAnnotation *m = board.notes.lastObject;
    pump(.04);
    NSPoint hit = NSMakePoint(47,NSMidY(m.contentView.bounds));
    NSRect original = m.frame;
    markMouse(m,NSEventTypeLeftMouseDown,hit,1);
    markMouse(m,NSEventTypeLeftMouseDragged,NSMakePoint(hit.x+20,hit.y+8),1);
    markMouse(m,NSEventTypeLeftMouseUp,hit,1);
    assert(!board.editing && !m.canBecomeKeyWindow && !NSEqualRects(original,m.frame));
    assert(NSEqualPoints(anchor,m.anchor));
    for (int i=1;i<=2;i++) {
        markMouse(m,NSEventTypeLeftMouseDown,hit,i);
        markMouse(m,NSEventTypeLeftMouseUp,hit,i);
        assert(board.editing == (i == 2));
    }
    pump(.04);
    assert(m.editor && m.firstResponder == m.editor && m.isKeyWindow);
    assert(!m.editor.selectedRange.length && m.editor.selectedRange.location > 0 &&
        m.editor.selectedRange.location < m.label.text.length);
    capture(m,@"edit-light");
    AnnotationDictation *native = [AnnotationDictation alloc];
    tapLeftOption(native,anchor);
    tapLeftOption(native,anchor);
    assert(board.editing && board.count == 1 && !native.annotationTapTimer);
    assert(!native.capturing && tabEvent(native,anchor,kCGEventKeyDown,0,NO));
    markKey(m,0,@"a",NSEventModifierFlagCommand);
    assert(m.editor.selectedRange.length == m.label.text.length);
    [m.editor setMarkedText:@"zi" selectedRange:NSMakeRange(2,0) replacementRange:m.editor.selectedRange];
    assert(m.editor.hasMarkedText && board.editing);
    [m.editor insertText:@"字号调大" replacementRange:NSMakeRange(NSNotFound,0)];
    assert(!m.editor.hasMarkedText);
    CGFloat singleHeight = NSHeight(m.frame);
    markKey(m,36,@"\r",NSEventModifierFlagShift);
    [m.editor insertText:@"这行去掉" replacementRange:m.editor.selectedRange];
    assert(NSHeight(m.frame) > singleHeight);
    capture(m,@"edit-multiline");
    markKey(m,36,@"\r",0);
    NSString *updated = @"字号调大\n这行去掉";
    assert(!board.editing && !m.isKeyWindow && !m.canBecomeKeyWindow && m.isVisible);
    assert([m.label.text isEqual:updated] && [m.label.accessibilityValue isEqual:updated]);
    assert(m.linePanel.isVisible && NSEqualPoints(m.anchor,anchor) && recorded == 1);
    assert(!m.insideMonitor && !m.outsideMonitor && testBoard.changeCount == before);
    capture(m,@"edited");
    [m copyText:nil];
    assert([[testBoard stringForType:NSPasteboardTypeString] isEqual:updated]);
    NSRect savedFrame = m.frame;
    board.dark = YES;
    [m.label.menu update];
    [m.label.menu performActionForItemAtIndex:[m.label.menu indexOfItemWithTitle:@"编辑文字"]];
    assert(board.editing && m.editor.selectedRange.length == updated.length);
    assert(!m.editor.undoManager.canUndo);
    [m.editor insertText:@"这里用标题字号" replacementRange:m.editor.selectedRange];
    pump(.02);
    markKey(m,6,@"z",NSEventModifierFlagCommand);
    assert([m.editor.string isEqual:updated]);
    markKey(m,6,@"z",NSEventModifierFlagCommand | NSEventModifierFlagShift);
    assert([m.editor.string isEqual:@"这里用标题字号"]);
    capture(m,@"edit-dark");
    markKey(m,53,@"\033",0);
    assert(!board.editing && NSEqualRects(savedFrame,m.frame) && [m.label.text isEqual:updated]);
    [m editText:nil];
    [m.editor insertText:@" \n" replacementRange:m.editor.selectedRange];
    [m saveText:nil];
    assert([m.label.text isEqual:updated] && !board.editing);
    [m toggleArrow:nil];
    [m editText:nil];
    NSString *longText = [@"字" stringByPaddingToLength:500 withString:@"长句测试" startingAtIndex:0];
    [m.editor insertText:longText replacementRange:m.editor.selectedRange];
    assert(NSHeight(m.frame) <= 244 && NSHeight(m.editor.frame) > NSHeight(m.frame));
    VocoMarkPanel *other = [VocoMarkPanel new];
    [other orderFrontRegardless];
    markMouse(other,NSEventTypeLeftMouseDown,NSMakePoint(30,30),1);
    markMouse(other,NSEventTypeLeftMouseUp,NSMakePoint(30,30),1);
    [other orderOut:nil];
    assert(!board.editing && [m.label.text isEqual:longText] && recorded == 1);
    assert(!m.linePanel.isVisible && NSHeight(m.frame) <= 260 && NSHeight(m.label.frame) > 260);
    [m editText:nil];
    [board clearAll:nil];
    assert(!board.editing && !board.count && !m.outsideMonitor && !m.insideMonitor && !m.isVisible);
    puts("OK: annotation drag, double-click caret, marked text, multiline commit, cancel, outside click, copy, clear");
}
