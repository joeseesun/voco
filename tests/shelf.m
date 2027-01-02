// [INPUT]: 在独立进程中注入识别结果，不启动全局监听和麦克风。
// [OUTPUT]: 验证空闲时仅 Agent 请求也能唤醒隐藏窗口的事件循环。离屏验证收纳篮开合、连发、改键和关闭。离屏截图替换系统采集接口。VOCO_RECOVERY_OFFSCREEN 单测恢复目录。VOCO_RUNTIME_OFFSCREEN 分发运行时测试。离屏验证收纳篮和菜单的设置快捷键。按原始索引核对表格复用。验证终稿导出、文件入口、点击开合与整篮拖出。检查提示音资源和静音。验证工具探测隔离、设置窗口的应用模式、写作工具、改词学习、听写整理、重试、识别协议、Tab 收纳、显隐、复制、拖出、标注编辑和磁盘权限。
// [POS]: VOCO_SHOT_OFFSCREEN 隔离截图测试。用模拟授权替代系统请求。只供本地测试。与签名应用分开编译。
// 离屏检查设置窗口的标题栏与内容拖动范围。
// [PROTOCOL]: Update this header on change, then check AGENTS.md
// 此处以头文件方式引入实现，避免将实现文件当成对外的空值约束。
#pragma clang diagnostic push
#pragma clang diagnostic ignored "-Wnullability-completeness"
#import "../Native/voco_mac.m"
#pragma clang diagnostic pop
#import "../Native/voco_shelf.m"
// ==== 测试进程禁止申请系统录屏权限 ====
static BOOL shotAllowed, shotGrant;
static NSUInteger shotRequests;
#define CGPreflightScreenCaptureAccess() shotAllowed
#define CGRequestScreenCaptureAccess() (shotRequests++, shotGrant)
#import <ScreenCaptureKit/ScreenCaptureKit.h>
// ==== 不向 WindowServer 请求任何屏幕像素 ====
@interface ShotFilterStub : NSObject
@property NSInteger kind;
@property(readonly) float pointPixelScale;
- (instancetype)initWithDesktopIndependentWindow:(SCWindow *)window;
- (instancetype)initWithDisplay:(SCDisplay *)display includingWindows:(NSArray *)windows;
- (instancetype)initWithDisplay:(SCDisplay *)display excludingWindows:(NSArray *)windows;
+ (void)captureImageWithFilter:(ShotFilterStub *)filter configuration:(SCStreamConfiguration *)config
             completionHandler:(void (^)(CGImageRef,NSError *))done;
@end
#define SCContentFilter ShotFilterStub
#define SCScreenshotManager ShotFilterStub
#import "../Native/voco_annotations.m"
#undef SCScreenshotManager
#undef SCContentFilter
#undef CGRequestScreenCaptureAccess
#undef CGPreflightScreenCaptureAccess
#include <assert.h>

uint64_t blood_ui_set_visible(uint64_t host,uint64_t visible) { return 0; }
static int32_t agentPending;
static unsigned agentTicks;
int32_t voco_agent_pending(void) { return agentPending; }
uint64_t blood_ui_post_event(uint64_t host,uint64_t kind,uint64_t mods,int64_t a,int64_t b) {
    if (host == 42 && kind == 1) agentTicks++;
    return 0;
}

static void testAgentWake(void) {
    assert(!voco_events_pending() && !g_ui_host && !g_quitting);
    g_ui_host = 42;
    g_first_tick_seen = YES;
    voco_wake_if_needed();
    assert(agentTicks == 0);
    agentPending = 1;
    voco_wake_if_needed();
    assert(agentTicks == 1);
    agentPending = 0;
    voco_wake_if_needed();
    assert(agentTicks == 1);
    g_ui_host = 0;
    g_first_tick_seen = NO;
}

