// [INPUT]: 读取当前空间的标注视图、窗口层级和截图范围。使用录屏授权和 ScreenCaptureKit 单帧。
// [OUTPUT]: 按落点核对窗口，支持智能、窗口、区域和整屏。授权不足时打开录屏设置，提示重试当前截图键。叠加箭头和文字，复制一张 PNG。
// [POS]: 由 voco_annotations.m 引入。主线程冻结视图，后台拼图和编码。
// [PROTOCOL]: Update this header on change, then check AGENTS.md
#import <ImageIO/ImageIO.h>
#import "voco_bridge.h"

// ==== 定位和截图各核对一次窗口。只保留窗口编号，不保存标题或底图 ====
static NSArray<NSDictionary *> *shotWindowList(void) {
    return CFBridgingRelease(CGWindowListCopyWindowInfo(
        kCGWindowListOptionOnScreenOnly | kCGWindowListExcludeDesktopElements,kCGNullWindowID));
}

static CGWindowID shotWindowAt(NSPoint point, NSArray<NSDictionary *> *windows, CGFloat top) {
    // WindowServer 按从前到后排列。主屏左上角是 Quartz 全局原点。
    CGPoint location = CGPointMake(point.x,top-point.y);
    for (NSDictionary *info in windows) {
        NSInteger level = [info[(__bridge id)kCGWindowLayer] integerValue];
        if (level < NSNormalWindowLevel || [info[(__bridge id)kCGWindowAlpha] doubleValue] <= 0) continue;
        if (level > NSNormalWindowLevel && [info[(__bridge id)kCGWindowOwnerPID] intValue] == getpid()) continue;
        CGRect frame;
        if (!CGRectMakeWithDictionaryRepresentation((__bridge CFDictionaryRef)info[(__bridge id)kCGWindowBounds],&frame)
            || !CGRectContainsPoint(frame,location)) continue;
        // 遇到菜单、系统面板时不能穿透截取后面的私人窗口。
        if (level != NSNormalWindowLevel) return kCGNullWindowID;
        return [info[(__bridge id)kCGWindowNumber] unsignedIntValue];
    }
    return kCGNullWindowID;
}

static NSRect shotSourceRect(NSRect screen, NSRect crop) {
    return NSMakeRect(NSMinX(crop)-NSMinX(screen),NSMaxY(screen)-NSMaxY(crop),NSWidth(crop),NSHeight(crop));
}

static NSRect shotRegion(NSArray<VocoAnnotation *> *notes) {
    NSRect area = NSZeroRect;
    for (VocoAnnotation *note in notes) {
        area = NSUnionRect(area,note.frame);
        area = NSUnionRect(area,NSMakeRect(note.anchor.x,note.anchor.y,1,1));
    }
    return NSIntegralRect(NSInsetRect(area,-48,-48));
}

static NSSet<NSNumber *> *shotTargets(NSArray<VocoAnnotation *> *notes, NSArray<NSDictionary *> *windows,
                                     CGFloat top) {
    NSMutableSet *targets = [NSMutableSet set];
    for (VocoAnnotation *note in notes) {
        if (!note.shotWindow || shotWindowAt(note.anchor,windows,top) != note.shotWindow) return [NSSet set];
        [targets addObject:@(note.shotWindow)];
    }
    return targets;
}

// 无法确定窗口时只取各落点附近。两点相距很远也不填入中间的桌面。
static NSRect shotDetail(NSPoint anchor, NSRect screen) {
    if (!NSPointInRect(anchor,screen)) return NSZeroRect;
    return NSIntersectionRect(screen,NSMakeRect(floor(anchor.x)-120,floor(anchor.y)-80,240,160));
}

static NSRect shotCrop(int scope, NSRect display, NSRect windows, NSRect region) {
    if (scope == VOCO_SHOT_SCREEN) return display;
    return NSIntersectionRect(display,scope == VOCO_SHOT_WINDOW ? windows : region);
}

static NSRect shotAppKitFrame(CGRect frame, CGFloat top) {
    frame.origin.y = top-NSMaxY(frame);
    return frame;
}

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

