// [INPUT]: 读取当前空间的标注视图、屏幕坐标、录屏授权和 ScreenCaptureKit 单帧。
// [OUTPUT]: 授权不足时打开录屏设置，提示重试当前截图键。只截有标注的屏幕。叠加箭头和文字，复制一张 PNG。
// [POS]: 由 voco_annotations.m 引入。主线程冻结视图，后台拼图和编码。
// [PROTOCOL]: Update this header on change, then check AGENTS.md
#import <ImageIO/ImageIO.h>

// ==== 全部图层使用 AppKit 的全局点坐标，保留负原点和屏幕高差 ====
@interface VocoShotLayer : NSObject
@property(nonatomic) NSRect frame;
@property(nonatomic,strong) NSBitmapImageRep *bitmap;
@property(nonatomic) BOOL accessDenied;
@end
@implementation VocoShotLayer
@end

static VocoShotLayer *shotPanel(NSPanel *panel) {
    NSView *view = panel.contentView;
    [view layoutSubtreeIfNeeded];
    NSBitmapImageRep *rep = [view bitmapImageRepForCachingDisplayInRect:view.bounds];
    if (!rep) return nil;
    [view cacheDisplayInRect:view.bounds toBitmapImageRep:rep];
    VocoShotLayer *layer = [VocoShotLayer new];
    layer.frame = panel.frame;
    layer.bitmap = rep;
    return layer;
}

static BOOL visibleMark(VocoAnnotation *note) {
    return note.visible && note.onActiveSpace;
}

static BOOL shotIncludesScreen(NSRect screen, NSArray<VocoAnnotation *> *notes) {
    for (VocoAnnotation *note in notes) {
        if (NSIntersectsRect(screen,note.frame)) return YES;
        // 箭头窗口有 20 点透明留白，不能因此多截一块临近屏幕。
        if (note.linePanel.visible && NSPointInRect(note.anchor,screen)) return YES;
    }
    return NO;
}

static NSData *markedPNG(NSArray<VocoShotLayer *> *screens, NSArray<VocoShotLayer *> *marks) {
    if (!screens.count || !marks.count) return nil;
    NSRect area = NSZeroRect;
    CGFloat scale = 1;
    for (VocoShotLayer *layer in screens) {
        if (!layer.bitmap || NSIsEmptyRect(layer.frame)) return nil;
        area = NSUnionRect(area,layer.frame);
        scale = MAX(scale,layer.bitmap.pixelsWide/NSWidth(layer.frame));
    }
    // 混合分辨率时统一到最高倍率。限制超大桌面拼图的内存。
    scale = MIN(scale,sqrt(40000000.0/(NSWidth(area)*NSHeight(area))));
    CGColorSpaceRef space = CGColorSpaceCreateWithName(kCGColorSpaceSRGB);
    CGContextRef ctx = CGBitmapContextCreate(NULL,ceil(NSWidth(area)*scale),ceil(NSHeight(area)*scale),
        8,0,space,(CGBitmapInfo)kCGImageAlphaPremultipliedLast);
    CGColorSpaceRelease(space);
    if (!ctx) return nil;
    CGContextScaleCTM(ctx,scale,scale);
    CGContextTranslateCTM(ctx,-NSMinX(area),-NSMinY(area));
    for (VocoShotLayer *layer in [screens arrayByAddingObjectsFromArray:marks]) {
        CGImageRef image = layer.bitmap.CGImage;
        if (!image) { CGContextRelease(ctx); return nil; }
        CGContextDrawImage(ctx,layer.frame,image);
    }
    CGImageRef result = CGBitmapContextCreateImage(ctx);
    CGContextRelease(ctx);
    if (!result) return nil;
    NSMutableData *png = [NSMutableData data];
    CGImageDestinationRef dest = CGImageDestinationCreateWithData((__bridge CFMutableDataRef)png,
        CFSTR("public.png"),1,NULL);
    if (dest) CGImageDestinationAddImage(dest,result,NULL);
    BOOL ok = dest && CGImageDestinationFinalize(dest);
    if (dest) CFRelease(dest);
    CGImageRelease(result);
    return ok ? png : nil;
}

static NSString *copyMarkedPNG(NSData *png, NSPasteboard *board, NSInteger revision) {
    if (!png.length) return @"截图失败，请重试";
    if (board.changeCount != revision) return @"剪贴板有新内容，未覆盖";
    [board clearContents];
    return [board setData:png forType:NSPasteboardTypePNG] ? @"已复制标注截图 · ⌘V 粘贴" : @"复制截图失败，请重试";
}

// ==== 请求授权或跳转后结束本次操作，避免把系统设置截进图片 ====
static NSString *openShotPrivacy(void) {
    NSURL *url = [NSURL URLWithString:@"x-apple.systempreferences:com.apple.preference.security?Privacy_ScreenCapture"];
    if (![NSWorkspace.sharedWorkspace openURL:url])
        return @"请打开系统设置 → 隐私与安全 → 录屏与系统录音，允许 Voco";
    return @"请允许 Voco 录屏，再次使用截图快捷键";
}

