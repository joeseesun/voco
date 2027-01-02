// [INPUT]: 模拟面板、窗口、焦点、指针与前台进程。剪贴板使用私有名称。
// [OUTPUT]: 核对独立终端、Herdr 和编辑器终端的窗口、焦点与单行限制。模拟原输入框延迟显示粘贴，验证短词纠正只发一次。核对无焦点元素时的原生听写、单击粘贴、误点和剪贴板恢复。
// [POS]: shelf.sh 单独编译。拦截辅助功能查询和所有按键投递。
// [PROTOCOL]: Update this header on change, then check AGENTS.md
#import <AppKit/AppKit.h>
#import <Carbon/Carbon.h>
#import <ApplicationServices/ApplicationServices.h>
#import <objc/runtime.h>
#include <assert.h>

static NSDictionary *window, *hit, *focus;
static BOOL switchWindow, secureInput;
static int requests;
static NSCursor *pointer;
static NSPasteboard *board;
static id privateBoard(id obj, SEL cmd) { return board; }
static id fakeCursor(id obj, SEL cmd) { return pointer; }
@interface ClickApp : NSObject
@property(nonatomic) pid_t processIdentifier;
@property(nonatomic,copy) NSString *bundleIdentifier;
@end
@implementation ClickApp
@end
static ClickApp *app;
static id fakeFront(id obj, SEL cmd) { return app; }
static AXUIElementRef element(NSDictionary *node) {
    return (AXUIElementRef)CFBridgingRetain(node);
}
// ==== 合成输入框。粘贴后第一次读取仍为空，随后只改一处短词 ====
static int samples;
static NSString *const dictated=@"这个是乔母的项目";
static AXError copySpan(AXUIElementRef el, CFStringRef key, CFTypeRef param, CFTypeRef *out) {
    if (!focus[@"delayed"] || !CFEqual(key,kAXStringForRangeParameterizedAttribute)) return kAXErrorNoValue;
    CFRange span;
    assert(AXValueGetValue((AXValueRef)param,kAXValueCFRangeType,&span));
    assert(span.location==0 && span.length==dictated.length);
    *out=CFBridgingRetain(samples==3 ? dictated : @"这个是乔木的项目");
    return kAXErrorSuccess;
}
static AXError copyAttribute(AXUIElementRef el, CFStringRef key, CFTypeRef *out) {
    NSDictionary *node = (__bridge NSDictionary *)el;
    NSString *attr = (__bridge NSString *)key;
    id value = node[attr];
    if (node[@"delayed"]) {
        CFIndex length = samples<2 ? 0 : (CFIndex)dictated.length;
        if ([attr isEqual:@"AXSelectedTextRange"]) {
            CFRange caret=CFRangeMake(length,0);
            value=CFBridgingRelease(AXValueCreate(kAXValueCFRangeType,&caret));
        }
        if ([attr isEqual:@"AXNumberOfCharacters"]) { value=@(length); samples++; }
    }
    if ([attr isEqual:@"AXFocusedWindow"]) {
        value = switchWindow && NSThread.isMainThread ? @{@"AXRole":@"AXWindow", @"other":@YES} : window;
    }
    if ([attr isEqual:@"AXFocusedUIElement"]) value = focus;
    *out = CFBridgingRetain(value);
    return value ? kAXErrorSuccess : kAXErrorNoValue;
}
static void interceptKey(CGEventTapLocation location, CGEventRef key) {
    assert(![app.bundleIdentifier isEqual:@"com.tencent.xinWeChat"]);
    assert(CGEventGetIntegerValueField(key,kCGKeyboardEventKeycode)==9);
    assert(CGEventGetFlags(key)==kCGEventFlagMaskCommand);
    if (CGEventGetType(key)==kCGEventKeyDown) {
        assert([[board stringForType:NSPasteboardTypeString] isEqual:@"这句只粘贴一次"]);
        requests++;
    }
}
#import "../Native/Palette/transport.h"
static VocoPaletteResult verdict=VocoPaletteSubmitted;
static VocoPaletteResult testPaletteRequest(NSDictionary *r) {
    assert([r[@"pid"] intValue]==4242);
    if (r[@"x"] && !focus) return VocoPaletteBlocked;
    if (verdict==VocoPaletteSubmitted) requests++;
    return verdict;
}
#define paletteExchange testPaletteRequest
#define AXUIElementGetTypeID CFDictionaryGetTypeID
#define AXUIElementCreateSystemWide() element(@{})
#define AXUIElementCreateApplication(pid) element(@{})
#define AXUIElementSetMessagingTimeout(...) ((void)0)
#define AXUIElementGetPid(el,p) (*(p) = 4242, kAXErrorSuccess)
#define AXUIElementCopyElementAtPosition(sys,x,y,out) (*(out) = element(hit), kAXErrorSuccess)
#define AXUIElementCopyParameterizedAttributeValue copySpan
#define AXUIElementCopyAttributeValue copyAttribute
#define AXUIElementCopyAttributeValues(...) kAXErrorNoValue
#define AXUIElementSetAttributeValue(...) kAXErrorFailure
#define AXIsProcessTrusted() true
#define IsSecureEventInputEnabled() secureInput
#define CGEventPost interceptKey
#pragma clang diagnostic push
#pragma clang diagnostic ignored "-Wnullability-completeness"
#import "../Native/voco_mac.m"
#pragma clang diagnostic pop
#import "../Native/voco_shelf.m"
#import "../Native/voco_annotations.m"