static NSData *markedPNG(NSArray<VocoShotLayer *> *screens, NSArray<VocoShotLayer *> *marks, BOOL extend) {
    if (!screens.count || !marks.count) return nil;
    NSRect area = NSZeroRect;
    CGFloat scale = 1;
    for (VocoShotLayer *layer in screens) {
        if (!layer.bitmap || NSIsEmptyRect(layer.frame)) return nil;
        area = NSUnionRect(area,layer.frame);
        scale = MAX(scale,layer.bitmap.pixelsWide/NSWidth(layer.frame));
    }
    // 越界的文字和箭头只扩展画布，绝不扩大底图采集范围。
    if (extend) for (VocoShotLayer *mark in marks) area = NSUnionRect(area,mark.frame);
    // 混合分辨率时统一到最高倍率。限制超大桌面拼图的内存。
    scale = MIN(scale,sqrt(40000000.0/(NSWidth(area)*NSHeight(area))));
    CGColorSpaceRef space = CGColorSpaceCreateWithName(kCGColorSpaceSRGB);
    CGContextRef ctx = CGBitmapContextCreate(NULL,ceil(NSWidth(area)*scale),ceil(NSHeight(area)*scale),
        8,0,space,(CGBitmapInfo)kCGImageAlphaPremultipliedLast);
    CGColorSpaceRelease(space);
    if (!ctx) return nil;
    CGContextScaleCTM(ctx,scale,scale);
    CGContextTranslateCTM(ctx,-NSMinX(area),-NSMinY(area));
    if (extend) {
        CGContextSetRGBFillColor(ctx,1,1,1,1);
        CGContextFillRect(ctx,area);
    }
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

// ==== 固定底图范围。只在取到所有底图时复制 ====
static void shotCapture(VocoShotLayer *layer, SCContentFilter *filter, NSRect source, dispatch_group_t group) {
    SCStreamConfiguration *config = [SCStreamConfiguration new];
    config.width = lround(NSWidth(layer.frame)*filter.pointPixelScale);
    config.height = lround(NSHeight(layer.frame)*filter.pointPixelScale);
    if (!config.width || !config.height || (double)config.width*config.height > 64000000) return;
    if (!NSIsEmptyRect(source)) config.sourceRect = source;
    config.showsCursor = NO;
    config.ignoreShadowsSingleWindow = YES;
    if (!NSIsEmptyRect(source)) config.ignoreShadowsDisplay = YES;
    dispatch_group_enter(group);
    [SCScreenshotManager captureImageWithFilter:filter configuration:config
        completionHandler:^(CGImageRef image, NSError *failure) {
        layer.accessDenied = shotAccessDenied(failure);
        if (image && !failure) layer.bitmap = [[NSBitmapImageRep alloc] initWithCGImage:image];
        dispatch_group_leave(group);
    }];
}

// ==== 底图采集不读取活动窗口或鼠标。窗口失效只重试一次落点附近 ====
typedef void (^ShotFinish)(NSArray<VocoShotLayer *> *, BOOL);
static void shotBackgrounds(SCShareableContent *content, NSArray<SCWindow *> *included,
                            NSArray<SCWindow *> *excluded, NSSet<NSNumber *> *screens,
                            NSDictionary<NSNumber *,NSMutableArray<NSValue *> *> *details,
                            NSRect region, CGFloat top, int scope, ShotFinish finish) {
    BOOL resolved = included.count > 0;
    BOOL full = scope == VOCO_SHOT_SCREEN;
    dispatch_group_t group = dispatch_group_create();
    NSMutableArray<VocoShotLayer *> *layers = [NSMutableArray array];
    if (resolved && included.count == 1) {
        SCWindow *window = included.firstObject;
        VocoShotLayer *layer = [VocoShotLayer new];
        layer.frame = shotAppKitFrame(window.frame,top);
        [layers addObject:layer];
        SCContentFilter *filter = [[SCContentFilter alloc] initWithDesktopIndependentWindow:window];
        shotCapture(layer,filter,NSZeroRect,group);
    } else {
        // 跨窗按系统层级合成。手动窗口模式取完整窗口，智能模式裁到标注附近。
        NSRect bounds = NSZeroRect;
        if (resolved) for (SCWindow *window in included)
            bounds = NSUnionRect(bounds,shotAppKitFrame(window.frame,top));
        BOOL detail = scope == VOCO_SHOT_SMART && !resolved;
        NSArray *requested = detail ? details.allKeys : screens.allObjects;
        if (scope == VOCO_SHOT_WINDOW) {
            NSMutableArray *keys = [NSMutableArray array];
            for (SCDisplay *d in content.displays) {
                NSRect displayFrame = shotAppKitFrame(d.frame,top);
                for (SCWindow *w in included) {
                    if (!NSIntersectsRect(shotAppKitFrame(w.frame,top),displayFrame)) continue;
                    [keys addObject:@(d.displayID)];
                    break;
                }
            }
            requested = keys;
        }
        for (NSNumber *key in requested) {
            SCDisplay *display = nil;
            for (SCDisplay *candidate in content.displays) {
                if (candidate.displayID == key.unsignedIntValue) { display = candidate; break; }
            }
            if (!display) { [layers addObject:[VocoShotLayer new]]; break; }
            NSRect frame = shotAppKitFrame(display.frame,top);
            NSRect crop = shotCrop(scope,frame,bounds,region);
            NSArray<NSValue *> *rects = detail ? details[key] : @[[NSValue valueWithRect:crop]];
            SCContentFilter *filter = resolved ?
                [[SCContentFilter alloc] initWithDisplay:display includingWindows:included] :
                [[SCContentFilter alloc] initWithDisplay:display excludingWindows:excluded];
            for (NSValue *rect in rects) {
                if (NSIsEmptyRect(rect.rectValue)) continue;
                VocoShotLayer *layer = [VocoShotLayer new];
                layer.frame = rect.rectValue;
                [layers addObject:layer];
                shotCapture(layer,filter,full ? NSZeroRect : shotSourceRect(frame,layer.frame),group);
            }
        }
    }
    dispatch_group_notify(group,dispatch_get_global_queue(QOS_CLASS_USER_INITIATED,0),^{
        // 多屏同时拒绝时只打开一次设置，不写入残图。
        for (VocoShotLayer *screen in layers) {
            if (screen.accessDenied) {
                finish(nil,YES);
                return;
            }
        }
        if (resolved && scope == VOCO_SHOT_SMART) {
            for (VocoShotLayer *layer in layers) {
                if (layer.bitmap) continue;
                shotBackgrounds(content,@[],excluded,screens,details,region,top,scope,finish);
                return;
            }
        }
        finish(layers,NO);
    });
}

static void captureMarkedScreens(NSArray<VocoAnnotation *> *notes, int scope, void (^done)(NSString *)) {
    NSMutableArray<VocoAnnotation *> *visible = [NSMutableArray array];
    for (VocoAnnotation *note in notes) {
        if (visibleMark(note)) [visible addObject:note];
    }
    if (!visible.count) { done(@"当前桌面没有标注"); return; }
    NSString *hint = shotPermissionHint();
    if (hint) { done(hint); return; }
    CGFloat top = NSMaxY(NSScreen.screens.firstObject.frame);
    BOOL full = scope == VOCO_SHOT_SCREEN;
    BOOL smart = scope == VOCO_SHOT_SMART;
    NSSet *targets = smart || scope == VOCO_SHOT_WINDOW ?
        shotTargets(visible,shotWindowList(),top) : [NSSet set];
    NSRect region = shotRegion(visible);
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
    NSMutableSet<NSNumber *> *screens = [NSMutableSet set];
    NSMutableDictionary<NSNumber *,NSMutableArray<NSValue *> *> *details = [NSMutableDictionary dictionary];
    for (NSScreen *screen in NSScreen.screens) {
        NSNumber *key = screen.deviceDescription[@"NSScreenNumber"];
        if (shotIncludesScreen(screen.frame,visible)) [screens addObject:key];
        if (!full) for (VocoAnnotation *note in visible)
            if (NSPointInRect(note.anchor,screen.frame)) [screens addObject:key];
        if (!smart) continue;
        for (VocoAnnotation *note in visible) {
            NSRect crop = shotDetail(note.anchor,screen.frame);
            if (NSIsEmptyRect(crop)) continue;
            if (!details[key]) details[key] = [NSMutableArray array];
            [details[key] addObject:[NSValue valueWithRect:crop]];
        }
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
        NSMutableArray<SCWindow *> *included = [NSMutableArray array];
        for (SCWindow *window in content.windows) {
            if ([targets containsObject:@(window.windowID)] && window.windowLayer == NSNormalWindowLevel)
                [included addObject:window];
            // 保留设置主窗口，去掉原标注、收纳篮和状态浮窗。
            if (window.owningApplication.processID == pid && window.windowLayer > NSNormalWindowLevel)
                [excluded addObject:window];
        }
        BOOL resolved = targets.count && included.count == targets.count;
        if (!resolved && scope == VOCO_SHOT_WINDOW) {
            dispatch_async(dispatch_get_main_queue(),^{ done(@"没有可截取的标注窗口"); });
            return;
        }
        shotBackgrounds(content,resolved ? included : @[],excluded,screens,details,region,top,scope,
            ^(NSArray<VocoShotLayer *> *layers, BOOL denied) {
            NSData *png = denied ? nil : markedPNG(layers,marks,!full);
            dispatch_async(dispatch_get_main_queue(),^{
                done(denied ? openShotPrivacy() : copyMarkedPNG(png,board,revision));
            });
        });
    }];
}
