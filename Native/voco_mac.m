// [INPUT]: voco_caption.h 接续同次录音的预览。voco_hud.h 绘制字幕浮窗。默认安装并连接签名面板，尊重手动停用。所有 Mac 包接入更新器。先保留本机朗读插件。通过 Blood 窗口宿主显示设置。使用独立录音缓冲和外部识别队列。依赖听写提示音、 SenseVoice 持久缓存、AppKit、标注面板、AVFoundation、识别协议、听写整理、改词对比与恢复队列。
// [OUTPUT]: 读取本机 Agent 的待处理标记。按起录窗口和焦点校验终端单行粘贴。界面请求按票据传入超时秒数。复用起录时的受保护输入框检查。语境判断只在录音期间异步请求，停录只读已有结论。普通听写预览应用已启用的纠错词对，保留识别原文。支持翻译输入选择 Option 侧键。打开配置目录。拒绝输出超限的 AI 回复。按真实音频帧更新录音状态并拒绝全零样本。菜单显示收纳篮开合键。同步标注截图范围。录音条选择按起录应用保存。转写和翻译按会话取模型。在交付聊天终稿前复核句末标点。Windows 文件选择与测试接口在 Mac 返回未启用。菜单栏可暂停和恢复听写与标注。复用听写规则预览纠错和提取候选。普通听写按开关启动 AI 预览。停录撤销请求。隔离录音菜单事件。分段累积本机预览。切麦沿用本句编号。按会话绑定麦克风，监听录音路由变化。Apple 结束后恢复本机预览。改写只使用本次听写的选文。校验短词。删除最新记录时保留重试队列。菜单展开或收纳篮交互时用 ⌘, 打开设置。本地字幕与终稿隔离。缓存权限快照。合并连续下载进度。后台请求独立于听写。接入最近输入导出面板。为 Qwen3-ASR 极速版下载模型与 CrispASR。报告设置窗口可见状态。分离工具探测与听写进程。实现 voco_bridge.h 的事件、录音、组合键录入、全局朗读、写作动作和窗口服务。绘制菜单栏 V 与状态标记。按设置窗口开关切换 Dock 入口。
// [POS]: 优先向原生面板提交终稿。微信只接受面板或用户按键。按自选修饰键区分单按、长按和双击。语音标注键二次定位，编辑时放行按键。普通听写按 Tab 收纳。
// 设置窗口仅从标题栏移动。内容拖动交给 Blood。
// [PROTOCOL]: Update this header on change, then check AGENTS.md
#if !__has_feature(objc_arc)
#error "native/voco_mac.m requires -fobjc-arc"
#endif

#import <AppKit/AppKit.h>
#import <UniformTypeIdentifiers/UniformTypeIdentifiers.h>
#import <AVFoundation/AVFoundation.h>
#import <Speech/Speech.h>
#import <CoreAudio/CoreAudio.h>
#import <ApplicationServices/ApplicationServices.h>
#import <Security/Security.h>
#import <QuartzCore/QuartzCore.h>
#import <CoreText/CoreText.h>
#import <ImageIO/ImageIO.h>
#import <ServiceManagement/ServiceManagement.h>
#import <objc/runtime.h>
#include <CommonCrypto/CommonDigest.h>
#include <math.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <zlib.h>
#include "voco_bridge.h"
#import "voco_shelf.h"
#import "voco_annotations.h"
#import "voco_cloud_asr.h"
#import "voco_cleanup.h"
#import "voco_recovery.h"
#import "voco_private.h"
#import "voco_external_asr.h"
#import "voco_capture.h"
#import "voco_signal.h"

static const int64_t kVocoSyntheticTag = 0x564F434F5F31LL;
static NSString *const kVocoKeychainService = @"ai.qiaomu.voco";

// ---------------------------------------------------------------------------
// Thread-safe Event Ring Buffer (Native -> Blood)
// ---------------------------------------------------------------------------
typedef struct {
    int32_t kind;
    int32_t int_val;
    char *str_a;
    char *str_b;
} VocoQueuedEvent;

static int g_ev_capacity = 128;
static NSLock *voco_event_lock(void) {
    static NSLock *lock;
    static dispatch_once_t once;
    dispatch_once(&once, ^{ lock = [NSLock new]; });
    return lock;
}
static VocoQueuedEvent *g_ev_buf;
static int g_ev_head = 0;
static int g_ev_tail = 0;

// External Blood UI wakeup symbol (kind 1 = UI_EV_TICK)
extern uint64_t blood_ui_set_visible(uint64_t host, uint64_t visible);
extern uint64_t blood_ui_post_event(uint64_t host, uint64_t kind, uint64_t mods, int64_t a, int64_t b);
static _Atomic(uint64_t) g_ui_host = 0;
static BOOL g_first_tick_seen = NO;

static void voco_diag(NSString *msg) {
    static dispatch_queue_t q = nil;
    static dispatch_once_t once;
    dispatch_once(&once, ^{ q = dispatch_queue_create("ai.qiaomu.voco.diag", DISPATCH_QUEUE_SERIAL); });
    NSString *stamp = [[NSDate date] description];
    NSString *line = [NSString stringWithFormat:@"[%@] %@\n", stamp, msg];
    dispatch_async(q, ^{
        NSString *path = [NSHomeDirectory() stringByAppendingPathComponent:@"Library/Logs/voco.log"];
        NSFileManager *fm = [NSFileManager defaultManager];
        [fm createDirectoryAtPath:[path stringByDeletingLastPathComponent] withIntermediateDirectories:YES attributes:nil error:nil];
        NSData *data = [line dataUsingEncoding:NSUTF8StringEncoding];
        if (!data) return;
        NSDictionary *attrs = [fm attributesOfItemAtPath:path error:nil];
        if ([attrs fileSize] > 512 * 1024) {
            [data writeToFile:path atomically:YES];
            return;
        }
        if ([fm fileExistsAtPath:path]) {
            NSFileHandle *fh = [NSFileHandle fileHandleForWritingAtPath:path];
            if (fh) { [fh seekToEndOfFile]; [fh writeData:data]; [fh closeFile]; return; }
        }
        [data writeToFile:path atomically:YES];
    });
}

static void voco_wake_ui(void) {
    uint64_t host = g_ui_host;
    if (host != 0) {
        blood_ui_post_event(host, 1u, 0u, 0, 0);
    }
}

static void voco_push_event(int32_t kind, const char *a, const char *b, int32_t int_val) {
    NSLock *lock = voco_event_lock();
    [lock lock];
    // 只合并队尾同一模型的进度。听写、完成事件及不同模型保持原序。
    if (kind == VOCO_EV_DL_PROGRESS && a && g_ev_head != g_ev_tail) {
        VocoQueuedEvent *last = &g_ev_buf[(g_ev_head + g_ev_capacity - 1) % g_ev_capacity];
        if (last->kind == kind && last->str_a && !strcmp(last->str_a,a)) {
            free(last->str_b);
            last->str_b = b ? strdup(b) : NULL;
            last->int_val = int_val;
            [lock unlock];
            return;
        }
    }
    if (!g_ev_buf) g_ev_buf = calloc(g_ev_capacity, sizeof(*g_ev_buf));
    int next = (g_ev_head + 1) % g_ev_capacity;
    if (next == g_ev_tail) {
        // 下载进度拥塞时仍保留队首的听写结果。
        VocoQueuedEvent *larger = calloc(g_ev_capacity * 2, sizeof(*larger));
        for (int i=0;i<g_ev_capacity-1;i++) larger[i] = g_ev_buf[(g_ev_tail+i)%g_ev_capacity];
        free(g_ev_buf);
        g_ev_buf = larger;
        g_ev_tail = 0;
        g_ev_head = g_ev_capacity-1;
        next = g_ev_capacity;
        g_ev_capacity *= 2;
    }
    g_ev_buf[g_ev_head].kind = kind;
    g_ev_buf[g_ev_head].int_val = int_val;
    g_ev_buf[g_ev_head].str_a = a ? strdup(a) : NULL;
    g_ev_buf[g_ev_head].str_b = b ? strdup(b) : NULL;
    g_ev_head = next;
    [lock unlock];
    voco_wake_ui();
}

static BOOL voco_events_pending(void) {
    NSLock *lock = voco_event_lock();
    [lock lock];
    BOOL pending = g_ev_head != g_ev_tail;
    [lock unlock];
    return pending;
}

int32_t voco_poll_event(char *out_a, int32_t cap_a, char *out_b, int32_t cap_b, int32_t *out_int) {
    g_first_tick_seen = YES;
    if (out_int) *out_int = 0;
    if (out_a && cap_a > 0) out_a[0] = '\0';
    if (out_b && cap_b > 0) out_b[0] = '\0';
    NSLock *lock = voco_event_lock();
    [lock lock];
    if (g_ev_head == g_ev_tail) {
        [lock unlock];
        return VOCO_EV_NONE;
    }
    VocoQueuedEvent ev = g_ev_buf[g_ev_tail];
    size_t a = out_a && ev.str_a ? strlen(ev.str_a)+1 : 0;
    size_t b = out_b && ev.str_b ? strlen(ev.str_b)+1 : 0;
    if (a > cap_a || b > cap_b) {
        [lock unlock];
        return -(int32_t)MAX(a,b);
    }
    g_ev_buf[g_ev_tail].str_a = NULL;
    g_ev_buf[g_ev_tail].str_b = NULL;
    g_ev_tail = (g_ev_tail + 1) % g_ev_capacity;
    [lock unlock];
    if (ev.kind == VOCO_EV_AI_REQUEST || ev.kind == VOCO_EV_CLOUD_ASR_REQ || ev.kind == VOCO_EV_TRANSCRIPT) {
        voco_diag([NSString stringWithFormat:@"POLL kind=%d int=%d", ev.kind, ev.int_val]);
    }
    if (out_int) *out_int = ev.int_val;
    if (ev.str_a && out_a && cap_a > 1) {
        size_t len = strlen(ev.str_a);
        if ((int32_t)len >= cap_a) len = (size_t)(cap_a - 1);
        memcpy(out_a, ev.str_a, len);
        out_a[len] = '\0';
    }
    if (ev.str_b && out_b && cap_b > 1) {
        size_t len = strlen(ev.str_b);
        if ((int32_t)len >= cap_b) len = (size_t)(cap_b - 1);
        memcpy(out_b, ev.str_b, len);
        out_b[len] = '\0';
    }
    if (ev.str_a) free(ev.str_a);
    if (ev.str_b) free(ev.str_b);
    return ev.kind;
}

// ---------------------------------------------------------------------------
// Global Config Mirrored from Blood
// ---------------------------------------------------------------------------
static BOOL g_quitting = NO;

// ==== 设置窗口隐藏时，两条请求队列都需要唤醒 Blood ====
extern int32_t voco_agent_pending(void);
static void voco_wake_if_needed(void) {
    if (voco_events_pending() || voco_agent_pending() || g_quitting || !g_first_tick_seen) voco_wake_ui();
}

static BOOL g_close_hook_installed = NO;
static NSInteger g_settings_window_number = 0;
static BOOL g_enabled = YES;
static int32_t g_output_mode = VOCO_OUTPUT_AUTO;
static int32_t g_hotkey_mode = 0;      // 0=R-Opt, 1=L-Opt, 2=R-Cmd, 3=Fn, 4=R-Ctrl, 5=Opt+Space, 6=Ctrl+Space, 7=off, 8=L-Cmd, 9=L-Ctrl, 10=L-Shift, 11=R-Shift
static BOOL g_hotkey_single_tap = YES;
static int32_t g_annotation_hotkey = 1;
static int32_t g_clear_hotkey = 1, g_shot_hotkey = 0;
enum { VocoTriggerAnnotation = 3, VocoTriggerTranslate };
static BOOL g_collect = NO;
static BOOL g_organize = YES;
static int32_t g_hold_ms = 0;
static int32_t g_quick_button = 2;     // 0=side, 1=middle, 2=off
static NSString *g_read_key, *g_shelf_key;
static CGKeyCode g_shelf_code;
static CGEventFlags g_shelf_mods;
static CGKeyCode g_read_code;
static CGEventFlags g_read_mods;
static BOOL g_dark_theme = NO;
static BOOL g_haptics_enabled = YES;
static BOOL g_mute_during_record = NO;
static BOOL vocoLocalOnly;
static int32_t g_asr_backend_mode = 0; // 0=sensevoice_builtin, 1=apple_only, 2=delegate_to_blood
static NSString *g_lang_code = @"zh";
static NSString *g_proxy_url = @"";
static NSArray<NSString *> *g_history_items = nil;
static NSData *g_last_wav = nil;
static NSLock *g_wav_lock = nil;

static NSString *voco_lang_locale(NSString *code) {
    if ([code isEqualToString:@"en"]) return @"en-US";
    if ([code isEqualToString:@"ja"]) return @"ja-JP";
    if ([code isEqualToString:@"ko"]) return @"ko-KR";
    if ([code isEqualToString:@"es"]) return @"es-ES";
    if ([code isEqualToString:@"fr"]) return @"fr-FR";
    if ([code isEqualToString:@"de"]) return @"de-DE";
    if ([code isEqualToString:@"it"]) return @"it-IT";
    if ([code isEqualToString:@"pt"]) return @"pt-BR";
    return @"zh-CN";
}

static BOOL voco_lang_supports_sv(NSString *code) {
    return [code isEqualToString:@"zh"] || [code isEqualToString:@"en"] ||
           [code isEqualToString:@"ja"] || [code isEqualToString:@"ko"];
}

// ---------------------------------------------------------------------------
// Helpers: Color, Haptics, TemporaryPasteboard, AX
// ---------------------------------------------------------------------------
static NSColor *voco_hex(uint32_t hex, CGFloat alpha) {
    return [NSColor colorWithSRGBRed:((hex >> 16) & 0xFF) / 255.0
                               green:((hex >> 8) & 0xFF) / 255.0
                                blue:(hex & 0xFF) / 255.0
                               alpha:alpha];
}

static NSColor *voco_emphasis(void) {
    return voco_hex(g_dark_theme ? 0xF5F5F5 : 0x171717, 1);
}

static void voco_haptic(NSHapticFeedbackPattern pattern) {
    if (!g_haptics_enabled) return;
    [[NSHapticFeedbackManager defaultPerformer] performFeedbackPattern:pattern performanceTime:NSHapticFeedbackPerformanceTimeNow];
}

static AudioDeviceID voco_default_output_device(void) {
    AudioDeviceID dev = kAudioObjectUnknown;
    UInt32 size = sizeof(dev);
    AudioObjectPropertyAddress addr = {
        kAudioHardwarePropertyDefaultOutputDevice,
        kAudioObjectPropertyScopeGlobal,
        kAudioObjectPropertyElementMain
    };
    if (AudioObjectGetPropertyData(kAudioObjectSystemObject, &addr, 0, NULL, &size, &dev) != noErr) {
        return kAudioObjectUnknown;
    }
    return dev;
}

static BOOL voco_get_output_mute(AudioDeviceID dev, UInt32 *out_muted) {
    if (dev == kAudioObjectUnknown || !out_muted) return NO;
    UInt32 muted = 0;
    UInt32 size = sizeof(muted);
    AudioObjectPropertyAddress addr = {
        kAudioDevicePropertyMute,
        kAudioDevicePropertyScopeOutput,
        0
    };
    if (!AudioObjectHasProperty(dev, &addr)) return NO;
    if (AudioObjectGetPropertyData(dev, &addr, 0, NULL, &size, &muted) != noErr) return NO;
    *out_muted = muted;
    return YES;
}

static void voco_set_output_mute(AudioDeviceID dev, UInt32 muted) {
    if (dev == kAudioObjectUnknown) return;
    AudioObjectPropertyAddress addr = {
        kAudioDevicePropertyMute,
        kAudioDevicePropertyScopeOutput,
        0
    };
    if (!AudioObjectHasProperty(dev, &addr)) return;
    AudioObjectSetPropertyData(dev, &addr, 0, NULL, sizeof(muted), &muted);
}

static NSString *voco_bundle_resources(void) {
    NSString *res = [[NSBundle mainBundle] resourcePath];
    if (res.length > 0 && [[NSFileManager defaultManager] fileExistsAtPath:[res stringByAppendingPathComponent:@"assets"]]) {
        return res;
    }
    NSString *cwd = [[NSFileManager defaultManager] currentDirectoryPath];
    if ([[NSFileManager defaultManager] fileExistsAtPath:[cwd stringByAppendingPathComponent:@"assets"]]) {
        return cwd;
    }
    return res ?: cwd;
}

// ==== V 的右笔向上收尖。右下角只替换状态，菜单栏宽度保持不变。 ====
static NSImage *voco_make_menu_icon(BOOL listening, BOOL disabled, BOOL reading, BOOL paused) {
    NSImage *img = [NSImage imageWithSize:NSMakeSize(20, 18) flipped:YES drawingHandler:^BOOL(NSRect rect) {
        CGContextRef ctx = NSGraphicsContext.currentContext.CGContext;
        CGContextSetGrayFillColor(ctx, 0, 1);
        CGContextMoveToPoint(ctx, 0, 4);
        CGContextAddCurveToPoint(ctx, 2, 2, 5, 2, 6.3, 5);
        CGContextAddLineToPoint(ctx, 9.2, 12);
        CGContextAddLineToPoint(ctx, 14.4, 2.5);
        CGContextAddCurveToPoint(ctx, 15.8, 0, 20, 0.6, 20, 3.4);
        CGContextAddCurveToPoint(ctx, 17, 3.2, 15.2, 6.3, 13.8, 8.8);
        CGContextAddLineToPoint(ctx, 9.8, 16);
        CGContextAddLineToPoint(ctx, 6, 16);
        CGContextAddLineToPoint(ctx, 2, 6.5);
        CGContextAddQuadCurveToPoint(ctx, 1.3, 4.8, 0, 4);
        CGContextFillPath(ctx);

        if (listening) {
            CGContextSetLineWidth(ctx, 1.5);
            CGContextSetLineCap(ctx, kCGLineCapRound);
            CGContextSetGrayStrokeColor(ctx, 0, 1);
            for (int i = 0; i < 3; i++) {
                CGFloat x = 14.25 + i * 2.5;
                CGFloat half = i == 1 ? 3.5 : 1.5;
                CGContextMoveToPoint(ctx, x, 13 - half);
                CGContextAddLineToPoint(ctx, x, 13 + half);
            }
            CGContextStrokePath(ctx);
        } else if (paused || (disabled && !reading)) {
            for (int i = 0; i < 2; i++) {
                [[NSBezierPath bezierPathWithRoundedRect:NSMakeRect(14 + i * 3.5, 10, 2, 6)
                                                xRadius:0.75 yRadius:0.75] fill];
            }
        } else if (reading) {
            CGContextMoveToPoint(ctx, 14.5, 9.5);
            CGContextAddLineToPoint(ctx, 20, 13);
            CGContextAddLineToPoint(ctx, 14.5, 16.5);
            CGContextFillPath(ctx);
        } else {
            CGContextFillEllipseInRect(ctx, CGRectMake(14, 10.5, 5.5, 5.5));
        }
        return YES;
    }];
    img.template = YES;
    return img;
}

static NSArray<NSPasteboardItem *> *voco_pb_snapshot(NSPasteboard *pb) {
    NSInteger before = pb.changeCount;
    NSMutableArray<NSPasteboardItem *> *saved = [NSMutableArray array];
    NSUInteger bytes = 0;
    for (NSPasteboardItem *item in pb.pasteboardItems ?: @[]) {
        NSPasteboardItem *holder = [[NSPasteboardItem alloc] init];
        for (NSPasteboardType type in item.types) {
            NSData *data = [item dataForType:type];
            if (!data) continue;
            if (bytes + data.length > 32 * 1024 * 1024) return nil;
            if ([holder setData:data forType:type]) bytes += data.length;
        }
        if (holder.types.count > 0) [saved addObject:holder];
    }
    return before == pb.changeCount ? saved : nil;
}

static void voco_pb_restore(NSArray<NSPasteboardItem *> *items, NSPasteboard *pb, NSInteger expected) {
    if (pb.changeCount != expected) return;
    [pb prepareForNewContentsWithOptions:NSPasteboardContentsCurrentHostOnly];
    if (items.count > 0) [pb writeObjects:items];
}

// AppKit 与 Quartz 以主屏顶边互换纵坐标。
static CGPoint voco_flip_screen_point(NSPoint cocoaPt) {
    NSArray<NSScreen *> *screens = [NSScreen screens];
    CGFloat maxY = screens.count > 0 ? NSMaxY(screens.firstObject.frame) : 0.0;
    return CGPointMake(cocoaPt.x, maxY - cocoaPt.y);
}

static NSString *voco_ax_string_attr(AXUIElementRef el, CFStringRef key) {
    if (!el) return nil;
    CFTypeRef val = NULL;
    NSString *out = nil;
    if (AXUIElementCopyAttributeValue(el, key, &val) == kAXErrorSuccess && val) {
        if (CFGetTypeID(val) == CFStringGetTypeID()) {
            out = [(__bridge NSString *)val copy];
        }
        CFRelease(val);
    }
    return out;
}

static BOOL voco_ax_bool_attr(AXUIElementRef el, CFStringRef key, BOOL *outVal) {
    if (!el) return NO;
    CFTypeRef val = NULL;
    BOOL ok = NO;
    if (AXUIElementCopyAttributeValue(el, key, &val) == kAXErrorSuccess && val) {
        if (CFGetTypeID(val) == CFBooleanGetTypeID()) {
            if (outVal) *outVal = CFBooleanGetValue((CFBooleanRef)val) ? YES : NO;
            ok = YES;
        }
        CFRelease(val);
    }
    return ok;
}

static AXUIElementRef voco_ax_element_attr(AXUIElementRef el, CFStringRef key) {
    if (!el) return NULL;
    CFTypeRef val = NULL;
    if (AXUIElementCopyAttributeValue(el, key, &val) == kAXErrorSuccess && val) {
        if (CFGetTypeID(val) == AXUIElementGetTypeID()) {
            return (AXUIElementRef)val;
        }
        CFRelease(val);
    }
    return NULL;
}

static pid_t voco_ax_pid(AXUIElementRef el) {
    if (!el) return 0;
    pid_t pid = 0;
    if (AXUIElementGetPid(el, &pid) != kAXErrorSuccess) return 0;
    return pid;
}

static BOOL voco_ax_rect(AXUIElementRef el, CGRect *outRect) {
    if (!el) return NO;
    CFTypeRef posRef = NULL, sizeRef = NULL;
    BOOL ok = NO;
    if (AXUIElementCopyAttributeValue(el, CFSTR("AXPosition"), &posRef) == kAXErrorSuccess &&
        AXUIElementCopyAttributeValue(el, CFSTR("AXSize"), &sizeRef) == kAXErrorSuccess &&
        posRef && sizeRef &&
        CFGetTypeID(posRef) == AXValueGetTypeID() &&
        CFGetTypeID(sizeRef) == AXValueGetTypeID()) {
        CGPoint pt = CGPointZero;
        CGSize sz = CGSizeZero;
        if (AXValueGetValue((AXValueRef)posRef, kAXValueTypeCGPoint, &pt) &&
            AXValueGetValue((AXValueRef)sizeRef, kAXValueTypeCGSize, &sz) &&
            sz.width > 0.0 && sz.height > 0.0) {
            if (outRect) *outRect = CGRectMake(pt.x, pt.y, sz.width, sz.height);
            ok = YES;
        }
    }
    if (posRef) CFRelease(posRef);
    if (sizeRef) CFRelease(sizeRef);
    return ok;
}

static BOOL voco_ax_is_barrier_role(NSString *role) {
    if (!role.length) return NO;
    static NSSet<NSString *> *barriers = nil;
    static dispatch_once_t once;
    dispatch_once(&once, ^{
        barriers = [NSSet setWithObjects:
            @"AXApplication", @"AXWindow", @"AXButton", @"AXMenuItem",
            @"AXMenuBarItem", @"AXMenu", @"AXMenuBar", @"AXLink",
            @"AXToolbar", @"AXTab", @"AXCheckBox", @"AXRadioButton",
            @"AXPopUpButton", @"AXSlider", @"AXImage", @"AXDockItem",
            @"AXScrollBar", nil];
    });
    return [barriers containsObject:role];
}

static BOOL voco_ax_is_input_role(NSString *role) {
    if (!role.length) return NO;
    static NSSet<NSString *> *inputs = nil;
    static dispatch_once_t once;
    dispatch_once(&once, ^{
        inputs = [NSSet setWithObjects:
            @"AXTextArea", @"AXTextField", @"AXComboBox", @"AXSearchField", nil];
    });
    return [inputs containsObject:role];
}

static BOOL voco_is_terminal_bundle(NSString *bid) {
    if (!bid.length) return NO;
    static NSSet<NSString *> *terminals = nil;
    static dispatch_once_t once;
    dispatch_once(&once, ^{
        terminals = [NSSet setWithObjects:
            @"com.apple.Terminal", @"com.googlecode.iterm2",
            @"dev.warp.Warp-Stable", @"com.mitchellh.ghostty",
            @"net.kovidgoyal.kitty", @"org.alacritty",
            @"com.github.wez.wezterm", @"com.raphaelamorim.rio",
            @"co.zeit.hyper", @"dev.herdr.app", @"com.cmuxterm.app",
            @"org.alacritty.Alacritty", @"com.googlecode.iterm2-nightly",
            @"dev.warp.Warp-Preview", nil];
    });
    return [terminals containsObject:bid];
}

static BOOL voco_terminal_host(NSString *bid) {
    return voco_is_terminal_bundle(bid) || [bid isEqual:@"com.microsoft.VSCode"] ||
        [bid isEqual:@"com.microsoft.VSCodeInsiders"] || [bid isEqual:@"com.todesktop.230313mzl4w4u92"] ||
        [bid isEqual:@"com.cursor.Cursor"];
}

static BOOL voco_is_protected_ax(AXUIElementRef el) {
    if (!el) return NO;
    NSString *sub = voco_ax_string_attr(el, CFSTR("AXSubrole"));
    if ([sub isEqualToString:@"AXSecureTextField"]) return YES;
    NSString *role = voco_ax_string_attr(el, CFSTR("AXRole"));
    if ([role isEqualToString:@"AXSecureTextField"]) return YES;
    BOOL prot = NO;
    if (voco_ax_bool_attr(el, CFSTR("AXProtectedContent"), &prot) && prot) return YES;
    return NO;
}

static BOOL voco_ax_is_blocked(AXUIElementRef el) {
    if (!el) return YES;
    if (voco_is_protected_ax(el)) return YES;
    BOOL enabled = YES;
    if (voco_ax_bool_attr(el, CFSTR("AXEnabled"), &enabled) && !enabled) return YES;
    NSString *role = voco_ax_string_attr(el, CFSTR("AXRole"));
    return voco_ax_is_barrier_role(role);
}

static AXUIElementRef voco_focused_ax(pid_t pid) {
    if (pid <= 0) return NULL;
    AXUIElementRef app = AXUIElementCreateApplication(pid);
    AXUIElementSetMessagingTimeout(app, 0.15);
    AXUIElementRef focused = voco_ax_element_attr(app, CFSTR("AXFocusedUIElement"));
    CFRelease(app);
    if (focused) return focused;
    AXUIElementRef sys = AXUIElementCreateSystemWide();
    AXUIElementSetMessagingTimeout(sys, 0.15);
    AXUIElementRef sysFocused = voco_ax_element_attr(sys, CFSTR("AXFocusedUIElement"));
    CFRelease(sys);
    if (sysFocused) {
        if (voco_ax_pid(sysFocused) == pid) return sysFocused;
        CFRelease(sysFocused);
    }
    return NULL;
}

static BOOL voco_is_protected_focused(pid_t pid) {
    AXUIElementRef f = voco_focused_ax(pid);
    if (!f) return NO;
    BOOL p = voco_is_protected_ax(f);
    CFRelease(f);
    return p;
}

static NSMutableSet<NSNumber *> *g_ax_prepared = nil;
static NSLock *g_ax_prep_lock = nil;

static void voco_prepare_web_ax(pid_t pid) {
    if (pid <= 0 || pid == getpid()) return;
    static NSSet<NSString *> *skipped = nil;
    static dispatch_once_t once;
    dispatch_once(&once, ^{
        g_ax_prep_lock = [[NSLock alloc] init];
        g_ax_prepared = [NSMutableSet set];
        skipped = [NSSet setWithObjects:
            @"com.tencent.xinWeChat", @"com.apple.finder", @"com.apple.dock",
            @"com.apple.WindowManager", @"com.apple.controlcenter",
            @"com.apple.notificationcenterui", nil];
    });
    NSRunningApplication *running = [NSRunningApplication runningApplicationWithProcessIdentifier:pid];
    NSString *bid = running.bundleIdentifier ?: @"";
    if (bid.length > 0 && [skipped containsObject:bid]) return;
    NSNumber *key = @(pid);
    [g_ax_prep_lock lock];
    BOOL seen = [g_ax_prepared containsObject:key];
    if (!seen) [g_ax_prepared addObject:key];
    [g_ax_prep_lock unlock];
    if (seen) return;
    AXUIElementRef app = AXUIElementCreateApplication(pid);
    AXUIElementSetMessagingTimeout(app, 0.12);
    BOOL manual = NO;
    if (!voco_ax_bool_attr(app, CFSTR("AXManualAccessibility"), &manual) || !manual) {
        AXUIElementSetAttributeValue(app, CFSTR("AXManualAccessibility"), kCFBooleanTrue);
    }
    BOOL enhanced = NO;
    if (!voco_ax_bool_attr(app, CFSTR("AXEnhancedUserInterface"), &enhanced) || !enhanced) {
        AXUIElementSetAttributeValue(app, CFSTR("AXEnhancedUserInterface"), kCFBooleanTrue);
    }
    CFRelease(app);
}