static NSPasteboard *testBoard;
static NSPasteboard *privateBoard(id obj, SEL op) { return testBoard; }
static void pump(double seconds) {
    NSDate *end = [NSDate dateWithTimeIntervalSinceNow:seconds];
    while (end.timeIntervalSinceNow > 0) {
        NSEvent *event = [NSApp nextEventMatchingMask:NSEventMaskAny untilDate:end inMode:NSDefaultRunLoopMode dequeue:YES];
        if (event) [NSApp sendEvent:event];
    }
}
static void capture(NSPanel *panel, NSString *name) {
    const char *dir = getenv("VOCO_SNAPSHOTS");
    if (!dir) return;
    pump(0.35);
    NSTask *t = [[NSTask alloc] init];
    t.executableURL = [NSURL fileURLWithPath:@"/usr/sbin/screencapture"];
    t.arguments = @[@"-x",@"-o",@"-l",@(panel.windowNumber).stringValue,[@(dir) stringByAppendingPathComponent:[name stringByAppendingPathExtension:@"png"]]];
    assert([t launchAndReturnError:nil]);
    [t waitUntilExit];
    assert(!t.terminationStatus);
}
#import "annotations.m"
#import "annotation_shot.m"
#import "asr.m"
#import "delivery.m"
#import "history_export.m"
#import "export_notice.m"
#import "learning.m"
// ==== 探测使用独立编号。非零退出不能把标准输出当成成功。 ====
static void testCliProbe(void) {
    voco_ensure_ai_lock();
    g_ai_active_sid = 1234;
    voco_ai_cli_async(17, "/usr/bin/printf", "[\"OK\"]", "", 3, 1);
    voco_ai_cli_async(18, "/bin/sh", "[\"-c\",\"echo partial; echo IneligibleTierError >&2; exit 55\"]", "", 3, 1);
    BOOL ok = NO, failed = NO;
    for (int i = 0; i < 300 && !(ok && failed); i++) {
        char out[128], err[128];
        int32_t ticket = 0;
        int kind = voco_poll_event(out, sizeof(out), err, sizeof(err), &ticket);
        if (!kind) { pump(0.01); continue; }
        assert(kind == VOCO_EV_CLI_PROBE);
        if (ticket == 17) ok = !strcmp(out, "OK") && !err[0];
        if (ticket == 18) failed = !out[0] && strstr(err, "IneligibleTierError");
    }
    assert(ok && failed && g_ai_active_sid == 1234);
    g_ai_active_sid = 0;
}
static void testRouting(void) {
    VocoNative *native = [VocoNative alloc];
    native.ready = YES;
    native.readyClickDown = YES;
    native.pendingReadyText = @"测试收下";
    NSPoint target = NSEvent.mouseLocation;
    assert(tabEvent(native,target,kCGEventKeyDown,kCGEventFlagMaskCommand,NO) && native.ready);
    pressTab(native,target);
    assert(!native.ready && !native.pendingReadyText);
    assert(!VocoAnnotationBoard.shared.pending);
    assert(!native.ready && !native.pendingReadyText && !native.readyClickDown);
    char buf[100];
    int32_t value;
    assert(voco_poll_event(buf,100,NULL,0,&value) == VOCO_EV_SHELF_ADD);
    assert(strcmp(buf,"测试收下") == 0);
    native.collectSession = YES;
    native.finishing = YES;
    NSString *longText = [@"中文" stringByPaddingToLength:20000 withString:@"测试" startingAtIndex:0];
    [native deliverFinalText:longText fallback:nil];
    assert(!native.ready && !native.collectSession && !native.finishing);
    assert(!testBoard.pasteboardItems.count);
    int32_t size = -voco_poll_event(buf,sizeof(buf),NULL,0,&value);
    assert(size > 16384);
    char *big = calloc(1,size);
    assert(voco_poll_event(big,size,NULL,0,&value) == VOCO_EV_SHELF_ADD);
    assert(!strcmp(big,longText.UTF8String));
    free(big);
    assert(!voco_poll_event(buf,100,NULL,0,&value));
    native.collectSession = YES;
    [native cancelSessionWithToast:nil];
    assert(!native.collectSession && !native.ready && !voco_poll_event(buf,100,NULL,0,&value));
}
// ==== 不移动真实鼠标。只截取拖放会话的纯文本 ====
@interface TestDragSource : VocoShelfRowButton
@property(nonatomic,copy) NSString *sent;
@end
@implementation TestDragSource
- (NSDraggingSession *)beginDraggingSessionWithItems:(NSArray<NSDraggingItem *> *)items
        event:(NSEvent *)event source:(id<NSDraggingSource>)source {
    assert(items.count == 1 && source == self);
    NSPasteboardItem *item = items.firstObject.item;
    self.sent = [item stringForType:NSPasteboardTypeString];
    assert(items.firstObject.draggingFrame.size.width <= 246);
    return nil;
}
@end
static NSEvent *pointerEvent(NSEventType type,NSWindow *window,NSPoint pt) {
    return [NSEvent mouseEventWithType:type location:pt modifierFlags:0 timestamp:0
        windowNumber:window.windowNumber context:nil eventNumber:1 clickCount:1 pressure:1];
}
static VocoShelfCell *shelfCellAt(VocoShelfPanel *s, NSInteger pos) {
    NSView *doc = s.list.documentView;
    if ([doc isKindOfClass:NSTableView.class])
        return [(NSTableView *)doc viewAtColumn:0 row:pos makeIfNecessary:YES];
    return (VocoShelfCell *)doc.subviews[pos];
}
static void testDrag(VocoShelfPanel *s) {
    NSView *row = shelfCellAt(s,0);
    TestDragSource *test = [[TestDragSource alloc] initWithFrame:row.bounds];
    [s attach:test to:row title:@"" symbol:nil help:@"测试" action:@selector(copyOne:)];
    test.text = @"完整首行\n第二行 · 中文和 emoji 👋";
    test.tag = 2;
    NSPoint a = [test convertPoint:NSMakePoint(26,35) toView:nil];
    NSInteger before = testBoard.changeCount;
    [test mouseDown:pointerEvent(NSEventTypeLeftMouseDown,s.panel,a)];
    [test mouseDragged:pointerEvent(NSEventTypeLeftMouseDragged,s.panel,NSMakePoint(a.x+2,a.y))];
    assert(!test.sent && test.trackingClick);
    [test mouseDragged:pointerEvent(NSEventTypeLeftMouseDragged,s.panel,NSMakePoint(a.x+10,a.y))];
    [test mouseUp:pointerEvent(NSEventTypeLeftMouseUp,s.panel,a)];
    assert([test.sent isEqual:test.text] && testBoard.changeCount == before && !test.trackingClick);
    [test mouseDown:pointerEvent(NSEventTypeLeftMouseDown,s.panel,a)];
    [test mouseUp:pointerEvent(NSEventTypeLeftMouseUp,s.panel,a)];
    assert([[testBoard stringForType:NSPasteboardTypeString] isEqual:s.items.lastObject]);
    [test removeFromSuperview];
    // 复用真实按钮的合并稿和事件路径，拦截系统拖放会话。
    VocoShelfRowButton *all = s.allButton;
    assert([all.text isEqual:[s.items componentsJoinedByString:@"\n\n"]]);
    TestDragSource *batch = [[TestDragSource alloc] initWithFrame:all.frame];
    [s attach:batch to:all.superview title:all.title symbol:nil help:@"批量" action:all.action];
    batch.text = all.text;
    styleButton(batch,all.base,all.hover,all.contentTintColor);
    NSPoint b = [batch convertPoint:NSMakePoint(21,16) toView:nil];
    before = testBoard.changeCount;
    [batch mouseDown:pointerEvent(NSEventTypeLeftMouseDown,s.panel,b)];
    [batch mouseDragged:pointerEvent(NSEventTypeLeftMouseDragged,s.panel,NSMakePoint(b.x-20,b.y))];
    [batch mouseUp:pointerEvent(NSEventTypeLeftMouseUp,s.panel,b)];
    assert([batch.sent isEqual:all.text] && testBoard.changeCount == before);
    [batch removeFromSuperview];
}
static void testOrder(VocoShelfPanel *s,NSArray<NSString *> *items) {
    assert(s.list.contentView.bounds.origin.y == 0);
    NSView *doc = s.list.documentView;
    NSInteger count = [doc isKindOfClass:NSTableView.class] ? [(NSTableView *)doc numberOfRows] : doc.subviews.count;
    assert(count == items.count);
    for (NSInteger pos=0; pos<count; ++pos) {
        NSInteger i = items.count-1-pos;
        NSView *row = shelfCellAt(s,pos);
        VocoShelfRowButton *button = (VocoShelfRowButton *)[row hitTest:NSMakePoint(35,NSMidY(row.frame))];
        assert([button isKindOfClass:VocoShelfRowButton.class]);
        assert([button.text isEqual:items[i]] && button.tag == i && row.subviews.lastObject.tag == i);
        [button performClick:nil];
        assert([[testBoard stringForType:NSPasteboardTypeString] isEqual:items[i]]);
    }

    [s.allButton performClick:nil];
    assert([[testBoard stringForType:NSPasteboardTypeString] isEqual:[items componentsJoinedByString:@"\n\n"]]);
    assert(s.count == items.count);
}
@interface StaticShelf : VocoShelfPanel
@end
@implementation StaticShelf
- (BOOL)reduceMotion { return YES; }
@end
static void testMotion(VocoShelfPanel *s, NSArray *items) {
    [s collapse];
    assert(!s.expanded && s.edge.isVisible && s.panel.ignoresMouseEvents);
    assert(![s containsWindow:s.panel.windowNumber] && [s containsWindow:s.edge.windowNumber]);
    assert(!s.clickMonitor && !s.localMonitor);
    if (!s.reduceMotion) {
        assert(s.motion);
        [s drawFold:0.5];
        CATransform3D frame = s.panel.contentView.layer.sublayerTransform;
        assert(fabs(frame.m41-(NSMinX(s.edge.frame)-NSMinX(s.panel.frame))/2)<0.01);
        assert(fabs(frame.m42-(NSMaxY(s.panel.frame)-NSMaxY(s.edge.frame))/2)<0.01);
        assert(fabs(frame.m11*NSWidth(s.panel.frame)-(NSWidth(s.edge.frame)+NSWidth(s.panel.frame))/2)<0.01);
    }
    [s open];
    pump(0.40);
    assert(s.expanded && s.list && !s.motion && !s.edge.isVisible);
    assert(CATransform3DIsIdentity(s.panel.contentView.layer.sublayerTransform));
    [s collapse];
    [s setReceiving:YES];
    [s open];
    assert(!s.expanded && !s.motion && !s.panel.isVisible && s.edge.isVisible && s.edge.frame.size.width == 92);
    [s setReceiving:NO];
    [s open];
    [s collapse];
    pump(0.45);
    assert(!s.panel.isVisible && !s.list && !s.motion && s.edge.contentView.alphaValue == 1);
    [s apply:@[] change:2 saved:YES];
    [s configureCollect:NO dark:NO];
    assert(!s.edge.isVisible);
    StaticShelf *still = [[StaticShelf alloc] init];
    [still apply:items change:0 saved:YES];
    [still open];
    assert(still.expanded && !still.motion && !still.edge.isVisible);
    [still togglePin:nil];
    assert(still.pinned && still.expanded);
    [still collapse];
    assert(!still.motion && !still.panel.isVisible && still.edge.isVisible);
    [still apply:@[] change:2 saved:YES];
    [still open];
    [still collapse];
    assert(!still.edge.isVisible);
}
// ---- 设置窗口的 Dock 与应用切换器入口 ----
@interface SettingsDelegate : NSObject <NSWindowDelegate>
@end
@implementation SettingsDelegate
- (BOOL)windowShouldClose:(NSWindow *)sender { return YES; }
@end

