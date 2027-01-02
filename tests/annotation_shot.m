// [INPUT]: 使用真实标注视图、合成按键、虚拟屏幕和私有剪贴板。
// [OUTPUT]: 验证窗口命中、跨窗裁剪与画布留白。检查自定义修饰键、授权与设置跳转、两侧 Option 分流、截图像素、屏幕选择和异步复制冲突。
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
    captureMarkedScreens(@[],VOCO_SHOT_SMART,^(NSString *value){ message=value; });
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

static NSDictionary *shotFixture(CGWindowID number, CGRect frame, int pid, NSInteger layer) {
    return @{(__bridge id)kCGWindowNumber:@(number), (__bridge id)kCGWindowOwnerPID:@(pid),
        (__bridge id)kCGWindowLayer:@(layer), (__bridge id)kCGWindowAlpha:@1,
        (__bridge id)kCGWindowBounds:CFBridgingRelease(CGRectCreateDictionaryRepresentation(frame))};
}

// ==== 模拟系统返回窗口、显示器和 Retina 图像 ====
@interface ShotContentStub : NSObject
@property NSRect frame;
@property CGDirectDisplayID displayID;
@property(copy) NSArray *displays;
@end
@implementation ShotContentStub
@end

static int shotFailure;
static NSMutableArray *shotCalls;
@implementation ShotFilterStub
- (float)pointPixelScale { return 2; }
- (instancetype)initWithDesktopIndependentWindow:(SCWindow *)window {
    if ((self = [super init])) _kind = 1;
    return self;
}
- (instancetype)initWithDisplay:(SCDisplay *)display includingWindows:(NSArray *)windows {
    if ((self = [super init])) _kind = 2;
    return self;
}
- (instancetype)initWithDisplay:(SCDisplay *)display excludingWindows:(NSArray *)windows {
    if ((self = [super init])) _kind = 3;
    return self;
}
+ (void)captureImageWithFilter:(ShotFilterStub *)filter configuration:(SCStreamConfiguration *)config
             completionHandler:(void (^)(CGImageRef,NSError *))done {
    assert(!config.showsCursor);
    [shotCalls addObject:@(filter.kind)];
    if (filter.kind == 1 && shotFailure) {
        done(NULL,[NSError errorWithDomain:SCStreamErrorDomain code:shotFailure userInfo:nil]);
        return;
    }
    if (filter.kind == 3) assert(NSEqualRects(config.sourceRect,NSMakeRect(100,80,240,160)));
    VocoShotLayer *base = shotBackground(NSMakeRect(0,0,config.width,config.height),1,NSColor.whiteColor);
    done(base.bitmap.CGImage,nil);
}
@end

static void checkShotRouting(void) {
    ShotContentStub *desktop = [ShotContentStub new], *window = [ShotContentStub new];
    desktop.frame = NSMakeRect(0,0,1000,700);
    desktop.displayID = 1;
    desktop.displays = @[desktop];
    window.frame = NSMakeRect(30,60,400,300);
    NSRect crop = NSMakeRect(100,460,240,160);
    NSDictionary *details = @{@1:@[[NSValue valueWithRect:crop]]};
    for (int path=0; path<5; path++) {
        shotCalls = [NSMutableArray array];
        shotFailure = path == 3 ? -1 : path == 4 ? SCStreamErrorUserDeclined : 0;
        NSArray *targets = path == 1 ? @[window,window] : path == 2 ? @[] : @[window];
        dispatch_semaphore_t ready = dispatch_semaphore_create(0);
        shotBackgrounds((id)desktop,targets,@[],[NSSet setWithObject:@1],details,crop,700,VOCO_SHOT_SMART,
            ^(NSArray<VocoShotLayer *> *layers, BOOL denied) {
            assert(denied == (path == 4));
            if (!denied) {
                assert(layers.count == 1 && layers.firstObject.bitmap);
                assert(layers.firstObject.bitmap.pixelsWide == (path == 0 ? 800 : 480));
            }
            dispatch_semaphore_signal(ready);
        });
        assert(!dispatch_semaphore_wait(ready,dispatch_time(DISPATCH_TIME_NOW,3*NSEC_PER_SEC)));
        NSArray *expected = @[@[@1],@[@2],@[@3],@[@1,@3],@[@1]][path];
        assert([shotCalls isEqual:expected]);
    }
    puts("OK: independent window, filtered multi-window crop, unknown window, one retry, denial stops capture");
}