static AXUIElementRef voco_ax_editable_ancestor(AXUIElementRef item) {
    if (!item) return NULL;
    pid_t itemPid = voco_ax_pid(item);
    AXUIElementRef cur = (AXUIElementRef)CFRetain(item);
    AXUIElementRef possible = NULL;
    for (int i = 0; i < 12 && cur; i++) {
        if (voco_is_protected_ax(cur)) {
            CFRelease(cur);
            if (possible) CFRelease(possible);
            return NULL;
        }
        BOOL enabled = YES;
        if (voco_ax_bool_attr(cur, CFSTR("AXEnabled"), &enabled) && !enabled) {
            CFRelease(cur);
            if (possible) CFRelease(possible);
            return NULL;
        }
        NSString *role = voco_ax_string_attr(cur, CFSTR("AXRole"));
        if (voco_ax_is_barrier_role(role)) break;
        BOOL isEditable = NO;
        BOOL hasEditable = voco_ax_bool_attr(cur, CFSTR("AXEditable"), &isEditable);
        if (voco_ax_is_input_role(role) && !(hasEditable && !isEditable)) {
            if (possible) CFRelease(possible);
            return cur;
        }
        if ([role isEqualToString:@"AXWebArea"] || [role isEqualToString:@"AXScrollArea"]) break;
        if (hasEditable && isEditable && !possible) {
            possible = (AXUIElementRef)CFRetain(cur);
        }
        AXUIElementRef anc = voco_ax_element_attr(cur, CFSTR("AXEditableAncestor"));
        if (anc) {
            BOOL ancEditable = YES;
            voco_ax_bool_attr(anc, CFSTR("AXEditable"), &ancEditable);
            NSString *ancRole = voco_ax_string_attr(anc, CFSTR("AXRole"));
            if (!CFEqual(cur, anc) &&
                !voco_ax_is_blocked(anc) &&
                voco_ax_pid(anc) == itemPid &&
                ![ancRole isEqualToString:@"AXWebArea"] &&
                ancEditable) {
                CFRelease(cur);
                if (possible) CFRelease(possible);
                return anc;
            }
            CFRelease(anc);
        }
        AXUIElementRef parent = voco_ax_element_attr(cur, CFSTR("AXParent"));
        CFRelease(cur);
        cur = parent;
    }
    if (cur) CFRelease(cur);
    return possible;
}

static BOOL voco_is_editable_focused(NSRunningApplication *front, CGRect *outRect, BOOL *outHasRect) {
    if (outHasRect) *outHasRect = NO;
    if (!front || front.processIdentifier == getpid() || !voco_has_ax_permission()) return NO;
    pid_t pid = front.processIdentifier;
    voco_prepare_web_ax(pid);
    NSString *bid = front.bundleIdentifier ?: @"";
    BOOL isTerm = voco_is_terminal_bundle(bid);
    AXUIElementRef focused = voco_focused_ax(pid);
    if (focused) {
        if (voco_is_protected_ax(focused)) {
            CFRelease(focused);
            return NO;
        }
        AXUIElementRef ed = voco_ax_editable_ancestor(focused);
        if (ed) {
            if (outRect && outHasRect) {
                *outHasRect = voco_ax_rect(ed, outRect);
            }
            CFRelease(ed);
            CFRelease(focused);
            return YES;
        }
        if (isTerm && !voco_ax_is_blocked(focused)) {
            if (outRect && outHasRect) {
                AXUIElementRef win = voco_ax_element_attr(focused, CFSTR("AXWindow"));
                if (win) {
                    *outHasRect = voco_ax_rect(win, outRect);
                    CFRelease(win);
                }
            }
            CFRelease(focused);
            return YES;
        }
        CFRelease(focused);
        return NO;
    }
    return isTerm;
}

static BOOL voco_ax_search_descendant_editable(AXUIElementRef root, CGPoint pt, pid_t targetPid, int depth, int *budget) {
    if (!root || depth <= 0 || !budget || *budget <= 0) return NO;
    CFArrayRef list = NULL;
    if (AXUIElementCopyAttributeValues(root, CFSTR("AXChildren"), 0, 12, &list) != kAXErrorSuccess || !list) {
        return NO;
    }
    CFIndex count = CFArrayGetCount(list);
    BOOL found = NO;
    for (CFIndex i = count - 1; i >= 0; i--) {
        (*budget) -= 1;
        if (*budget < 0) break;
        CFTypeRef item = CFArrayGetValueAtIndex(list, i);
        if (!item || CFGetTypeID(item) != AXUIElementGetTypeID()) continue;
        AXUIElementRef el = (AXUIElementRef)item;
        CGRect r = CGRectZero;
        if (!voco_ax_rect(el, &r) || !CGRectContainsPoint(r, pt)) continue;
        if (voco_ax_pid(el) != targetPid || voco_ax_is_blocked(el)) continue;
        NSString *role = voco_ax_string_attr(el, CFSTR("AXRole"));
        BOOL isEditable = NO;
        BOOL hasEditable = voco_ax_bool_attr(el, CFSTR("AXEditable"), &isEditable);
        if (voco_ax_is_input_role(role) && !(hasEditable && !isEditable)) {
            found = YES;
            break;
        }
        if (voco_ax_search_descendant_editable(el, pt, targetPid, depth - 1, budget)) {
            found = YES;
            break;
        }
        if (![role isEqualToString:@"AXWebArea"] && hasEditable && isEditable) {
            found = YES;
            break;
        }
    }
    CFRelease(list);
    return found;
}

#import "voco_ready_click.h"
#import "voco_palette.h"

static BOOL voco_editable_at_point(CGPoint pt, pid_t *outPid, BOOL *outBlocked, id *outHit) {
    if (outHit) *outHit=nil;
    if (outPid) *outPid = 0;
    if (outBlocked) *outBlocked = NO;
    AXUIElementRef sys = AXUIElementCreateSystemWide();
    AXUIElementSetMessagingTimeout(sys, 0.15);
    AXUIElementRef node = NULL;
    AXError err = AXUIElementCopyElementAtPosition(sys, (float)pt.x, (float)pt.y, &node);
    CFRelease(sys);
    if (err != kAXErrorSuccess || !node) {
        if (node) CFRelease(node);
        return NO;
    }
    pid_t pid = voco_ax_pid(node);
    if (pid <= 0 || pid == getpid()) {
        CFRelease(node);
        return NO;
    }
    if (outPid) *outPid = pid;
    if (outHit) *outHit=(__bridge id)node;
    if (voco_ax_is_blocked(node)) {
        if (outBlocked) *outBlocked = YES;
        CFRelease(node);
        return NO;
    }
    voco_prepare_web_ax(pid);
    AXUIElementRef ed = voco_ax_editable_ancestor(node);
    if (ed) {
        CFRelease(ed);
        CFRelease(node);
        return YES;
    }
    AXUIElementRef app = AXUIElementCreateApplication(pid);
    AXUIElementSetMessagingTimeout(app, 0.15);
    AXUIElementRef local = NULL;
    if (AXUIElementCopyElementAtPosition(app, (float)pt.x, (float)pt.y, &local) == kAXErrorSuccess && local) {
        if (voco_ax_pid(local) == pid && !CFEqual(local, node) && !voco_ax_is_blocked(local)) {
            AXUIElementRef localEd = voco_ax_editable_ancestor(local);
            if (localEd) {
                CFRelease(localEd);
                CFRelease(local);
                CFRelease(app);
                CFRelease(node);
                return YES;
            }
        }
        CFRelease(local);
    }
    CFRelease(app);

    NSString *role = voco_ax_string_attr(node, CFSTR("AXRole"));
    BOOL isScroll = [role isEqualToString:@"AXScrollArea"];
    int budget = isScroll ? 48 : 24;
    if (voco_ax_search_descendant_editable(node, pt, pid, isScroll ? 12 : 4, &budget)) {
        CFRelease(node);
        return YES;
    }

    NSRunningApplication *appObj = [NSRunningApplication runningApplicationWithProcessIdentifier:pid];
    if (voco_is_terminal_bundle(appObj.bundleIdentifier)) {
        AXUIElementRef win = voco_ax_element_attr(node, CFSTR("AXWindow"));
        BOOL inBody = YES;
        if (win) {
            CGRect winRect = CGRectZero;
            if (voco_ax_rect(win, &winRect) && pt.y < CGRectGetMinY(winRect) + 28.0) {
                inBody = NO;
            }
            CFRelease(win);
        }
        if (inBody) {
            CFRelease(node);
            return YES;
        }
    }
    CFRelease(node);
    return NO;
}

// ==== 选区探测。保护字段、编辑器空选区复制的整行和临时内容不进入改写 ====
static BOOL voco_sensitive_clipboard(NSPasteboard *pb) {
    return [pb availableTypeFromArray:@[@"org.nspasteboard.ConcealedType",@"org.nspasteboard.TransientType"]] != nil;
}

static BOOL voco_line_copy(NSPasteboard *pb) {
    return [pb availableTypeFromArray:@[@"org.nspasteboard.PasteboardTypeLineMode",@"com.microsoft.VSCode.CopiedFromEmptySelection"]] != nil;
}

static BOOL voco_post_cmd_key(CGKeyCode key) {
    CGEventSourceRef src = CGEventSourceCreate(kCGEventSourceStatePrivate);
    CGEventRef down = CGEventCreateKeyboardEvent(src, key, true);
    CGEventRef up = CGEventCreateKeyboardEvent(src, key, false);
    if (down && up) {
        CGEventSetFlags(down, kCGEventFlagMaskCommand);
        CGEventSetFlags(up, kCGEventFlagMaskCommand);
        CGEventSetIntegerValueField(down, kCGEventSourceUserData, kVocoSyntheticTag);
        CGEventSetIntegerValueField(up, kCGEventSourceUserData, kVocoSyntheticTag);
        CGEventPost(kCGHIDEventTap, down);
        CGEventPost(kCGHIDEventTap, up);
    }
    BOOL sent = down && up;
    if (down) CFRelease(down);
    if (up) CFRelease(up);
    if (src) CFRelease(src);
    return sent;
}

static BOOL voco_post_clean_cmd_c(void) {
    CGEventFlags phys = CGEventSourceFlagsState(kCGEventSourceStateHIDSystemState);
    if ((phys & kCGEventFlagMaskControl) != 0) {
        return NO;
    }
    CGEventSourceRef src = CGEventSourceCreate(kCGEventSourceStatePrivate);
    CGEventRef down = CGEventCreateKeyboardEvent(src, 8, true); // C
    CGEventRef up = CGEventCreateKeyboardEvent(src, 8, false);
    BOOL posted = NO;
    if (down && up) {
        CGEventSetFlags(down, kCGEventFlagMaskCommand);
        CGEventSetFlags(up, kCGEventFlagMaskCommand);
        CGEventSetIntegerValueField(down, kCGEventSourceUserData, kVocoSyntheticTag);
        CGEventSetIntegerValueField(up, kCGEventSourceUserData, kVocoSyntheticTag);
        CGEventPost(kCGSessionEventTap, down);
        CGEventPost(kCGSessionEventTap, up);
        posted = YES;
    }
    if (down) CFRelease(down);
    if (up) CFRelease(up);
    if (src) CFRelease(src);
    return posted;
}

static BOOL voco_try_direct_ax_insert(NSString *text, NSRunningApplication *front) {
    NSString *bid = front.bundleIdentifier ?: @"";
    if (![bid hasPrefix:@"com.apple."]) return NO;
    if ([bid isEqualToString:@"com.apple.Terminal"] || [bid isEqualToString:@"com.apple.Safari"]) return NO;
    AXUIElementRef focused = voco_focused_ax(front.processIdentifier);
    if (!focused) return NO;
    if (voco_is_protected_ax(focused)) { CFRelease(focused); return NO; }
    Boolean settable = false;
    if (AXUIElementIsAttributeSettable(focused, CFSTR("AXSelectedText"), &settable) != kAXErrorSuccess || !settable) {
        CFRelease(focused);
        return NO;
    }
    CFTypeRef lenBeforeRef = NULL;
    NSInteger lenBefore = -1;
    if (AXUIElementCopyAttributeValue(focused, CFSTR("AXNumberOfCharacters"), &lenBeforeRef) == kAXErrorSuccess && lenBeforeRef) {
        if (CFGetTypeID(lenBeforeRef) == CFNumberGetTypeID()) lenBefore = [(__bridge NSNumber *)lenBeforeRef integerValue];
        CFRelease(lenBeforeRef);
    }
    NSInteger selectedLenBefore = -1;
    CFTypeRef selBeforeRef = NULL;
    if (AXUIElementCopyAttributeValue(focused, CFSTR("AXSelectedText"), &selBeforeRef) == kAXErrorSuccess && selBeforeRef) {
        if (CFGetTypeID(selBeforeRef) == CFStringGetTypeID()) {
            selectedLenBefore = (NSInteger)[(__bridge NSString *)selBeforeRef length];
        }
        CFRelease(selBeforeRef);
    }
    AXError err = AXUIElementSetAttributeValue(focused, CFSTR("AXSelectedText"), (__bridge CFStringRef)text);
    if (err != kAXErrorSuccess) { CFRelease(focused); return NO; }
    CFTypeRef lenAfterRef = NULL;
    NSInteger lenAfter = -1;
    if (AXUIElementCopyAttributeValue(focused, CFSTR("AXNumberOfCharacters"), &lenAfterRef) == kAXErrorSuccess && lenAfterRef) {
        if (CFGetTypeID(lenAfterRef) == CFNumberGetTypeID()) lenAfter = [(__bridge NSNumber *)lenAfterRef integerValue];
        CFRelease(lenAfterRef);
    }
    CFRelease(focused);
    if (lenBefore < 0 || lenAfter < 0) return YES;
    if (lenAfter != lenBefore) return YES;
    return selectedLenBefore > 0 && selectedLenBefore == (NSInteger)text.length;
}

// ==== 短时间连续粘贴共享第一份快照。用户主动复制后立即放弃旧快照 ====
static NSArray *g_clipboard_base;
static NSInteger g_clipboard_mark;
static NSArray *voco_original_clipboard(NSPasteboard *pb) {
    if (g_clipboard_base && pb.changeCount == g_clipboard_mark) return g_clipboard_base;
    g_clipboard_base = nil;
    return voco_pb_snapshot(pb);
}
static void voco_restore_after_paste(NSPasteboard *pb, NSArray *saved) {
    g_clipboard_base = saved;
    NSInteger mark = g_clipboard_mark = pb.changeCount;
    dispatch_after(dispatch_time(DISPATCH_TIME_NOW, 400*NSEC_PER_MSEC), dispatch_get_main_queue(), ^{
        if (g_clipboard_mark != mark) return;
        voco_pb_restore(saved,pb,mark);
        g_clipboard_base = nil;
    });
}

#import "voco_learning.h"
#import "voco_writing.h"

// ==== 自绘终端可能只返回窗口。只向起录时的同一窗口发送一次粘贴。 ====
static BOOL voco_terminal_surface(NSString *bid, AXUIElementRef field) {
    if (!voco_terminal_host(bid) || IsSecureEventInputEnabled()) return NO;
    if (!field || voco_opaque_surface(field)) return YES;
    if (voco_ax_is_blocked(field)) return NO;
    NSString *role=voco_ax_string_attr(field,kAXRoleAttribute);
    if (voco_is_terminal_bundle(bid) && [role isEqual:@"AXTextArea"]) return YES;
    for (NSString *attr in @[@"AXDescription",@"AXTitle",@"AXIdentifier"]) {
        NSString *label=voco_ax_string_attr(field,(__bridge CFStringRef)attr);
        if ([label localizedCaseInsensitiveContainsString:@"terminal"] ||
            [label containsString:@"终端"] || [label containsString:@"xterm-helper"]) return YES;
    }
    return NO;
}

static BOOL voco_terminal_line(NSString *text) {
    return text.length && [text rangeOfCharacterFromSet:NSCharacterSet.controlCharacterSet].location==NSNotFound &&
        [text rangeOfCharacterFromSet:NSCharacterSet.newlineCharacterSet].location==NSNotFound;
}

static BOOL voco_paste_at_target(NSString *text, pid_t expectedPID, BOOL learn, id expectedWindow,
                                 double since,const CGPoint *point,BOOL requirePalette,uint64_t token) {
    if (text.length == 0) { paletteTrace(token,@"skip=empty_text"); return NO; }
    NSRunningApplication *front = [NSWorkspace sharedWorkspace].frontmostApplication;
    if (!front || front.processIdentifier != expectedPID || expectedPID == getpid()) { paletteTrace(token,@"skip=wrong_front"); return NO; }
    id field = CFBridgingRelease(voco_focused_ax(expectedPID));
    AXUIElementRef target = (__bridge AXUIElementRef)field;
    if (voco_is_protected_ax(target)) { paletteTrace(token,@"skip=protected_field"); return NO; }
    BOOL terminal=voco_terminal_surface(front.bundleIdentifier,target);
    if (voco_terminal_host(front.bundleIdentifier) && IsSecureEventInputEnabled()) return NO;
    if (expectedWindow && voco_terminal_host(front.bundleIdentifier) && !terminal) return NO;
    if (terminal && (!voco_terminal_line(text) || requirePalette)) return NO;
    VocoCorrectionProbe *probe = nil;
    if (!terminal && !expectedWindow && g_auto_learn && learn && !voco_is_terminal_bundle(front.bundleIdentifier)) {
        probe = [VocoCorrectionProbe beforePaste:text field:target pid:expectedPID];
    }
    if (NSWorkspace.sharedWorkspace.frontmostApplication.processIdentifier != expectedPID) { paletteTrace(token,@"skip=front_changed"); return NO; }
    if (expectedWindow && ![voco_focused_window(expectedPID) isEqual:expectedWindow]) { paletteTrace(token,@"skip=window_changed"); return NO; }
    // 部分终端接受 IMK 调用却不写入。确定目标后只用粘贴键，避免重复提交。
    VocoPaletteResult result=terminal ? VocoPaletteAbsent : vocoPaletteSubmit(token,text,expectedPID,since,point);
    if (result==VocoPaletteUncertain) {
        // 面板可能已经提交。只保留历史，不用快捷键再发一次。
        return YES;
    }
    if (result==VocoPaletteBlocked) return NO;
    if (result==VocoPaletteSubmitted) {
        [probe watch];
        return YES;
    }
    if (requirePalette || voco_is_wechat(front)) return NO;
    if (!terminal && voco_try_direct_ax_insert(text, front)) {
        [probe watch];
        return YES;
    }
    NSPasteboard *pb = [NSPasteboard generalPasteboard];
    NSInteger revision = pb.changeCount;
    NSArray<NSPasteboardItem *> *saved = voco_original_clipboard(pb);
    if (!saved || pb.changeCount != revision || NSWorkspace.sharedWorkspace.frontmostApplication.processIdentifier != expectedPID) return NO;
    NSPasteboardItem *temp = [[NSPasteboardItem alloc] init];
    [temp setString:text forType:NSPasteboardTypeString];
    [temp setData:[NSData data] forType:@"org.nspasteboard.TransientType"];
    [pb prepareForNewContentsWithOptions:NSPasteboardContentsCurrentHostOnly];
    NSInteger emptyMark = pb.changeCount;
    if (![pb writeObjects:@[temp]]) {
        voco_pb_restore(saved,pb,emptyMark);
        return NO;
    }
    NSInteger mark = pb.changeCount;
    if (NSWorkspace.sharedWorkspace.frontmostApplication.processIdentifier != expectedPID ||
        (terminal && (IsSecureEventInputEnabled() || voco_is_protected_focused(expectedPID) ||
         (expectedWindow && ![voco_focused_window(expectedPID) isEqual:expectedWindow]))) ||
        pb.changeCount!=mark || !voco_post_cmd_key(9)) {
        voco_pb_restore(saved,pb,mark);
        return NO;
    }
    voco_restore_after_paste(pb,saved);
    [probe watch];
    return YES;
}

static BOOL voco_paste_text_frontmost(NSString *text,pid_t pid,BOOL learn) {
    return voco_paste_at_target(text,pid,learn,nil,0,NULL,NO,clock_gettime_nsec_np(CLOCK_UPTIME_RAW));
}

// ---------------------------------------------------------------------------
// ==== 听写、待输入和朗读共用非激活面板 ====
#import "voco_microphone.h"
#import "voco_hud.h"
#import "voco_caption.h"
#import "voco_live_polish.h"

// Local SenseVoice Engine + Audio Capture + SpeechRecognizer
// ---------------------------------------------------------------------------
static const void *g_sv_handle = NULL;
static BOOL g_sv_ready = NO;
static dispatch_queue_t g_sv_queue = nil;

static NSString *const kSenseVoiceId = @"sensevoice-builtin";
static BOOL voco_sv_available(void) {
    return voco_lang_supports_sv(g_lang_code) && g_sv_ready && g_sv_handle;
}
static BOOL voco_use_sensevoice(void) {
    return g_asr_backend_mode == 0 && voco_sv_available();
}

static NSData *voco_trim_silence_pcm16(NSData *pcm) {
    if (pcm.length < 6400) return pcm;
    const int16_t *samples = (const int16_t *)pcm.bytes;
    NSUInteger totalSamples = pcm.length / 2;
    const NSUInteger frame = 320; // 20ms @ 16kHz
    const NSUInteger pad = 4800;  // 保留 300 毫秒轻声首尾
    NSUInteger frames = totalSamples / frame;
    if (frames < 3) return pcm;
    NSUInteger first = frames;
    NSUInteger last = 0;
    for (NSUInteger f = 0; f < frames; f++) {
        double sum = 0.0;
        NSUInteger base = f * frame;
        for (NSUInteger i = 0; i < frame; i++) {
            double v = samples[base + i] / 32768.0;
            sum += v * v;
        }
        double rms = sqrt(sum / frame);
        if (rms > 0.0045) {
            if (f < first) first = f;
            last = f;
        }
    }
    if (first >= frames || last < first) return pcm;
    NSUInteger startS = (first * frame > pad) ? (first * frame - pad) : 0;
    NSUInteger endS = MIN(totalSamples, (last + 1) * frame + pad);
    if (endS <= startS || (endS - startS) * 2 < 3200) return pcm;
    return [NSData dataWithBytes:(samples + startS) length:(endS - startS) * 2];
}

static NSString *voco_decode_pcm16_chunked(const void *handle, NSData *pcm) {
    if (!handle || pcm.length < 3200) return nil;
    const int16_t *samples = (const int16_t *)pcm.bytes;
    int32_t total = (int32_t)(pcm.length / 2);
    const int32_t chunkMax = 25 * 16000;
    NSMutableArray<NSString *> *parts = [NSMutableArray array];
    int32_t off = 0;
    char buf[8192];
    while (off < total) {
        int32_t take = MIN(chunkMax, total - off);
        if (take < 1600) break;
        int32_t n = voco_asr_decode_pcm16(handle, samples + off, take, buf, sizeof(buf));
        if (n > 0) {
            NSString *seg = [[NSString stringWithUTF8String:buf] stringByTrimmingCharactersInSet:[NSCharacterSet whitespaceAndNewlineCharacterSet]];
            if (seg.length > 0) [parts addObject:seg];
        }
        off += take;
    }
    if (parts.count == 0) return nil;
    return [parts componentsJoinedByString:@""];
}

static NSData *voco_wav_at_rate(NSData *pcm,uint32_t sr) {
    NSMutableData *d = [NSMutableData dataWithCapacity:44 + pcm.length];
    uint32_t dataLen = (uint32_t)pcm.length;
    uint32_t riffLen = 36 + dataLen;
    uint32_t fmtLen = 16;
    uint16_t audioFmt = 1, ch = 1, blockAlign = 2, bits = 16;
    uint32_t byteRate = sr*2;
    [d appendBytes:"RIFF" length:4];
    [d appendBytes:&riffLen length:4];
    [d appendBytes:"WAVEfmt " length:8];
    [d appendBytes:&fmtLen length:4];
    [d appendBytes:&audioFmt length:2];
    [d appendBytes:&ch length:2];
    [d appendBytes:&sr length:4];
    [d appendBytes:&byteRate length:4];
    [d appendBytes:&blockAlign length:2];
    [d appendBytes:&bits length:2];
    [d appendBytes:"data" length:4];
    [d appendBytes:&dataLen length:4];
    [d appendData:pcm];
    return d;
}
static NSData *voco_make_wav(NSData *pcm) { return voco_wav_at_rate(pcm,16000); }
#import "voco_offline.h"
#import "voco_reader.h"

// ---------------------------------------------------------------------------
// Async AI Cancellation State
// ---------------------------------------------------------------------------
static NSLock *g_ai_lock = nil;
static NSURLSession *g_ai_http_session = nil;
static NSURLSessionDataTask *g_ai_http_task = nil;
static NSTask *g_ai_cli_task = nil;
static int32_t g_ai_active_sid = 0;

static void voco_ensure_ai_lock(void) {
    static dispatch_once_t once;
    dispatch_once(&once, ^{
        g_ai_lock = [[NSLock alloc] init];
    });
}

static void voco_cancel_active_ai(void) {
    voco_ensure_ai_lock();
    NSURLSessionDataTask *httpTask = nil;
    NSURLSession *httpSession = nil;
    NSTask *cliTask = nil;
    [g_ai_lock lock];
    httpTask = g_ai_http_task;
    httpSession = g_ai_http_session;
    cliTask = g_ai_cli_task;
    g_ai_http_task = nil;
    g_ai_http_session = nil;
    g_ai_cli_task = nil;
    g_ai_active_sid = 0;
    [g_ai_lock unlock];
    if (httpTask) [httpTask cancel];
    if (httpSession) [httpSession invalidateAndCancel];
    if (cliTask && cliTask.isRunning) [cliTask terminate];
}

// ---------------------------------------------------------------------------
// Main Native Controller (Menu Bar, Event Tap, Audio, TTS)
// ---------------------------------------------------------------------------
@interface VocoNative : NSObject <NSMenuDelegate>
@property(nonatomic,strong) VocoOutputPlan *plan,*previewPlan;
@property(nonatomic,strong) VocoSpan *translationSpan,*previewSpan;
@property(nonatomic,strong) NSPanel *previewPanel;
@property(nonatomic,copy) NSString *previewText;
@property(nonatomic,strong) NSButton *languageButton;
@property(nonatomic) BOOL translationArmed;
@property(nonatomic) CGKeyCode translationPrefix;
- (void)requestRead:(BOOL)selection translate:(BOOL)translate;
- (void)translateSelection:(NSString *)selected pid:(pid_t)pid;
- (void)finishOutput:(NSString *)value error:(NSString *)error;
@property (nonatomic, strong) NSStatusItem *statusItem;
@property (nonatomic, weak) NSMenu *trackingMenu;
@property (nonatomic, strong) VocoHUD *hud;
@property (nonatomic, strong) AVAudioEngine *engine;
@property (nonatomic, strong) SFSpeechRecognizer *recognizer;
@property (nonatomic, strong) SFSpeechAudioBufferRecognitionRequest *speechReq;
@property (nonatomic, strong) SFSpeechRecognitionTask *speechTask;
@property (nonatomic) BOOL waitingForApple;
@property (nonatomic) BOOL appleFinished;
@property (nonatomic, strong) VocoCaptureBuffer *captureBuffer;
@property (nonatomic, copy) NSString *liveText;
@property (nonatomic, strong) id inputObserver;
@property (nonatomic, strong) AVAudioEngine *warmingEngine;
@property (nonatomic, weak) NSMenu *recordingMenu;
@property (nonatomic, copy) NSString *captionPrefix;
@property (nonatomic) NSUInteger captionOffset;
@property (nonatomic, copy) NSString *previewCaption;
@property (nonatomic, strong) VocoCaptionStream *captionStream;
@property (nonatomic, strong) VocoLivePolish *polish;
@property (nonatomic) double nextCaption;
@property (nonatomic) BOOL captionPending;
@property (nonatomic, copy) NSString *pendingReadyText;
@property (nonatomic) BOOL readyLearns;
@property (nonatomic, copy) NSString *pendingSelection;
@property (nonatomic) BOOL capturing;
@property (nonatomic) BOOL collectSession;
@property (nonatomic) BOOL protectedTermSource;
@property (nonatomic) BOOL annotationSession;
@property (nonatomic) BOOL outputTabDown;
- (void)pinCurrent;
- (BOOL)handleOutputTab;
- (void)finishListening;
@property (nonatomic) BOOL finishing;
@property (nonatomic, strong) NSURLSessionDataTask *cloudTask;
@property (nonatomic) BOOL ready;
@property (nonatomic) BOOL locked;
@property (nonatomic) BOOL hotkeyDown;
@property (nonatomic) BOOL heardSignal;
@property (nonatomic) int route;
@property (nonatomic) double lastFrame, lastNonzero, nextCheckpoint;
@property (nonatomic) int remainingSeconds;
@property (nonatomic, copy) NSString *inputHealth;
@property (nonatomic) double captureStart;
@property (nonatomic) double holdBegan;
@property (nonatomic) BOOL holdActive;
@property (nonatomic) NSPoint holdOrigin;
@property (nonatomic) int32_t activeTrigger; // 0=left, 1=quick, 2=hotkey, 3=语音标注
@property (nonatomic) uint32_t activeBtn;
@property (nonatomic) double hotkeyDownAt;
@property (nonatomic) double lastTapUp;
@property (nonatomic) BOOL hasLastTap;
@property (nonatomic) BOOL hotkeyChorded;
@property (nonatomic) BOOL modifierHeld;
@property (nonatomic) BOOL annotationKeyArmed;
@property (nonatomic) NSPoint annotationKeyPoint;
@property (nonatomic, strong) NSTimer *annotationTapTimer;
@property (nonatomic) double annotationKeyDownAt;
@property (nonatomic) BOOL annotationSecondTap;
@property (nonatomic) CGKeyCode annotationTapCode;
@property (nonatomic) BOOL comboActive;
@property (nonatomic) double comboDownAt;
@property (nonatomic) double lastVoiceAt;
@property (nonatomic) BOOL didMuteAudio;
@property (nonatomic) AudioDeviceID mutedDevice;
@property (nonatomic, copy) NSString *committedLiveText;
@property (nonatomic, copy) NSString *segmentLiveText;
@property (nonatomic) NSInteger holdMissCount;
@property (nonatomic) double finishStartedAt;
@property (nonatomic, copy) NSString *lastFrontBundleId;
@property (nonatomic, copy) NSString *recordingAppName;
@property (nonatomic) pid_t sourcePID;
@property (nonatomic) double paletteStart;
@property (nonatomic, strong) id sourceField;
@property (nonatomic, strong) id sourceWindow;
@property (nonatomic, copy) NSString *rawDraft;
@property (nonatomic, copy) NSString *localDraft;
@property (nonatomic, copy) NSString *recognitionHint;
@property (nonatomic, copy) NSString *audioKey;
@property (nonatomic) BOOL retrying;
@property (nonatomic) BOOL recognized;
@property (nonatomic, strong) NSProgress *externalASR;
- (void)retryRecording:(NSString *)key;
@property (nonatomic, strong) NSTimer *holdTimer;
@property (nonatomic, strong) NSTimer *ringTimer;
@property (nonatomic, strong) NSTimer *hotkeyTimer;
@property (nonatomic, strong) NSTimer *tickTimer;
@property (nonatomic) CFMachPortRef tap;
@property (nonatomic) CFRunLoopSourceRef tapSource;
@property (nonatomic, strong) VocoReader *reader;
@property (nonatomic) NSMutableIndexSet *readDown;
@property (nonatomic) CFTimeInterval readRecordUntil;
- (BOOL)recordingReadKey;
@property (nonatomic) CFTimeInterval nextPermissionCheck;
@property (nonatomic) BOOL lastMic;
@property (nonatomic) BOOL lastAx;
@property (nonatomic) NSUInteger sessionId;
@property (nonatomic, strong) dispatch_queue_t axQueue;
@property (nonatomic) BOOL readyClickDown;
@property (nonatomic) BOOL readyClickDragged;
@property (nonatomic) NSPoint readyClickOrigin;
@property (nonatomic) NSUInteger readyClickSeq;
@property (nonatomic) NSUInteger readyProbeSeq;
@property (nonatomic) BOOL readyProbing;
@property (nonatomic) double lastReadyProbeAt;
@property (nonatomic) BOOL readyOverEditable;
- (BOOL)handleEventType:(CGEventType)type event:(CGEventRef)event;
@end