static void testSettingsDrag(void) {
    NSWindow *w = [[NSWindow alloc] initWithContentRect:NSMakeRect(0,0,704,520)
        styleMask:NSWindowStyleMaskTitled | NSWindowStyleMaskFullSizeContentView | NSWindowStyleMaskResizable
        backing:NSBackingStoreBuffered defer:NO];
    w.releasedWhenClosed = NO;
    w.titlebarAppearsTransparent = YES;
    w.titleVisibility = NSWindowTitleHidden;
    w.movableByWindowBackground = YES;
    assert(!w.visible && voco_find_main_window() == w);
    voco_configure_main_window();
    assert(!w.movableByWindowBackground && w.movable && !w.visible);
    assert((w.styleMask & NSWindowStyleMaskTitled) && (w.styleMask & NSWindowStyleMaskResizable));
    [w close];
    g_settings_window_number = 0;
    puts("OK: settings content keeps text drags, native title bar remains movable");
}

static void testSettingsDock(void) {
    [NSApp finishLaunching];
    NSPanel *panel = [[NSPanel alloc] initWithContentRect:NSMakeRect(20,20,80,40)
        styleMask:NSWindowStyleMaskNonactivatingPanel backing:NSBackingStoreBuffered defer:NO];
    [panel orderFrontRegardless];
    assert(!voco_find_main_window() && NSApp.activationPolicy == NSApplicationActivationPolicyAccessory);

    NSWindow *w = [[NSWindow alloc] initWithContentRect:NSMakeRect(20,100,240,160)
        styleMask:NSWindowStyleMaskTitled | NSWindowStyleMaskClosable backing:NSBackingStoreBuffered defer:NO];
    SettingsDelegate *delegate = [SettingsDelegate new];
    w.delegate = delegate;
    w.releasedWhenClosed = NO;
    [w makeKeyAndOrderFront:nil];
    voco_install_close_to_hide();
    pump(0.25);
    assert(w.visible && NSApp.activationPolicy == NSApplicationActivationPolicyRegular);
    [w resignKeyWindow];
    assert(NSApp.activationPolicy == NSApplicationActivationPolicyRegular);

    voco_hide_main_window();
    pump(0.25);
    assert(!w.visible && panel.visible && NSApp.activationPolicy == NSApplicationActivationPolicyAccessory);
    voco_set_window_theme(1);
    pump(0.1);
    assert(NSApp.activationPolicy == NSApplicationActivationPolicyAccessory);
    voco_show_main_window();
    pump(0.25);
    assert(w.visible && NSApp.activationPolicy == NSApplicationActivationPolicyRegular);
    [w performClose:nil];
    pump(0.25);
    assert(!w.visible && panel.visible && NSApp.activationPolicy == NSApplicationActivationPolicyAccessory);
    voco_show_main_window();
    pump(0.25);
    assert(w.visible && NSApp.activationPolicy == NSApplicationActivationPolicyRegular);
    w.delegate = nil;
    [w close];
    [panel orderOut:nil];
    puts("OK: settings startup, focus loss, hide, theme, reopen, native close and panel isolation");
}
#import "shelf_edge.m"
#import "shelf_list.m"
#import "reading.m"
#import "writing.m"
// ==== 菜单不弹出。按键、连发和松开只交给测试进程 ====
@interface SettingsTestMenu : NSMenu
@property(nonatomic) NSUInteger cancellations;
@end
@implementation SettingsTestMenu
- (void)cancelTrackingWithoutAnimation {
    self.cancellations++;
    [self.delegate menuDidClose:self];
}
@end

