// [INPUT]: 使用真实标注视图、合成按键、虚拟屏幕和私有剪贴板。
// [OUTPUT]: 检查自定义修饰键、授权与设置跳转、两侧 Option 分流、截图像素、屏幕选择和异步复制冲突。
// [POS]: shelf.m 的独立离屏进程。禁止显示窗口和请求屏幕权限。
// [PROTOCOL]: Update this header on change, then check AGENTS.md
@interface ShotKeys : AnnotationDictation
@property(nonatomic) NSUInteger shots;
@end
@implementation ShotKeys
- (BOOL)recordingReadKey { return self.readRecordUntil > CACurrentMediaTime(); }
- (void)copyMarkedScreens { self.shots++; }
@end

static void shotSkipFront(id obj, SEL op) {}
static BOOL shotHasMarks(VocoAnnotationBoard *board, SEL op) { return board.count > 0; }
static void tapRightOption(VocoNative *native) {
    modifier(native,61,kCGEventFlagMaskAlternate,NSZeroPoint);
    modifier(native,61,0,NSZeroPoint);
}
static void checkCustomKeys(void) {
    ShotKeys *native = [ShotKeys alloc];
    g_hotkey_mode = g_clear_hotkey = 7;
    for (NSNumber *mode in @[@0,@1,@2,@3,@4,@8,@9,@10,@11]) {
        g_annotation_hotkey = g_shot_hotkey = mode.intValue;
        CGKeyCode code = voco_hotkey_code(mode.intValue);
        CGEventFlags flag = voco_hotkey_flag(mode.intValue);
        NSUInteger before = native.shots;
        for (int i=0; i<2; i++) {
            modifier(native,code,flag,NSZeroPoint);
            modifier(native,code,0,NSZeroPoint);
        }
        assert(native.shots==before+1 && !native.capturing && !native.annotationTapTimer);
    }
    g_shot_hotkey = 7;
    g_annotation_hotkey = 11;
    for (int first=56; first<=60; first+=4) {
        modifier(native,first,kCGEventFlagMaskShift,NSZeroPoint);
        modifier(native,116-first,kCGEventFlagMaskShift,NSZeroPoint);
        modifier(native,56,kCGEventFlagMaskShift,NSZeroPoint);
        modifier(native,60,0,NSZeroPoint);
        assert(!native.capturing && !native.annotationKeyArmed);
    }
    tapRightOption(native); tapRightOption(native);
    assert(native.shots==9 && !native.capturing && !native.annotationTapTimer);
    modifier(native,60,kCGEventFlagMaskShift,NSZeroPoint);
    modifier(native,60,0,NSZeroPoint);
    assert(native.annotationSession && native.capturing);
    [native cancelSessionWithToast:nil];
    g_hotkey_mode = g_shot_hotkey = 0;
    g_annotation_hotkey = g_clear_hotkey = 1;
}