static VocoNative *g_native = nil;
#import "voco_sounds.h"
#import "voco_updates.h"

static CGEventRef voco_tap_cb(CGEventTapProxy proxy, CGEventType type, CGEventRef event, void *refcon) {
    (void)proxy; (void)refcon;
    if (!g_native) return event;
    return [g_native handleEventType:type event:event] ? event : NULL;
}

static BOOL voco_hotkey_is_modifier_mode(void) {
    return (g_hotkey_mode >= 0 && g_hotkey_mode <= 4) || (g_hotkey_mode >= 8 && g_hotkey_mode <= 11);
}

static CGKeyCode voco_hotkey_code(int32_t mode) {
    switch (mode) {
        case 0: return 61; // Right Option
        case 1: return 58; // Left Option
        case 2: return 54; // Right Command
        case 3: return 63; // Fn
        case 4: return 62; // Right Control
        case 8: return 55; // Left Command
        case 9: return 59; // Left Control
        case 10: return 56; // 左 Shift
        case 11: return 60; // 右 Shift
        default: return 0xFFFF;
    }
}

static CGEventFlags voco_hotkey_flag(int32_t mode) {
    switch (mode) {
        case 0:
        case 1: return kCGEventFlagMaskAlternate;
        case 2:
        case 8: return kCGEventFlagMaskCommand;
        case 3: return kCGEventFlagMaskSecondaryFn;
        case 4:
        case 9: return kCGEventFlagMaskControl;
        case 10:
        case 11: return kCGEventFlagMaskShift;
        default: return 0;
    }
}

static BOOL voco_hotkey_hardware_down(void) {
    if (g_hotkey_mode == 3) {
        return (CGEventSourceFlagsState(kCGEventSourceStateHIDSystemState) & kCGEventFlagMaskSecondaryFn) != 0;
    }
    CGKeyCode code = voco_hotkey_code(g_hotkey_mode);
    if (code == 0xFFFF) return NO;
    return CGEventSourceKeyState(kCGEventSourceStateHIDSystemState, code);
}

static void voco_mute_output_if_needed(VocoNative *s) {
    if (!g_mute_during_record || !s || s.didMuteAudio) return;
    AudioDeviceID dev = voco_default_output_device();
    UInt32 muted = 0;
    if (voco_get_output_mute(dev, &muted) && muted == 0) {
        voco_set_output_mute(dev, 1);
        s.didMuteAudio = YES;
        s.mutedDevice = dev;
    }
}

static void voco_restore_output_mute(VocoNative *s) {
    if (!s || !s.didMuteAudio) return;
    voco_set_output_mute(s.mutedDevice, 0);
    s.didMuteAudio = NO;
    s.mutedDevice = kAudioObjectUnknown;
}

@implementation VocoNative

- (instancetype)init {
    if ((self = [super init])) {
        _hud = [[VocoHUD alloc] init];
        vocoPaletteWatch();
        _axQueue = dispatch_queue_create("ai.qiaomu.voco.ax", dispatch_queue_attr_make_with_qos_class(DISPATCH_QUEUE_SERIAL, QOS_CLASS_USER_INITIATED, 0));
        _liveText = @"";
        _committedLiveText = @"";
        _segmentLiveText = @"";
        _lastFrontBundleId = @"";
        _reader=[VocoReader new];
        _reader.hud=_hud;
        __weak VocoNative *owner=self;
        _reader.changed=^{ [owner updateMenuIcon]; };
        _statusItem = [[NSStatusBar systemStatusBar] statusItemWithLength:NSVariableStatusItemLength];
        _statusItem.button.toolTip = @"Voco · 语音听写";
        NSMenu *menu = [[NSMenu alloc] init];
        menu.delegate = self;
        _statusItem.menu = menu;
        [self updateMenuIcon];
        _lastMic = (voco_has_mic_permission() != 0);
        _lastAx = (voco_has_ax_permission() != 0);
        __weak VocoNative *ws = self;
        VocoShelfPanel.shared.onEdit = ^(int32_t kind, int32_t value) {
            voco_push_event(kind, NULL, NULL, value);
        };
        VocoShelfPanel.shared.onPin = ^{ [ws pinCurrent]; };
        _tickTimer = [NSTimer scheduledTimerWithTimeInterval:0.10 repeats:YES block:^(NSTimer * _Nonnull t) {
            (void)t;
            [ws periodicCheck];
        }];
        [[NSRunLoop mainRunLoop] addTimer:_tickTimer forMode:NSRunLoopCommonModes];
        g_sv_queue = dispatch_queue_create("ai.qiaomu.voco.sensevoice", DISPATCH_QUEUE_SERIAL);
        voco_asr_download_start(kSenseVoiceId.UTF8String);
        [self ensureTap];
    }
    return self;
}

- (void)updateMenuIcon {
    self.statusItem.button.image = voco_make_menu_icon(self.capturing, !g_enabled,self.reader.active,self.reader.paused);
    self.statusItem.button.toolTip = self.capturing ? @"Voco · 听写中" : self.reader.active ?
        (self.reader.paused ? @"Voco · 朗读已暂停" : @"Voco · 朗读中") : (g_enabled ? @"Voco · 语音输入" : @"Voco · 听写已暂停");
}

- (void)periodicCheck {
    if (vocoUpdates.resumeInstall) [vocoUpdates resumeWhenIdle];
    if (self.readRecordUntil) [self recordingReadKey];
    CFTimeInterval now = CACurrentMediaTime();
    if (now >= self.nextPermissionCheck) {
        self.nextPermissionCheck = now + (self.capturing || self.finishing || self.ready ? 0.10 : 0.50);
        BOOL mic = (voco_has_mic_permission() != 0);
        BOOL ax = (voco_has_ax_permission() != 0);
        if (mic != self.lastMic || ax != self.lastAx) {
            self.lastMic = mic;
            self.lastAx = ax;
            if (!ax && (VocoAnnotationBoard.shared.pending || self.voiceAnnotationActive)) [self cancelSessionWithToast:nil];
            voco_push_event(VOCO_EV_PERMS_CHANGED, NULL, NULL, (mic ? 1 : 0) | (ax ? 2 : 0));
        }
        if (ax && !self.tap) {
            [self ensureTap];
        }
    }
    voco_wake_if_needed();
    [VocoShelfPanel.shared setReceiving:(self.ready || (self.capturing && !self.finishing && !self.collectSession && !self.annotationSession))];
    [VocoShelfPanel.shared checkScreenEdge];
    if (self.capturing || self.finishing || self.ready) {
        [self.hud moveNearCursor];
    }
    if (self.ready) {
        [self scheduleReadyHoverProbe];
    }
    if (self.capturing && !self.finishing && !self.ready) {
        NSString *status = @(voco_input_status(now,self.captureStart,self.lastFrame,self.lastNonzero));
        if (![status isEqual:self.inputHealth]) {
            self.inputHealth = status;
            [self showRecordingStatus];
        }
        [self updateCaptionAt:now];
        if (voco_context_due(now) && !vocoLocalOnly && vocoLivePreview &&
            !self.annotationSession && !self.collectSession && !self.pendingSelection.length &&
            !self.plan.verbatim && !self.plan.translating && !IsSecureEventInputEnabled() &&
            !voco_is_terminal_bundle(self.lastFrontBundleId) &&
            !self.protectedTermSource)
            voco_context_tick(now,self.lastFrontBundleId.UTF8String ?: "");
        if (self.polish && IsSecureEventInputEnabled()) [self endPolish];
        if (!self.hud.bubble.reviewing) [self.polish tick:now bundle:self.lastFrontBundleId];
        if (now - self.captureStart >= 600) {
            [self finishListening];
            return;
        }
        if (self.collectSession || self.annotationSession || self.pendingSelection.length || self.plan.translating) {
            if (vocoCheckpointKey) voco_clear_checkpoint();
        } else if (vocoProtectLong && now>=self.nextCheckpoint) {
            NSData *snapshot=[self.captureBuffer checkpoint];
            if (snapshot) {
                self.nextCheckpoint=now+30;
                if (voco_has_samples(snapshot.bytes,snapshot.length/2)) voco_checkpoint(voco_make_wav(snapshot));
            }
        }
        int remaining=(int)ceil(600-(now-self.captureStart));
        if (remaining<=30 && self.remainingSeconds!=remaining) {
            self.remainingSeconds=remaining;
            [self showRecordingStatus];
        }
        if (self.activeTrigger == 2 && !self.locked && voco_hotkey_is_modifier_mode() && now - self.captureStart > 0.8) {
            if (voco_hotkey_hardware_down()) {
                self.holdMissCount = 0;
            } else {
                self.holdMissCount += 1;
                if (self.holdMissCount >= 3) {
                    voco_diag(@"holdRelease src=periodicHardwareCheck");
                    [self finishListening];
                }
            }
        } else if (self.locked) {
            double silentFor = now - self.lastVoiceAt;
            if (silentFor >= 60.0) {
                if (self.heardSignal || self.liveText.length > 0) {
                    [self finishListening];
                } else {
                    [self cancelSessionWithToast:@"静默超时已停止"];
                }
            } else if (silentFor >= 50.0) {
                int rem = (int)ceil(60.0 - silentFor);
                if (rem < 1) rem = 1;
                NSString *t = [NSString stringWithFormat:@"持续录音 · %ds 后自动结束", rem];
                [self.hud showMode:VocoBubbleRecord title:t body:self.hud.bubble.bodyText accent:nil];
            }
        }
    }
}

- (void)ensureTap {
    if (self.tap) return;
    if (!AXIsProcessTrusted()) return;
    CGEventMask mask = CGEventMaskBit(kCGEventLeftMouseDown) |
                       CGEventMaskBit(kCGEventLeftMouseUp) |
                       CGEventMaskBit(kCGEventLeftMouseDragged) |
                       CGEventMaskBit(kCGEventOtherMouseDown) |
                       CGEventMaskBit(kCGEventOtherMouseUp) |
                       CGEventMaskBit(kCGEventOtherMouseDragged) |
                       CGEventMaskBit(kCGEventMouseMoved) |
                       CGEventMaskBit(kCGEventRightMouseDown) |
                       CGEventMaskBit(kCGEventScrollWheel) |
                       CGEventMaskBit(kCGEventKeyDown) |
                       CGEventMaskBit(kCGEventKeyUp) |
                       CGEventMaskBit(kCGEventFlagsChanged);
    CFMachPortRef tap = CGEventTapCreate(kCGSessionEventTap, kCGHeadInsertEventTap, kCGEventTapOptionDefault, mask, voco_tap_cb, NULL);
    if (!tap) return;
    self.tap = tap;
    self.tapSource = CFMachPortCreateRunLoopSource(kCFAllocatorDefault, tap, 0);
    CFRunLoopAddSource(CFRunLoopGetMain(), self.tapSource, kCFRunLoopCommonModes);
    CGEventTapEnable(tap, true);
}

- (void)teardown {
    [self cancelSessionWithToast:nil];
    if (self.tickTimer) { [self.tickTimer invalidate]; self.tickTimer = nil; }
    if (self.tap) { CGEventTapEnable(self.tap, false); CFMachPortInvalidate(self.tap); self.tap = NULL; }
    if (self.tapSource) { CFRunLoopRemoveSource(CFRunLoopGetMain(), self.tapSource, kCFRunLoopCommonModes); CFRelease(self.tapSource); self.tapSource = NULL; }
    voco_asr_download_cancel(kSenseVoiceId.UTF8String);
    g_sv_ready = NO;
    if (g_sv_handle) {
        const void *handle = g_sv_handle;
        dispatch_async(g_sv_queue, ^{ voco_asr_close(handle); });
        g_sv_handle = NULL;
    }
    g_sv_queue = nil;
    voco_tinyasr_shutdown();
    voco_cohere_shutdown();
    [self.reader finish:nil];
}

// ---- Menu Bar ----
- (void)menuWillOpen:(NSMenu *)menu { self.trackingMenu = menu; }
- (void)menuDidClose:(NSMenu *)menu { self.trackingMenu = nil; }

- (void)menuNeedsUpdate:(NSMenu *)menu {
    [menu removeAllItems];
    NSString *status = !g_enabled ? @"已暂停" : (voco_has_mic_permission() && voco_has_ax_permission() ? @"就绪" : @"需权限");
    NSMenuItem *head = [[NSMenuItem alloc] initWithTitle:[NSString stringWithFormat:@"Voco · %@", status] action:nil keyEquivalent:@""];
    head.enabled = NO;
    [menu addItem:head];
    [menu addItemWithTitle:@"打开 Voco…" action:@selector(onOpenWindow) keyEquivalent:@""].target = self;
    [menu addItemWithTitle:@"设置…" action:@selector(onOpenSettings) keyEquivalent:@","].target = self;
    if (!voco_has_mic_permission()) {
        [menu addItemWithTitle:@"授权麦克风…" action:@selector(onReqMic) keyEquivalent:@""].target = self;
    }
    if (!voco_has_ax_permission()) {
        [menu addItemWithTitle:@"授权辅助功能…" action:@selector(onReqAx) keyEquivalent:@""].target = self;
    }
    [menu addItem:[NSMenuItem separatorItem]];

    NSMenuItem *input = [menu addItemWithTitle:@"麦克风" action:nil keyEquivalent:@""];
    input.submenu = voco_input_menu(voco_microphones(),voco_default_mic());
    NSMenu *langMenu = [[NSMenu alloc] initWithTitle:@"听写语言"];
    NSArray *langs = @[
        @[@"zh", @"中文"], @[@"en", @"English"], @[@"ja", @"日本語"],
        @[@"ko", @"한국어"], @[@"es", @"Español"], @[@"fr", @"Français"],
        @[@"de", @"Deutsch"], @[@"it", @"Italiano"], @[@"pt", @"Português"]
    ];
    for (NSArray *pair in langs) {
        NSMenuItem *it = [langMenu addItemWithTitle:pair[1] action:@selector(onPickLang:) keyEquivalent:@""];
        it.target = self;
        it.representedObject = pair[0];
        it.state = [g_lang_code isEqualToString:pair[0]] ? NSControlStateValueOn : NSControlStateValueOff;
    }
    NSMenuItem *langRoot = [[NSMenuItem alloc] initWithTitle:@"听写语言" action:nil keyEquivalent:@""];
    langRoot.submenu = langMenu;
    [menu addItem:langRoot];

    NSMenu *hkMenu = [[NSMenu alloc] initWithTitle:@"键盘热键"];
    NSArray *hks = @[
        @[@0, @"right_option", @"右 ⌥"],
        @[@1, @"left_option", @"左 ⌥"],
        @[@2, @"right_command", @"右 ⌘"],
        @[@8, @"left_command", @"左 ⌘"],
        @[@3, @"fn", @"Fn"],
        @[@4, @"right_control", @"右 ⌃"],
        @[@9, @"left_control", @"左 ⌃"],
        @[@10, @"left_shift", @"左 ⇧"],
        @[@11, @"right_shift", @"右 ⇧"],
        @[@5, @"opt_space", @"⌥ Space"],
        @[@6, @"ctrl_space", @"⌃ Space"],
        @[@7, @"off", @"关闭"]
    ];
    hkMenu.autoenablesItems = NO;
    for (NSArray *pair in hks) {
        NSMenuItem *it = [hkMenu addItemWithTitle:pair[2] action:@selector(onPickHotkey:) keyEquivalent:@""];
        it.target = self;
        it.representedObject = pair[1];
        int key = [pair[0] intValue];
        it.enabled = key == 7 || (key != g_annotation_hotkey && (g_hotkey_single_tap ||
            (key != g_shot_hotkey && key != g_clear_hotkey)));
        it.state = (g_hotkey_mode == [pair[0] intValue]) ? NSControlStateValueOn : NSControlStateValueOff;
    }
    NSMenuItem *hkRoot = [[NSMenuItem alloc] initWithTitle:@"键盘热键" action:nil keyEquivalent:@""];
    hkRoot.submenu = hkMenu;
    [menu addItem:hkRoot];

    NSString *basket = [NSString stringWithFormat:@"打开收纳篮    %lu", VocoShelfPanel.shared.count];
    if (self.ready || (self.capturing && !self.finishing && !self.annotationSession)) {
        [menu addItemWithTitle:@"收下这一句" action:@selector(pinCurrent) keyEquivalent:@""].target = self;
    } else {
        if (g_shelf_key) basket=[basket stringByAppendingFormat:@"    %@",g_shelf_key];
        [menu addItemWithTitle:basket action:@selector(openShelf) keyEquivalent:@""].target = self;
    }
    NSMenuItem *collect = [menu addItemWithTitle:@"连续收纳，不粘贴" action:@selector(toggleCollection) keyEquivalent:@""];
    collect.target = self;
    collect.state = g_collect ? NSControlStateValueOn : NSControlStateValueOff;
    NSMenuItem *autoItem = [menu addItemWithTitle:@"自动粘贴到光标处" action:@selector(onTogglePaste) keyEquivalent:@""];
    autoItem.target = self;
    autoItem.state = !g_collect && (g_output_mode == VOCO_OUTPUT_AUTO) ? NSControlStateValueOn : NSControlStateValueOff;
    id palette=vocoPaletteSource();
    NSInteger bundled=paletteVersion(paletteEmbedded());
    NSURL *installed=[paletteFolder() URLByAppendingPathComponent:@"Voco Palette.app"];
    if (bundled && (!palette || paletteVersion(installed)<bundled)) {
        NSString *label=palette ? @"更新 Voco Palette…" : @"安装并启用 Voco Palette…";
        [menu addItemWithTitle:label action:@selector(installPalette) keyEquivalent:@""].target=self;
    }
    if (palette) {
        if (!paletteSelected && [paletteProperty(palette,kTISPropertyInputSourceIsEnabled) boolValue]) vocoPaletteRefresh();
        BOOL enabled=[paletteProperty(palette,kTISPropertyInputSourceIsEnabled) boolValue];
        NSMenuItem *item=[menu addItemWithTitle:enabled ? @"原生输入 · Voco Palette" : @"启用 Voco Palette…"
                                         action:@selector(togglePalette) keyEquivalent:@""];
        item.target=self;
        item.state=paletteSelected ? NSControlStateValueOn : NSControlStateValueOff;
    }
    [VocoShelfPanel.shared appendVisibilityItemToMenu:menu];
    if (VocoAnnotationBoard.shared.count) {
        [VocoAnnotationBoard.shared appendClearAllToMenu:menu];
    }
    [menu addItemWithTitle:g_enabled ? @"暂停语音输入和标注" : @"恢复语音输入和标注" action:@selector(onToggleEnabled) keyEquivalent:@""].target = self;
    [menu addItem:[NSMenuItem separatorItem]];

    if (g_enabled) [self appendWritingMenu:menu];
    NSString *readTitle=self.reader.active ? @"停止朗读" : @"朗读选文或最近输入";
    if (g_read_key) readTitle=[readTitle stringByAppendingFormat:@"    %@",g_read_key];
    [menu addItemWithTitle:readTitle action:@selector(onSpeakLast) keyEquivalent:@""].target = self;
    NSMenuItem *retryItem = [menu addItemWithTitle:@"重新识别上次语音" action:@selector(onRetryLast) keyEquivalent:@""];
    retryItem.target = self;
    retryItem.enabled = (voco_has_last_wav() != 0);
    if (g_recordings.count) {
        NSMenu *pending = [[NSMenu alloc] initWithTitle:@"待重识别"];
        for (NSString *key in voco_recording_keys().reverseObjectEnumerator) {
            NSDate *date = [NSDate dateWithTimeIntervalSince1970:key.doubleValue/1000];
            NSString *time = [NSDateFormatter localizedStringFromDate:date dateStyle:NSDateFormatterShortStyle timeStyle:NSDateFormatterMediumStyle];
            NSString *label = [NSString stringWithFormat:@"%@ · %.1f 秒",time,(g_recordings[key].length-44)/32000.0];
            NSMenuItem *item = [pending addItemWithTitle:label action:@selector(onRetryRecording:) keyEquivalent:@""];
            item.target = self;
            item.representedObject = key;
        }
        [menu addItemWithTitle:@"待重识别" action:nil keyEquivalent:@""].submenu = pending;
    }
    NSMenu *histMenu = [[NSMenu alloc] initWithTitle:@"历史记录"];
    if (g_history_items.count == 0) {
        NSMenuItem *empty = [histMenu addItemWithTitle:@"暂无记录" action:nil keyEquivalent:@""];
        empty.enabled = NO;
    } else {
        for (NSString *entry in g_history_items) {
            NSString *shortTitle = entry.length > 28 ? [[entry substringToIndex:28] stringByAppendingString:@"…"] : entry;
            shortTitle = [shortTitle stringByReplacingOccurrencesOfString:@"\n" withString:@" "];
            NSMenuItem *it = [histMenu addItemWithTitle:shortTitle action:@selector(onCopyHistory:) keyEquivalent:@""];
            it.target = self;
            it.representedObject = entry;
        }
        [histMenu addItem:[NSMenuItem separatorItem]];
        [histMenu addItemWithTitle:@"清空历史" action:@selector(onClearHistory) keyEquivalent:@""].target = self;
    }
    NSMenuItem *histRoot = [[NSMenuItem alloc] initWithTitle:@"历史记录" action:nil keyEquivalent:@""];
    histRoot.submenu = histMenu;
    [menu addItem:histRoot];

    [menu addItem:[NSMenuItem separatorItem]];
    [vocoUpdates addToMenu:menu];
    [menu addItemWithTitle:@"退出 Voco" action:@selector(onQuit) keyEquivalent:@"q"].target = self;
}

- (void)onOpenWindow { voco_show_main_window(); voco_push_event(VOCO_EV_SHOW_WINDOW, NULL, NULL, 0); }
- (void)onOpenSettings {
    [VocoShelfPanel.shared leaveShelf];
    voco_show_main_window();
    voco_push_event(VOCO_EV_OPEN_SETTINGS, NULL, NULL, 0);
}
- (void)onReqMic { voco_request_mic_permission(); }
- (void)onReqAx { voco_request_ax_permission(); }
- (void)openShelf { [VocoShelfPanel.shared open]; }
- (void)toggleCollection { voco_push_event(VOCO_EV_SHELF_TOGGLE, NULL, NULL, 0); }

- (void)installPalette {
    if (!vocoPalettePrepare(paletteEmbedded(),paletteFolder(),YES)) {
        [self.hud toast:@"面板安装失败，请检查输入法目录和应用签名"];
    } else if (!vocoPaletteSource()) {
        [self.hud toast:@"面板已安装，请重新登录"];
    } else if (!paletteSelected) {
        [self.hud toast:@"请按系统提示确认启用 Voco Palette"];
    }
}

- (void)togglePalette {
    if (!paletteSelected) { [self installPalette]; return; }
    id source=vocoPaletteSource();
    if (source && TISDeselectInputSource((__bridge TISInputSourceRef)source)!=noErr) {
        [self.hud toast:@"面板未能停用，请重试"];
        return;
    }
    [NSUserDefaults.standardUserDefaults setBool:YES forKey:paletteOff];
    paletteSelected=NO;
}
- (void)onTogglePaste { voco_push_event(VOCO_EV_TOGGLE_PASTE, NULL, NULL, 0); }
- (void)onToggleEnabled { voco_push_event(VOCO_EV_TOGGLE_ENABLED, NULL, NULL, 0); }
- (void)onSpeakLast { [self requestRead:YES]; }
#import "voco_read_keys.h"
#import "voco_writing_actions.h"
- (void)onRetryRecording:(NSMenuItem *)item { [self retryRecording:item.representedObject]; }
- (void)onRetryLast { voco_push_event(VOCO_EV_RETRY_LAST, NULL, NULL, 0); }
- (void)onClearHistory { voco_push_event(VOCO_EV_CLEAR_HISTORY, NULL, NULL, 0); }
- (void)onPickLang:(NSMenuItem *)item {
    NSString *code = item.representedObject;
    if (code) voco_push_event(VOCO_EV_SET_LANG, code.UTF8String, NULL, 0);
}
- (void)onPickHotkey:(NSMenuItem *)item {
    NSString *key = item.representedObject;
    if (key) voco_push_event(VOCO_EV_SET_HOTKEY, key.UTF8String, NULL, 0);
}
- (void)onCopyHistory:(NSMenuItem *)item {
    NSString *text = item.representedObject;
    if (text.length > 0) {
        voco_clipboard_set(text.UTF8String);
        [self.hud toast:@"已复制 · ⌘V 粘贴"];
    }
}
- (void)onQuit {
    voco_request_quit();
    voco_push_event(VOCO_EV_QUIT, NULL, NULL, 0);
}

#import "voco_annotation_keys.h"