uint64_t blood_ui_post_event(uint64_t host,uint64_t kind,uint64_t mods,int64_t a,int64_t b) { return 0; }
uint64_t blood_ui_set_visible(uint64_t host,uint64_t visible) { return 0; }

static NSDictionary *node(NSString *role, CGRect frame) {
    return @{@"AXRole":role, @"AXPosition":CFBridgingRelease(AXValueCreate(kAXValueTypeCGPoint,&frame.origin)),
             @"AXSize":CFBridgingRelease(AXValueCreate(kAXValueTypeCGSize,&frame.size))};
}

static void pump(double seconds) {
    NSDate *end = [NSDate dateWithTimeIntervalSinceNow:seconds];
    while (end.timeIntervalSinceNow > 0)
        [NSRunLoop.currentRunLoop runMode:NSDefaultRunLoopMode beforeDate:end];
}
static void click(VocoNative *native, CGPoint pt, BOOL expectPaste, BOOL cancel) {
    int before = requests;
    native.ready = YES;
    native.readyClickDown = YES;
    native.pendingReadyText = @"这句只粘贴一次";
    CGEventRef up = CGEventCreateMouseEvent(NULL, kCGEventLeftMouseUp, pt, kCGMouseButtonLeft);
    assert([native handleEventType:kCGEventLeftMouseUp event:up]);
    CFRelease(up);
    if (cancel) [native takeReadyText];
    pump(0.32);
    assert(requests == before + expectPaste);
    assert(native.ready == !(expectPaste || cancel));
    assert((native.pendingReadyText != nil) == native.ready);
}
int main(void) {
    @autoreleasepool {
        [NSApplication sharedApplication];
        [NSApp setActivationPolicy:NSApplicationActivationPolicyAccessory];
        g_haptics_enabled = NO;
        board = [NSPasteboard pasteboardWithUniqueName];
        method_setImplementation(class_getClassMethod(NSPasteboard.class,@selector(generalPasteboard)),(IMP)privateBoard);
        method_setImplementation(class_getClassMethod(NSCursor.class,@selector(currentSystemCursor)),(IMP)fakeCursor);
        method_setImplementation(class_getInstanceMethod(NSWorkspace.class,@selector(frontmostApplication)),(IMP)fakeFront);
        [board setString:@"原始内容" forType:NSPasteboardTypeString];
        VocoNative *native = [VocoNative alloc];
        native.axQueue = dispatch_queue_create("test.click",DISPATCH_QUEUE_SERIAL);
        native.hud = [VocoHUD new];
        native.hud.bubble.mode = VocoBubbleReady;
        paletteSelected=YES;
        app = [ClickApp new];
        app.bundleIdentifier = @"com.tencent.xinWeChat";
        app.processIdentifier = 4242;
        // ==== 自绘输入框无 AX 焦点。会话缺失时禁止补发，重建后只提交一次 ====
        NSInteger initialChange=board.changeCount;
        double since=paletteClock();
        verdict=VocoPaletteAbsent;
        assert(!voco_paste_at_target(@"会话未就绪",4242,NO,nil,since,NULL,YES,1));
        assert(!requests && board.changeCount==initialChange);
        verdict=VocoPaletteSubmitted;
        assert(voco_paste_at_target(@"新录音",4242,NO,nil,paletteClock(),NULL,YES,2));
        assert(requests==1 && board.changeCount==initialChange);
        requests=0;
        window = hit = node(@"AXWindow",CGRectMake(-1000,100,900,700));
        CGPoint pt = CGPointMake(-400,710);
        pointer = [[NSCursor alloc] initWithImage:NSCursor.IBeamCursor.image hotSpot:NSCursor.IBeamCursor.hotSpot];
        click(native,pt,YES,NO);
        pump(0.25);
        assert([[board stringForType:NSPasteboardTypeString] isEqual:@"原始内容"]);
        click(native,CGPointMake(-900,710),NO,NO);
        click(native,CGPointMake(-400,350),NO,NO);
        click(native,CGPointMake(-160,775),NO,NO);
        pointer = NSCursor.pointingHandCursor;
        click(native,pt,NO,NO);
        pointer = nil;
        click(native,pt,NO,NO);
        pointer = NSCursor.arrowCursor;
        click(native,pt,NO,NO);
        assert(native.hud.bubble.pasteHint);
        if (getenv("VOCO_CLICK_SHOTS")) {
            VocoBubbleView *view = native.hud.bubble;
            view.bodyText = native.pendingReadyText;
            view.frame = NSMakeRect(0,0,240,36);
            for (int dark=0;dark<2;dark++) {
                g_dark_theme = dark;
                NSBitmapImageRep *rep = [view bitmapImageRepForCachingDisplayInRect:view.bounds];
                [view cacheDisplayInRect:view.bounds toBitmapImageRep:rep];
                NSString *path = [@(getenv("VOCO_CLICK_SHOTS")) stringByAppendingPathComponent:dark ? @"dark.png" : @"light.png"];
                assert([[rep representationUsingType:NSBitmapImageFileTypePNG properties:@{}] writeToFile:path atomically:YES]);
            }
        }
        focus = @{@"AXRole":@"AXTextArea",@"AXWindow":window,
                  @"AXPosition":window[@"AXPosition"],@"AXSize":window[@"AXSize"]};
        click(native,pt,YES,NO);
        pointer = NSCursor.IBeamCursor;
        focus = @{@"AXRole":@"AXTextField",@"AXSubrole":@"AXSecureTextField",@"AXWindow":window};
        click(native,pt,NO,NO);
        focus = nil;
        hit = @{@"AXRole":@"AXButton",@"AXWindow":window};
        click(native,pt,NO,NO);
        hit = @{@"AXRole":@"AXWindow",@"AXEnabled":@NO};
        click(native,pt,NO,NO);
        hit = window;
        app.bundleIdentifier = @"test.other";
        click(native,pt,NO,NO);
        app.bundleIdentifier = @"com.tencent.xinWeChat";
        app.processIdentifier = 999;
        click(native,pt,NO,NO);
        app.processIdentifier = 4242;
        secureInput = YES;
        click(native,pt,NO,NO);
        secureInput = NO;
        switchWindow = YES;
        click(native,pt,NO,NO);
        switchWindow = NO;
        click(native,pt,NO,YES);
        assert(requests == 2);
        verdict=VocoPaletteAbsent;
        click(native,pt,NO,NO);
        assert([[board stringForType:NSPasteboardTypeString] isEqual:@"原始内容"]);
        CGEventRef paste=CGEventCreateKeyboardEvent(NULL,9,true);
        CGEventSetFlags(paste,kCGEventFlagMaskCommand);
        assert([native handleEventType:kCGEventKeyDown event:paste]);
        CFRelease(paste);
        assert(!native.ready && [[board stringForType:NSPasteboardTypeString] isEqual:@"这句只粘贴一次"]);
        pump(0.5);
        assert([[board stringForType:NSPasteboardTypeString] isEqual:@"原始内容"]);
        // ==== 终端只暴露窗口时也能自动投递。拦截所有按键，保证没有回车。 ====
        native.sourcePID=4242;
        native.sourceWindow=window;
        focus=nil;
        native.sourceField=nil;
        for (NSString *bid in @[@"com.apple.Terminal",@"com.googlecode.iterm2",@"com.mitchellh.ghostty",
                                 @"dev.warp.Warp-Stable",@"dev.herdr.app",@"com.cmuxterm.app",
                                 @"com.microsoft.VSCode",@"com.todesktop.230313mzl4w4u92"]) {
            app.bundleIdentifier=bid;
            int before=requests;
            assert([native matchesTerminal:(id)app]);
            paletteSelected=NO;
            assert([native tryAutoPaste:@"这句只粘贴一次" learn:YES token:4]);
            paletteSelected=YES;
            assert(requests==before+1);
            assert(!voco_paste_at_target(@"第一行\n第二行",4242,NO,window,0,NULL,NO,5));
            switchWindow=YES;
            assert(![native matchesTerminal:(id)app]);
            assert(![native tryAutoPaste:@"拒绝切窗" learn:NO token:6]);
            switchWindow=NO;
            secureInput=YES;
            assert(![native matchesTerminal:(id)app]);
            assert(!voco_paste_at_target(@"安全输入",4242,NO,window,0,NULL,NO,7));
            secureInput=NO;
            assert(requests==before+1);
        }
        focus=native.sourceField=@{@"AXRole":@"AXTextArea",@"AXDescription":@"Terminal input"};
        assert([native matchesTerminal:(id)app]);
        focus=@{@"AXRole":@"AXTextArea",@"AXDescription":@"编辑器"};
        assert(![native matchesTerminal:(id)app]);
        focus=native.sourceField=@{@"AXRole":@"AXSecureTextField"};
        assert(![native matchesTerminal:(id)app]);
        focus=native.sourceField=window;
        assert([native matchesTerminal:(id)app]);
        assert([native tryAutoPaste:@"这句只粘贴一次" learn:NO token:8]);
        app.bundleIdentifier = @"test.other";
        assert(![native matchesTerminal:(id)app]);
        focus=nil;
        pump(0.5);
        assert([[board stringForType:NSPasteboardTypeString] isEqual:@"原始内容"]);
        puts("OK: Terminal, iTerm, Ghostty, Warp, Herdr, cmux, VS Code and Cursor, window and control guards");
        hit = node(@"AXTextArea",CGRectMake(-700,645,590,150));
        click(native,pt,YES,NO);
        pump(0.25);
        assert([[board stringForType:NSPasteboardTypeString] isEqual:@"原始内容"]);
        focus = @{@"AXRole":@"AXTextArea", @"delayed":@YES};
        verdict=VocoPaletteSubmitted;
        voco_set_learning(YES,NULL);
        assert(voco_paste_at_target(dictated,4242,YES,nil,paletteClock(),NULL,NO,3));
        pump(2.8);
        char wrong[128],right[128];
        int32_t kind,unused;
        int learned=0;
        while ((kind=voco_poll_event(wrong,128,right,128,&unused))!=VOCO_EV_NONE) {
            if (kind!=VOCO_EV_LEARN) continue;
            assert(!strcmp(wrong,"乔母") && !strcmp(right,"乔木"));
            learned++;
        }
        assert(learned==1);
        assert([[board stringForType:NSPasteboardTypeString] isEqual:@"原始内容"]);
        puts("OK: delayed AX paste, verified original span and one automatic correction");
        for (NSWindow *w in NSApp.windows) assert(!w.visible);
        [board releaseGlobally];
        puts("OK: window-only click, focused editor, exclusions, focus switch, cancellation, private clipboard");
    }
}