static void checkShotKeys(VocoAnnotation *note) {
    ShotKeys *native = [ShotKeys alloc];
    VocoAnnotationBoard *board = VocoAnnotationBoard.shared;
    tapRightOption(native);
    assert(native.annotationTapTimer.valid && !native.capturing);
    tapRightOption(native);
    pump(.38);
    assert(native.shots==1 && !native.sessionId && board.count==1 && !native.annotationTapTimer);
    tapRightOption(native);
    pump(.4);
    assert(native.locked && native.capturing && !native.annotationSession);
    [native cancelSessionWithToast:nil];
    modifier(native,61,kCGEventFlagMaskAlternate,NSZeroPoint);
    pump(.26);
    assert(native.capturing && !native.locked && !native.annotationSession);
    modifier(native,61,0,NSZeroPoint);
    assert(native.finishing);
    [native cancelSessionWithToast:nil];

    // 长按已经开始录音后再打组合键，也不提交误录。
    modifier(native,61,kCGEventFlagMaskAlternate,NSZeroPoint);
    pump(.26);
    assert(native.capturing && !native.locked);
    assert(tabEvent(native,NSZeroPoint,kCGEventKeyDown,kCGEventFlagMaskAlternate,NO));
    modifier(native,61,0,NSZeroPoint);
    assert(!native.capturing && !native.finishing && !native.annotationTapTimer);

    // 两侧交替、第二次组成快捷键、编辑、转写和朗读录键均不截屏。
    tapLeftOption(native,NSZeroPoint);
    tapRightOption(native);
    modifier(native,61,kCGEventFlagMaskAlternate,NSZeroPoint);
    assert(tabEvent(native,NSZeroPoint,kCGEventKeyDown,kCGEventFlagMaskAlternate,NO));
    modifier(native,61,0,NSZeroPoint);
    assert(!native.annotationTapTimer && !native.capturing && native.shots==1 && board.count==1);
    tapRightOption(native);
    modifier(native,61,kCGEventFlagMaskAlternate,NSZeroPoint);
    [native handleEventType:kCGEventTapDisabledByTimeout event:NULL];
    assert(!native.hotkeyDown && !native.hotkeyTimer && !native.annotationTapTimer);
    board.editingNote = note;
    tapRightOption(native); tapRightOption(native);
    board.editingNote = nil;
    native.finishing = YES;
    tapRightOption(native); tapRightOption(native);
    native.finishing = NO;
    native.readRecordUntil = CACurrentMediaTime()+1;
    tapRightOption(native); tapRightOption(native);
    native.readRecordUntil = 0;
    assert(native.shots==1 && !native.capturing && !native.annotationTapTimer);

    g_hotkey_single_tap = NO;
    tapRightOption(native); tapRightOption(native);
    assert(native.shots==1 && native.capturing && native.locked && !native.hasLastTap);
    [native cancelSessionWithToast:nil];
    g_hotkey_single_tap = YES;
    g_hotkey_mode = 4;
    g_annotation_hotkey = 0;
    tapRightOption(native); tapRightOption(native);
    assert(native.shots==2 && !native.capturing);
    tapRightOption(native); pump(.38);
    assert(native.annotationSession);
    [native cancelSessionWithToast:nil];
    g_annotation_hotkey = 1;
    g_hotkey_mode = 0;
    tapLeftOption(native,NSZeroPoint); tapLeftOption(native,NSZeroPoint);
    assert(!board.count);
    tapRightOption(native);
    assert(native.capturing && native.locked && native.shots==2);
    [native cancelSessionWithToast:nil];
    puts("OK: double right captures, single/hold dictate, left clears, chords and active sessions isolated");
}

static VocoShotLayer *shotBackground(NSRect frame, int scale, NSColor *color) {
    VocoShotLayer *layer = [VocoShotLayer new];
    layer.frame = frame;
    layer.bitmap = [[NSBitmapImageRep alloc] initWithBitmapDataPlanes:NULL
        pixelsWide:NSWidth(frame)*scale pixelsHigh:NSHeight(frame)*scale bitsPerSample:8 samplesPerPixel:4
        hasAlpha:YES isPlanar:NO colorSpaceName:NSDeviceRGBColorSpace bytesPerRow:0 bitsPerPixel:0];
    [NSGraphicsContext saveGraphicsState];
    NSGraphicsContext.currentContext = [NSGraphicsContext graphicsContextWithBitmapImageRep:layer.bitmap];
    [color setFill];
    NSRectFill(NSMakeRect(0,0,layer.bitmap.pixelsWide,layer.bitmap.pixelsHigh));
    [NSGraphicsContext restoreGraphicsState];
    return layer;
}
static NSUInteger shotRed(NSBitmapImageRep *bitmap, NSRect box) {
    NSUInteger count = 0;
    for (int x=NSMinX(box);x<NSMaxX(box);x++) for (int y=NSMinY(box);y<NSMaxY(box);y++) {
        NSColor *color = [bitmap colorAtX:x y:y];
        if (color.redComponent>.7 && color.greenComponent<.35 && color.blueComponent<.35) count++;
    }
    return count;
}

// ==== 仅截获设置链接。禁止离屏测试打开真实窗口 ====
static NSUInteger shotOpens;
static BOOL shotCanOpen;
static BOOL shotOpenSettings(id obj, SEL op, NSURL *url) {
    assert(NSThread.isMainThread);
    assert([url.absoluteString isEqual:@"x-apple.systempreferences:com.apple.preference.security?Privacy_ScreenCapture"]);
    shotOpens++;
    return shotCanOpen;
}