// ---- Global Event Tap ----
- (BOOL)handleEventType:(CGEventType)type event:(CGEventRef)event {
    if (type == kCGEventTapDisabledByTimeout || type == kCGEventTapDisabledByUserInput) {
        self.paletteStart=0;
        self.readyClickSeq++;
        self.modifierHeld=NO;
        [self.readDown removeAllIndexes];
        if (self.readRecordUntil) [self endReadRecording:nil];
        self.outputTabDown = NO;
        [self markHotkeyChorded];
        self.hotkeyDown = NO;
        if (self.tap) CGEventTapEnable(self.tap, true);
        return YES;
    }
    if (CGEventGetIntegerValueField(event, kCGEventSourceUserData) == kVocoSyntheticTag) return YES;
    if (self.recordingMenu && (type==kCGEventLeftMouseDown || type==kCGEventRightMouseDown ||
        (type==kCGEventKeyDown && CGEventGetIntegerValueField(event,kCGKeyboardEventKeycode)==kVK_Escape))) return YES;
    if (type==kCGEventLeftMouseDown && self.capturing && !self.finishing &&
        !self.hud.panel.ignoresMouseEvents &&
        CGEventGetIntegerValueField(event,kCGMouseEventWindowUnderMousePointer)==self.hud.panel.windowNumber) return YES;
    if (type==kCGEventLeftMouseDown || type==kCGEventRightMouseDown || type==kCGEventOtherMouseDown ||
        type==kCGEventScrollWheel || type==kCGEventKeyDown) {
        self.paletteStart=0;
        if (self.ready) self.readyClickSeq++;
    }
    if (type==kCGEventKeyUp || type==kCGEventKeyDown) {
        CGKeyCode code=(CGKeyCode)CGEventGetIntegerValueField(event,kCGKeyboardEventKeycode);
        if ([self.readDown containsIndex:code]) {
            if (type==kCGEventKeyUp) { [self.readDown removeIndex:code]; return NO; }
            if (CGEventGetIntegerValueField(event,kCGKeyboardEventAutorepeat)) return NO;
            [self.readDown removeIndex:code];
        }
    }
    if (self.readRecordUntil && [self recordingReadKey]) {
        if (type==kCGEventFlagsChanged) return YES;
        if (type==kCGEventKeyDown) { [self captureReadKey:event]; return NO; }
        if (type==kCGEventLeftMouseDown || type==kCGEventRightMouseDown) [self endReadRecording:nil];
    }
    // 编辑中的中文组字、选区和快捷键均交给原生文本视图。
    if (VocoAnnotationBoard.shared.editing && !self.capturing) {
        if (self.holdActive) [self disarmHold];
        [self markHotkeyChorded];
        self.hotkeyDown = NO;
        self.outputTabDown = NO;
        return YES;
    }
    NSPoint loc = CGEventGetLocation(event);
    double now = CACurrentMediaTime();

    if (type == kCGEventScrollWheel) {
        [self markHotkeyChorded];
        return YES;
    }
    if (type == kCGEventMouseMoved) {
        if (self.capturing || self.finishing || self.ready) {
            [self.hud moveNearCursor];
        }
        if (self.ready) {
            [self scheduleReadyHoverProbe];
        }
        return YES;
    }
    if (!self.capturing && !self.finishing && !self.ready &&
        (type==kCGEventFlagsChanged || type==kCGEventOtherMouseDown || type==kCGEventLeftMouseDown) &&
        voco_input_paused()) {
        [self markHotkeyChorded];
        [self disarmHold];
        self.hotkeyDown=self.modifierHeld=self.translationArmed=NO;
        self.translationPrefix=0;
        return YES;
    }
    if (type == kCGEventFlagsChanged) {
        if (!g_enabled) return YES;
        CGKeyCode code = (CGKeyCode)CGEventGetIntegerValueField(event, kCGKeyboardEventKeycode);
        CGEventFlags flags = CGEventGetFlags(event);
        // 同类键共用一个标志位。左右交叠时，中间的按下和松开都不能算独按。
        BOOL previous = self.modifierHeld;
        self.modifierHeld = (flags & (kCGEventFlagMaskCommand | kCGEventFlagMaskControl |
            kCGEventFlagMaskAlternate | kCGEventFlagMaskShift | kCGEventFlagMaskSecondaryFn)) != 0;
        if ([self handleTranslationModifier:code flags:flags previous:previous]) return YES;
        if (self.comboActive) {
            CGEventFlags comboFlag = (g_hotkey_mode == 5) ? kCGEventFlagMaskAlternate : kCGEventFlagMaskControl;
            if ((flags & comboFlag) == 0) {
                self.comboActive = NO;
                if (self.capturing && !self.finishing && self.activeTrigger == 2 && (now - self.comboDownAt) >= 0.35) {
                    [self finishListening];
                }
            }
        }
        if (previous && self.modifierHeld) {
            [self markHotkeyChorded];
            return YES;
        }
        if ([self handleAnnotationKey:code flags:flags location:loc]) return YES;
        if (self.voiceAnnotationActive) return YES;
        if (!voco_hotkey_is_modifier_mode()) return YES;
        CGEventFlags target = voco_hotkey_flag(g_hotkey_mode);
        CGEventFlags others = (kCGEventFlagMaskCommand | kCGEventFlagMaskControl | kCGEventFlagMaskAlternate | kCGEventFlagMaskShift | kCGEventFlagMaskSecondaryFn) & ~target;
        CGKeyCode targetCode = voco_hotkey_code(g_hotkey_mode);
        BOOL isDown = (flags & target) != 0;
        if (code != targetCode) {
            if (self.hotkeyDown && !isDown && !voco_hotkey_hardware_down()) {
                // Target modifier was physically released while reporting another keycode
            } else {
                if (self.hotkeyDown) {
                    [self markHotkeyChorded];
                }
                return YES;
            }
        }
        if (isDown) {
            if (flags & others) {
                self.hotkeyChorded = YES;
                self.hasLastTap = NO;
                return YES;
            }
            if (self.hotkeyDown) return YES;
            self.hotkeyDown = YES;
            self.hotkeyChorded = NO;
            // 锁定录音也等独按松开，避免复制、切换输入法等组合键提前停录。
            if (self.capturing && self.activeTrigger == 2 && self.locked) {
                self.hotkeyChorded = (now - self.captureStart) < 0.35 && !self.heardSignal;
                return YES;
            }
            self.hotkeyDownAt = now;
            [self.hotkeyTimer invalidate];
            __weak VocoNative *ws = self;
            self.hotkeyTimer = [NSTimer scheduledTimerWithTimeInterval:0.22 repeats:NO block:^(NSTimer * _Nonnull t) {
                (void)t;
                VocoNative *s = ws;
                if (s && s.hotkeyDown && !s.hotkeyChorded && !s.capturing && !s.finishing && g_enabled) {
                    voco_diag(@"holdStart trigger=2");
                    [s beginCaptureWithTrigger:2 btn:0 locked:NO allowCopy:YES];
                }
            }];
            [[NSRunLoop mainRunLoop] addTimer:self.hotkeyTimer forMode:NSRunLoopCommonModes];
        } else {
            BOOL wasHoldCapturing = (self.capturing && !self.finishing && self.activeTrigger == 2 && !self.locked);
            BOOL wasDown = self.hotkeyDown;
            self.hotkeyDown = NO;
            [self.hotkeyTimer invalidate]; self.hotkeyTimer = nil;
            if (wasDown && !self.hotkeyChorded && self.capturing && !self.finishing &&
                self.activeTrigger == 2 && self.locked) {
                [self finishListening];
            } else if (wasHoldCapturing) {
                voco_diag(@"holdRelease src=flagsChanged");
                [self finishListening];
            } else if (wasDown && !self.capturing && !self.finishing && !self.hotkeyChorded && (now - self.hotkeyDownAt) <= 0.28) {
                if (self.annotationKeyArmed && targetCode == self.annotationTapCode) {
                    [self finishMarkTap:targetCode];
                } else if (g_hotkey_single_tap || (self.hasLastTap && self.hotkeyDownAt - self.lastTapUp <= 0.42)) {
                    self.hasLastTap = NO;
                    voco_diag(@"singleTapLock trigger=2");
                    [self beginCaptureWithTrigger:2 btn:0 locked:YES allowCopy:YES];
                } else {
                    self.hasLastTap = YES;
                    self.lastTapUp = now;
                }
            } else {
                self.hasLastTap = NO;
                [self resetAnnotationTap];
            }
        }
        return YES;
    }
    if (type == kCGEventOtherMouseDown) {
        [self markHotkeyChorded];
        int64_t btn = CGEventGetIntegerValueField(event, kCGMouseEventButtonNumber);
        BOOL match = (g_quick_button == 0 && (btn == 3 || btn == 4)) || (g_quick_button == 1 && btn == 2);
        if (!match || !g_enabled) return YES;
        if (self.voiceAnnotationActive) return YES;
        if (self.finishing) return NO;
        if (self.capturing || self.ready) { [self cancelSessionWithToast:@"已取消"]; return NO; }
        [self beginCaptureWithTrigger:1 btn:(uint32_t)btn locked:NO allowCopy:YES];
        return NO;
    }
    if (type == kCGEventOtherMouseDragged) {
        [self markHotkeyChorded];
        return YES;
    }
    if (type == kCGEventOtherMouseUp) {
        int64_t btn = CGEventGetIntegerValueField(event, kCGMouseEventButtonNumber);
        if (self.capturing && !self.finishing && self.activeTrigger == 1 && (uint32_t)btn == self.activeBtn) {
            [self finishListening];
            return NO;
        }
        return YES;
    }
    if (type == kCGEventLeftMouseDown) {
        [self markHotkeyChorded];
        NSInteger pointed = CGEventGetIntegerValueField(event,kCGMouseEventWindowUnderMousePointer);
        if ((self.previewPanel && pointed==self.previewPanel.windowNumber) ||
            (self.languageButton && pointed==self.hud.panel.windowNumber)) return YES;
        if (self.reader.controls && (pointed==self.hud.panel.windowNumber || NSPointInRect([NSEvent mouseLocation],self.hud.panel.frame))) return YES;
        if ([VocoAnnotationBoard.shared containsWindow:pointed] || [VocoShelfPanel.shared containsWindow:pointed] || VocoShelfPanel.shared.overTarget) {
            self.readyClickDown = NO;
            [self disarmHold];
            return YES;
        }
        // 左键交给原应用。等待标注时不再启动长按听写。
        if (VocoAnnotationBoard.shared.pending || self.voiceAnnotationActive) return YES;
        if (self.ready) {
            CGEventFlags rmods = CGEventGetFlags(event) & (kCGEventFlagMaskCommand | kCGEventFlagMaskControl | kCGEventFlagMaskAlternate | kCGEventFlagMaskShift);
            if (rmods == 0) {
                self.readyClickDown = YES;
                self.readyClickDragged = NO;
                self.readyClickOrigin = loc;
            } else {
                self.readyClickDown = NO;
                self.readyClickDragged = NO;
            }
            return YES;
        }
        [self disarmHold];
        CGEventFlags mods = CGEventGetFlags(event) & (kCGEventFlagMaskCommand | kCGEventFlagMaskControl | kCGEventFlagMaskAlternate | kCGEventFlagMaskShift);
        // 在设置窗口里拖动或选择文字时，不启动长按听写。
        int64_t win = CGEventGetIntegerValueField(event, kCGMouseEventWindowUnderMousePointer);
        if (win > 0 && win == g_settings_window_number) return YES;
        if (!self.capturing && g_enabled && g_hold_ms > 0 && mods == 0 && CGEventGetIntegerValueField(event, kCGMouseEventClickState) <= 1) {
            self.holdActive = YES;
            self.holdOrigin = loc;
            self.holdBegan = now;
            double dur = g_hold_ms / 1000.0;
            __weak VocoNative *ws = self;
            self.holdTimer = [NSTimer scheduledTimerWithTimeInterval:dur repeats:NO block:^(NSTimer * _Nonnull t) {
                (void)t;
                VocoNative *s = ws;
                if (s && s.holdActive && CGEventSourceButtonState(kCGEventSourceStateHIDSystemState, kCGMouseButtonLeft)) {
                    [s disarmHold];
                    [s beginCaptureWithTrigger:0 btn:0 locked:NO allowCopy:YES];
                }
            }];
            self.ringTimer = [NSTimer scheduledTimerWithTimeInterval:1.0/30.0 repeats:YES block:^(NSTimer * _Nonnull t) {
                VocoNative *s = ws;
                if (!s || !s.holdActive) { [t invalidate]; return; }
                double elapsed = CACurrentMediaTime() - s.holdBegan;
                double ringDelay = MIN(0.10, dur * 0.30);
                if (elapsed >= ringDelay && !s.reader.active) {
                    [s.hud showCountdown:elapsed / dur];
                }
            }];
            [[NSRunLoop mainRunLoop] addTimer:self.holdTimer forMode:NSRunLoopCommonModes];
            [[NSRunLoop mainRunLoop] addTimer:self.ringTimer forMode:NSRunLoopCommonModes];
        }
        return YES;
    }
    if (type == kCGEventLeftMouseDragged) {
        [self markHotkeyChorded];
        if (self.ready) {
            [self.hud moveNearCursor];
            if (self.readyClickDown && hypot(loc.x - self.readyClickOrigin.x, loc.y - self.readyClickOrigin.y) > 9.0) {
                self.readyClickDragged = YES;
            }
            return YES;
        }
        if (self.holdActive) {
            if (hypot(loc.x - self.holdOrigin.x, loc.y - self.holdOrigin.y) > 9.0) {
                [self disarmHold];
            }
        }
        return YES;
    }
    if (type == kCGEventLeftMouseUp) {
        if (self.ready) {
            if (self.readyClickDown && !self.readyClickDragged) {
                self.readyClickDown = NO;
                self.readyClickSeq += 1;
                NSUInteger cseq = self.readyClickSeq;
                NSRunningApplication *front=NSWorkspace.sharedWorkspace.frontmostApplication;
                NSCursor *cursor=voco_is_wechat(front) ? NSCursor.currentSystemCursor : nil;
                [self probeAndPasteReadyAt:loc clickSeq:cseq front:front cursor:cursor attempt:0];
            } else {
                self.readyClickDown = NO;
                self.readyClickDragged = NO;
            }
            return YES;
        }
        [self disarmHold];
        if (self.capturing && !self.finishing && self.activeTrigger == 0) {
            [self finishListening];
        }
        return YES;
    }
    if (type == kCGEventKeyUp) {
        CGKeyCode code = (CGKeyCode)CGEventGetIntegerValueField(event, kCGKeyboardEventKeycode);
        if (code == 48 && self.outputTabDown) { self.outputTabDown = NO; return NO; }
        if (self.comboActive && code == 49) {
            self.comboActive = NO;
            if (self.capturing && !self.finishing && self.activeTrigger == 2 && (now - self.comboDownAt) >= 0.35) {
                [self finishListening];
            }
            return NO;
        }
        return YES;
    }
    if (type == kCGEventKeyDown || type == kCGEventRightMouseDown) {
        [self markHotkeyChorded];
        if (type == kCGEventRightMouseDown) {
            NSInteger window = CGEventGetIntegerValueField(event,kCGMouseEventWindowUnderMousePointer);
            if ([VocoShelfPanel.shared containsWindow:window] || VocoShelfPanel.shared.overTarget) return YES;
        }
        if (type == kCGEventKeyDown) {
            CGKeyCode code = (CGKeyCode)CGEventGetIntegerValueField(event, kCGKeyboardEventKeycode);
            CGEventFlags mods = CGEventGetFlags(event) & (kCGEventFlagMaskCommand | kCGEventFlagMaskControl | kCGEventFlagMaskAlternate | kCGEventFlagMaskShift);
            BOOL isRepeat = CGEventGetIntegerValueField(event, kCGKeyboardEventAutorepeat) != 0;

            // 菜单和收纳篮都不要求 Voco 成为前台应用。只在交互期间接管 ⌘,。
            if (code == kVK_ANSI_Comma && mods == kCGEventFlagMaskCommand &&
                !(CGEventGetFlags(event) & kCGEventFlagMaskSecondaryFn) &&
                (self.trackingMenu || VocoShelfPanel.shared.shortcutFocused)) {
                [self consumeReadDown:code];
                if (!isRepeat) {
                    [self.trackingMenu cancelTrackingWithoutAnimation];
                    [self onOpenSettings];
                }
                return NO;
            }
            if ([self consumeReadKey:code flags:CGEventGetFlags(event) repeat:isRepeat]) return NO;
            if (!(CGEventGetFlags(event)&kCGEventFlagMaskSecondaryFn) && [self handleWritingKey:code mods:mods repeat:isRepeat]) return NO;
            if (code == 53 && !VocoAnnotationBoard.shared.pending && VocoShelfPanel.shared.expanded && !self.capturing && !self.ready && !self.finishing) {
                [VocoShelfPanel.shared collapse];
                return NO;
            }
            // 只收本次独立按键。修饰组合和空闲时的 Tab 交给前台。
            if (code == 48) {
                if (self.outputTabDown) return NO;
                if (g_enabled && !isRepeat && !mods && !(CGEventGetFlags(event) & kCGEventFlagMaskSecondaryFn)
                    && [self handleOutputTab]) {
                    self.outputTabDown = YES;
                    return NO;
                }
            }
            if (g_enabled && !self.voiceAnnotationActive) {
                BOOL matchCombo = (g_hotkey_mode == 5 && code == 49 && mods == kCGEventFlagMaskAlternate) ||
                                  (g_hotkey_mode == 6 && code == 49 && mods == kCGEventFlagMaskControl);
                if (matchCombo && (self.capturing || !voco_input_paused())) {
                    if (isRepeat) return NO;
                    if (self.capturing && !self.finishing && self.activeTrigger == 2 && self.locked) {
                        [self finishListening];
                        return NO;
                    }
                    self.comboActive = YES;
                    self.comboDownAt = now;
                    [self beginCaptureWithTrigger:2 btn:0 locked:YES allowCopy:YES];
                    return NO;
                }
            }

            if (self.ready && code == 9 && mods == kCGEventFlagMaskCommand) {
                NSRunningApplication *front = [NSWorkspace sharedWorkspace].frontmostApplication;
                if (front && front.processIdentifier != getpid() && !voco_is_protected_focused(front.processIdentifier)) {
                    if (voco_is_wechat(front)) {
                        // 仅在用户亲自按下 ⌘V 时借用剪贴板。放行这次原始按键。
                        if (isRepeat || IsSecureEventInputEnabled()) return NO;
                        NSPasteboard *pb=NSPasteboard.generalPasteboard;
                        NSInteger revision=pb.changeCount;
                        NSArray *saved=voco_original_clipboard(pb);
                        if (!saved || pb.changeCount!=revision ||
                            NSWorkspace.sharedWorkspace.frontmostApplication.processIdentifier!=front.processIdentifier) return NO;
                        [pb prepareForNewContentsWithOptions:NSPasteboardContentsCurrentHostOnly];
                        NSInteger empty=pb.changeCount;
                        NSPasteboardItem *item=[NSPasteboardItem new];
                        [item setString:self.pendingReadyText forType:NSPasteboardTypeString];
                        [item setData:NSData.data forType:@"org.nspasteboard.TransientType"];
                        if (![pb writeObjects:@[item]]) {
                            voco_pb_restore(saved,pb,empty);
                            return NO;
                        }
                        voco_restore_after_paste(pb,saved);
                        [self takeReadyText];
                        return YES;
                    }
                    NSUInteger seq = self.readyClickSeq;
                    dispatch_async(dispatch_get_main_queue(), ^{
                        if (self.ready && self.readyClickSeq == seq &&
                            voco_paste_text_frontmost(self.pendingReadyText,front.processIdentifier,self.readyLearns)) {
                            [self takeReadyText];
                            voco_haptic(NSHapticFeedbackPatternLevelChange);
                        }
                    });
                    return NO;
                }
            }

            if (self.hotkeyDown && !self.capturing) {
                [self markHotkeyChorded];
            }
        }
        [self disarmHold];
        BOOL isEsc = (type == kCGEventKeyDown && CGEventGetIntegerValueField(event, kCGKeyboardEventKeycode) == 53);
        if ((self.capturing || self.finishing || self.ready || VocoAnnotationBoard.shared.pending) && (isEsc || type == kCGEventRightMouseDown)) {
            [self cancelSessionWithToast:isEsc ? @"已取消" : nil];
            return !isEsc;
        }
    }
    return YES;
}

- (void)scheduleReadyHoverProbe {
    if (!self.ready || self.readyProbing || !voco_has_ax_permission()) return;
    double now = CACurrentMediaTime();
    if (now - self.lastReadyProbeAt < 0.08) return;
    self.readyProbing = YES;
    self.lastReadyProbeAt = now;
    NSUInteger pseq = self.readyProbeSeq;
    CGPoint cgPt = voco_flip_screen_point([NSEvent mouseLocation]);
    __weak VocoNative *ws = self;
    dispatch_async(self.axQueue, ^{
        BOOL over = voco_editable_at_point(cgPt, NULL, NULL, NULL);
        dispatch_async(dispatch_get_main_queue(), ^{
            VocoNative *s = ws;
            if (!s) return;
            s.readyProbing = NO;
            if (s.ready && s.readyProbeSeq == pseq) {
                s.readyOverEditable = over;
                [s.hud setReadyOverEditable:over];
            }
        });
    });
}

- (void)probeAndPasteReadyAt:(CGPoint)clickPt clickSeq:(NSUInteger)cseq
                       front:(NSRunningApplication *)front cursor:(NSCursor *)cursor attempt:(int)attempt {
    double delay = (attempt == 0) ? 0.06 : 0.09;
    __weak VocoNative *ws = self;
    dispatch_after(dispatch_time(DISPATCH_TIME_NOW, (int64_t)(delay * NSEC_PER_SEC)), dispatch_get_main_queue(), ^{
        VocoNative *s = ws;
        if (!s || !s.ready || s.readyClickSeq != cseq || s.pendingReadyText.length == 0) return;
        if (!front || front.processIdentifier != NSWorkspace.sharedWorkspace.frontmostApplication.processIdentifier) return;
        BOOL chat = voco_is_wechat(front);
        BOOL textCursor = chat && voco_text_cursor(cursor);
        BOOL allowOpaque = textCursor || paletteSelected;
        dispatch_async(s.axQueue, ^{
            BOOL hitBlocked = NO;
            pid_t hitPid = 0;
            id hit = nil;
            BOOL hitEditable = voco_editable_at_point(clickPt, &hitPid, &hitBlocked, &hit);
            id window = nil;
            BOOL shouldPaste = NO;
            if (hitEditable && front.processIdentifier == hitPid && !voco_is_protected_focused(hitPid) &&
                !(chat && IsSecureEventInputEnabled())) {
                shouldPaste = YES;
            } else if (chat) {
                window = voco_chat_click_window(front, hit, clickPt, allowOpaque);
                shouldPaste = window != nil;
            } else if (!hitBlocked && front && front.processIdentifier != getpid() && !voco_is_protected_focused(front.processIdentifier)) {
                CGRect focusRect = CGRectZero;
                BOOL hasFocusRect = NO;
                if (voco_is_editable_focused(front, &focusRect, &hasFocusRect)) {
                    if (hasFocusRect) {
                        shouldPaste = CGRectContainsPoint(CGRectInset(focusRect, -16.0, -16.0), clickPt);
                    } else if (voco_is_terminal_bundle(front.bundleIdentifier) && (hitPid == 0 || hitPid == front.processIdentifier)) {
                        shouldPaste = YES;
                    }
                }
            }
            dispatch_async(dispatch_get_main_queue(), ^{
                VocoNative *s2 = ws;
                if (!s2 || !s2.ready || s2.readyClickSeq != cseq || s2.pendingReadyText.length == 0) return;
                uint64_t token=clock_gettime_nsec_np(CLOCK_UPTIME_RAW);
                paletteTrace(token,[NSString stringWithFormat:@"route=click attempt=%ld editable=%d blocked=%d same_pid=%d window=%d cursor=%d submit=%d",
                    (long)attempt,hitEditable,hitBlocked,hitPid==front.processIdentifier,window!=nil,textCursor,shouldPaste]);
                if (shouldPaste) {
                    NSString *toPaste = s2.pendingReadyText;
                    const CGPoint *verifyPoint=window && !textCursor ? &clickPt : NULL;
                    if (voco_paste_at_target(toPaste,front.processIdentifier,s2.readyLearns,window,0,verifyPoint,chat,token)) {
                        [s2 takeReadyText];
                        voco_haptic(NSHapticFeedbackPatternLevelChange);
                        voco_diag(window ? @"readyClick window paste requested" : @"readyClick pasted");
                        return;
                    }
                }
                if (!shouldPaste && !hitBlocked && attempt < 2) {
                    [s2 probeAndPasteReadyAt:clickPt clickSeq:cseq front:front cursor:cursor attempt:attempt + 1];
                } else {
                    s2.hud.bubble.pasteHint = chat;
                    s2.hud.bubble.needsDisplay = YES;
                    voco_diag(@"readyClick non-editable -> keep following");
                }
            });
        });
    });
}

- (void)disarmHold {
    self.holdActive = NO;
    if (self.holdTimer) { [self.holdTimer invalidate]; self.holdTimer = nil; }
    if (self.ringTimer) { [self.ringTimer invalidate]; self.ringTimer = nil; }
    if (!self.capturing && !self.finishing && !self.ready && !self.reader.active) [self.hud hide];
}

// ==== 本句去向。先使待粘贴的异步探测失效，再交出文字 ====
- (NSString *)takeReadyText {
    NSString *text = self.pendingReadyText;
    self.ready = self.readyClickDown = self.readyClickDragged = self.readyOverEditable = NO;
    self.pendingReadyText = nil;
    self.readyProbeSeq++;
    self.readyClickSeq++;
    [VocoShelfPanel.shared setReceiving:NO];
    [self.hud hide];
    return text;
}
- (BOOL)handleOutputTab {
    if (self.annotationSession || self.collectSession || (!self.capturing && !self.ready)) return NO;
    [self pinCurrent];
    return YES;
}
- (void)sendToShelf:(NSString *)text elapsed:(int32_t)elapsed {
    [self.hud hide];
    voco_push_event(VOCO_EV_SHELF_ADD, text.UTF8String, NULL, elapsed);
    voco_haptic(NSHapticFeedbackPatternLevelChange);
}
- (void)pinCurrent {
    if (self.annotationSession || self.collectSession) return;
    if (self.ready && self.pendingReadyText.length) {
        [self sendToShelf:[self takeReadyText] elapsed:0];
    } else if (self.capturing) {
        // 识别尚未完成时只切换本句的去向，避免重复停录或触发选区改写。
        self.collectSession = YES;
        self.pendingSelection = nil;
        if (!self.finishing) [self finishListening];
        else [self showProcessing:@"收纳中…"];
    }
}

// ==== 选区改写独立于听写精校 ====
- (void)rewriteSelectionWithInstruction:(NSString *)text {
    NSUInteger sid = self.sessionId;
    self.capturing = NO;
    self.finishing = YES;
    self.ready = NO;
    [self.hud showMode:VocoBubbleFinish title:@"改写中…" body:text accent:voco_emphasis()];
    voco_push_event(VOCO_EV_AI_REQUEST, text.UTF8String, self.pendingSelection.UTF8String, (int32_t)sid);
    __weak VocoNative *ws = self;
    dispatch_after(dispatch_time(DISPATCH_TIME_NOW, (int64_t)(30.0 * NSEC_PER_SEC)), dispatch_get_main_queue(), ^{
        VocoNative *s = ws;
        if (s.sessionId == sid && s.finishing) [s cancelSessionWithToast:@"AI 处理超时"];
    });
}

- (void)probeSelectionByCopyForSession:(NSUInteger)sid
                            completion:(void (^)(NSString * _Nullable selected))completion {
    if (self.sessionId != sid) return;
    CGEventFlags phys = CGEventSourceFlagsState(kCGEventSourceStateHIDSystemState);
    if ((phys & kCGEventFlagMaskControl) != 0) {
        if (completion) completion(nil);
        return;
    }
    NSPasteboard *pb = [NSPasteboard generalPasteboard];
    pid_t pid = self.sourcePID;
    if (!pid || voco_sensitive_clipboard(pb)) return;
    NSInteger before = pb.changeCount;
    NSArray *saved = voco_original_clipboard(pb);
    if (!saved || pb.changeCount != before || NSWorkspace.sharedWorkspace.frontmostApplication.processIdentifier != pid ||
        !voco_post_clean_cmd_c()) {
        if (completion) completion(nil);
        return;
    }
    __weak VocoNative *ws = self;
    dispatch_after(dispatch_time(DISPATCH_TIME_NOW, (int64_t)(0.11 * NSEC_PER_SEC)), dispatch_get_main_queue(), ^{
        VocoNative *s = ws;
        if (!s || s.sessionId != sid || NSWorkspace.sharedWorkspace.frontmostApplication.processIdentifier != pid) return;
        NSInteger after = pb.changeCount;
        NSString *raw = nil;
        if (after != before) {
            if (!voco_sensitive_clipboard(pb) && !voco_line_copy(pb))
                raw = [[pb stringForType:NSPasteboardTypeString] stringByTrimmingCharactersInSet:NSCharacterSet.whitespaceAndNewlineCharacterSet];
            if (after != pb.changeCount) return;
            voco_pb_restore(saved, pb, after);
        }
        if (raw.length > 0 && raw.length <= 8000) {
            if (completion) completion(raw);
        } else {
            if (completion) completion(nil);
        }
    });
}

// ==== 启动时确定本句去向。异步识别完成时不重读设置 ====
- (void)startOutputSession {
    self.route=0;
    [self resetAnnotationTap];
    [self.reader finish:nil];
    [VocoAnnotationBoard.shared cancel];
    g_probe_id++;
    [self closePreview];
    [self hideLanguage];
    self.plan=nil; self.translationSpan=nil;
    self.recognized = self.retrying = NO;
    self.sourcePID = 0;
    self.paletteStart=0;
    self.sourceField = self.sourceWindow = nil;
    self.protectedTermSource = NO;
    self.rawDraft = self.localDraft = self.recognitionHint = self.audioKey = nil;
    BOOL voiceMark = self.voiceAnnotationActive;
    self.collectSession = !voiceMark && g_collect && self.activeTrigger<VocoTriggerTranslate;
    self.annotationSession = voiceMark;
}
// 普通听写只对显示的副本纠错。停录等待终稿时也保持相同的拼写。
- (NSString *)displayDictation:(NSString *)text {
    if (!vocoLivePreview) return nil;
    if (self.plan.verbatim || self.plan.literal || self.plan.translating ||
        self.pendingSelection.length || self.collectSession || self.annotationSession) return text;
    return voco_match_terms(text,self.capturing && !self.finishing ? VOCO_PREVIEW : VOCO_DISPLAY,self.lastFrontBundleId);
}
- (void)showProcessing:(NSString *)title {
    if (self.annotationSession) {
        [self.hud hide];
        // 静默超时停录时没有第二次按键，使用停录时的指针位置。
        if (!VocoAnnotationBoard.shared.located) [VocoAnnotationBoard.shared lockAt:NSEvent.mouseLocation];
    } else {
        BOOL choose = self.capturing && !self.collectSession;
        [self.hud showMode:choose ? VocoBubbleChoose : VocoBubbleFinish title:title body:[self displayDictation:self.liveText] accent:nil];
    }
}