static void checkShotScopes(void) {
    NSRect screen = NSMakeRect(-1200,-200,1200,900);
    NSRect first = NSMakeRect(-790,150,380,420);
    NSRect second = NSMakeRect(-1150,200,800,450);
    NSDictionary *front = shotFixture(10,first,753,0);
    NSDictionary *back = shotFixture(11,second,754,0);
    NSDictionary *panel = shotFixture(12,first,getpid(),10);
    NSArray *stack = @[panel,front,back];
    VocoAnnotation *a = [VocoAnnotation new], *b = [VocoAnnotation new];
    a.anchor = NSMakePoint(-620,460);
    b.anchor = NSMakePoint(-570,440);
    [a setFrame:NSMakeRect(-590,415,80,35) display:NO];
    [b setFrame:NSMakeRect(-530,360,80,35) display:NO];
    a.shotWindow = b.shotWindow = 10;
    assert(shotWindowAt(a.anchor,stack,800)==10);
    assert(shotWindowAt(a.anchor,@[shotFixture(15,first,555,5),front],800)==0);
    assert(shotTargets(@[a,b],stack,800).count==1);
    assert(!shotTargets(@[a,b],@[back],800).count);
    b.anchor = NSMakePoint(-900,340);
    b.shotWindow = 11;
    assert(shotTargets(@[a,b],stack,800).count==2);
    NSRect region = shotRegion(@[a,b]);
    assert(NSContainsRect(region,a.frame) && NSContainsRect(region,b.frame));
    assert(NSPointInRect(a.anchor,region) && NSPointInRect(b.anchor,region));
    NSRect frame = shotAppKitFrame(first,800);
    assert(NSEqualRects(frame,NSMakeRect(-790,230,380,420)));
    assert(NSEqualRects(shotSourceRect(screen,frame),NSMakeRect(410,50,380,420)));
    assert(NSEqualRects(shotCrop(VOCO_SHOT_SMART,screen,frame,region),region));
    assert(NSEqualRects(shotCrop(VOCO_SHOT_WINDOW,screen,frame,region),frame));
    assert(NSEqualRects(shotCrop(VOCO_SHOT_REGION,screen,frame,region),region));
    assert(NSEqualRects(shotCrop(VOCO_SHOT_SCREEN,screen,frame,region),screen));
    assert(NSEqualRects(shotDetail(a.anchor,screen),NSMakeRect(-740,380,240,160)));
    assert(NSIsEmptyRect(shotDetail(NSMakePoint(20,20),screen)));
    assert(NSEqualRects(shotDetail(NSMakePoint(-1199,-199),screen),NSMakeRect(-1200,-200,121,81)));
    VocoShotLayer *base = shotBackground(NSMakeRect(-80,0,100,80),2,NSColor.blackColor);
    VocoShotLayer *outside = shotBackground(NSMakeRect(35,20,60,24),1,NSColor.redColor);
    NSBitmapImageRep *result = [NSBitmapImageRep imageRepWithData:markedPNG(@[base],@[outside],YES)];
    assert(result.pixelsWide == 350 && result.pixelsHigh == 160);
    assert([result colorAtX:10 y:70].redComponent<.1);
    assert([result colorAtX:209 y:90].greenComponent>.95);
    assert(shotRed(result,NSMakeRect(235,80,45,20)) == 900);
    VocoShotLayer *far = shotBackground(NSMakeRect(800,0,100,80),1,NSColor.blackColor);
    NSBitmapImageRep *separate = [NSBitmapImageRep imageRepWithData:markedPNG(@[base,far],@[outside],YES)];
    assert([separate colorAtX:900 y:70].greenComponent>.95);
    puts("OK: window stacking, stale targets, smart detail, crop, negative origin, Retina padding and separate patches");
}

static void testAnnotationShot(void) {
    checkShotScopes();
    checkShotRouting();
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
    NSData *png = markedPNG(@[left,right],@[arrow,label],NO);
    if (getenv("VOCO_SHOT_SAMPLE")) assert([png writeToFile:@(getenv("VOCO_SHOT_SAMPLE")) atomically:YES]);
    NSBitmapImageRep *bitmap = [NSBitmapImageRep imageRepWithData:png];
    assert(bitmap.pixelsWide==720 && bitmap.pixelsHigh==360);
    assert(shotRed(bitmap,NSMakeRect(228,187,29,26))>8);
    assert(shotRed(bitmap,NSMakeRect(294,80,275,85))>120);
    assert(shotRed(bitmap,NSMakeRect(360,80,208,85))>50);
    assert([bitmap colorAtX:5 y:355].alphaComponent==0 && [bitmap colorAtX:5 y:5].redComponent>.95);
    NSBitmapImageRep *noArrow = [NSBitmapImageRep imageRepWithData:markedPNG(@[left,right],@[label],NO)];
    assert(!shotRed(noArrow,NSMakeRect(228,187,29,26)));
    assert(!markedPNG(@[left,[VocoShotLayer new]],@[label],NO));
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