static void checkShotPermission(void) {
    Method open = class_getInstanceMethod(NSWorkspace.class,@selector(openURL:));
    IMP original = method_setImplementation(open,(IMP)shotOpenSettings);
    NSInteger revision = testBoard.changeCount;
    __block NSString *message = nil;
    captureMarkedScreens(@[],^(NSString *value){ message=value; });
    assert([message containsString:@"没有标注"] && !shotRequests && !shotOpens);
    shotAllowed=YES;
    assert(!shotPermissionHint() && !shotRequests && !shotOpens);
    shotAllowed=NO;
    shotGrant=YES;
    assert([shotPermissionHint() containsString:@"已授权"] && shotRequests==1 && !shotOpens);
    shotGrant=NO;
    shotCanOpen=YES;
    assert([shotPermissionHint() containsString:@"请允许 Voco"] && shotRequests==2 && shotOpens==1);
    shotCanOpen=NO;
    assert([shotPermissionHint() containsString:@"隐私与安全"] && shotRequests==3 && shotOpens==2);
    assert(shotAccessDenied([NSError errorWithDomain:SCStreamErrorDomain code:SCStreamErrorUserDeclined userInfo:nil]));
    assert(!shotAccessDenied([NSError errorWithDomain:NSCocoaErrorDomain code:SCStreamErrorUserDeclined userInfo:nil]));
    assert(!shotAccessDenied([NSError errorWithDomain:SCStreamErrorDomain code:SCStreamErrorMissingEntitlements userInfo:nil]));
    assert(!shotAccessDenied(nil) && testBoard.changeCount==revision);
    method_setImplementation(open,original);
    puts("OK: no marks, granted, first grant, denied, recording settings link, fallback and capture errors");
}

static void testAnnotationShot(void) {
    checkShotPermission();
    g_haptics_enabled = NO;
    g_sound_enabled = NO;
    method_setImplementation(class_getInstanceMethod(NSWindow.class,@selector(orderFrontRegardless)),(IMP)shotSkipFront);
    method_setImplementation(class_getInstanceMethod(VocoAnnotationBoard.class,@selector(hasVisibleMarks)),(IMP)shotHasMarks);
    VocoAnnotationBoard *board = VocoAnnotationBoard.shared;
    NSRect area = NSScreen.screens.firstObject.visibleFrame;
    NSPoint point = NSMakePoint(NSMidX(area),NSMidY(area));
    [board lockAt:point]; [board acceptText:@"字号再大一点" onPlacement:nil];
    VocoAnnotation *note = board.notes.firstObject;
    assert(!note.visible && !note.linePanel.visible);
    assert(shotIncludesScreen(area,board.notes));
    assert(!shotIncludesScreen(NSOffsetRect(area,-NSWidth(area),0),board.notes));
    VocoShotLayer *label = shotPanel(note), *arrow = shotPanel(note.linePanel);
    assert(label && arrow);
    NSPoint shift = NSMakePoint(-point.x-60,-point.y+60);
    label.frame = NSOffsetRect(label.frame,shift.x,shift.y);
    arrow.frame = NSOffsetRect(arrow.frame,shift.x,shift.y);
    VocoShotLayer *left = shotBackground(NSMakeRect(-180,0,180,160),1,NSColor.whiteColor);
    VocoShotLayer *right = shotBackground(NSMakeRect(0,-20,180,160),2,NSColor.lightGrayColor);
    NSData *png = markedPNG(@[left,right],@[arrow,label]);
    if (getenv("VOCO_SHOT_SAMPLE")) assert([png writeToFile:@(getenv("VOCO_SHOT_SAMPLE")) atomically:YES]);
    NSBitmapImageRep *bitmap = [NSBitmapImageRep imageRepWithData:png];
    assert(bitmap.pixelsWide==720 && bitmap.pixelsHigh==360);
    assert(shotRed(bitmap,NSMakeRect(228,187,29,26))>8);
    assert(shotRed(bitmap,NSMakeRect(294,80,275,85))>120);
    assert(shotRed(bitmap,NSMakeRect(360,80,208,85))>50);
    assert([bitmap colorAtX:5 y:355].alphaComponent==0 && [bitmap colorAtX:5 y:5].redComponent>.95);
    NSBitmapImageRep *noArrow = [NSBitmapImageRep imageRepWithData:markedPNG(@[left,right],@[label])];
    assert(!shotRed(noArrow,NSMakeRect(228,187,29,26)));
    assert(!markedPNG(@[left,[VocoShotLayer new]],@[label]));
    NSInteger before = testBoard.changeCount;
    copyMarkedPNG(nil,testBoard,before);
    assert(testBoard.changeCount==before);
    copyMarkedPNG(png,testBoard,before);
    assert([[testBoard dataForType:NSPasteboardTypePNG] isEqual:png]);
    [testBoard clearContents]; [testBoard setString:@"新内容" forType:NSPasteboardTypeString];
    copyMarkedPNG(png,testBoard,before);
    assert([[testBoard stringForType:NSPasteboardTypeString] isEqual:@"新内容"]);
    puts("OK: real annotation and arrow pixels, negative screen origin, Retina, pasteboard revision, missing frame");
    checkCustomKeys();
    checkShotKeys(note);
}