// ==== Apple 没有返回实时文字时，复用本机 SenseVoice。预览不参与终稿选择 ====
- (void)acceptCaption:(NSString *)text session:(NSUInteger)sid {
    if (self.sessionId != sid) return;
    self.captionPending = NO;
    if (!vocoLivePreview || !self.capturing || self.finishing || (self.liveText.length && !self.appleFinished) || !text.length) return;
    self.previewCaption = text;
    [self.captionStream accept:text start:0 end:0];
    [self showRecordingStatus];
}
- (void)updateCaptionAt:(double)now {
    if (!vocoLivePreview || (self.liveText.length && !self.appleFinished) || self.captionPending || now < self.nextCaption || !self.heardSignal ||
        now-self.lastVoiceAt > 1.2 || !voco_lang_supports_sv(g_lang_code) || !g_sv_ready || !g_sv_handle || !g_sv_queue) return;
    // 长静默后从最近的音频恢复，保留静默前已显示的文字。
    NSUInteger bytes = self.captureBuffer.byteCount;
    if (bytes > self.captionOffset + 12*32000) {
        self.captionOffset = bytes - 6*32000;
        if (self.previewCaption.length) self.captionPrefix = [self.previewCaption stringByAppendingString:@" "];
    }
    NSUInteger offset = self.captionOffset;
    NSData *pcm = [self.captureBuffer previewFrom:offset];
    if (!pcm) return;
    self.captionPending = YES;
    self.nextCaption = now + 0.9;
    NSUInteger sid = self.sessionId;
    const void *handle = g_sv_handle;
    __weak VocoNative *owner = self;
    dispatch_async(g_sv_queue, ^{
        NSString *text = voco_decode_pcm16_chunked(handle,pcm);
        dispatch_async(dispatch_get_main_queue(), ^{
            VocoNative *s = owner;
            if (!s || sid != s.sessionId) return;
            s.captionPending = NO;
            if (!s.capturing || s.finishing || !vocoLivePreview || s.captionOffset != offset || (s.liveText.length && !s.appleFinished)) return;
            NSString *full = [s.captionPrefix ?: @"" stringByAppendingString:text ?: @""];
            if (pcm.length == 6*32000) {
                s.captionOffset += pcm.length;
                s.captionPrefix = full.length ? [full stringByAppendingString:@" "] : @"";
            }
            if (text.length) [s acceptCaption:full session:sid];
        });
    });
}
- (void)endPolish {
    [self.polish cancel];
    self.hud.bubble.resumePreview = nil;
    self.polish = nil;
}
- (void)refreshRecordingPolish {
    [self endPolish];
    __weak VocoNative *ws=self;
    NSUInteger sid=self.sessionId;
    if (!vocoLocalOnly && !self.plan.verbatim && self.plan.scene!=3 && vocoLivePolish && !self.annotationSession && !self.collectSession && !self.pendingSelection.length &&
        !self.plan.translating && !self.plan.literal && !IsSecureEventInputEnabled() &&
        !voco_is_protected_ax((__bridge AXUIElementRef)self.sourceField)) {
        self.polish = [VocoLivePolish new];
        self.hud.bubble.resumePreview = self.polish.refresh = ^{
            VocoNative *s = ws;
            if (s.sessionId==sid && s.capturing && !s.finishing && !s.hud.bubble.reviewing) [s showRecordingStatus];
        };
    }
}
- (void)selectRecordingScene:(NSMenuItem *)item {
    if (!self.capturing || self.finishing || self.sessionId!=[item.representedObject unsignedIntegerValue] ||
        !self.lastFrontBundleId.length || item.tag<0 || item.tag>3 || self.plan.scene==item.tag) return;
    voco_context_clear();
    self.hud.bubble.scene=self.plan.scene=item.tag;
    self.hud.bubble.needsDisplay=YES;
    voco_push_event(VOCO_EV_SCENE,self.lastFrontBundleId.UTF8String,self.recordingAppName.UTF8String,(int32_t)item.tag);
    [self refreshRecordingPolish];
    [self showRecordingStatus];
}
- (NSMenu *)recordingSceneChoices {
    NSMenu *menu=[NSMenu new];
    NSMenuItem *title=[menu addItemWithTitle:[NSString stringWithFormat:@"%@ · 记住这次选择",self.recordingAppName] action:nil keyEquivalent:@""];
    title.enabled=NO;
    title.tag=-1;
    NSArray *labels=@[@"自动判断",@"聊天　短句省略句号",@"文档　保留句末标点",@"代码　跳过自动精校"];
    for (NSInteger i=0;i<4;i++) {
        NSMenuItem *item=[menu addItemWithTitle:labels[i] action:@selector(selectRecordingScene:) keyEquivalent:@""];
        item.target=self;
        item.tag=i;
        item.image=voco_scene_icon(i);
        item.representedObject=@(self.sessionId);
        if (i==self.plan.scene) item.state=NSControlStateValueOn;
    }
    return menu;
}
- (void)openRecordingScenes {
    if (!self.capturing || self.finishing || self.recordingMenu || !self.hud.bubble.pickScene) return;
    NSMenu *menu=[self recordingSceneChoices];
    self.recordingMenu=menu;
    NSRect button=self.hud.bubble.sceneRect;
    [menu popUpMenuPositioningItem:nil atLocation:NSMakePoint(NSMinX(button),NSMinY(button)) inView:self.hud.bubble];
    self.recordingMenu=nil;
}
- (void)showRecordingStatus {
    NSString *title;
    NSColor *accent = voco_emphasis();
    if (self.annotationSession) {
        title = @"语音标注 · 再按定位";
    } else if (self.plan.translating) {
        title=[NSString stringWithFormat:@"译为 %@ ▾ · 再按结束",self.plan.target];
    } else if (self.collectSession) {
        title = self.locked ? @"连续收纳 · 再按一次收下" : @"松开收进右侧";
    } else if (self.pendingSelection.length) {
        title = @"已选中 · 说出改写要求";
    } else {
        title = self.locked ? @"再按结束 · Esc 取消" : @"按住说话 · 松开结束";
        accent = nil;
    }
    NSString *caption = self.liveText.length && (!self.appleFinished || !self.previewCaption.length)
        ? self.liveText : self.previewCaption;
    if (self.captionStream.text.length) caption=self.captionStream.text;
    if (!accent && caption.length && vocoLivePreview) title = self.locked ? @"听写中 · 再按结束" : @"听写中 · 松开结束";
    if (accent) { [self endPolish]; self.hud.bubble.pickScene=nil; }
    if (self.polish && caption.length) {
        caption = [self.polish display:caption];
        if (self.hud.bubble.reviewing) return;
        if (self.polish.unavailable) title = @"听写中 · AI 暂不可用";
        else if (self.polish.ticket || self.polish.edited.length)
            title = self.locked ? @"AI 润色 · 再按结束" : @"AI 润色 · 松开结束";
    }
    // 润色仍核对识别原文，避免提前把本机纠错词送入润色请求。
    caption=[self displayDictation:caption];
    if (self.remainingSeconds>0) title=[NSString stringWithFormat:@"%d 秒后自动结束",self.remainingSeconds];
    if (self.inputHealth.length) title = self.inputHealth;
    [self.hud showMode:VocoBubbleRecord title:title body:caption accent:accent];
    if (self.plan.translating) [self showLanguage];
}

// ==== 初始化本句。先确定触发方式和去向，再读取选区或启动麦克风 ====
- (void)prepareCaptureWithTrigger:(int32_t)trigger btn:(uint32_t)btn locked:(BOOL)locked {
    self.sessionId += 1;
    self.capturing = YES;
    self.activeTrigger = trigger;
    [self startOutputSession];
    self.pendingReadyText = nil;
    [VocoShelfPanel.shared setReceiving:!self.collectSession && !self.annotationSession];
    self.finishing = NO;
    self.ready = NO;
    self.readyClickDown = NO;
    self.readyClickDragged = NO;
    self.readyOverEditable = NO;
    self.readyProbing = NO;
    self.readyClickSeq += 1;
    self.readyProbeSeq += 1;
    self.locked = locked;
    self.activeBtn = btn;
    self.holdMissCount = 0;
    self.captureStart = CACurrentMediaTime();
    self.lastFrame = self.lastNonzero = 0;
    self.nextCheckpoint = self.captureStart+30;
    self.remainingSeconds=0;
    self.inputHealth = @"正在连接麦克风…";
    self.paletteStart=paletteSelected ? paletteClock() : 0;
    self.lastVoiceAt = self.captureStart;
    self.liveText = @"";
    self.committedLiveText = @"";
    self.segmentLiveText = @"";
    self.pendingSelection = nil;
    self.heardSignal = NO;
    self.previewCaption = nil;
    voco_context_clear();
    self.captionStream = vocoLivePreview ? [VocoCaptionStream new] : nil;
    self.captionPending = NO;
    self.nextCaption = self.captureStart + 0.85;
    self.captionOffset = 0;
    self.captionPrefix = nil;
    [self.hud resetRecording];
    self.hud.nextVisibilityCheck = 0;
    // 普通听写先给出视觉反馈。焦点查询和音频设备启动均可能阻塞主线程。
    if (trigger < VocoTriggerAnnotation) {
        [self showRecordingStatus];
        [self.hud.panel displayIfNeeded];
    }
}

// ---- Capture & Recognition ----
- (void)beginCaptureWithTrigger:(int32_t)trigger btn:(uint32_t)btn locked:(BOOL)locked allowCopy:(BOOL)allowCopy {
    if (self.finishing || self.capturing || voco_input_paused()) return;
    if (!voco_has_mic_permission()) {
        [self.hud toast:@"请在设置中允许麦克风权限"];
        return;
    }
    NSRunningApplication *frontApp = NSWorkspace.sharedWorkspace.frontmostApplication;
    NSString *bid = frontApp.processIdentifier != getpid() ? (frontApp.bundleIdentifier ?: @"") : @"";
    VocoOutputPlan *plan=voco_output_plan(self.voiceAnnotationActive ? nil : bid,trigger==VocoTriggerTranslate);
    if (vocoLocalOnly) {
        if (trigger==VocoTriggerTranslate) { [self.hud toast:@"仅本机处理，未翻译"]; return; }
        plan.backend=0;
        plan.asr=@{@"provider":@"local",@"model":@"sensevoice-builtin"};
        plan.target=plan.style=nil;
    }
    BOOL useSV=plan.backend==0 && voco_sv_available();
    BOOL local=[plan.asr[@"provider"] isEqual:@"local"] && plan.backend!=1;
    if (local && plan.backend==0 && !useSV) {
        [self.hud toast:@"此应用指定的 SenseVoice 暂不可用，请检查模型和语言"];
        return;
    }
    if (plan.backend != 2 && !useSV) {
        SFSpeechRecognizerAuthorizationStatus auth = SFSpeechRecognizer.authorizationStatus;
        if (auth == SFSpeechRecognizerAuthorizationStatusNotDetermined) {
            [SFSpeechRecognizer requestAuthorization:^(SFSpeechRecognizerAuthorizationStatus status) {
                dispatch_async(dispatch_get_main_queue(), ^{
                    [self.hud toast:status == SFSpeechRecognizerAuthorizationStatusAuthorized
                        ? @"已允许语音识别，请重新听写" : @"请在系统设置中允许语音识别"];
                });
            }];
            return;
        }
        if (auth != SFSpeechRecognizerAuthorizationStatusAuthorized) {
            [self.hud toast:@"请在系统设置中允许 Voco 使用语音识别"];
            return;
        }
    }
    [self prepareCaptureWithTrigger:trigger btn:btn locked:locked];
    NSUInteger sid = self.sessionId;
    self.lastFrontBundleId = bid;
    self.recordingAppName=frontApp.localizedName ?: bid;
    self.plan=plan;
    voco_mute_output_if_needed(self);
    voco_haptic(NSHapticFeedbackPatternGeneric);

    [self updateMenuIcon];

    if (!self.collectSession && !self.annotationSession && voco_has_ax_permission()) {
        NSRunningApplication *front = [NSWorkspace sharedWorkspace].frontmostApplication;
        if (front && front.processIdentifier != getpid()) {
            voco_prepare_web_ax(front.processIdentifier);
            self.sourcePID = front.processIdentifier;
            AXUIElementRef field = voco_focused_ax(self.sourcePID);
            if (field) {
                self.sourceField = CFBridgingRelease(field);
                self.sourceWindow = CFBridgingRelease(voco_ax_element_attr(field,CFSTR("AXWindow")));
            }
            if (voco_terminal_surface(front.bundleIdentifier,field) && !self.sourceWindow)
                self.sourceWindow=voco_focused_window(self.sourcePID);
            BOOL inspect = !vocoLocalOnly && trigger < VocoTriggerTranslate && !voco_is_protected_ax(field);
            self.protectedTermSource = !inspect;
            NSString *selection = inspect && field ? voco_ax_string_attr(field, kAXSelectedTextAttribute) : nil;
            NSString *sel = [selection stringByTrimmingCharactersInSet:NSCharacterSet.whitespaceAndNewlineCharacterSet];
            if (sel.length > 0 && sel.length <= 8000) {
                self.pendingSelection = sel;
                voco_diag([NSString stringWithFormat:@"beginCapture axSelLen=%lu trigger=%d", (unsigned long)sel.length, trigger]);
            } else if (inspect && allowCopy && !selection.length && !voco_is_wechat(front)) {
                CFRange range;
                CFIndex count;
                BOOL known = field && voco_read_caret(field,&range,&count);
                if (known ? range.length > 0 && range.length <= 8000 : !selection) {
                    __weak VocoNative *ws = self;
                    [self probeSelectionByCopyForSession:sid completion:^(NSString * _Nullable raw) {
                        VocoNative *s = ws;
                        if (!s || s.sessionId != sid || !s.capturing || s.finishing || s.collectSession || raw.length == 0) return;
                        s.pendingSelection = raw;
                        voco_diag([NSString stringWithFormat:@"beginCapture copySelLen=%lu trigger=%d", (unsigned long)raw.length, trigger]);
                        [s showRecordingStatus];
                    }];
                }
            }
        }
    }

    if (trigger >= VocoTriggerAnnotation || self.pendingSelection.length) [self showRecordingStatus];

    // Start AVAudioEngine + SFSpeechRecognizer
    AVAudioEngine *engine = [AVAudioEngine new];
    AVAudioInputNode *input = engine.inputNode;
    AudioDeviceID requested = 0;
    if (vocoMicUID.length) {
        requested = [voco_find_mic(voco_microphones(),vocoMicUID)[@"id"] unsignedIntValue];
        if (!voco_bind_mic(input,requested)) {
            [self cancelSessionWithToast:@"所选麦克风不可用，请在菜单栏重新选择"];
            return;
        }
    }
    AVAudioFormat *inFmt = [input outputFormatForBus:0];
    if (inFmt.sampleRate <= 0 || inFmt.channelCount == 0) {
        [self cancelSessionWithToast:@"未检测到麦克风输入"];
        return;
    }
    NSLocale *loc = [NSLocale localeWithLocaleIdentifier:voco_lang_locale(g_lang_code)];
    self.waitingForApple = NO;
    self.appleFinished = NO;
    self.recognizer = vocoLocalOnly ? nil : [[SFSpeechRecognizer alloc] initWithLocale:loc];
    if (!self.recognizer.isAvailable && plan.backend != 2 && !useSV) {
        [self cancelSessionWithToast:@"Apple 听写暂不可用，请稍后重试"];
        return;
    }
    self.speechReq = self.recognizer.isAvailable && (!local || self.recognizer.supportsOnDeviceRecognition) ? [SFSpeechAudioBufferRecognitionRequest new] : nil;
    // 低四位记录起录路径，高位记录实际调用过的服务。
    self.route = vocoLocalOnly ? 1 : plan.backend==2 ? 3 : useSV ? 2 : 4;
    if (self.speechReq) self.route |= 16;
    self.speechReq.shouldReportPartialResults = YES;
    if (self.recognizer.supportsOnDeviceRecognition) {
        self.speechReq.requiresOnDeviceRecognition = YES;
    }
    __weak VocoNative *ws = self;
    if (self.speechReq) {
        self.speechTask = [self.recognizer recognitionTaskWithRequest:self.speechReq resultHandler:^(SFSpeechRecognitionResult * _Nullable result, NSError * _Nullable error) {
            if (!result && !error) return;
            dispatch_async(dispatch_get_main_queue(), ^{
                VocoNative *s = ws;
                if (!s || s.sessionId != sid) return;
                NSString *txt = [result.bestTranscription.formattedString stringByTrimmingCharactersInSet:[NSCharacterSet whitespaceAndNewlineCharacterSet]];
                if (txt.length > 0) {
                    if (s.segmentLiveText.length >= 6 && txt.length + 4 < s.segmentLiveText.length && ![s.segmentLiveText hasPrefix:txt]) {
                        s.committedLiveText = s.committedLiveText.length > 0
                            ? [NSString stringWithFormat:@"%@ %@", s.committedLiveText, s.segmentLiveText]
                            : s.segmentLiveText;
                    }
                    s.segmentLiveText = txt;
                    if (result.isFinal) {
                        s.committedLiveText = s.committedLiveText.length > 0
                            ? [NSString stringWithFormat:@"%@ %@", s.committedLiveText, txt]
                            : txt;
                        s.segmentLiveText = @"";
                    }
                    NSString *joined = s.committedLiveText.length > 0
                        ? (s.segmentLiveText.length > 0 ? [NSString stringWithFormat:@"%@ %@", s.committedLiveText, s.segmentLiveText] : s.committedLiveText)
                        : s.segmentLiveText;
                    s.previewCaption = nil;
                    s.liveText = joined;
                    if (s.capturing && !s.finishing) {
                        NSArray<SFTranscriptionSegment *> *segments=result.bestTranscription.segments;
                        SFTranscriptionSegment *last=segments.lastObject;
                        [s.captionStream accept:txt start:segments.firstObject.timestamp
                            end:last.duration>0 ? last.timestamp+last.duration : 0];
                        [s showRecordingStatus];
                    }
                }
                if (result.isFinal || error) {
                    if (s.liveText.length) {
                        s.captionOffset = s.captureBuffer.byteCount;
                        s.captionPrefix = [s.liveText stringByAppendingString:@" "];
                    }
                    s.appleFinished = YES;
                    if (s.waitingForApple && s.finishing) [s finalizeTranscript:s.liveText fallback:nil];
                }
            });
        }];
    }

    VocoCaptureBuffer *capture = [[VocoCaptureBuffer alloc] initWithInput:inFmt speech:self.speechReq];
    self.captureBuffer = capture;
    if (!capture || ![self startInput:engine format:inFmt buffer:capture replacement:nil]) {
        [self cancelSessionWithToast:@"麦克风启动失败，请检查输入设备后重试"];
        return;
    }
    self.engine = engine;
    AudioDeviceID actual = voco_active_mic(input);
    if (requested && requested != actual) {
        [self cancelSessionWithToast:@"麦克风已切换，请重新选择"];
        return;
    }
    [self watchInput:actual];
    self.hud.bubble.pickMicrophone = ^{ [ws openRecordingMenu]; };
    if (!self.annotationSession && !self.collectSession && !self.pendingSelection.length &&
        !self.plan.translating && self.lastFrontBundleId.length) {
        self.hud.bubble.scene=self.plan.scene;
        self.hud.bubble.pickScene=^{ [ws openRecordingScenes]; };
        [self.hud.panel invalidateCursorRectsForView:self.hud.bubble];
    }
    [self refreshRecordingPolish];
    [self showRecordingStatus];
    dispatch_after(dispatch_time(DISPATCH_TIME_NOW, 350*NSEC_PER_MSEC),dispatch_get_main_queue(), ^{
        VocoNative *s=ws;
        if (!s || s.sessionId!=sid || !s.capturing || s.finishing) return;
        NSPanel *panel=s.hud.panel;
        voco_diag([NSString stringWithFormat:@"HUD record shown=%d space=%d visible=%d",
            panel.isVisible,panel.isOnActiveSpace,!!(panel.occlusionState & NSWindowOcclusionStateVisible)]);
    });
}

#import "voco_input_switch.h"

- (NSData *)stopCapture {
    [self endPolish];
    [self.recordingMenu cancelTrackingWithoutAnimation];
    [self discardWarmingInput];
    [self unwatchInput];
    self.captionPrefix = nil;
    self.hud.bubble.pickScene = self.hud.bubble.pickMicrophone = nil;
    if (self.engine) voco_diag([NSString stringWithFormat:@"HUD caption system=%d local=%d voice=%d",
        self.liveText.length>0,self.previewCaption.length>0,self.heardSignal]);
    self.previewCaption=nil;
    self.captionStream=nil;
    if (self.engine) {
        [self.engine stop];
        [self.engine.inputNode removeTapOnBus:0];
        self.engine = nil;
    }
    NSData *pcm = [self.captureBuffer close];
    self.captureBuffer = nil;
    self.speechReq = nil;
    return pcm;
}

- (void)finishListening {
    if (!self.capturing || self.finishing) return;
    [self hideLanguage];
    if (self.activeTrigger == 2 && !self.locked && VocoShelfPanel.shared.overTarget) {
        self.collectSession = YES;
        self.pendingSelection = nil;
    }
    [VocoShelfPanel.shared setReceiving:NO];
    self.finishing = YES;
    self.finishStartedAt = CACurrentMediaTime();
    NSUInteger sid = self.sessionId;
    NSData *rawPcm = [self stopCapture];
    voco_restore_output_mute(self);
    voco_play_cue(VocoCueStop);
    [self updateMenuIcon];

    NSData *pcm = voco_trim_silence_pcm16(rawPcm ?: NSData.data);

    if ((rawPcm.length && !voco_has_samples(rawPcm.bytes,rawPcm.length/2)) || (pcm.length < 3200 && self.liveText.length == 0)) {
        [self cancelSessionWithToast:@"未检测到语音"];
        return;
    }
    if (!g_wav_lock) g_wav_lock = [[NSLock alloc] init];
    [g_wav_lock lock];
    g_last_wav = voco_make_wav(pcm);
    [g_wav_lock unlock];
    if (!self.annotationSession && !self.collectSession && !self.pendingSelection.length)
        self.audioKey = voco_stage_recording(g_last_wav);
    else voco_clear_checkpoint();

    [self showProcessing:self.collectSession ? @"收纳中…" : @"识别中…"];
    [self armRecognitionTimeout:sid];

    // Mode 2 delegates to Blood (Cloud ASR or external local CrispASR/Whisper)
    if (self.plan.backend == 2 && pcm.length >= 3200) {
        voco_push_event(VOCO_EV_CLOUD_ASR_REQ, (self.liveText ?: @"").UTF8String, NULL, (int32_t)sid);
        return;
    }

    // Mode 0: Local SenseVoice second pass (chunked for long recordings)
    if (self.plan.backend == 0 && voco_sv_available() && pcm.length >= 3200) {
        __weak VocoNative *ws = self;
        const void *handle = g_sv_handle;
        dispatch_async(g_sv_queue, ^{
            NSString *svText = voco_decode_pcm16_chunked(handle, pcm);
            dispatch_async(dispatch_get_main_queue(), ^{
                VocoNative *s = ws;
                if (!s || s.sessionId != sid || !s.finishing) return;
                NSString *chosen = s.liveText ?: @"";
                if (svText.length > 0) {
                    if ([s.plan.asr[@"model"] isEqual:@"sensevoice-builtin"]) chosen=svText;
                    else if ([g_lang_code isEqualToString:@"zh"] || chosen.length == 0) {
                        chosen = (chosen.length >= 14 && svText.length * 2 < chosen.length) ? chosen : svText;
                    }
                }
                [s finalizeTranscript:chosen fallback:nil];
            });
        });
        return;
    }

    // ==== 优先等 Apple 的终稿。超时交付最近一次实时文本 ====
    self.waitingForApple = YES;
    if (self.appleFinished) {
        [self finalizeTranscript:self.liveText fallback:nil];
        return;
    }
    double grace = self.liveText.length ? 0.35 : 2.0;
    dispatch_after(dispatch_time(DISPATCH_TIME_NOW, (int64_t)(grace * NSEC_PER_SEC)), dispatch_get_main_queue(), ^{
        if (self.sessionId == sid && self.finishing && !self.recognized) {
            [self finalizeTranscript:self.liveText fallback:nil];
        }
    });
}

- (void)armRecognitionTimeout:(NSUInteger)sid {
    dispatch_after(dispatch_time(DISPATCH_TIME_NOW, 45*NSEC_PER_SEC),dispatch_get_main_queue(), ^{
        if (self.sessionId == sid && self.finishing && !self.recognized)
            [self finalizeTranscript:self.liveText fallback:@"识别超时"];
    });
}
- (void)retryLastAudio {
    NSString *key = nil;
    for (NSString *candidate in g_recordings) {
        if (g_recordings[candidate] == g_last_wav) { key = candidate; break; }
    }
    [self retryRecording:key];
}
- (void)retryRecording:(NSString *)key {
    if (self.capturing || self.finishing) return;
    if (key && !g_recordings[key]) return;
    if (key) {
        if (!g_wav_lock) g_wav_lock = [NSLock new];
        [g_wav_lock lock];
        g_last_wav = g_recordings[key];
        [g_wav_lock unlock];
    }
    NSData *wav = nil;
    if (g_wav_lock) {
        [g_wav_lock lock];
        wav = g_last_wav;
        [g_wav_lock unlock];
    }
    if (!wav || wav.length < 44 + 3200) {
        [self.hud toast:@"没有可重试的录音"];
        return;
    }
    NSData *pcm = [wav subdataWithRange:NSMakeRange(44, wav.length - 44)];
    if (self.ready) [self takeReadyText];
    self.activeTrigger = 2;
    self.sessionId += 1;
    NSUInteger sid = self.sessionId;
    self.finishing = YES;
    [self startOutputSession];
    self.retrying = YES;
    self.route = vocoLocalOnly ? 1 : g_asr_backend_mode==2 ? 3 : 2;
    self.audioKey = key;
    self.lastFrontBundleId = @"";
    self.collectSession = self.annotationSession = NO;
    [self armRecognitionTimeout:sid];
    self.finishStartedAt = CACurrentMediaTime();
    self.liveText = @"";
    self.pendingSelection = nil;
    [self showProcessing:@"重新识别中…"];
    if (g_asr_backend_mode == 2) {
        voco_push_event(VOCO_EV_CLOUD_ASR_REQ, "", NULL, (int32_t)sid);
        return;
    }
    if (voco_use_sensevoice()) {
        __weak VocoNative *ws = self;
        const void *handle = g_sv_handle;
        dispatch_async(g_sv_queue, ^{
            NSString *svText = voco_decode_pcm16_chunked(handle, pcm);
            dispatch_async(dispatch_get_main_queue(), ^{
                VocoNative *s = ws;
                if (!s || s.sessionId != sid || !s.finishing) return;
                [s finalizeTranscript:svText ?: @"" fallback:svText.length ? nil : @"未识别到文字"];
            });
        });
        return;
    }
    [self cancelSessionWithToast:@"当前模式不支持离线重转"];
}

- (void)finalizeTranscript:(NSString *)text fallback:(NSString *)fb {
    if (!self.finishing || self.recognized) return;
    self.recognized = YES;
    self.recognitionHint = fb;
    [self.externalASR cancel];
    self.externalASR = nil;
    [self.cloudTask cancel];
    self.cloudTask = nil;
    NSString *clean = [(text ?: @"") stringByTrimmingCharactersInSet:[NSCharacterSet whitespaceAndNewlineCharacterSet]];
    // 从停录计时，和识别并行。仅极快的自动粘贴需要补足按键时间。
    double remaining = 0.30 - (CACurrentMediaTime() - self.finishStartedAt);
    if (remaining > 0 && clean.length && self.capturing && !self.annotationSession &&
        !self.collectSession && g_output_mode == VOCO_OUTPUT_AUTO) {
        NSUInteger sid = self.sessionId;
        dispatch_after(dispatch_time(DISPATCH_TIME_NOW,(int64_t)(remaining * NSEC_PER_SEC)),dispatch_get_main_queue(), ^{
            if (self.sessionId == sid && self.finishing && self.capturing)
                [self routeTranscript:clean fallback:fb];
        });
        return;
    }
    [self routeTranscript:clean fallback:fb];
}

- (void)routeTranscript:(NSString *)clean fallback:(NSString *)fb {
    if (!clean.length) {
        if (self.audioKey) {
            self.audioKey = nil;
            [self cancelSessionWithToast:@"录音已保留，可在最近输入重试"];
            return;
        }
        [self cancelSessionWithToast:fb ?: (self.pendingSelection.length ? @"请说出改写要求" : @"未识别到文字")];
        return;
    }
    if (self.pendingSelection.length) {
        [self rewriteSelectionWithInstruction:clean];
        return;
    }
    if (!self.annotationSession && !self.plan.translating && !self.retrying) {
        if (self.plan.verbatim && !self.collectSession) {
            self.rawDraft=clean;
            self.plan.literal=YES;
            [self deliverFinalText:clean fallback:fb];
            return;
        }
        NSString *phrase=voco_phrase(clean);
        if (phrase.length) {
            self.rawDraft=clean;
            self.plan.literal=YES;
            [self deliverFinalText:phrase fallback:nil];
            return;
        }
    }
    if (self.annotationSession || (self.collectSession && !self.plan.translating)) {
        self.rawDraft = clean;
        [self deliverFinalText:voco_apply_learned(clean) fallback:fb];
        return;
    }
    [self prepareTranscript:clean];
}

// ==== 先统一词表与本地整理，再交给粘贴和历史。任何阶段超时都能交付 ====
- (void)prepareTranscript:(NSString *)clean {
    NSUInteger sid = self.sessionId;
    self.rawDraft = clean;
    NSString *corrected = voco_match_terms(clean,VOCO_FINAL,self.lastFrontBundleId);
    NSString *text = g_organize && self.plan.scene!=1 && self.plan.scene!=3 ? voco_organize(corrected) : corrected;
    voco_push_event(VOCO_EV_PREPARE,text.UTF8String,self.lastFrontBundleId.UTF8String,(int32_t)sid);
    dispatch_after(dispatch_time(DISPATCH_TIME_NOW, NSEC_PER_SEC),dispatch_get_main_queue(), ^{
        if (self.sessionId == sid && self.finishing && !self.localDraft && self.rawDraft && !self.plan.instruction) {
            if ((self.plan.target.length || self.plan.style.length) && (!self.collectSession || self.plan.translating)) [self requestOutput:text];
            else [self deliverFinalText:text fallback:self.recognitionHint];
        }
    });
}
- (BOOL)matchesTerminal:(NSRunningApplication *)front {
    if (self.retrying || !self.sourcePID || self.sourcePID!=front.processIdentifier ||
        !self.sourceWindow || !voco_terminal_host(front.bundleIdentifier) ||
        ![self.sourceWindow isEqual:voco_focused_window(self.sourcePID)]) return NO;
    id now=CFBridgingRelease(voco_focused_ax(self.sourcePID));
    AXUIElementRef start=(__bridge AXUIElementRef)self.sourceField;
    AXUIElementRef end=(__bridge AXUIElementRef)now;
    if (!voco_terminal_surface(front.bundleIdentifier,start) || !voco_terminal_surface(front.bundleIdentifier,end)) return NO;
    if ([self.sourceField isEqual:now]) return YES;
    // 只允许在同一窗口与缺失的焦点元素之间切换。不跨输入框或分栏。
    return (!start || [self.sourceField isEqual:self.sourceWindow]) && (!end || [now isEqual:self.sourceWindow]);
}

- (BOOL)matchesSource:(NSRunningApplication *)front {
    if (!self.sourcePID || self.sourcePID != front.processIdentifier || !self.sourceField) return NO;
    id field = CFBridgingRelease(voco_focused_ax(self.sourcePID));
    if (!field || !CFEqual((__bridge CFTypeRef)field,(__bridge CFTypeRef)self.sourceField)) return NO;
    if (!self.sourceWindow) return YES;
    id window = CFBridgingRelease(voco_ax_element_attr((__bridge AXUIElementRef)field,CFSTR("AXWindow")));
    return window && CFEqual((__bridge CFTypeRef)window,(__bridge CFTypeRef)self.sourceWindow);
}

- (BOOL)tryAutoPaste:(NSString *)clean learn:(BOOL)learn token:(uint64_t)token {
    NSRunningApplication *front = [NSWorkspace sharedWorkspace].frontmostApplication;
    BOOL automatic = g_output_mode == VOCO_OUTPUT_AUTO && voco_has_ax_permission() && front && front.processIdentifier != getpid();
    BOOL terminal = automatic && [self matchesTerminal:front];
    BOOL terminalSource = voco_terminal_surface(front.bundleIdentifier,(__bridge AXUIElementRef)self.sourceField);
    BOOL canAuto = automatic && (terminal || ((!terminalSource || !self.sourceWindow) && [self matchesSource:front])) && !voco_is_protected_focused(front.processIdentifier);
    BOOL editableNow = canAuto && (terminal || voco_is_editable_focused(front, NULL, NULL));
    BOOL nativeOnly=!voco_terminal_host(front.bundleIdentifier) && paletteSelected && self.paletteStart>0 && !self.sourceField &&
        self.sourcePID>0 && front.processIdentifier==self.sourcePID && g_output_mode==VOCO_OUTPUT_AUTO &&
        !self.retrying && !voco_is_protected_focused(self.sourcePID);
    paletteTrace(token,[NSString stringWithFormat:@"route=dictation auto=%d ax_eligible=%d editable=%d source_field=%d same_pid=%d selected=%d started=%d native_only=%d retry=%d",
        g_output_mode==VOCO_OUTPUT_AUTO,canAuto,editableNow,self.sourceField!=nil,
        front.processIdentifier==self.sourcePID,paletteSelected,self.paletteStart>0,nativeOnly,self.retrying]);
    return (nativeOnly || (canAuto && editableNow)) &&
        voco_paste_at_target(clean,self.sourcePID,learn,terminal ? self.sourceWindow : nil,self.paletteStart,NULL,nativeOnly,token);
}