static void testSettingsShortcut(void) {
    assert(!voco_find_main_window() && !voco_events_pending());
    VocoNative *native = [VocoNative alloc];
    VocoShelfPanel *s = VocoShelfPanel.shared;
    s.edge = [TestShelfSurface new];
    s.panel = [TestShelfSurface new];
    s.edge.shelf = s.panel.shelf = s;
    [s apply:@[@"保留这条"] change:0 saved:YES];
    CGEventFlags cmd = kCGEventFlagMaskCommand;
    assert(s.edge.isVisible && !writingKey(native,kVK_ANSI_Comma,cmd));
    CGEventFlags opt=kCGEventFlagMaskAlternate;
    voco_tts_hotkey("⌥ R");
    assert(voco_shelf_hotkey("⌥ B"));
    assert(!writingKey(native,kVK_ANSI_B,opt|cmd) && !s.expanded);
    assert(writingKey(native,kVK_ANSI_B,opt) && s.expanded);
    assert(writingKey(native,kVK_ANSI_B,opt) && !s.expanded);
    assert(voco_shelf_hotkey("⌃ ⇧ K") && !voco_shelf_hotkey("⌥ R"));
    assert(!writingKey(native,kVK_ANSI_B,opt));
    assert(writingKey(native,kVK_ANSI_K,kCGEventFlagMaskControl|kCGEventFlagMaskShift) && s.expanded);
    [s collapse];
    assert(voco_shelf_hotkey("off") && !writingKey(native,kVK_ANSI_K,kCGEventFlagMaskControl|kCGEventFlagMaskShift));
    assert(!s.expanded && !voco_events_pending());
    puts("OK: shelf open, repeat, close, custom binding, conflict and off");
    [s open];
    assert(s.expanded && !s.panel.canBecomeKeyWindow);
    for (NSNumber *flags in @[@0,@(cmd|kCGEventFlagMaskShift),@(cmd|kCGEventFlagMaskControl),
                               @(cmd|kCGEventFlagMaskAlternate),@(cmd|kCGEventFlagMaskSecondaryFn)])
        assert(!writingKey(native,kVK_ANSI_Comma,flags.unsignedLongLongValue));
    assert(!writingKey(native,kVK_ANSI_Period,cmd) && !voco_events_pending());
    assert(writingKey(native,kVK_ANSI_Comma,cmd));
    assert(voco_poll_event(NULL,0,NULL,0,NULL)==VOCO_EV_OPEN_SETTINGS && !voco_events_pending());
    assert(!s.expanded && s.count==1 && !writingKey(native,kVK_ANSI_Comma,cmd));

    [s open];
    [s togglePin:nil];
    [s leaveShelf];
    assert(s.pinned && s.expanded && !writingKey(native,kVK_ANSI_Comma,cmd));
    [s open];
    [NSWorkspace.sharedWorkspace.notificationCenter postNotificationName:NSWorkspaceDidActivateApplicationNotification object:nil];
    assert(!writingKey(native,kVK_ANSI_Comma,cmd));
    // 菜单替身已在 testShelfOffscreen 中安装。直接向非激活面板分发点击。
    [s.panel sendEvent:pointerEvent(NSEventTypeRightMouseDown,s.panel,NSMakePoint(20,20))];
    assert(writingKey(native,kVK_ANSI_Comma,cmd));
    assert(voco_poll_event(NULL,0,NULL,0,NULL)==VOCO_EV_OPEN_SETTINGS && !voco_events_pending());
    assert(s.expanded && s.pinned && !writingKey(native,kVK_ANSI_Comma,cmd));
    [s collapse];

    SettingsTestMenu *menu = [SettingsTestMenu new];
    menu.delegate = native;
    // 构造真实菜单时不切换用户的输入源。
    BOOL selected = paletteSelected;
    paletteSelected = YES;
    [native menuNeedsUpdate:menu];
    paletteSelected = selected;
    NSMenuItem *settings = [menu itemWithTitle:@"设置…"];
    assert(settings.target==native && settings.action==@selector(onOpenSettings));
    assert([settings.keyEquivalent isEqual:@","] && settings.keyEquivalentModifierMask==NSEventModifierFlagCommand);
    assert(!writingKey(native,kVK_ANSI_Comma,cmd));
    [native menuWillOpen:menu];
    assert(writingKey(native,kVK_ANSI_Comma,cmd) && menu.cancellations==1);
    assert(voco_poll_event(NULL,0,NULL,0,NULL)==VOCO_EV_OPEN_SETTINGS && !voco_events_pending());
    assert(!writingKey(native,kVK_ANSI_Comma,cmd));
    puts("OK: settings shortcut, menu dismissal, shelf focus, pinning, repeat and modifier isolation");
}