static NSString *shotPermissionHint(void) {
    if (CGPreflightScreenCaptureAccess()) return nil;
    if (CGRequestScreenCaptureAccess()) return @"已授权，请再次使用截图快捷键";
    return openShotPrivacy();
}

static BOOL shotAccessDenied(NSError *error) {
    return [error.domain isEqualToString:SCStreamErrorDomain] && error.code == SCStreamErrorUserDeclined;
}

// ==== 先固定标注，再异步取各屏底图。缺少任意一屏时不交付残图 ====
static void captureMarkedScreens(NSArray<VocoAnnotation *> *notes, void (^done)(NSString *)) {
    NSMutableArray<VocoAnnotation *> *visible = [NSMutableArray array];
    for (VocoAnnotation *note in notes) {
        if (visibleMark(note)) [visible addObject:note];
    }
    if (!visible.count) { done(@"当前桌面没有标注"); return; }
    NSString *hint = shotPermissionHint();
    if (hint) { done(hint); return; }
    NSPasteboard *board = NSPasteboard.generalPasteboard;
    NSInteger revision = board.changeCount;
    NSMutableArray<VocoShotLayer *> *marks = [NSMutableArray array];
    // 先画全部箭头，再画文字。相同层级按窗口前后顺序叠加。
    for (int pass=0; pass<2; pass++) {
        NSMutableArray<NSPanel *> *panels = [NSMutableArray array];
        for (VocoAnnotation *note in visible) {
            if (pass) [panels addObject:note];
            else if (note.linePanel.visible) [panels addObject:note.linePanel];
        }
        [panels sortUsingComparator:^NSComparisonResult(NSPanel *a, NSPanel *b) {
            return [@(b.orderedIndex) compare:@(a.orderedIndex)];
        }];
        for (NSPanel *panel in panels) {
            VocoShotLayer *layer = shotPanel(panel);
            if (!layer) { done(@"标注截图失败，请重试"); return; }
            [marks addObject:layer];
        }
    }
    NSMutableDictionary<NSNumber *,VocoShotLayer *> *screens = [NSMutableDictionary dictionary];
    for (NSScreen *screen in NSScreen.screens) {
        if (!shotIncludesScreen(screen.frame,visible)) continue;
        VocoShotLayer *layer = [VocoShotLayer new];
        layer.frame = screen.frame;
        screens[screen.deviceDescription[@"NSScreenNumber"]] = layer;
    }
    if (!screens.count) { done(@"找不到标注所在屏幕"); return; }
    pid_t pid = NSProcessInfo.processInfo.processIdentifier;
    [SCShareableContent getShareableContentExcludingDesktopWindows:NO onScreenWindowsOnly:YES
        completionHandler:^(SCShareableContent *content, NSError *error) {
        if (error) {
            dispatch_async(dispatch_get_main_queue(),^{
                done(shotAccessDenied(error) ? openShotPrivacy() : @"截图失败，请重试");
            });
            return;
        }
        NSMutableArray<SCWindow *> *excluded = [NSMutableArray array];
        for (SCWindow *window in content.windows) {
            // 保留设置主窗口，去掉原标注、收纳篮和状态浮窗。
            if (window.owningApplication.processID == pid && window.windowLayer > NSNormalWindowLevel)
                [excluded addObject:window];
        }
        dispatch_group_t group = dispatch_group_create();
        for (SCDisplay *display in content.displays) {
            VocoShotLayer *layer = screens[@(display.displayID)];
            if (!layer) continue;
            SCContentFilter *filter = [[SCContentFilter alloc] initWithDisplay:display excludingWindows:excluded];
            SCStreamConfiguration *config = [SCStreamConfiguration new];
            config.width = lround(NSWidth(layer.frame)*filter.pointPixelScale);
            config.height = lround(NSHeight(layer.frame)*filter.pointPixelScale);
            config.showsCursor = NO;
            dispatch_group_enter(group);
            [SCScreenshotManager captureImageWithFilter:filter configuration:config
                completionHandler:^(CGImageRef image, NSError *failure) {
                layer.accessDenied = shotAccessDenied(failure);
                if (image && !failure) layer.bitmap = [[NSBitmapImageRep alloc] initWithCGImage:image];
                dispatch_group_leave(group);
            }];
        }
        dispatch_group_notify(group,dispatch_get_global_queue(QOS_CLASS_USER_INITIATED,0),^{
            // 多屏同时拒绝时只打开一次设置，不写入残图。
            for (VocoShotLayer *screen in screens.allValues) {
                if (screen.accessDenied) {
                    dispatch_async(dispatch_get_main_queue(),^{ done(openShotPrivacy()); });
                    return;
                }
            }
            NSData *png = markedPNG(screens.allValues,marks);
            dispatch_async(dispatch_get_main_queue(),^{ done(copyMarkedPNG(png,board,revision)); });
        });
    }];
}