- (void)deliverFinalText:(NSString *)text fallback:(NSString *)fb {
    NSString *clean = [(text ?: @"") stringByTrimmingCharactersInSet:[NSCharacterSet whitespaceAndNewlineCharacterSet]];
    if (self.plan.literal) clean=text;
    else if (self.plan.chat && voco_chat_period(clean.UTF8String))
        clean=[[clean substringToIndex:clean.length-1] stringByTrimmingCharactersInSet:NSCharacterSet.whitespaceCharacterSet];
    BOOL learn = !self.pendingSelection.length && !self.plan.instruction && !self.plan.literal;
    self.plan=nil;
    [self hideLanguage];
    NSString *raw = self.rawDraft ?: clean;
    // 持久化时等 Blood 确认历史已写入，再删除源录音。
    [self confirmAudioWithText:clean];
    self.audioKey = self.rawDraft = self.localDraft = nil;
    BOOL pin = self.collectSession;
    BOOL annotation = self.annotationSession;
    self.annotationSession = NO;
    self.collectSession = NO;
    [VocoShelfPanel.shared setReceiving:NO];
    [self.speechTask cancel]; self.speechTask = nil;
    self.speechReq = nil;
    self.capturing = NO;
    self.finishing = NO;
    self.pendingSelection = nil;
    [self updateMenuIcon];

    if (clean.length == 0) {
        if (annotation) [VocoAnnotationBoard.shared cancel];
        [self.hud toast:fb ?: @"未识别到文字"];
        return;
    }
    int32_t elapsedMs = self.finishStartedAt > 0
        ? (int32_t)MAX(0, MIN(60000, llround((CACurrentMediaTime() - self.finishStartedAt) * 1000.0)))
        : 0;
    if (pin) {
        self.ready = NO;
        self.pendingReadyText = nil;
        [self sendToShelf:clean elapsed:elapsedMs];
        return;
    }
    NSString *original = [raw isEqual:clean] ? @"" : raw;
    void (^record)(void) = ^{
        voco_push_event(VOCO_EV_TRANSCRIPT, clean.UTF8String, original.UTF8String, elapsedMs | (self.route<<16));
    };

    if (annotation) {
        self.ready = NO;
        self.pendingReadyText = nil;
        [self.hud hide];
        [VocoAnnotationBoard.shared acceptText:clean onPlacement:record];
        return;
    }
    record();
    uint64_t token=clock_gettime_nsec_np(CLOCK_UPTIME_RAW);
    if ([self tryAutoPaste:clean learn:learn token:token]) {
        voco_haptic(NSHapticFeedbackPatternLevelChange);
        if (fb.length > 0) [self.hud toast:fb]; else [self.hud hide];
    } else {
        paletteTrace(token,@"route=follow_cursor");
        voco_diag(@"deliver follow-cursor");
        self.ready = YES;
        [VocoShelfPanel.shared setReceiving:YES];
        self.pendingReadyText = clean;
        self.readyLearns = learn;
        self.readyClickDown = NO;
        self.readyClickDragged = NO;
        self.readyOverEditable = NO;
        self.readyClickSeq += 1;
        self.readyProbeSeq += 1;
        [self.hud showMode:VocoBubbleReady title:@"" body:clean accent:nil];
        [self scheduleReadyHoverProbe];
        if (fb.length > 0) {
            dispatch_after(dispatch_time(DISPATCH_TIME_NOW, (int64_t)(0.1 * NSEC_PER_SEC)), dispatch_get_main_queue(), ^{
                if (self.ready) [self.hud showMode:VocoBubbleReady title:fb body:clean accent:nil];
            });
        }
    }
}

- (void)cancelSessionWithToast:(NSString *)msg {
    [self hideLanguage];
    self.plan=nil; self.translationSpan=nil; self.translationArmed=NO;
    voco_clear_checkpoint();
    if (!self.retrying) voco_drop_recording(self.audioKey);
    self.audioKey = self.rawDraft = self.localDraft = nil;
    [self.externalASR cancel];
    self.externalASR = nil;
    [self.cloudTask cancel];
    self.cloudTask = nil;
    self.sessionId += 1;
    voco_cancel_active_ai();
    [self disarmHold];
    [self.hotkeyTimer invalidate]; self.hotkeyTimer = nil;
    self.hotkeyDown = NO;
    [self resetAnnotationTap];
    [self stopCapture];
    [self.speechTask cancel]; self.speechTask = nil;
    voco_restore_output_mute(self);
    self.capturing = NO; self.finishing = NO; self.ready = NO;
    self.collectSession = NO;
    self.annotationSession = NO;
    [VocoAnnotationBoard.shared cancel];
    [VocoShelfPanel.shared setReceiving:NO];
    self.readyClickDown = NO; self.readyClickDragged = NO; self.readyOverEditable = NO; self.readyProbing = NO;
    self.readyClickSeq += 1; self.readyProbeSeq += 1;
    self.holdMissCount = 0; self.committedLiveText = @""; self.segmentLiveText = @"";
    self.comboActive = NO;
    self.pendingReadyText = nil; self.pendingSelection = nil;
    [self updateMenuIcon];
    if (msg.length > 0) {
        voco_play_cue(VocoCueCancel);
        [self.hud toast:msg];
    } else {
        [self.hud hide];
    }
}

@end

// ---------------------------------------------------------------------------
// Close-to-Hide Window Swizzle
// ---------------------------------------------------------------------------
static NSWindow *voco_find_main_window(void) {
    // 更新对话框也能成为主窗口。首轮绑定后只使用设置窗口。
    if (g_settings_window_number > 0) {
        NSWindow *settings = [NSApp windowWithWindowNumber:g_settings_window_number];
        if (settings) return settings;
    }
    for (NSWindow *w in [NSApp windows]) {
        if ([w isKindOfClass:[NSPanel class]]) continue;
        if (w.canBecomeKeyWindow) return w;
    }
    return nil;
}

// 只跟随设置窗口的开关。切到其他应用或操作浮窗时保留原模式。
static void voco_set_settings_open(BOOL open) {
    NSApplicationActivationPolicy policy = open ? NSApplicationActivationPolicyRegular
                                               : NSApplicationActivationPolicyAccessory;
    if (NSApp.activationPolicy != policy) [NSApp setActivationPolicy:policy];
}

static void voco_hide_settings(NSWindow *window) {
    [window orderOut:nil];
    voco_set_settings_open(NO);
}

static BOOL (*g_orig_should_close)(id, SEL, NSWindow *) = NULL;
static BOOL voco_swizzled_should_close(id self, SEL _cmd, NSWindow *sender) {
    if (g_quitting || sender.windowNumber != g_settings_window_number) {
        if (g_orig_should_close) return g_orig_should_close(self, _cmd, sender);
        return YES;
    }
    voco_hide_settings(sender);
    return NO;
}

static void voco_configure_main_window(void) {
    NSWindow *w = voco_find_main_window();
    if (!w) return;
    [[w standardWindowButton:NSWindowCloseButton] setHidden:YES];
    [[w standardWindowButton:NSWindowMiniaturizeButton] setHidden:YES];
    [[w standardWindowButton:NSWindowZoomButton] setHidden:YES];
    g_settings_window_number = w.windowNumber;
    // Blood 在同一视图里绘制所有输入框。标题栏以外的拖动留给视图选字。
    w.movableByWindowBackground = NO;
    w.appearance = [NSAppearance appearanceNamed:g_dark_theme ? NSAppearanceNameDarkAqua : NSAppearanceNameAqua];
    [w invalidateShadow];
}

void voco_install_close_to_hide(void) {
    dispatch_async(dispatch_get_main_queue(), ^{
        voco_configure_main_window();
        if (g_close_hook_installed) return;
        NSWindow *w = voco_find_main_window();
        // 后台启动时窗口已创建，但尚未显示。
        voco_set_settings_open(w.isVisible || w.isMiniaturized);
        if (!w || !w.delegate) return;
        Class cls = [w.delegate class];
        Method m = class_getInstanceMethod(cls, @selector(windowShouldClose:));
        if (m) {
            g_orig_should_close = (BOOL (*)(id, SEL, NSWindow *))method_getImplementation(m);
            method_setImplementation(m, (IMP)voco_swizzled_should_close);
            g_close_hook_installed = YES;
        }
    });
}

// ---------------------------------------------------------------------------
// Exported C ABI
// ---------------------------------------------------------------------------
void voco_preview_http(int32_t ticket, const char *url, const char *headers, const char *body) {
    VocoNative *s = g_native;
    if (!s.capturing || s.finishing || !vocoLivePolish || IsSecureEventInputEnabled()) return;
    if (vocoLocalOnly) return;
    if (url && *url) s.route |= 32;
    [s.polish start:ticket url:@(url ?: "") headers:@(headers ?: "") body:@(body ?: "")];
}

void voco_sync_input(const char *uid, const char *name, int32_t preview) {
    vocoMicUID = @(uid ?: "") ?: @"";
    vocoMicName = @(name ?: "") ?: @"";
    BOOL changed = vocoLivePreview != (preview != 0);
    vocoLivePolish = preview==2;
    if (!vocoLivePolish && g_native.polish) {
        [g_native endPolish];
        if (!changed && g_native.capturing && !g_native.finishing) [g_native showRecordingStatus];
    }
    vocoLivePreview = preview != 0;
    if (changed && g_native.capturing && !g_native.finishing) {
        voco_context_clear();
        g_native.previewCaption = nil;
        g_native.captionStream = vocoLivePreview ? [VocoCaptionStream new] : nil;
        g_native.captionOffset = g_native.captureBuffer.byteCount;
        g_native.captionPrefix = nil;
        [g_native showRecordingStatus];
    }
}

int32_t voco_mac_ping(void) { return 42; }
int32_t voco_apple_silicon(void) {
#if defined(__arm64__) || defined(__aarch64__)
    return 1;
#else
    return 0;
#endif
}

void voco_init_runtime(uint64_t ui_host) {
    g_ui_host = ui_host;
    dispatch_async(dispatch_get_main_queue(), ^{
        if (!g_native) {
            g_native = [[VocoNative alloc] init];
            voco_configure_main_window();
            VocoUpdates *updates = [VocoUpdates new];
            if (!voco_preserve_neu(voco_neu_embedded(),voco_neu_saved())) {
                voco_push_event(VOCO_EV_UPDATER, "未能保留 NeuTTS，请检查磁盘和签名后重启", NULL, 7);
            } else if ([updates start]) {
                vocoUpdates = updates;
                updates.notify = ^(NSString *text, int32_t bits) {
                    voco_push_event(VOCO_EV_UPDATER, text.UTF8String, NULL, bits);
                };
                [updates refresh];
            } else {
                voco_push_event(VOCO_EV_UPDATER, "在线更新不可用", NULL, 5);
            }
        }
        voco_install_close_to_hide();
        dispatch_after(dispatch_time(DISPATCH_TIME_NOW, (int64_t)(0.15 * NSEC_PER_SEC)), dispatch_get_main_queue(), ^{
            voco_configure_main_window();
            voco_wake_ui();
        });
    });
}

void voco_shutdown_runtime(void) {
    g_ui_host = 0;
    vocoUpdates = nil;
    if (g_native) {
        [g_native teardown];
        g_native = nil;
    }
}

void voco_update_action(int32_t action) {
    dispatch_async(dispatch_get_main_queue(), ^{
        if (action == 0) [vocoUpdates check:nil];
        else if (action == 1) [vocoUpdates toggle:nil];
    });
}
void voco_request_quit(void) { g_quitting = YES; }
int32_t voco_should_quit(void) { return g_quitting ? 1 : 0; }

void voco_show_main_window(void) {
    dispatch_async(dispatch_get_main_queue(), ^{
        NSWindow *w = voco_find_main_window();
        if (w) {
            voco_set_settings_open(YES);
            voco_configure_main_window();
            // 后台启动后首次打开设置时，同步恢复宿主的重绘。
            uint64_t host = g_ui_host;
            if (host && blood_ui_set_visible(host, 1)) return;
            [w makeKeyAndOrderFront:nil];
            [w orderFrontRegardless];
            [NSApp activateIgnoringOtherApps:YES];
        }
    });
}

void voco_hide_main_window(void) {
    dispatch_async(dispatch_get_main_queue(), ^{
        NSWindow *w = voco_find_main_window();
        if (w) voco_hide_settings(w);
    });
}

void voco_set_window_theme(int32_t is_dark) {
    g_dark_theme = (is_dark != 0);
    dispatch_async(dispatch_get_main_queue(), ^{
        voco_configure_main_window();
        VocoAnnotationBoard.shared.dark = g_dark_theme;
        [VocoShelfPanel.shared configureCollect:g_collect dark:g_dark_theme];
        if (g_native && g_native.hud && g_native.hud.bubble) {
            g_native.hud.bubble.needsDisplay = YES;
            VocoReader *reader=g_native.reader;
            reader.controls.appearance=[NSAppearance appearanceNamed:g_dark_theme ? NSAppearanceNameDarkAqua : NSAppearanceNameAqua];
            reader.label.textColor=voco_emphasis();
            for (NSButton *button in reader.buttons) button.contentTintColor=voco_emphasis();
        }
    });
}

void voco_sync_config(
    int32_t enabled,
    const char *lang_code,
    int32_t output_mode,
    int32_t collect,
    int32_t shelf_auto_hide,
    int32_t hotkey_mode,
    int32_t hotkey_single_tap,
    int32_t annotation_hotkey, // 与 hotkey_mode 共用键码
    int32_t clear_hotkey,
    int32_t shot_hotkey,
    int32_t shot_scope,
    int32_t hold_ms,
    int32_t quick_button,
    int32_t haptics_enabled,
    int32_t sound_enabled,
    int32_t sound_style,
    int32_t sound_level,
    int32_t mute_during_record,
    int32_t asr_backend_mode,
    int32_t organize,
    int32_t learn,
    const char *learned_json,
    const char *proxy_url
) {
    voco_set_learning(learn != 0,learned_json);
    VocoAnnotationBoard.shared.onCorrection = ^(NSString *before, NSString *after) {
        voco_learn_edit(before,after);
    };
    g_enabled = (enabled != 0);
    g_output_mode = output_mode;
    g_collect = (collect != 0);
    BOOL changedDictationKey = g_hotkey_mode != hotkey_mode;
    g_hotkey_mode = hotkey_mode;
    BOOL changedAnnotationKey = g_annotation_hotkey != annotation_hotkey;
    if (!g_enabled) {
        g_native.modifierHeld=NO;
        [g_native closePreview];
    }
    if (changedDictationKey || changedAnnotationKey || g_clear_hotkey != clear_hotkey ||
        g_shot_hotkey != shot_hotkey || g_hotkey_single_tap != (hotkey_single_tap != 0) || !g_enabled) {
        [g_native markHotkeyChorded];
        g_native.hotkeyDown = NO;
        g_native.comboActive = NO;
    }
    g_clear_hotkey = clear_hotkey;
    g_shot_hotkey = shot_hotkey;
    VocoAnnotationBoard.shared.shotScope = shot_scope;
    g_annotation_hotkey = annotation_hotkey;
    g_hotkey_single_tap = (hotkey_single_tap != 0);
    g_hold_ms = hold_ms;
    g_quick_button = quick_button;
    g_haptics_enabled = (haptics_enabled != 0);
    voco_set_sounds(sound_enabled != 0, sound_style, sound_level);
    g_mute_during_record = (mute_during_record != 0);
    vocoLocalOnly = asr_backend_mode == 4;
    g_asr_backend_mode = vocoLocalOnly ? 0 : asr_backend_mode;
    g_organize = organize != 0;
    if (lang_code && lang_code[0]) g_lang_code = [NSString stringWithUTF8String:lang_code];
    g_proxy_url = (proxy_url && proxy_url[0]) ? [NSString stringWithUTF8String:proxy_url] : @"";
    dispatch_async(dispatch_get_main_queue(), ^{
        VocoAnnotationBoard.shared.dark = g_dark_theme;
        VocoShelfPanel.shared.autoHide = shelf_auto_hide != 0;
        [VocoShelfPanel.shared configureCollect:g_collect dark:g_dark_theme];
        [g_native updateMenuIcon];
        if ((!g_enabled && (g_native.capturing || g_native.finishing || g_native.ready || VocoAnnotationBoard.shared.pending)) ||
            (changedAnnotationKey && g_native.voiceAnnotationActive && !g_native.finishing) ||
            (changedDictationKey && g_native.capturing && g_native.activeTrigger == 2 && !g_native.finishing)) {
            [g_native cancelSessionWithToast:nil];
        }
    });
}

int32_t voco_lexicon_file(const char *data, char *out, int32_t cap) {
    if (data && *data) {
        NSSavePanel *panel=[NSSavePanel savePanel];
        panel.nameFieldStringValue=@"Voco词库.json";
        if ([panel runModal]!=NSModalResponseOK) return 0;
        if (!voco_save_private(panel.URL.path,[NSData dataWithBytes:data length:strlen(data)])) return -1;
        [NSWorkspace.sharedWorkspace activateFileViewerSelectingURLs:@[panel.URL]];
        return 1;
    }
    NSOpenPanel *panel=[NSOpenPanel openPanel];
    panel.allowsMultipleSelection=NO;
    if ([panel runModal]!=NSModalResponseOK) return 0;
    NSFileHandle *file=[NSFileHandle fileHandleForReadingFromURL:panel.URL error:nil];
    NSData *bytes=[file readDataUpToLength:cap error:nil];
    [file closeFile];
    if (!bytes.length || bytes.length>=(NSUInteger)cap || memchr(bytes.bytes,0,bytes.length)) return -1;
    memcpy(out,bytes.bytes,bytes.length);
    return (int32_t)bytes.length;
}

int32_t voco_save_dictionary(const char *path, const char *json) {
    if (!path || !*path || !json || !*json) return 0;
    return voco_save_private(@(path),[NSData dataWithBytes:json length:strlen(json)]);
}

#import "voco_history_export.h"

void voco_sync_history_json(const char *json_lines) {
    NSData *data = [@(json_lines ?: "") dataUsingEncoding:NSUTF8StringEncoding];
    NSDictionary *history = [NSJSONSerialization JSONObjectWithData:data options:0 error:nil];
    if (![history isKindOfClass:NSDictionary.class] || ![history[@"entries"] isKindOfClass:NSArray.class]) return;
    g_history_items = history[@"entries"];
    if (!g_history_items.count) { [g_native closePreview]; voco_remove_file(kHistoryFile); return; }
    if (!voco_private_write(kHistoryFile,data)) return;
    for (NSString *key in g_waiting_history.allKeys) {
        if ([g_history_items containsObject:g_waiting_history[key]]) voco_drop_recording(key);
    }
}

int32_t voco_term_answer(int32_t ticket, int32_t mask) {
    if (!g_native.capturing || g_native.finishing || vocoLocalOnly || !vocoLivePreview) return 0;
    if (!voco_context_reply(ticket,mask)) return 0;
    if (mask>0 && !g_native.hud.bubble.reviewing) [g_native showRecordingStatus];
    return 1;
}

int32_t voco_agent_text(const char *before, const char *after, char *out, int32_t cap) {
    NSString *value;
    if (*after) {
        NSArray *pair = voco_correction(@(before), @(after));
        value = [pair componentsJoinedByString:@"\t"];
    } else {
        value = voco_apply_learned(@(before));
    }
    NSData *bytes = [value dataUsingEncoding:NSUTF8StringEncoding];
    if (bytes.length > cap) return -1;
    if (bytes.length) memcpy(out, bytes.bytes, bytes.length);
    return (int32_t)bytes.length;
}

int32_t voco_valid_term(const char *word) {
    return word && voco_plausible_term(@(word));
}

void voco_discard_latest(const char *next) {
    g_probe_id++;
    [g_wav_lock lock];
    g_last_wav = nil;
    [g_wav_lock unlock];
}

void voco_clear_audio(void) {
    voco_clear_checkpoint();
    if (g_native.finishing || g_native.capturing) return;
    for (NSString *key in voco_recording_keys()) voco_drop_recording(key);
    voco_discard_latest(NULL);
}

void voco_retry_failed(int32_t index) {
    NSArray *keys = voco_recording_keys();
    if (index >= 0 && index < keys.count) [g_native retryRecording:keys[index]];
}

int32_t voco_session_model(int32_t sid, int32_t translation, char *out, int32_t cap) {
    if (!g_native.finishing || (int32_t)g_native.sessionId!=sid || !out || cap<2) return -1;
    VocoOutputPlan *plan=g_native.plan;
    NSDictionary *model=translation ? (plan.target.length ? plan.translation : nil) : plan.asr;
    if (!model) return 0;
    NSData *data=[NSJSONSerialization dataWithJSONObject:model options:0 error:nil];
    if (!data || data.length>=(NSUInteger)cap) return -1;
    memcpy(out,data.bytes,data.length);
    out[data.length]=0;
    return (int32_t)data.length;
}

int32_t voco_accept_draft(int32_t session_id, const char *text, int32_t flags) {
    VocoNative *s = g_native;
    if (!s.finishing || (int32_t)s.sessionId != session_id || !s.rawDraft || s.localDraft || s.plan.instruction) return 0;
    s.plan.chat = (flags & VOCO_DRAFT_CHAT) && !s.plan.target.length;
    s.localDraft = text && text[0] ? @(text) : s.rawDraft;
    if ((s.plan.target.length || s.plan.style.length) && (!s.collectSession || s.plan.translating)) {
        [s requestOutput:s.localDraft];
        return 0;
    }
    if (!(flags & VOCO_DRAFT_PROOFREAD) || s.collectSession || s.localDraft.length > 3000) {
        [s deliverFinalText:s.localDraft fallback:s.recognitionHint];
        return 0;
    }
    [s showProcessing:@"精校中…"];
    dispatch_after(dispatch_time(DISPATCH_TIME_NOW,4*NSEC_PER_SEC),dispatch_get_main_queue(), ^{
        if (s.finishing && (int32_t)s.sessionId == session_id && s.localDraft) {
            voco_cancel_active_ai();
            [s deliverFinalText:s.localDraft fallback:@"精校超时，已用本地稿"];
        }
    });
    return 1;
}

void voco_complete_ai_for_session(int32_t session_id, const char *text, const char *fallback_err) {
    NSString *t = (text && text[0]) ? [NSString stringWithUTF8String:text] : nil;
    NSString *fb = (fallback_err && fallback_err[0]) ? [NSString stringWithUTF8String:fallback_err] : nil;
    dispatch_async(dispatch_get_main_queue(), ^{
        if (!g_native) return;
        int32_t curSid = (int32_t)g_native.sessionId;
        if (!g_native.finishing || (session_id > 0 && session_id != curSid)) {
            voco_diag([NSString stringWithFormat:@"AI_COMPLETE_STALE reqSid=%d curSid=%d finishing=%d outLen=%lu err=%@",
                       session_id, curSid, g_native.finishing, (unsigned long)t.length, fb ?: @"ok"]);
            return;
        }
        voco_ensure_ai_lock();
        [g_ai_lock lock];
        if (g_ai_active_sid == session_id || session_id == 0) {
            g_ai_http_task = nil;
            g_ai_http_session = nil;
            g_ai_cli_task = nil;
            g_ai_active_sid = 0;
        }
        [g_ai_lock unlock];
        voco_diag([NSString stringWithFormat:@"AI_COMPLETE sid=%d outLen=%lu err=%@", session_id, (unsigned long)t.length, fb ?: @"ok"]);
        if (g_native.plan.instruction) {
            [g_native finishOutput:t error:fb];
        } else if (g_native.localDraft) {
            BOOL use = !fb.length && voco_safe_proofread(g_native.localDraft,t);
            [g_native deliverFinalText:use ? t : g_native.localDraft
                               fallback:use ? g_native.recognitionHint : @"已用本地整理稿"];
        } else if (t.length == 0 && fb.length > 0) {
            [g_native cancelSessionWithToast:fb];
        } else {
            [g_native deliverFinalText:t fallback:fb];
        }
    });
}

void voco_complete_ai(const char *text, const char *fallback_err) {
    voco_complete_ai_for_session(0, text, fallback_err);
}

static NSString *voco_extract_ai_reply(NSInteger status, NSData *data, NSString *proto, NSString **outErr) {
    NSString *jsonErrMsg = nil;
    id parsed = nil;
    if (data.length > 0) {
        parsed = [NSJSONSerialization JSONObjectWithData:data options:0 error:nil];
        if ([parsed isKindOfClass:[NSDictionary class]]) {
            id errObj = parsed[@"error"];
            if ([errObj isKindOfClass:[NSDictionary class]] && [errObj[@"message"] isKindOfClass:[NSString class]]) {
                jsonErrMsg = [(NSString *)errObj[@"message"] stringByTrimmingCharactersInSet:[NSCharacterSet whitespaceAndNewlineCharacterSet]];
            }
        }
    }
    BOOL isAnt = [proto isEqualToString:@"anthropic"];
    if (status == 401 || status == 403) {
        if (outErr) *outErr = isAnt ? @"Claude 密钥无效" : @"密钥无效或无权限";
        return nil;
    }
    if (status == 402) {
        if (outErr) *outErr = @"账户余额不足";
        return nil;
    }
    if (status == 429) {
        if (outErr) *outErr = @"请求过于频繁";
        return nil;
    }
    if (status != 200) {
        if (outErr) {
            if (jsonErrMsg.length > 0) {
                NSString *shortMsg = jsonErrMsg.length > 60 ? [[jsonErrMsg substringToIndex:60] stringByAppendingString:@"…"] : jsonErrMsg;
                *outErr = [NSString stringWithFormat:@"%ld: %@", (long)status, shortMsg];
            } else {
                *outErr = isAnt ? [NSString stringWithFormat:@"Claude 服务不可用 (%ld)", (long)status]
                                : [NSString stringWithFormat:@"服务不可用 (%ld)", (long)status];
            }
        }
        return nil;
    }
    if (![parsed isKindOfClass:[NSDictionary class]]) {
        if (outErr) *outErr = isAnt ? @"无法解析 Claude 返回" : @"无法解析模型返回";
        return nil;
    }
    NSString *text = nil;
    if (isAnt) {
        if ([parsed[@"stop_reason"] isEqual:@"max_tokens"]) {
            if (outErr) *outErr = @"模型输出达到长度限制，请分段重试";
            return nil;
        }
        id content = parsed[@"content"];
        if ([content isKindOfClass:[NSArray class]]) {
            for (id blk in (NSArray *)content) {
                if ([blk isKindOfClass:[NSDictionary class]] && [blk[@"text"] isKindOfClass:[NSString class]]) {
                    text = blk[@"text"];
                    break;
                }
            }
        }
    } else {
        id choices = parsed[@"choices"];
        if ([choices isKindOfClass:[NSArray class]] && [(NSArray *)choices count] > 0) {
            id first = choices[0];
            if ([first isKindOfClass:[NSDictionary class]]) {
                if ([first[@"finish_reason"] isEqual:@"length"]) {
                    if (outErr) *outErr = @"模型输出达到长度限制，请分段重试";
                    return nil;
                }
                id msg = first[@"message"];
                if ([msg isKindOfClass:[NSDictionary class]] && [msg[@"content"] isKindOfClass:[NSString class]]) {
                    text = msg[@"content"];
                }
            }
        }
    }
    NSString *trimmed = [text stringByTrimmingCharactersInSet:[NSCharacterSet whitespaceAndNewlineCharacterSet]];
    if (trimmed.length == 0) {
        if (outErr) *outErr = @"返回内容为空";
        return nil;
    }
    return trimmed;
}

@implementation VocoNoRedirect
- (void)URLSession:(NSURLSession *)session task:(NSURLSessionTask *)task
willPerformHTTPRedirection:(NSHTTPURLResponse *)response
        newRequest:(NSURLRequest *)request
 completionHandler:(void (^)(NSURLRequest * _Nullable))completionHandler {
    (void)session; (void)task; (void)response; (void)request;
    completionHandler(nil);
}
@end

static NSURLSessionConfiguration *voco_ephemeral_config(int32_t timeout_sec) {
    NSURLSessionConfiguration *cfg = [NSURLSessionConfiguration ephemeralSessionConfiguration];
    cfg.URLCache = nil;
    cfg.HTTPCookieStorage = nil;
    cfg.URLCredentialStorage = nil;
    cfg.timeoutIntervalForRequest = timeout_sec > 0 ? timeout_sec : 15;
    cfg.timeoutIntervalForResource = (timeout_sec > 0 ? timeout_sec : 15) + 5;
    if (g_proxy_url.length > 0) {
        NSURL *pu = [NSURL URLWithString:g_proxy_url];
        if (pu.host.length > 0) {
            NSNumber *port = pu.port ?: @7890;
            cfg.connectionProxyDictionary = @{
                @"HTTPEnable": @1, @"HTTPProxy": pu.host, @"HTTPPort": port,
                @"HTTPSEnable": @1, @"HTTPSProxy": pu.host, @"HTTPSPort": port,
            };
        }
    }
    return cfg;
}

static BOOL voco_valid_endpoint(NSURL *url) {
    if (!url.host.length || url.user || url.password) return NO;
    return [url.scheme isEqual:@"https"] || ([url.scheme isEqual:@"http"] &&
        [@[@"localhost",@"127.0.0.1"] containsObject:url.host.lowercaseString]);
}

static NSMutableURLRequest *voco_json_request(NSURL *nsurl, NSString *hdrStr, NSString *bodyStr, int32_t tsec) {
    NSMutableURLRequest *req = [NSMutableURLRequest requestWithURL:nsurl];
    req.HTTPMethod = bodyStr.length ? @"POST" : @"GET";
    req.timeoutInterval = tsec;
    if (hdrStr.length > 0) {
        for (NSString *line in [hdrStr componentsSeparatedByString:@"\n"]) {
            NSRange colon = [line rangeOfString:@":"];
            if (colon.location == NSNotFound) continue;
            NSString *k = [[line substringToIndex:colon.location] stringByTrimmingCharactersInSet:[NSCharacterSet whitespaceCharacterSet]];
            NSString *v = [[line substringFromIndex:colon.location + 1] stringByTrimmingCharactersInSet:[NSCharacterSet whitespaceCharacterSet]];
            if (k.length > 0) [req setValue:v forHTTPHeaderField:k];
        }
    }
    if (bodyStr.length > 0) {
        req.HTTPBody = [bodyStr dataUsingEncoding:NSUTF8StringEncoding];
    }
    return req;
}