static void testSounds(void) {
    assert(g_hold_ms == 0 && g_quick_button == 2);
    NSString *directory = [NSFileManager.defaultManager.currentDirectoryPath stringByAppendingPathComponent:@"assets/sounds"];
    for (int style = 0; style <= 4; style++) {
        for (int cue = VocoCueStart; cue <= VocoCueCancel; cue++) {
            NSSound *sound = voco_load_cue(directory, style, cue);
            assert(sound.duration > 0);
            if (style < 4) assert(sound.duration <= 0.35);
        }
    }
    voco_set_sounds(NO, 0, 0);
    float low = g_sound_volume;
    voco_set_sounds(NO, 0, 1);
    float mid = g_sound_volume;
    voco_set_sounds(NO, 0, 2);
    assert(low < mid && mid < g_sound_volume && g_sound_volume < 0.4f);
    voco_preview_sound(VocoCueStart);
    assert(!g_playing_cue);
}

#import "runtime.m"
int main(void) {
    @autoreleasepool {
        [NSApplication sharedApplication];
        [NSApp setActivationPolicy:NSApplicationActivationPolicyAccessory];
        BOOL offscreen = [NSProcessInfo.processInfo.environment[@"VOCO_SHELF_OFFSCREEN"] isEqual:@"1"];
        if (!offscreen && getenv("VOCO_SETTINGS_ONLY")) { testHistoryExport(); testExportNotice(); testSounds(); testSettingsDock(); return 0; }
        testBoard = [NSPasteboard pasteboardWithUniqueName];
        method_setImplementation(class_getClassMethod(NSPasteboard.class,@selector(generalPasteboard)),(IMP)privateBoard);
        if (getenv("VOCO_SHOT_OFFSCREEN")) { testAnnotationShot(); [testBoard releaseGlobally]; return 0; }
        g_haptics_enabled = NO;
        g_sound_enabled = NO;
        if (getenv("VOCO_RECOVERY_OFFSCREEN")) { testRecovery(); [testBoard releaseGlobally]; return 0; }
        if (getenv("VOCO_RUNTIME_OFFSCREEN")) { testAgentWake(); testRuntime(); [testBoard releaseGlobally]; return 0; }
        if (offscreen) { testShelfOffscreen(); testShelfList(); testSettingsShortcut(); testSettingsDrag(); [testBoard releaseGlobally]; return 0; }
        if (getenv("VOCO_WRITING_ONLY")) { testWriting(); [testBoard releaseGlobally]; return 0; }
        // 命令行测试独享 shelf 偏好域。重复执行时从默认入口开始。
        [NSUserDefaults.standardUserDefaults removeObjectForKey:shelfPositionKey];
        testCliProbe();
        testAsrProtocols();
        testRouting();
        testCleanup(); testDraftBridge(); testRecovery(); testQueueAndClipboard(); testLearning();
        VocoShelfPanel *s = VocoShelfPanel.shared;
        __block int32_t kind = 0, idx = 0;
        s.onEdit = ^(int32_t k,int32_t i){ kind = k; idx = i; };
        [s setReceiving:YES];
        capture(s.edge,@"receiving");
        [s setReceiving:NO];
        // 避免测试期间桌面上的无关点击收起面板。单独验证解除置顶后的行为。
        s.pinned=YES;
        [s open];
        capture(s.panel,@"empty");
        assert(!s.panel.canBecomeKeyWindow);
        NSArray *items = @[@"周五下午三点，我们在楼下的咖啡馆见。",@"我会带上新版设计稿，大家可以直接在上面标注想改的地方。",@"如果时间有变，提前跟我说一声就好。"];
        NSData *data = [NSJSONSerialization dataWithJSONObject:@{@"entries":items} options:0 error:nil];
        NSString *path = [NSTemporaryDirectory() stringByAppendingPathComponent:NSUUID.UUID.UUIDString];
        NSString *json = [[NSString alloc] initWithData:data encoding:NSUTF8StringEncoding];
        voco_shelf_sync(path.UTF8String,json.UTF8String,1);
        pump(0.25);
        assert(s.count == 3 && !s.unsaved);
        struct stat st;
        assert(!stat(path.fileSystemRepresentation,&st) && (st.st_mode & 0777) == 0600);
        assert([[NSData dataWithContentsOfFile:path] isEqual:data]);
        unlink(path.fileSystemRepresentation);
        capture(s.panel,@"shelf");
        testOrder(s,items);
        testDrag(s);
        NSMutableArray *more = [items mutableCopy];
        [more addObjectsFromArray:items];
        [s apply:more change:1 saved:YES];
        [s.list.documentView scrollPoint:NSMakePoint(0,120)];
        assert(s.list.contentView.bounds.origin.y > 0);
        [s apply:[more arrayByAddingObject:@"最后一条"] change:1 saved:YES];
        assert(s.list.contentView.bounds.origin.y == 0);
        [s apply:items change:2 saved:YES];
        [s configureCollect:YES dark:YES];
        capture(s.panel,@"shelf-dark");
        [s.clearButton performClick:nil];
        assert(s.confirming && s.allButton.hidden && kind == 0);
        [s.clearButton performClick:nil];
        assert(!s.confirming && s.count == 3 && kind == 0);
        [s.clearButton performClick:nil];
        [s.confirmButton performClick:nil];
        assert(kind == VOCO_EV_SHELF_CLEAR && idx == 3);
        [s apply:items change:0 saved:YES];
        [shelfCellAt(s,0).remove performClick:nil];
        assert(kind == VOCO_EV_SHELF_REMOVE && idx == 2);
        NSArray *kept = [items subarrayWithRange:NSMakeRange(0,2)];
        [s apply:kept change:2 saved:YES];
        testOrder(s,kept);
        testMotion(s,items);
        s.pinned=NO;
        testShelfEdge(s,items);
        [NSUserDefaults.standardUserDefaults removeObjectForKey:shelfPositionKey];
        testTabRoutes();
        testInputRouting();
        testAnnotationKey();
        testDoubleOptionClear();
        testAnnotations();
        testMarkEditing();
        testReading();
        [testBoard releaseGlobally];
        puts("OK: routing, UTF-8, newest first, oldest-first copy, drag, delete, click, motion, reduce motion, permissions");
        return 0;
    }
}