void voco_ai_http_async(
    int32_t session_id,
    const char *url,
    const char *headers_nl,
    const char *body,
    const char *proto,
    const char *fallback_text,
    int32_t timeout_sec
) {
    if (!g_native.finishing || (int32_t)g_native.sessionId != session_id) return;
    if (vocoLocalOnly) return;
    g_native.route |= 32;
    NSString *urlStr = url ? [NSString stringWithUTF8String:url] : @"";
    NSString *hdrStr = headers_nl ? [NSString stringWithUTF8String:headers_nl] : @"";
    NSString *bodyStr = body ? [NSString stringWithUTF8String:body] : @"";
    NSString *protoStr = proto ? [NSString stringWithUTF8String:proto] : @"openai";
    NSString *fbStr = fallback_text ? [NSString stringWithUTF8String:fallback_text] : @"";
    int32_t tsec = timeout_sec > 0 ? timeout_sec : 20;

    NSURL *nsurl = [NSURL URLWithString:urlStr];
    if (!voco_valid_endpoint(nsurl)) {
        voco_complete_ai_for_session(session_id, fbStr.UTF8String, "接口地址无效");
        return;
    }
    NSMutableURLRequest *req = voco_json_request(nsurl,hdrStr,bodyStr,tsec);
    voco_cancel_active_ai();
    NSURLSession *session = [NSURLSession sessionWithConfiguration:voco_ephemeral_config(tsec)
                                                          delegate:[[VocoNoRedirect alloc] init]
                                                     delegateQueue:nil];
    NSURLSessionDataTask *task = [session dataTaskWithRequest:req completionHandler:^(NSData * _Nullable d, NSURLResponse * _Nullable r, NSError * _Nullable e) {
        NSInteger status = [r isKindOfClass:[NSHTTPURLResponse class]] ? ((NSHTTPURLResponse *)r).statusCode : 0;
        [session finishTasksAndInvalidate];
        if (e && e.code == NSURLErrorCancelled) {
            voco_diag([NSString stringWithFormat:@"AI_HTTP_CANCELLED sid=%d", session_id]);
            return;
        }
        voco_ensure_ai_lock();
        [g_ai_lock lock];
        if (g_ai_active_sid == session_id) {
            g_ai_http_task = nil;
            g_ai_http_session = nil;
            g_ai_active_sid = 0;
        }
        [g_ai_lock unlock];
        if (e) {
            NSString *msg = (e.code == NSURLErrorTimedOut) ? @"AI 请求超时" : (e.localizedDescription ?: @"网络请求失败");
            voco_diag([NSString stringWithFormat:@"AI_HTTP_ERR sid=%d code=%ld err=%@", session_id, (long)e.code, msg]);
            voco_complete_ai_for_session(session_id, fbStr.UTF8String, msg.UTF8String);
            return;
        }
        NSString *parseErr = nil;
        NSString *reply = voco_extract_ai_reply(status, d, protoStr, &parseErr);
        if (reply.length > 0) {
            voco_complete_ai_for_session(session_id, reply.UTF8String, NULL);
        } else {
            voco_diag([NSString stringWithFormat:@"AI_HTTP_FAIL sid=%d status=%ld err=%@", session_id, (long)status, parseErr ?: @"unknown"]);
            voco_complete_ai_for_session(session_id, fbStr.UTF8String, (parseErr ?: @"请求失败").UTF8String);
        }
    }];
    voco_ensure_ai_lock();
    [g_ai_lock lock];
    g_ai_http_session = session;
    g_ai_http_task = task;
    g_ai_active_sid = session_id;
    [g_ai_lock unlock];
    voco_diag([NSString stringWithFormat:@"AI_HTTP_START sid=%d proto=%@ bodyLen=%lu", session_id, protoStr, (unsigned long)bodyStr.length]);
    [task resume];
}

#include "voco_cli.h"

void voco_complete_cloud_asr(int32_t session_id, const char *text, const char *fallback_err) {
    NSString *t = (text && text[0]) ? [NSString stringWithUTF8String:text] : nil;
    NSString *fb = (fallback_err && fallback_err[0]) ? [NSString stringWithUTF8String:fallback_err] : nil;
    dispatch_async(dispatch_get_main_queue(), ^{
        if (g_native && (int32_t)g_native.sessionId == session_id && g_native.finishing) {
            NSString *chosen = t.length > 0 ? t : g_native.liveText;
            [g_native finalizeTranscript:chosen fallback:fb];
        }
    });
}

int32_t voco_has_last_wav(void) {
    if (!g_wav_lock) return 0;
    [g_wav_lock lock];
    BOOL has = (g_last_wav != nil && g_last_wav.length >= 44 + 3200);
    [g_wav_lock unlock];
    return has ? 1 : 0;
}

void voco_retry_last_audio(void) {
    dispatch_async(dispatch_get_main_queue(), ^{
        if (g_native) [g_native retryLastAudio];
    });
}

int32_t voco_frontmost_bundle_id(char *out_buf, int32_t out_cap) {
    if (!out_buf || out_cap <= 1) return 0;
    out_buf[0] = '\0';
    NSRunningApplication *front = [NSWorkspace sharedWorkspace].frontmostApplication;
    if (!front || front.processIdentifier == getpid()) return 0;
    NSString *bid = front.bundleIdentifier ?: @"";
    if (!bid.length) return 0;
    const char *utf = bid.UTF8String;
    size_t len = MIN(strlen(utf), (size_t)(out_cap - 1));
    memcpy(out_buf, utf, len);
    out_buf[len] = '\0';
    return (int32_t)len;
}

void voco_hud_toast(const char *msg) {
    if (!msg || !msg[0]) return;
    NSString *s = [NSString stringWithUTF8String:msg];
    dispatch_async(dispatch_get_main_queue(), ^{
        if (!g_native.reader.active) [g_native.hud toast:s];
    });
}

int32_t voco_has_mic_permission(void) {
    return [AVCaptureDevice authorizationStatusForMediaType:AVMediaTypeAudio] == AVAuthorizationStatusAuthorized ? 1 : 0;
}

int32_t voco_has_ax_permission(void) {
    return AXIsProcessTrusted() ? 1 : 0;
}

int32_t voco_sensevoice_ready(void) {
    return g_sv_ready ? 1 : 0;
}

void voco_request_mic_permission(void) {
    AVAuthorizationStatus st = [AVCaptureDevice authorizationStatusForMediaType:AVMediaTypeAudio];
    if (st == AVAuthorizationStatusNotDetermined) {
        [AVCaptureDevice requestAccessForMediaType:AVMediaTypeAudio completionHandler:^(BOOL granted) {
            dispatch_async(dispatch_get_main_queue(), ^{
                g_native.lastMic = granted;
                voco_push_event(VOCO_EV_PERMS_CHANGED, NULL, NULL, (granted ? 1 : 0) | (voco_has_ax_permission() ? 2 : 0));
                if (granted) {
                    [SFSpeechRecognizer requestAuthorization:^(SFSpeechRecognizerAuthorizationStatus s) { (void)s; }];
                }
            });
        }];
    } else {
        voco_open_url("x-apple.systempreferences:com.apple.preference.security?Privacy_Microphone");
    }
}

void voco_request_ax_permission(void) {
    NSDictionary *opts = @{(__bridge id)kAXTrustedCheckOptionPrompt: @YES};
    AXIsProcessTrustedWithOptions((__bridge CFDictionaryRef)opts);
    dispatch_after(dispatch_time(DISPATCH_TIME_NOW, (int64_t)(0.35 * NSEC_PER_SEC)), dispatch_get_main_queue(), ^{
        if (!AXIsProcessTrusted()) {
            voco_open_url("x-apple.systempreferences:com.apple.preference.security?Privacy_Accessibility");
        } else if (g_native) {
            g_native.lastAx = YES;
            [g_native ensureTap];
            voco_push_event(VOCO_EV_PERMS_CHANGED, NULL, NULL, (voco_has_mic_permission() ? 1 : 0) | 2);
        }
    });
}

// ---- Keychain ----
static NSDictionary *voco_kc_query(const char *account) {
    return @{
        (__bridge id)kSecClass: (__bridge id)kSecClassGenericPassword,
        (__bridge id)kSecAttrService: kVocoKeychainService,
        (__bridge id)kSecAttrAccount: [NSString stringWithUTF8String:account ?: ""],
    };
}

int32_t voco_keychain_set(const char *account, const char *secret) {
    if (!account || !secret) return 0;
    NSData *data = [[NSString stringWithUTF8String:secret] dataUsingEncoding:NSUTF8StringEncoding];
    NSDictionary *q = voco_kc_query(account);
    OSStatus st = SecItemUpdate((__bridge CFDictionaryRef)q, (__bridge CFDictionaryRef)@{(__bridge id)kSecValueData: data});
    if (st == errSecItemNotFound) {
        NSMutableDictionary *add = [q mutableCopy];
        add[(__bridge id)kSecValueData] = data;
        add[(__bridge id)kSecAttrLabel] = [NSString stringWithFormat:@"Voco · %s", account];
        st = SecItemAdd((__bridge CFDictionaryRef)add, NULL);
    }
    return st == errSecSuccess ? 1 : 0;
}

int32_t voco_keychain_get(const char *account, char *out_buf, int32_t out_cap) {
    if (!account || !out_buf || out_cap <= 1) return 0;
    out_buf[0] = '\0';
    NSMutableDictionary *q = [voco_kc_query(account) mutableCopy];
    q[(__bridge id)kSecReturnData] = @YES;
    q[(__bridge id)kSecMatchLimit] = (__bridge id)kSecMatchLimitOne;
    CFTypeRef result = NULL;
    OSStatus st = SecItemCopyMatching((__bridge CFDictionaryRef)q, &result);
    if (st != errSecSuccess || !result) return 0;
    NSData *data = (__bridge_transfer NSData *)result;
    size_t len = MIN(data.length, (NSUInteger)(out_cap - 1));
    memcpy(out_buf, data.bytes, len);
    out_buf[len] = '\0';
    return (int32_t)len;
}

int32_t voco_keychain_del(const char *account) {
    if (!account) return 0;
    OSStatus st = SecItemDelete((__bridge CFDictionaryRef)voco_kc_query(account));
    return (st == errSecSuccess || st == errSecItemNotFound) ? 1 : 0;
}

int32_t voco_keychain_has(const char *account) {
    if (!account) return 0;
    NSMutableDictionary *q = [voco_kc_query(account) mutableCopy];
    q[(__bridge id)kSecReturnAttributes] = @YES;
    q[(__bridge id)kSecMatchLimit] = (__bridge id)kSecMatchLimitOne;
    CFTypeRef result = NULL;
    OSStatus st = SecItemCopyMatching((__bridge CFDictionaryRef)q, &result);
    if (result) CFRelease(result);
    return st == errSecSuccess ? 1 : 0;
}

// ==== 设置和历史请求。复用协议，独立于当前听写的取消槽 ====
static void voco_ui_reply(int32_t ticket, NSData *data, NSInteger status, NSError *error) {
    NSString *body = nil;
    if (error) status = error.code == NSURLErrorTimedOut ? -1 : 0;
    else if (data.length > 524288) status = -2;
    else if (data.length) {
        body = [[NSString alloc] initWithData:data encoding:NSUTF8StringEncoding];
        if (!body || strlen(body.UTF8String) != data.length) { status = -3; body = nil; }
    }
    voco_push_event(VOCO_EV_UI_HTTP, body.UTF8String, @(status).stringValue.UTF8String, ticket);
}

void voco_ui_http_async(int32_t ticket, const char *url, const char *headers, const char *body, int32_t timeout) {
    NSURL *endpoint = [NSURL URLWithString:@(url ?: "")];
    if (!voco_valid_endpoint(endpoint)) { voco_ui_reply(ticket,nil,-4,nil); return; }
    NSMutableURLRequest *req = voco_json_request(endpoint,@(headers ?: ""),@(body ?: ""),timeout);
    NSURLSession *session = [NSURLSession sessionWithConfiguration:voco_ephemeral_config(timeout)
        delegate:[VocoNoRedirect new] delegateQueue:nil];
    [[session dataTaskWithRequest:req completionHandler:^(NSData *data, NSURLResponse *response, NSError *error) {
        NSInteger status = [response isKindOfClass:NSHTTPURLResponse.class] ? ((NSHTTPURLResponse *)response).statusCode : 0;
        voco_ui_reply(ticket,data,status,error);
    }] resume];
    [session finishTasksAndInvalidate];
}

int32_t voco_clipboard_revision(void) {
    return (int32_t)NSPasteboard.generalPasteboard.changeCount;
}

int32_t voco_copy_result(const char *text, int32_t revision) {
    if (!text || !text[0] || revision != voco_clipboard_revision()) return 0;
    NSPasteboard *pb = NSPasteboard.generalPasteboard;
    [pb clearContents];
    return [pb setString:@(text) forType:NSPasteboardTypeString];
}

void voco_cloud_asr_async(int32_t session_id, const char *url, const char *protocol,
                          const char *api_key, const char *model) {
    if (vocoLocalOnly) return;
    if ((int32_t)g_native.sessionId==session_id) g_native.route |= 64;
    NSString *proto = @(protocol ?: ""), *key = @(api_key ?: ""), *modelName = @(model ?: "");
    NSURL *endpoint = [NSURL URLWithString:@(url ?: "")];
    dispatch_async(dispatch_get_main_queue(), ^{
        if (!g_native.finishing || (int32_t)g_native.sessionId != session_id || g_native.cloudTask) return;
        [g_wav_lock lock];
        NSData *wav = g_last_wav;
        [g_wav_lock unlock];
        // 编码和网络等待均离开事件循环。发送前再次检查取消和超时。
        dispatch_async(dispatch_get_global_queue(QOS_CLASS_USER_INITIATED, 0), ^{
            NSURLRequest *req = voco_asr_request(endpoint, proto, key, modelName, wav);
            dispatch_async(dispatch_get_main_queue(), ^{
                if (!g_native.finishing || (int32_t)g_native.sessionId != session_id || g_native.cloudTask) return;
                if (!req) {
                    [g_native finalizeTranscript:g_native.liveText fallback:@"请检查语音识别设置"];
                    return;
                }
                NSURLSessionConfiguration *cfg = voco_ephemeral_config(15);
                if ([endpoint.host isEqualToString:@"127.0.0.1"]) cfg.connectionProxyDictionary = @{};
                NSURLSession *session = [NSURLSession sessionWithConfiguration:cfg delegate:[VocoNoRedirect new] delegateQueue:nil];
                g_native.cloudTask = [session dataTaskWithRequest:req completionHandler:^(NSData *data, NSURLResponse *resp, NSError *err) {
                    NSString *hint = @"识别服务连接失败";
                    NSString *text = err ? nil : voco_asr_response(proto, (NSHTTPURLResponse *)resp, data, &hint);
                    dispatch_async(dispatch_get_main_queue(), ^{
                        if ((int32_t)g_native.sessionId != session_id || !g_native.finishing || !g_native.cloudTask) return;
                        g_native.cloudTask = nil;
                        [g_native finalizeTranscript:text.length ? text : g_native.liveText fallback:hint];
                    });
                }];
                [g_native.cloudTask resume];
                [session finishTasksAndInvalidate];
            });
        });
    });
}

// ==== 朗读会话。来自全局键的请求必须匹配签发时的编号 ====
int32_t voco_record_read_key(int32_t enabled) {
    if (!enabled) { g_native.readRecordUntil=0; return 0; }
    if (!g_native.tap || !CGEventTapIsEnabled(g_native.tap) || !AXIsProcessTrusted()) return 0;
    [g_native markHotkeyChorded];
    g_native.hotkeyDown=NO;
    g_native.hasLastTap=NO;
    g_native.readRecordUntil=CACurrentMediaTime()+20;
    return 1;
}
void voco_tts_start(int32_t ticket, const char *fallback, const char *options, const char *secret, int32_t preview) {
    NSString *text=@(fallback ?: ""), *key=@(secret ?: "");
    NSDictionary *cfg=voco_voice_json([@(options ?: "") dataUsingEncoding:NSUTF8StringEncoding]);
    dispatch_async(dispatch_get_main_queue(),^{
        VocoReader *r=g_native.reader;
        if (!r || (ticket && ticket!=r.epoch)) return;
        if (g_native.capturing || g_native.finishing || g_native.ready || VocoAnnotationBoard.shared.pending) {
            if (r.active) [r finish:nil]; else voco_push_event(VOCO_EV_TTS_DONE,"请先结束听写",NULL,0);
            return;
        }
        if (!ticket) {
            [r finish:nil]; r.epoch++; r.active=YES;
            [g_native updateMenuIcon];
        }
        if (cfg[@"error"]) { [r finish:cfg[@"error"]]; return; }
        if (!cfg[@"engine"] || !cfg[@"voice"] || !cfg[@"model"]) { [r finish:@"朗读配置无效"]; return; }
        [r begin:text config:cfg key:key preview:preview!=0];
    });
}
void voco_tts_stop(void) {
    dispatch_async(dispatch_get_main_queue(),^{ [g_native.reader finish:nil]; });
}
int32_t voco_tts_is_speaking(void) { return g_native.reader.active ? 1 : 0; }

// ---- System Utilities ----
void voco_clipboard_set(const char *text) {
    if (!text) return;
    NSString *s = [NSString stringWithUTF8String:text];
    dispatch_async(dispatch_get_main_queue(), ^{
        NSPasteboard *pb = [NSPasteboard generalPasteboard];
        [pb clearContents];
        [pb setString:s forType:NSPasteboardTypeString];
    });
}

int32_t voco_clipboard_get(char *out_buf, int32_t out_cap) {
    if (!out_buf || out_cap <= 1) return 0;
    out_buf[0] = '\0';
    __block NSString *str = nil;
    dispatch_block_t work = ^{
        str = [[NSPasteboard generalPasteboard] stringForType:NSPasteboardTypeString];
    };
    if ([NSThread isMainThread]) work();
    else dispatch_sync(dispatch_get_main_queue(), work);
    if (!str.length) return 0;
    const char *utf = str.UTF8String;
    if (!utf) return 0;
    size_t len = MIN(strlen(utf), (size_t)(out_cap - 1));
    memcpy(out_buf, utf, len);
    out_buf[len] = '\0';
    return (int32_t)len;
}

int32_t voco_list_dir_files(const char *dir_path, char *out_buf, int32_t out_cap) {
    if (!dir_path || !dir_path[0] || !out_buf || out_cap <= 1) return 0;
    out_buf[0] = '\0';
    NSString *dir = [NSString stringWithUTF8String:dir_path];
    NSFileManager *fm = [NSFileManager defaultManager];
    BOOL isDir = NO;
    if (![fm fileExistsAtPath:dir isDirectory:&isDir] || !isDir) return 0;
    NSArray<NSString *> *items = [fm contentsOfDirectoryAtPath:dir error:nil];
    if (!items.count) return 0;
    NSMutableString *lines = [NSMutableString string];
    for (NSString *name in items) {
        NSString *full = [dir stringByAppendingPathComponent:name];
        NSDictionary *attrs = [fm attributesOfItemAtPath:full error:nil];
        if (!attrs) continue;
        NSString *ft = attrs[NSFileType];
        if ([ft isEqualToString:NSFileTypeSymbolicLink]) {
            NSDictionary *tattrs = [fm attributesOfItemAtPath:[full stringByResolvingSymlinksInPath] error:nil];
            if (![tattrs[NSFileType] isEqualToString:NSFileTypeRegular]) continue;
            attrs = tattrs;
        } else if (![ft isEqualToString:NSFileTypeRegular]) {
            continue;
        }
        unsigned long long sz = [attrs[NSFileSize] unsignedLongLongValue];
        [lines appendFormat:@"%@\t%llu\n", name, sz];
    }
    const char *utf = lines.UTF8String;
    if (!utf) return 0;
    size_t len = MIN(strlen(utf), (size_t)(out_cap - 1));
    memcpy(out_buf, utf, len);
    out_buf[len] = '\0';
    return (int32_t)len;
}

int32_t voco_open_config_folder(const char *path) {
    NSString *dir = path ? [NSString stringWithUTF8String:path] : nil;
    BOOL directory = NO;
    if (!dir.length || ![[NSFileManager defaultManager] fileExistsAtPath:dir isDirectory:&directory] || !directory) return 0;
    return [[NSWorkspace sharedWorkspace] openURL:[NSURL fileURLWithPath:dir isDirectory:YES]];
}

void voco_open_url(const char *url) {
    if (!url || !url[0]) return;
    NSURL *u = [NSURL URLWithString:[NSString stringWithUTF8String:url]];
    if (u) [[NSWorkspace sharedWorkspace] openURL:u];
}

void voco_reveal_app(void) {
    [[NSWorkspace sharedWorkspace] activateFileViewerSelectingURLs:@[[NSBundle mainBundle].bundleURL]];
}

int32_t voco_scan_asr_files(const char *recent, char *out, int32_t cap) { return 0; }
int32_t voco_pick_asr_model(char *out, int32_t cap) { return 0; }
int32_t voco_test_asr(int32_t ticket, const char *profile, const char *terms) { return 0; }

int32_t voco_pick_executable(char *out_path, int32_t out_cap) {
    if (!out_path || out_cap <= 1) return 0;
    out_path[0] = '\0';
    __block NSString *chosen = nil;
    dispatch_block_t work = ^{
        NSOpenPanel *panel = [NSOpenPanel openPanel];
        panel.title = @"选择 CLI 可执行文件";
        panel.canChooseFiles = YES;
        panel.canChooseDirectories = NO;
        panel.allowsMultipleSelection = NO;
        panel.showsHiddenFiles = YES;
        if ([panel runModal] == NSModalResponseOK) {
            chosen = panel.URL.path;
        }
    };
    if ([NSThread isMainThread]) work();
    else dispatch_sync(dispatch_get_main_queue(), work);
    if (!chosen) return 0;
    const char *utf = chosen.UTF8String;
    size_t len = MIN(strlen(utf), (size_t)(out_cap - 1));
    memcpy(out_path, utf, len);
    out_path[len] = '\0';
    return (int32_t)len;
}

void voco_set_launch_at_login(int32_t enabled) {
    if (@available(macOS 13.0, *)) {
        SMAppService *svc = [SMAppService mainAppService];
        NSError *err = nil;
        if (enabled) [svc registerAndReturnError:&err];
        else [svc unregisterAndReturnError:&err];
    }
}

int32_t voco_set_app_icon(const char *png_path) {
    if (!png_path || !png_path[0]) {
        dispatch_async(dispatch_get_main_queue(), ^{ [NSApp setApplicationIconImage:nil]; });
        return 1;
    }
    NSString *path = [NSString stringWithUTF8String:png_path];
    NSImage *img = [[NSImage alloc] initWithContentsOfFile:path];
    if (!img) return 0;
    dispatch_async(dispatch_get_main_queue(), ^{
        [NSApp setApplicationIconImage:img];
    });
    return 1;
}

int32_t voco_resource_dir(char *out_path, int32_t out_cap) {
    if (!out_path || out_cap <= 1) return 0;
    NSString *res = voco_bundle_resources();
    const char *utf = res.UTF8String;
    size_t len = MIN(strlen(utf), (size_t)(out_cap - 1));
    memcpy(out_path, utf, len);
    out_path[len] = '\0';
    return (int32_t)len;
}

int32_t voco_load_png_rgba(const char *png_path, uint8_t *out_rgba, int32_t max_bytes, int32_t *out_w, int32_t *out_h) {
    if (!png_path || !out_rgba || max_bytes <= 0) return 0;
    if (out_w) *out_w = 0;
    if (out_h) *out_h = 0;
    NSString *path = [NSString stringWithUTF8String:png_path];
    NSURL *url = [NSURL fileURLWithPath:path];
    CGImageSourceRef src = CGImageSourceCreateWithURL((__bridge CFURLRef)url, NULL);
    if (!src) return 0;
    CGImageRef img = CGImageSourceCreateImageAtIndex(src, 0, NULL);
    CFRelease(src);
    if (!img) return 0;
    int32_t w = (int32_t)CGImageGetWidth(img);
    int32_t h = (int32_t)CGImageGetHeight(img);
    size_t needed = (size_t)w * (size_t)h * 4;
    if (w <= 0 || h <= 0 || needed > (size_t)max_bytes) {
        CGImageRelease(img);
        return 0;
    }
    CGColorSpaceRef cs = CGColorSpaceCreateDeviceRGB();
    CGContextRef ctx = CGBitmapContextCreate(out_rgba, (size_t)w, (size_t)h, 8, (size_t)w * 4, cs,
                                             kCGImageAlphaPremultipliedLast | kCGBitmapByteOrder32Big);
    CGColorSpaceRelease(cs);
    if (!ctx) { CGImageRelease(img); return 0; }
    CGContextClearRect(ctx, CGRectMake(0, 0, w, h));
    CGContextDrawImage(ctx, CGRectMake(0, 0, w, h), img);
    CGContextRelease(ctx);
    CGImageRelease(img);
    if (out_w) *out_w = w;
    if (out_h) *out_h = h;
    return (int32_t)needed;
}

int32_t voco_get_status_code(void) {
    int32_t bits = 0;
    // 权限由原生定时器刷新。开始录音和粘贴仍即时核验。
    if (g_native.lastMic) bits |= 1;
    if (g_native.lastAx) bits |= 2;
    g_first_tick_seen = YES;
    if (voco_events_pending()) bits |= 1 << 18;
    if (g_sv_ready) bits |= 4;
    if (NSApp.keyWindow && NSApp.keyWindow.windowNumber == g_settings_window_number &&
        (NSApp.keyWindow.occlusionState & NSWindowOcclusionStateVisible)) bits |= 1 << 17;
    if (g_native.capturing) bits |= 8;
    if (g_native.reader.active) bits |= 16;
    if (g_native.finishing || VocoAnnotationBoard.shared.located) bits |= 32;
    if (g_native.ready) bits |= 64;
    if (g_native.capturing && !g_native.finishing) {
        if (g_native.locked) bits |= 128;
        if (g_native.activeTrigger == VocoTriggerAnnotation) bits |= 1 << 16;
        bits |= ((int32_t)lround(g_native.hud.bubble.levels.lastObject.doubleValue * 100)) << 8;
    }
    return bits;
}

// ---------------------------------------------------------------------------
// Async Local ASR Runner (TinyASR / Cohere) + Streaming Model Downloader
// ---------------------------------------------------------------------------
static dispatch_queue_t g_local_asr_queue = nil;

static NSString *voco_find_tinyasr_vad(void) {
    NSString *res = voco_bundle_resources();
    NSArray<NSString *> *cands = @[
        [res stringByAppendingPathComponent:@"TinyASR/silero_vad.onnx"],
        [NSHomeDirectory() stringByAppendingPathComponent:@"Library/Application Support/ai.qiaomu.sip/media-core/models/tinyasr-silero-vad.onnx"],
    ];
    NSFileManager *fm = [NSFileManager defaultManager];
    for (NSString *p in cands) {
        if ([fm fileExistsAtPath:p]) return p;
    }
    return nil;
}

void voco_local_asr_transcribe_async(
    int32_t session_id,
    const char *engine,
    const char *model_path,
    const char *runtime_dir,
    const char *lang,
    const char *hotwords,
    const char *fallback_text
) {
    NSString *eng = engine ? [NSString stringWithUTF8String:engine] : @"";
    NSString *mpath = model_path ? [NSString stringWithUTF8String:model_path] : @"";
    NSString *rtdir = runtime_dir ? [NSString stringWithUTF8String:runtime_dir] : @"";
    NSString *lcode = lang ? [NSString stringWithUTF8String:lang] : @"zh";
    NSString *hwords = hotwords ? [NSString stringWithUTF8String:hotwords] : @"";
    NSString *fb = fallback_text ? [NSString stringWithUTF8String:fallback_text] : @"";

    if (!g_native.finishing || g_native.recognized || (int32_t)g_native.sessionId != session_id) return;
    NSData *wav = nil;
    if (g_wav_lock) {
        [g_wav_lock lock];
        wav = g_last_wav;
        [g_wav_lock unlock];
    }
    if (!wav || wav.length < 44 + 3200) {
        voco_complete_cloud_asr(session_id, fb.UTF8String, "录音过短");
        return;
    }
    if (!g_local_asr_queue) {
        dispatch_queue_attr_t attr = dispatch_queue_attr_make_with_qos_class(DISPATCH_QUEUE_SERIAL, QOS_CLASS_USER_INITIATED, 0);
        g_local_asr_queue = dispatch_queue_create("ai.qiaomu.voco.local_asr", attr);
    }

    if (![eng isEqual:@"tinyasr"] && ![eng isEqual:@"cohere"]) {
        NSProgress *job = [NSProgress discreteProgressWithTotalUnitCount:1];
        [g_native.externalASR cancel];
        g_native.externalASR = job;
        dispatch_async(g_local_asr_queue, ^{ @autoreleasepool {
            NSString *failure = nil;
            NSString *result = voco_external_asr(eng,rtdir,mpath,lcode,hwords,wav,job,&failure);
            if (job.cancelled) return;
            if (result && ![eng isEqual:@"whisper"]) {
                voco_push_event(VOCO_EV_CRISP_JSON,result.UTF8String,fb.UTF8String,session_id);
            } else {
                voco_complete_cloud_asr(session_id,(result ?: fb).UTF8String,failure.UTF8String);
            }
        }});
        return;
    }
    dispatch_async(g_local_asr_queue, ^{
        char out_buf[131072];
        out_buf[0] = '\0';
        int32_t rc = -1;
        const int16_t *samples = (const int16_t *)((const uint8_t *)wav.bytes + 44);
        int32_t count = (int32_t)((wav.length - 44) / 2);

        if ([eng isEqualToString:@"tinyasr"]) {
            NSString *vad = voco_find_tinyasr_vad();
            if (!vad.length) {
                voco_complete_cloud_asr(session_id, fb.UTF8String, "缺少 Silero VAD 资源");
                return;
            }
            rc = voco_tinyasr_decode_pcm16(mpath.UTF8String, vad.UTF8String, lcode.UTF8String, hwords.UTF8String, samples, count, out_buf, sizeof(out_buf));
        } else if ([eng isEqualToString:@"cohere"]) {
            rc = voco_cohere_decode_pcm16(mpath.UTF8String, rtdir.UTF8String, lcode.UTF8String, hwords.UTF8String, samples, count, out_buf, sizeof(out_buf));
        } else {
            voco_complete_cloud_asr(session_id, fb.UTF8String, "不支持的离线引擎");
            return;
        }

        if (rc > 0 && out_buf[0]) {
            voco_complete_cloud_asr(session_id, out_buf, NULL);
        } else if (rc == 0) {
            voco_complete_cloud_asr(session_id, fb.UTF8String, "未识别到文字");
        } else {
            voco_complete_cloud_asr(session_id, fb.UTF8String, out_buf[0] ? out_buf : "本机识别失败");
        }
    });
}

static NSString *voco_sha256_file_hex(NSString *path) {
    FILE *fp = fopen(path.fileSystemRepresentation, "rb");
    if (!fp) return nil;
    CC_SHA256_CTX ctx;
    CC_SHA256_Init(&ctx);
    unsigned char buf[65536];
    size_t n;
    while ((n = fread(buf, 1, sizeof(buf), fp)) > 0) {
        CC_SHA256_Update(&ctx, buf, (CC_LONG)n);
    }
    fclose(fp);
    unsigned char digest[CC_SHA256_DIGEST_LENGTH];
    CC_SHA256_Final(digest, &ctx);
    NSMutableString *hex = [NSMutableString stringWithCapacity:CC_SHA256_DIGEST_LENGTH * 2];
    for (int i = 0; i < CC_SHA256_DIGEST_LENGTH; i++) {
        [hex appendFormat:@"%02x", digest[i]];
    }
    return hex;
}

static BOOL voco_gunzip_file(NSString *gzPath, NSString *outPath) {
    gzFile gz = gzopen(gzPath.fileSystemRepresentation, "rb");
    if (!gz) return NO;
    FILE *out = fopen(outPath.fileSystemRepresentation, "wb");
    if (!out) {
        gzclose(gz);
        return NO;
    }
    unsigned char buf[65536];
    BOOL ok = YES;
    int n;
    while ((n = gzread(gz, buf, sizeof(buf))) > 0) {
        if (fwrite(buf, 1, (size_t)n, out) != (size_t)n) {
            ok = NO;
            break;
        }
    }
    if (n < 0) ok = NO;
    if (fclose(out) != 0) ok = NO;
    gzclose(gz);
    if (!ok) [[NSFileManager defaultManager] removeItemAtPath:outPath error:nil];
    return ok;
}

static NSString *voco_support_dir(void) {
    return [NSHomeDirectory() stringByAppendingPathComponent:@"Library/Application Support/Voco"];
}

static NSString *voco_find_existing_crispasr(void) {
    NSString *home = NSHomeDirectory();
    NSArray<NSString *> *cands = @[
        [home stringByAppendingPathComponent:@"Library/Application Support/Voco/bin/crispasr-v0.8.54/crispasr-macos-arm64/crispasr"],
        [home stringByAppendingPathComponent:@"Library/Application Support/Voco/bin/crispasr-v0.8.54/crispasr-macos-x86_64/crispasr"],
        [home stringByAppendingPathComponent:@"Library/Application Support/ai.qiaomu.sip/media-core/bin/crispasr-v0.8.54/crispasr-macos-arm64/crispasr"],
        [home stringByAppendingPathComponent:@"Library/Application Support/ai.qiaomu.subcast/bin/crispasr-v0.8.54/crispasr-macos-arm64/crispasr"],
    ];
    NSFileManager *fm = [NSFileManager defaultManager];
    for (NSString *p in cands) {
        if ([p containsString:@"macos-arm64"] != voco_apple_silicon()) continue;
        if ([fm fileExistsAtPath:p]) return p;
    }
    return nil;
}

static NSString *voco_find_file_recursive(NSString *dir, NSString *targetName) {
    NSFileManager *fm = [NSFileManager defaultManager];
    NSDirectoryEnumerator *en = [fm enumeratorAtPath:dir];
    for (NSString *rel in en) {
        if ([rel.lastPathComponent isEqualToString:targetName]) {
            NSString *full = [dir stringByAppendingPathComponent:rel];
            BOOL isDir = NO;
            if ([fm fileExistsAtPath:full isDirectory:&isDir] && !isDir) return full;
        }
    }
    return nil;
}

static NSArray<NSArray<NSString *> *> *voco_cohere_runtime_specs(void) {
    return @[
        @[@"libggml-base.dylib", @"cb6b901263b342f9240f76f004cb4a010809bbcf4b0eecaea3b072142de3f099"],
        @[@"libggml.dylib", @"0a795047538f24e5e4b65595fbf4832067445172eb3c97787cd1030956e1719c"],
        @[@"libggml-cpu.dylib", @"adb23034ad451d8faff8a2628fba5a0aaf1ee636699436b8af88261af1d83053"],
        @[@"libggml-metal.dylib", @"be7b53346d49643f406c58d893f050968f5270e79a6a245aa1c1727103c39811"],
        @[@"libtranscribe.dylib", @"d10282ef3621b4eb210afa0548a9f5a353c0f6c4f51b9a89e59eef8c241cd6cf"],
        @[@"NOTICES.txt", @"ad4daaeb00bcf649bdb2bed78078b0d69b639b1f1ea94e594b32d0583746e89"],
    ];
}

static BOOL voco_verify_cohere_runtime_dir(NSString *dir) {
    NSFileManager *fm = [NSFileManager defaultManager];
    for (NSArray<NSString *> *pair in voco_cohere_runtime_specs()) {
        NSString *p = [dir stringByAppendingPathComponent:pair[0]];
        if (![fm fileExistsAtPath:p]) return NO;
        NSString *got = voco_sha256_file_hex(p);
        if (![got isEqualToString:pair[1]]) return NO;
    }
    return YES;
}

@interface VocoStreamDownload : NSObject <NSURLSessionDataDelegate>
@property (nonatomic, strong) NSFileHandle *fh;
@property (nonatomic, copy) NSString *modelId;
@property (nonatomic, copy) NSString *label;
@property (nonatomic) int64_t expected;
@property (nonatomic) int64_t received;
@property (nonatomic) int64_t lastPct;
@property (nonatomic) double lastEmit;
@property (nonatomic) NSInteger httpStatus;
@property (nonatomic, strong) NSError *error;
@property (nonatomic) BOOL done;
@property (nonatomic, strong) dispatch_semaphore_t sem;
@property (atomic) BOOL cancelled;
@end

@implementation VocoStreamDownload
- (void)emitProgressForce:(BOOL)force {
    double now = CACurrentMediaTime();
    int64_t pct = (self.expected > 0) ? MIN(99, (self.received * 100) / self.expected) : -1;
    if (!force && (now - self.lastEmit) < 0.15 && (pct < 0 || pct == self.lastPct)) return;
    self.lastEmit = now;
    self.lastPct = pct;
    NSString *msg;
    if ([self.modelId isEqual:kSenseVoiceId] && self.expected < 1000000) {
        msg = @"下载词表…";
        pct = -1;
    } else if (self.expected > 0) {
        double gotMb = (double)self.received / 1000000.0;
        double totMb = (double)self.expected / 1000000.0;
        msg = [NSString stringWithFormat:@"%@ · %.1f / %.1f MB", self.label ?: @"下载中", gotMb, totMb];
    } else if (self.received > 0) {
        msg = [NSString stringWithFormat:@"%@ · %.1f MB", self.label ?: @"下载中", (double)self.received / 1000000.0];
    } else {
        msg = self.label ?: @"下载中…";
    }
    voco_push_event(VOCO_EV_DL_PROGRESS, self.modelId.UTF8String, msg.UTF8String, (int32_t)pct);
}

- (void)URLSession:(NSURLSession *)session
          dataTask:(NSURLSessionDataTask *)dataTask
didReceiveResponse:(NSURLResponse *)response
 completionHandler:(void (^)(NSURLSessionResponseDisposition))completionHandler {
    (void)session;
    if ([response isKindOfClass:[NSHTTPURLResponse class]]) {
        NSHTTPURLResponse *hr = (NSHTTPURLResponse *)response;
        self.httpStatus = hr.statusCode;
        if ([self.modelId isEqual:kSenseVoiceId] && hr.expectedContentLength > 0 &&
            hr.expectedContentLength != self.expected) {
            completionHandler(NSURLSessionResponseCancel);
            return;
        }
        if (hr.statusCode >= 200 && hr.statusCode < 300 && hr.expectedContentLength > 0) {
            self.expected = hr.expectedContentLength;
        }
        if (hr.statusCode < 200 || hr.statusCode >= 300) {
            completionHandler(NSURLSessionResponseCancel);
            return;
        }
    }
    if (self.cancelled) {
        [dataTask cancel];
        completionHandler(NSURLSessionResponseCancel);
        return;
    }
    [self emitProgressForce:YES];
    completionHandler(NSURLSessionResponseAllow);
}

- (void)URLSession:(NSURLSession *)session dataTask:(NSURLSessionDataTask *)dataTask didReceiveData:(NSData *)data {
    (void)session;
    if (self.cancelled || ([self.modelId isEqual:kSenseVoiceId] && self.received + (int64_t)data.length > self.expected)) {
        [dataTask cancel];
        return;
    }
    if (self.fh && data.length > 0) {
        @try {
            [self.fh writeData:data];
            self.received += (int64_t)data.length;
            [self emitProgressForce:NO];
        } @catch (NSException *ex) {
            self.error = [NSError errorWithDomain:@"ai.qiaomu.voco.dl" code:1 userInfo:@{NSLocalizedDescriptionKey: ex.reason ?: @"写入文件失败"}];
            [dataTask cancel];
        }
    }
}

- (void)URLSession:(NSURLSession *)session task:(NSURLSessionTask *)task didCompleteWithError:(NSError *)error {
    (void)session; (void)task;
    if (!self.error && error) self.error = error;
    self.done = YES;
    if (self.sem) dispatch_semaphore_signal(self.sem);
}
@end

static NSLock *g_dl_lock = nil;
static BOOL g_dl_active = NO;
static BOOL g_dl_cancelled = NO;
static NSString *g_dl_model_id = nil;
static NSURLSessionDataTask *g_dl_task = nil;
static VocoStreamDownload *g_dl_delegate = nil;

static BOOL voco_dl_is_cancelled(void) {
    if (!g_dl_lock) return NO;
    [g_dl_lock lock];
    BOOL c = g_dl_cancelled;
    [g_dl_lock unlock];
    return c;
}

static BOOL voco_download_url_to_file(NSString *urlStr, NSString *destPath, NSString *modelId, NSString *label, int64_t fallbackSize, NSString **outErr) {
    if (voco_dl_is_cancelled()) return NO;
    NSURL *url = [NSURL URLWithString:urlStr];
    if (!url) {
        if (outErr) *outErr = @"下载地址无效";
        return NO;
    }
    NSFileManager *fm = [NSFileManager defaultManager];
    [fm createDirectoryAtPath:destPath.stringByDeletingLastPathComponent withIntermediateDirectories:YES attributes:nil error:nil];
    [fm removeItemAtPath:destPath error:nil];
    if (![fm createFileAtPath:destPath contents:nil attributes:nil]) {
        if (outErr) *outErr = @"无法创建临时文件";
        return NO;
    }
    NSFileHandle *fh = [NSFileHandle fileHandleForWritingAtPath:destPath];
    if (!fh) {
        if (outErr) *outErr = @"无法写入临时文件";
        return NO;
    }

    NSURLSessionConfiguration *cfg = [NSURLSessionConfiguration ephemeralSessionConfiguration];
    cfg.URLCache = nil;
    cfg.HTTPCookieStorage = nil;
    cfg.timeoutIntervalForRequest = [modelId isEqual:kSenseVoiceId] ? 15 : 30;
    cfg.timeoutIntervalForResource = 3600;
    if (g_proxy_url.length > 0) {
        NSURL *pu = [NSURL URLWithString:g_proxy_url];
        if (pu.host.length > 0) {
            NSNumber *port = pu.port ?: @7890;
            cfg.connectionProxyDictionary = @{
                @"HTTPEnable": @1, @"HTTPProxy": pu.host, @"HTTPPort": port,
                @"HTTPSEnable": @1, @"HTTPSProxy": pu.host, @"HTTPSPort": port,
            };
        }
    }

    VocoStreamDownload *del = [[VocoStreamDownload alloc] init];
    del.fh = fh;
    del.modelId = modelId;
    del.label = label;
    del.expected = fallbackSize;
    del.lastPct = -1;
    del.sem = dispatch_semaphore_create(0);

    NSURLSession *session = [NSURLSession sessionWithConfiguration:cfg delegate:del delegateQueue:nil];
    NSMutableURLRequest *req = [NSMutableURLRequest requestWithURL:url];
    [req setValue:@"Voco/1.0 (macOS)" forHTTPHeaderField:@"User-Agent"];
    NSURLSessionDataTask *task = [session dataTaskWithRequest:req];

    [g_dl_lock lock];
    if (g_dl_cancelled) {
        [g_dl_lock unlock];
        [fh closeFile];
        [fm removeItemAtPath:destPath error:nil];
        [session invalidateAndCancel];
        return NO;
    }
    g_dl_task = task;
    g_dl_delegate = del;
    [g_dl_lock unlock];

    [task resume];
    dispatch_semaphore_wait(del.sem, DISPATCH_TIME_FOREVER);

    [g_dl_lock lock];
    g_dl_task = nil;
    g_dl_delegate = nil;
    [g_dl_lock unlock];

    NSError *writeError = nil;
    if (![fh synchronizeAndReturnError:&writeError]) del.error = writeError;
    if (![fh closeAndReturnError:&writeError]) del.error = writeError;
    [session finishTasksAndInvalidate];

    if (voco_dl_is_cancelled() || del.cancelled) {
        [fm removeItemAtPath:destPath error:nil];
        return NO;
    }
    if (del.httpStatus < 200 || del.httpStatus >= 300 || del.error) {
        [fm removeItemAtPath:destPath error:nil];
        if (outErr) {
            if (del.httpStatus >= 400) {
                *outErr = [NSString stringWithFormat:@"下载返回 HTTP %ld", (long)del.httpStatus];
            } else {
                *outErr = del.error.localizedDescription ?: @"下载失败";
            }
        }
        return NO;
    }
    return YES;
}

static BOOL voco_download_mirrors(NSArray<NSString *> *urls, NSString *destPath, NSString *modelId, NSString *label, int64_t fallbackSize, NSString **outErr) {
    NSString *lastErr = @"下载失败";
    for (NSString *u in urls) {
        if (voco_dl_is_cancelled()) return NO;
        NSString *err = nil;
        if (voco_download_url_to_file(u, destPath, modelId, label, fallbackSize, &err)) {
            return YES;
        }
        if (err.length > 0) lastErr = err;
    }
    if (outErr) *outErr = lastErr;
    return NO;
}

static BOOL voco_ensure_crispasr_runtime(NSString *modelId, NSString **outErr) {
    if (voco_find_existing_crispasr().length > 0) return YES;
    NSString *asset =
#if defined(__arm64__) || defined(__aarch64__)
        @"crispasr-macos-arm64.tar.gz";
#else
        @"crispasr-macos-x86_64.tar.gz";
#endif
    NSString *binRoot = [voco_support_dir() stringByAppendingPathComponent:@"bin"];
    NSString *archive = [binRoot stringByAppendingPathComponent:asset];
    NSString *destDir = [binRoot stringByAppendingPathComponent:@"crispasr-v0.8.54"];
    NSString *url = [NSString stringWithFormat:@"https://github.com/CrispStrobe/CrispASR/releases/download/v0.8.54/%@", asset];
    voco_push_event(VOCO_EV_DL_PROGRESS, modelId.UTF8String, "下载 CrispASR 运行组件…", 0);
    if (!voco_download_url_to_file(url, archive, modelId, @"下载 CrispASR 组件", 20 * 1048576, outErr)) {
        return NO;
    }
    voco_push_event(VOCO_EV_DL_PROGRESS, modelId.UTF8String, "解压 CrispASR 组件…", -1);
    NSFileManager *fm = [NSFileManager defaultManager];
    [fm removeItemAtPath:destDir error:nil];
    [fm createDirectoryAtPath:destDir withIntermediateDirectories:YES attributes:nil error:nil];

    NSTask *tar = [[NSTask alloc] init];
    tar.executableURL = [NSURL fileURLWithPath:@"/usr/bin/tar"];
    tar.arguments = @[@"-xzf", archive, @"-C", destDir];
    NSError *terr = nil;
    if (![tar launchAndReturnError:&terr]) {
        [fm removeItemAtPath:archive error:nil];
        if (outErr) *outErr = @"解压 CrispASR 组件失败";
        return NO;
    }
    [tar waitUntilExit];
    [fm removeItemAtPath:archive error:nil];
    if (tar.terminationStatus != 0) {
        if (outErr) *outErr = @"CrispASR 组件解压出错";
        return NO;
    }
    NSString *bin = voco_find_file_recursive(destDir, @"crispasr");
    if (!bin.length) {
        if (outErr) *outErr = @"CrispASR 安装不完整";
        return NO;
    }
    chmod(bin.fileSystemRepresentation, 0755);
    return YES;
}

static BOOL voco_ensure_cohere_runtime(NSString *modelId, NSString **outErr) {
    NSString *vocoRt = [voco_support_dir() stringByAppendingPathComponent:@"engines/cohere-macos-arm64-v0.6.0"];
    NSString *sipRt = [NSHomeDirectory() stringByAppendingPathComponent:@"Library/Application Support/ai.qiaomu.sip/engines/cohere-macos-arm64-v0.6.0"];
    if (voco_verify_cohere_runtime_dir(vocoRt) || voco_verify_cohere_runtime_dir(sipRt)) {
        return YES;
    }
    NSFileManager *fm = [NSFileManager defaultManager];
    [fm createDirectoryAtPath:vocoRt withIntermediateDirectories:YES attributes:nil error:nil];
    for (NSArray<NSString *> *pair in voco_cohere_runtime_specs()) {
        if (voco_dl_is_cancelled()) return NO;
        NSString *name = pair[0];
        NSString *sha = pair[1];
        NSString *dest = [vocoRt stringByAppendingPathComponent:name];
        if ([fm fileExistsAtPath:dest] && [voco_sha256_file_hex(dest) isEqualToString:sha]) {
            continue;
        }
        NSString *tmp = [dest stringByAppendingString:@".part"];
        NSArray<NSString *> *urls = @[
            [NSString stringWithFormat:@"https://cdn.jsdelivr.net/gh/joeseesun/sip@v0.3.1/ext/sip-native/assets/transcribe-macos-arm64/%@", name],
            [NSString stringWithFormat:@"https://raw.githubusercontent.com/joeseesun/sip/v0.3.1/ext/sip-native/assets/transcribe-macos-arm64/%@", name],
        ];
        NSString *lbl = [NSString stringWithFormat:@"下载 Cohere 组件 (%@)", name];
        if (!voco_download_mirrors(urls, tmp, modelId, lbl, 0, outErr)) {
            [fm removeItemAtPath:tmp error:nil];
            return NO;
        }
        NSString *got = voco_sha256_file_hex(tmp);
        if (![got isEqualToString:sha]) {
            [fm removeItemAtPath:tmp error:nil];
            if (outErr) *outErr = [NSString stringWithFormat:@"Cohere 组件 %@ 校验失败", name];
            return NO;
        }
        [fm removeItemAtPath:dest error:nil];
        [fm moveItemAtPath:tmp toPath:dest error:nil];
    }
    return YES;
}

static NSString *voco_find_existing_cohere_model(void) {
    NSString *home = NSHomeDirectory();
    NSArray<NSString *> *cands = @[
        [voco_support_dir() stringByAppendingPathComponent:@"models/cohere-transcribe-2.0-nano-Q8_0.gguf"],
        [home stringByAppendingPathComponent:@"Library/Application Support/ai.qiaomu.sip/media-core/models/cohere-transcribe-2.0-nano-Q8_0.gguf"],
        [home stringByAppendingPathComponent:@"Library/Application Support/ai.qiaomu.sip/models/cohere-transcribe-2.0-nano-Q8_0.gguf"],
        [home stringByAppendingPathComponent:@"Library/Application Support/Zap/models/cohere-transcribe-2.0-nano-Q8_0.gguf"],
    ];
    NSString *expectedSha = @"2afb16bce03e75f2c25aefc3dbc0eaba8734a98a6ddb3bba50147d6b6fcbcd89";
    for (NSString *p in cands) {
        if (voco_file_magic_ok(p.UTF8String, "cohere")) {
            if ([voco_sha256_file_hex(p) isEqualToString:expectedSha]) return p;
        }
    }
    return nil;
}

static NSString *voco_find_existing_gguf(NSString *fname, const char *engine) {
    NSString *home = NSHomeDirectory();
    NSArray<NSString *> *dirs = @[
        [voco_support_dir() stringByAppendingPathComponent:@"models"],
        [home stringByAppendingPathComponent:@"Library/Application Support/ai.qiaomu.sip/media-core/models"],
        [home stringByAppendingPathComponent:@"Library/Application Support/ai.qiaomu.subcast/models"],
        [home stringByAppendingPathComponent:@"Library/Application Support/Rockshot/Models/ASR"],
        [home stringByAppendingPathComponent:@"Library/Application Support/Screen Studio/models"],
    ];
    for (NSString *d in dirs) {
        NSString *p = [d stringByAppendingPathComponent:fname];
        if (voco_file_magic_ok(p.UTF8String, engine)) return p;
    }
    return nil;
}

#import "voco_sensevoice.h"

static void voco_finish_download(NSString *mid, BOOL ok, NSString *finalPath, NSString *err, const void *handle) {
    [g_dl_lock lock];
    BOOL wasCancelled = g_dl_cancelled;
    g_dl_active = NO;
    g_dl_cancelled = NO;
    g_dl_model_id = nil;
    g_dl_task = nil;
    g_dl_delegate = nil;
    [g_dl_lock unlock];

    if ([mid isEqual:kSenseVoiceId]) {
        if (handle && !wasCancelled && g_sv_queue && !g_quitting) {
            g_sv_handle = handle;
            g_sv_ready = YES;
        } else if (handle) {
            voco_asr_close(handle);
        }
        if (!g_sv_queue || g_quitting) return;
    }
    if (wasCancelled) {
        voco_push_event(VOCO_EV_DL_DONE, mid.UTF8String, "已取消下载", 2);
    } else if (ok) {
        voco_push_event(VOCO_EV_DL_DONE, mid.UTF8String, (finalPath ?: @"").UTF8String, 1);
    } else {
        voco_push_event(VOCO_EV_DL_DONE, mid.UTF8String, (err ?: @"下载失败").UTF8String, 0);
    }
}

int32_t voco_asr_download_start(const char *model_id) {
    if (!model_id || !model_id[0]) return 0;
    if (!g_dl_lock) g_dl_lock = [[NSLock alloc] init];
    [g_dl_lock lock];
    if (g_dl_active || (g_sv_ready && !strcmp(model_id,kSenseVoiceId.UTF8String))) {
        [g_dl_lock unlock];
        return 0;
    }
    g_dl_active = YES;
    g_dl_cancelled = NO;
    g_dl_model_id = [NSString stringWithUTF8String:model_id];
    NSString *mid = g_dl_model_id;
    [g_dl_lock unlock];

    dispatch_async(dispatch_get_global_queue(QOS_CLASS_USER_INITIATED, 0), ^{
        NSFileManager *fm = [NSFileManager defaultManager];
        NSString *modelsDir = [voco_support_dir() stringByAppendingPathComponent:@"models"];
        [fm createDirectoryAtPath:modelsDir withIntermediateDirectories:YES attributes:nil error:nil];

        NSString *err = nil;
        if ([mid isEqual:kSenseVoiceId]) {
            NSString *dir = [modelsDir stringByAppendingPathComponent:@"SenseVoice"];
            const void *handle = voco_sv_prepare(dir, ^BOOL(NSString *url, NSString *path, NSString *label, int64_t size) {
                voco_sv_phase(label);
                return voco_download_url_to_file(url,path,mid,label,size,NULL);
            }, &err);
            dispatch_async(dispatch_get_main_queue(), ^{
                voco_finish_download(mid,handle != NULL,dir,err,handle);
            });
            return;
        }
        NSString *finalPath = nil;
        BOOL ok = NO;

        if ([mid isEqualToString:@"tinyasr-zh"] || [mid isEqualToString:@"tinyasr-en"]) {
            BOOL isZh = [mid isEqualToString:@"tinyasr-zh"];
            NSString *remote = isZh ? @"models/zh.tzf.gz" : @"models/en-ru-uk.tzf.gz";
            NSString *fname = isZh ? @"tinyasr-zh.tzf" : @"tinyasr-en.tzf";
            NSString *dest = [modelsDir stringByAppendingPathComponent:fname];
            NSString *gzPart = [dest stringByAppendingString:@".gz.part"];
            NSString *tzfPart = [dest stringByAppendingString:@".part"];
            NSArray<NSString *> *urls = @[
                [NSString stringWithFormat:@"https://hf-mirror.com/TelegramMessenger/TinyASR/resolve/main/%@", remote],
                [NSString stringWithFormat:@"https://huggingface.co/TelegramMessenger/TinyASR/resolve/main/%@", remote],
            ];
            NSString *lbl = isZh ? @"下载 TinyASR 中文" : @"下载 TinyASR 英文";
            int64_t est = isZh ? (36LL * 1048576) : (32LL * 1048576);
            if (voco_download_mirrors(urls, gzPart, mid, lbl, est, &err)) {
                voco_push_event(VOCO_EV_DL_PROGRESS, mid.UTF8String, "解压模型中…", -1);
                if (voco_gunzip_file(gzPart, tzfPart) && voco_file_magic_ok(tzfPart.UTF8String, "tinyasr")) {
                    [fm removeItemAtPath:dest error:nil];
                    if ([fm moveItemAtPath:tzfPart toPath:dest error:nil]) {
                        finalPath = dest;
                        ok = YES;
                    } else {
                        err = @"保存模型文件失败";
                    }
                } else {
                    [fm removeItemAtPath:tzfPart error:nil];
                    err = @"TinyASR 模型解压或校验失败";
                }
                [fm removeItemAtPath:gzPart error:nil];
            }
        } else if ([mid isEqualToString:@"qwen3-asr-q4"]) {
            NSString *repo = @"cstr/qwen3-asr-0.6b-GGUF";
            NSString *fname = @"qwen3-asr-0.6b-q4_k.gguf";
            NSString *lbl = @"下载 Qwen3-ASR Q4";
            const char *eng = "qwen3";
            int64_t est = 500LL * 1048576;
            if (voco_ensure_crispasr_runtime(mid, &err)) {
                NSString *existing = voco_find_existing_gguf(fname, eng);
                if (existing.length > 0) {
                    finalPath = existing;
                    ok = YES;
                } else {
                    NSString *dest = [modelsDir stringByAppendingPathComponent:fname];
                    NSString *part = [dest stringByAppendingString:@".part"];
                    NSArray<NSString *> *urls = @[
                        [NSString stringWithFormat:@"https://hf-mirror.com/%@/resolve/main/%@", repo, fname],
                        [NSString stringWithFormat:@"https://huggingface.co/%@/resolve/main/%@", repo, fname],
                    ];
                    if (voco_download_mirrors(urls, part, mid, lbl, est, &err)) {
                        voco_push_event(VOCO_EV_DL_PROGRESS, mid.UTF8String, "校验模型中…", 99);
                        if (voco_file_magic_ok(part.UTF8String, eng)) {
                            [fm removeItemAtPath:dest error:nil];
                            if ([fm moveItemAtPath:part toPath:dest error:nil]) {
                                finalPath = dest;
                                ok = YES;
                            } else {
                                err = @"保存模型文件失败";
                            }
                        } else {
                            [fm removeItemAtPath:part error:nil];
                            err = @"模型文件校验失败";
                        }
                    }
                }
            }
        } else if ([mid isEqualToString:@"cohere-transcribe-2.0-nano"]) {
            if (voco_ensure_cohere_runtime(mid, &err)) {
                NSString *existing = voco_find_existing_cohere_model();
                if (existing.length > 0) {
                    finalPath = existing;
                    ok = YES;
                } else {
                    NSString *fname = @"cohere-transcribe-2.0-nano-Q8_0.gguf";
                    NSString *expectedSha = @"2afb16bce03e75f2c25aefc3dbc0eaba8734a98a6ddb3bba50147d6b6fcbcd89";
                    NSString *dest = [modelsDir stringByAppendingPathComponent:fname];
                    NSString *part = [dest stringByAppendingString:@".part"];
                    NSArray<NSString *> *urls = @[
                        [NSString stringWithFormat:@"https://hf-mirror.com/handy-computer/cohere-transcribe-2.0-nano-gguf/resolve/main/%@", fname],
                        [NSString stringWithFormat:@"https://huggingface.co/handy-computer/cohere-transcribe-2.0-nano-gguf/resolve/main/%@", fname],
                    ];
                    if (voco_download_mirrors(urls, part, mid, @"下载 Cohere Nano", 527797280LL, &err)) {
                        voco_push_event(VOCO_EV_DL_PROGRESS, mid.UTF8String, "校验 Cohere 模型…", 99);
                        if (voco_file_magic_ok(part.UTF8String, "cohere") &&
                            [voco_sha256_file_hex(part) isEqualToString:expectedSha]) {
                            [fm removeItemAtPath:dest error:nil];
                            if ([fm moveItemAtPath:part toPath:dest error:nil]) {
                                finalPath = dest;
                                ok = YES;
                            } else {
                                err = @"保存模型文件失败";
                            }
                        } else {
                            [fm removeItemAtPath:part error:nil];
                            err = @"Cohere 模型校验失败";
                        }
                    }
                }
            }
        } else {
            err = @"不支持下载此模型";
        }

        voco_finish_download(mid,ok,finalPath,err,NULL);
    });
    return 1;
}

void voco_asr_download_cancel(const char *model_id) {
    if (!model_id || !g_dl_lock) return;
    [g_dl_lock lock];
    if (g_dl_active && !strcmp(g_dl_model_id.UTF8String,model_id)) {
        g_dl_cancelled = YES;
        if (g_dl_delegate) g_dl_delegate.cancelled = YES;
        if (g_dl_task) [g_dl_task cancel];
    }
    [g_dl_lock unlock];
}
