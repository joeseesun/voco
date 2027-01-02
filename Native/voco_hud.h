// [INPUT]: 主线程提供听写阶段、实时文字和音量。AppKit 提供屏幕和窗口状态。
// [OUTPUT]: 顶部折叠。本句默认八行，手动收起为三行。上翻时才显示回到最新。结束回看时通知录音条刷新最新预览。录音条固定位置。按内容增高，音量刷新复用排版。在当前屏幕显示非激活浮窗。录音时检查遮挡并恢复显示。
// [POS]: 与朗读和翻译共用面板。文字只用于展示，不写入诊断。
// [PROTOCOL]: Update this header on change, then check AGENTS.md
#pragma once

typedef NS_ENUM(NSInteger, VocoBubbleMode) {
    VocoBubbleCountdown = 0,
    VocoBubbleRecord,
    VocoBubbleFinish,
    VocoBubbleChoose,
    VocoBubbleReady,
    VocoBubbleNotice,
};

static BOOL voco_processing_bubble(VocoBubbleMode mode) {
    return mode == VocoBubbleFinish || mode == VocoBubbleChoose;
}

static CGFloat voco_hint_width(VocoBubbleMode mode) {
    return mode == VocoBubbleChoose || mode == VocoBubbleReady ? 74 : 0;
}

@interface VocoBubbleView : NSView
@property (nonatomic, copy) void (^pickMicrophone)(void);
@property (nonatomic, copy) void (^resumePreview)(void);
@property (nonatomic, copy) void (^resizeRecording)(void);
@property (nonatomic) BOOL collapsed;
@property (nonatomic, readonly) BOOL expanded;
@property (nonatomic) BOOL reviewing;
@property (nonatomic) NSInteger firstLine;
@property (nonatomic) CGFloat wheel;
@property (nonatomic, copy) NSArray<NSString *> *allLines;
@property (nonatomic, copy) NSString *inputNotice;
- (NSRect)microphoneRect;
- (NSRect)expandRect;
- (void)layoutCaptions;
- (BOOL)interactiveAt:(NSPoint)point;
@property (nonatomic) VocoBubbleMode mode;
@property (nonatomic) BOOL pasteHint;
@property (nonatomic) double progress;
@property (nonatomic) double phase;
@property (nonatomic, copy) NSString *microphone;
@property (nonatomic, copy) NSArray<NSString *> *captionLines;
@property (nonatomic, copy) NSString *titleText;
@property (nonatomic, copy) NSString *bodyText;
@property (nonatomic, strong) NSColor *accent;
@property (nonatomic, strong) NSMutableArray<NSNumber *> *levels;
@end

// ==== 每次文字更新只排版一次，音量重绘复用结果 ====
static NSArray<NSString *> *voco_caption_lines(NSString *text, CGFloat width) {
    if (!text.length) return @[];
    NSString *flat = [[text stringByReplacingOccurrencesOfString:@"\n" withString:@" "]
                      stringByReplacingOccurrencesOfString:@"\r" withString:@" "];
    NSAttributedString *value = [[NSAttributedString alloc] initWithString:flat
        attributes:@{NSFontAttributeName:[NSFont systemFontOfSize:15]}];
    CTTypesetterRef layout = CTTypesetterCreateWithAttributedString((__bridge CFAttributedStringRef)value);
    NSMutableArray *lines = [NSMutableArray array];
    for (NSUInteger i = 0; i < flat.length;) {
        CFIndex n = CTTypesetterSuggestLineBreak(layout,i,width);
        if (n <= 0) n = [flat rangeOfComposedCharacterSequenceAtIndex:i].length;
        [lines addObject:[flat substringWithRange:NSMakeRange(i,n)]];
        i += n;
    }
    CFRelease(layout);
    return lines;
}

@implementation VocoBubbleView
- (instancetype)initWithFrame:(NSRect)frame {
    if ((self = [super initWithFrame:frame])) {
        _levels = [NSMutableArray arrayWithObjects:@0,@0,@0,@0,@0,@0,@0, nil];
        _titleText = @"";
        _bodyText = @"";
    }
    return self;
}
// ==== 短句允许点击下方应用。超过八行时正文接收回看手势 ====
- (BOOL)expanded { return !self.collapsed && self.allLines.count>3; }
- (BOOL)canScroll { return !self.collapsed && self.allLines.count>8; }
- (NSRect)microphoneRect {
    if (self.mode != VocoBubbleRecord || !self.microphone.length) return NSZeroRect;
    return NSMakeRect(NSWidth(self.bounds)-164,NSHeight(self.bounds)-31,156,26);
}
- (NSRect)expandRect {
    if (self.mode != VocoBubbleRecord || self.allLines.count<=3) return NSZeroRect;
    return NSMakeRect(NSMidX(self.bounds)-18,NSHeight(self.bounds)-31,36,26);
}
- (NSRect)latestRect {
    return self.reviewing ? NSMakeRect(NSMinX(self.expandRect)-69,NSHeight(self.bounds)-31,68,26) : NSZeroRect;
}
- (BOOL)interactiveAt:(NSPoint)p {
    return NSPointInRect(p,self.microphoneRect) || NSPointInRect(p,self.expandRect) || NSPointInRect(p,self.latestRect) ||
        (self.canScroll && NSPointInRect(p,self.bounds) && p.y < NSHeight(self.bounds)-33);
}
- (BOOL)acceptsFirstMouse:(NSEvent *)event { return YES; }
- (void)resetCursorRects {
    for (NSValue *value in @[[NSValue valueWithRect:self.microphoneRect],
          [NSValue valueWithRect:self.expandRect],[NSValue valueWithRect:self.latestRect]]) {
        if (!NSIsEmptyRect(value.rectValue)) [self addCursorRect:value.rectValue cursor:NSCursor.pointingHandCursor];
    }
}
- (void)layoutCaptions {
    NSInteger count = self.allLines.count;
    NSInteger rows = MIN(count,self.expanded ? 8 : 3);
    if (!self.expanded || self.firstLine >= count-rows) self.reviewing = NO;
    if (!self.reviewing) self.firstLine = count-rows;
    self.captionLines = [self.allLines subarrayWithRange:NSMakeRange(self.firstLine,rows)];
    CGFloat height = rows ? 42+21*rows : 36;
    self.frame = NSMakeRect(0,0,368,height);
    [self.window invalidateCursorRectsForView:self];
    self.needsDisplay = YES;
}
- (void)clickRecordingAt:(NSPoint)p {
    if (NSPointInRect(p,self.microphoneRect)) {
        if (self.pickMicrophone) self.pickMicrophone();
        return;
    }
    if (NSPointInRect(p,self.expandRect)) self.collapsed = !self.collapsed;
    else if (!NSPointInRect(p,self.latestRect)) return;
    self.wheel = 0;
    self.reviewing = NO;
    [self layoutCaptions];
    if (self.resizeRecording) self.resizeRecording();
    if (self.resumePreview) self.resumePreview();
}
- (void)mouseDown:(NSEvent *)event {
    if (self.mode != VocoBubbleRecord) { [super mouseDown:event]; return; }
    [self clickRecordingAt:[self convertPoint:event.locationInWindow fromView:nil]];
}
- (void)scrollLines:(NSInteger)delta {
    if (!self.canScroll || !delta) return;
    self.firstLine = MAX(0,self.firstLine-delta);
    self.reviewing = YES;
    [self layoutCaptions];
    if (!self.reviewing && self.resumePreview) self.resumePreview();
}
- (void)scrollWheel:(NSEvent *)event {
    if (!self.canScroll) { [super scrollWheel:event]; return; }
    self.wheel += event.scrollingDeltaY / (event.hasPreciseScrollingDeltas ? 21.0 : 1.0);
    NSInteger lines = (NSInteger)self.wheel;
    self.wheel -= lines;
    [self scrollLines:lines];
}
- (void)drawRect:(NSRect)dirtyRect {
    (void)dirtyRect;
    [[NSColor clearColor] setFill];
    NSRectFillUsingOperation(self.bounds, NSCompositingOperationCopy);
    BOOL dark = g_dark_theme;
    if (self.mode == VocoBubbleCountdown) {
        NSPoint c = NSMakePoint(NSMidX(self.bounds), NSMidY(self.bounds));
        [(dark ? voco_hex(0x151515, 0.96) : voco_hex(0xFFFFFF, 0.97)) setFill];
        [[NSBezierPath bezierPathWithOvalInRect:NSInsetRect(self.bounds, 1, 1)] fill];
        NSBezierPath *track = [NSBezierPath bezierPathWithOvalInRect:NSInsetRect(self.bounds, 5, 5)];
        track.lineWidth = 2.0;
        [(dark ? voco_hex(0xFFFFFF, 0.22) : voco_hex(0x000000, 0.14)) setStroke];
        [track stroke];
        NSBezierPath *arc = [NSBezierPath bezierPath];
        [arc appendBezierPathWithArcWithCenter:c radius:10.0 startAngle:90.0 endAngle:90.0 - 360.0 * self.progress clockwise:YES];
        arc.lineCapStyle = NSLineCapStyleRound;
        arc.lineWidth = 2.0;
        [(dark ? [NSColor whiteColor] : voco_hex(0x171717, 1.0)) setStroke];
        [arc stroke];
        return;
    }
    NSRect r = NSInsetRect(self.bounds, 1, 1);
    NSBezierPath *bg = [NSBezierPath bezierPathWithRoundedRect:r xRadius:12 yRadius:12];
    BOOL useLightSurface = !dark;
    [(useLightSurface ? voco_hex(0xFFFFFF, 0.97) : voco_hex(0x151515, 0.96)) setFill];
    [bg fill];
    if (self.accent && (self.mode == VocoBubbleRecord || voco_processing_bubble(self.mode) || self.mode == VocoBubbleReady)) {
        [[self.accent colorWithAlphaComponent:0.9] setStroke];
        bg.lineWidth = 1.3;
    } else {
        [(useLightSurface ? voco_hex(0x000000, 0.12) : voco_hex(0xFFFFFF, 0.18)) setStroke];
        bg.lineWidth = 0.9;
    }
    [bg stroke];

    CGFloat cy = self.captionLines.count ? NSMaxY(r)-17 : NSMidY(r);
    CGFloat textX = 14.0;
    NSColor *fg = useLightSurface ? voco_hex(0x171717, 1.0) : [NSColor whiteColor];
    NSColor *ind = (self.accent && (self.mode == VocoBubbleRecord || voco_processing_bubble(self.mode))) ? self.accent : fg;
    [ind setFill];
    if (self.mode == VocoBubbleRecord) {
        for (NSUInteger i = 0; i < 7; i++) {
            CGFloat p = self.levels[i].doubleValue;
            CGFloat h = 2.5 + 15.0 * p;
            NSRect bar = NSMakeRect(12 + i * 3.2, cy - h / 2.0, 2.0, h);
            [[NSBezierPath bezierPathWithRoundedRect:bar xRadius:1 yRadius:1] fill];
        }
        // ==== 标题与设备各占一侧。正文从左边缘开始 ====
        NSMutableParagraphStyle *style = [NSMutableParagraphStyle new];
        style.lineBreakMode = NSLineBreakByTruncatingTail;
        NSDictionary *heading = @{NSFontAttributeName:[NSFont systemFontOfSize:12 weight:NSFontWeightMedium],
            NSForegroundColorAttributeName:fg, NSParagraphStyleAttributeName:style};
        NSRect mic = self.microphoneRect, expand = self.expandRect;
        CGFloat right = !NSIsEmptyRect(expand) ? NSMinX(expand) : self.microphone.length ? NSMinX(mic) : NSMaxX(r)-8;
        if (self.reviewing) right = NSMinX(self.latestRect);
        NSString *headingText = self.inputNotice ?: self.titleText;
        if (!NSIsEmptyRect(expand) && !self.inputNotice) headingText = [headingText componentsSeparatedByString:@" · "].firstObject;
        [headingText drawInRect:NSMakeRect(41,cy-9,right-42,17) withAttributes:heading];
        NSColor *secondary = [fg colorWithAlphaComponent:0.70];
        NSDictionary *control = @{NSFontAttributeName:[NSFont systemFontOfSize:12 weight:NSFontWeightMedium],
                                  NSForegroundColorAttributeName:secondary};
        if (!NSIsEmptyRect(expand)) {
            // ==== 双箭头指向展开或收起方向。保留整块点击区域 ====
            CGFloat sign = self.expanded ? 1 : -1;
            NSBezierPath *fold = [NSBezierPath bezierPath];
            fold.lineWidth = 1.55;
            fold.lineCapStyle = NSLineCapStyleRound;
            fold.lineJoinStyle = NSLineJoinStyleRound;
            for (int i=0;i<2;i++) {
                CGFloat x = NSMidX(expand), y = cy+5*i-2.5;
                [fold moveToPoint:NSMakePoint(x-4,y-sign*1.75)];
                [fold lineToPoint:NSMakePoint(x,y+sign*1.75)];
                [fold lineToPoint:NSMakePoint(x+4,y-sign*1.75)];
            }
            [secondary setStroke];
            [fold stroke];
            if (self.reviewing) {
                NSString *latest = @"回到最新 ↓";
                CGFloat w = [latest sizeWithAttributes:control].width;
                [latest drawAtPoint:NSMakePoint(NSMidX(self.latestRect)-w/2,cy-8) withAttributes:control];
            }
        }
        if (self.microphone.length) {
            style.alignment = NSTextAlignmentRight;
            style.lineBreakMode = NSLineBreakByTruncatingMiddle;
            [self.microphone drawInRect:NSMakeRect(NSMinX(mic)+2,cy-9,NSWidth(mic)-23,17)
                withAttributes:@{NSFontAttributeName:[NSFont systemFontOfSize:12],
                    NSForegroundColorAttributeName:secondary,NSParagraphStyleAttributeName:style}];
            NSBezierPath *arrow = [NSBezierPath bezierPath];
            CGFloat x = NSMaxX(mic)-11;
            [arrow moveToPoint:NSMakePoint(x-3.5,cy+1.5)];
            [arrow lineToPoint:NSMakePoint(x,cy-2)];
            [arrow lineToPoint:NSMakePoint(x+3.5,cy+1.5)];
            [secondary setStroke];
            arrow.lineWidth=1.4;
            arrow.lineCapStyle=NSLineCapStyleRound;
            [arrow stroke];
        }
        for (NSUInteger i=0; i<self.captionLines.count; i++) {
            [self.captionLines[i] drawAtPoint:NSMakePoint(14,cy-34-i*21)
                withAttributes:@{NSFontAttributeName:[NSFont systemFontOfSize:15],NSForegroundColorAttributeName:fg}];
        }
        return;
    } else if (voco_processing_bubble(self.mode)) {
        for (int i = 0; i < 3; i++) {
            CGFloat off = MAX(0, sin(self.phase * 8.0 - i * 0.65)) * 2.6;
            NSRect dot = NSMakeRect(14 + i * 5.2, cy - 1.3 + off, 2.6, 2.6);
            [[NSBezierPath bezierPathWithOvalInRect:dot] fill];
        }
        textX = 34.0;
    }
    NSString *raw = self.bodyText.length > 0 ? self.bodyText : self.titleText;
    NSString *display = [[raw stringByReplacingOccurrencesOfString:@"\n" withString:@" "] stringByReplacingOccurrencesOfString:@"\r" withString:@" "];
    NSMutableParagraphStyle *ps = [[NSMutableParagraphStyle alloc] init];
    ps.lineBreakMode = NSLineBreakByTruncatingHead;
    ps.alignment = NSTextAlignmentLeft;
    NSDictionary *attrs = @{
        NSFontAttributeName: [NSFont systemFontOfSize:13.5 weight:NSFontWeightMedium],
        NSForegroundColorAttributeName: fg,
        NSParagraphStyleAttributeName: ps,
    };
    NSSize sz = [display sizeWithAttributes:attrs];
    // 单独预留按键区。长句截断时仍能看到收纳操作。
    CGFloat hint = voco_hint_width(self.mode);
    if (hint > 0) {
        CGFloat x = NSMaxX(r)-hint;
        NSRect key = NSMakeRect(x, cy-9, 30, 18);
        [[fg colorWithAlphaComponent:0.085] setFill];
        [[NSBezierPath bezierPathWithRoundedRect:key xRadius:5 yRadius:5] fill];
        [(self.pasteHint ? @"⌘V" : @"Tab") drawAtPoint:NSMakePoint(x+5,cy-7) withAttributes:@{
            NSFontAttributeName:[NSFont systemFontOfSize:11 weight:NSFontWeightSemibold],
            NSForegroundColorAttributeName:fg}];
        [(self.pasteHint ? @"粘贴" : @"收纳") drawAtPoint:NSMakePoint(x+36,cy-8) withAttributes:@{
            NSFontAttributeName:[NSFont systemFontOfSize:12 weight:NSFontWeightMedium],
            NSForegroundColorAttributeName:[fg colorWithAlphaComponent:0.76]}];
    }
    CGFloat maxW = MAX(24.0, r.size.width - textX - 12.0 - hint);
    CGFloat drawH = MIN(ceil(sz.height) + 2.0, 22.0);
    NSRect tr = NSMakeRect(textX, cy - drawH / 2.0, maxW, drawH);
    [display drawInRect:tr withAttributes:attrs];
}
@end

@interface VocoHUD : NSObject
@property(nonatomic) BOOL anchored;
@property (nonatomic, strong) NSPanel *panel;
@property (nonatomic, strong) VocoBubbleView *bubble;
@property (nonatomic, strong) NSTimer *animTimer;
@property (nonatomic) NSUInteger token;
@property (nonatomic) double phaseStart;
@property (nonatomic) BOOL active;
@property (nonatomic) double nextVisibilityCheck;
@end

// ==== 指针越过屏幕边界时，使用新屏幕的可见范围 ====
static NSRect voco_bubble_rect(NSPoint p, NSRect box, NSSize sz, NSRect anchor) {
    CGFloat x = p.x + 17 + sz.width > NSMaxX(box) ? p.x - sz.width - 17 : p.x + 17;
    CGFloat y = p.y - sz.height - 19 < NSMinY(box) ? p.y + 19 : p.y - sz.height - 19;
    if (!NSIsEmptyRect(anchor)) {
        x = NSMinX(anchor);
        y = NSMinY(anchor);
    }
    x = MAX(NSMinX(box), MIN(x, NSMaxX(box) - sz.width));
    y = MAX(NSMinY(box), MIN(y, NSMaxY(box) - sz.height));
    return NSMakeRect(x,y,sz.width,sz.height);
}

@implementation VocoHUD
- (instancetype)init {
    if ((self = [super init])) {
        _panel = [[NSPanel alloc] initWithContentRect:NSMakeRect(0, 0, 120, 36)
                                            styleMask:(NSWindowStyleMaskNonactivatingPanel | NSWindowStyleMaskBorderless)
                                              backing:NSBackingStoreBuffered
                                                defer:NO];
        _panel.level = NSPopUpMenuWindowLevel;
        _panel.opaque = NO;
        _panel.backgroundColor = [NSColor clearColor];
        _panel.ignoresMouseEvents = YES;
        _panel.hasShadow = YES;
        _panel.hidesOnDeactivate = NO;
        _panel.canHide = NO;
        _panel.collectionBehavior = NSWindowCollectionBehaviorCanJoinAllSpaces | NSWindowCollectionBehaviorFullScreenAuxiliary | NSWindowCollectionBehaviorStationary | NSWindowCollectionBehaviorIgnoresCycle;
        _bubble = [[VocoBubbleView alloc] initWithFrame:NSMakeRect(0, 0, 120, 36)];
        _bubble.autoresizingMask = NSViewWidthSizable | NSViewHeightSizable;
        _panel.contentView = _bubble;
        __weak VocoHUD *owner = self;
        _bubble.resizeRecording = ^{ [owner moveNearCursor]; };
    }
    return self;
}
- (void)moveNearCursor {
    NSPoint p = [NSEvent mouseLocation];
    NSScreen *scr = [NSScreen mainScreen];
    for (NSScreen *s in [NSScreen screens]) {
        if (NSPointInRect(p, s.frame)) { scr = s; break; }
    }
    BOOL recording = self.bubble.mode == VocoBubbleRecord;
    BOOL anchored = (self.anchored || (recording && self.bubble.microphone.length)) && self.panel.isVisible;
    if (anchored && self.panel.screen) scr = self.panel.screen;
    if (!scr) return;
    NSRect anchor = anchored ? self.panel.frame : NSZeroRect;
    if (recording && anchored) anchor.origin.y = NSMaxY(anchor) - NSHeight(self.bubble.frame);
    NSRect frame = voco_bubble_rect(p, NSInsetRect(scr.visibleFrame,6,6), self.bubble.frame.size,anchor);
    if (recording) {
        NSPoint local = NSMakePoint(p.x-frame.origin.x,p.y-frame.origin.y);
        BOOL language = self.anchored && local.x>=0 && local.x<148 && local.y>=NSHeight(frame)-34 && local.y<NSHeight(frame);
        self.panel.ignoresMouseEvents = !language && ![self.bubble interactiveAt:local];
    }
    if (!NSEqualRects(self.panel.frame,frame)) [self.panel setFrame:frame display:YES];
    if (!self.active) return;

    // isVisible 只表示已加入窗口列表。切换全屏空间后还需核对遮挡状态。
    double now = CACurrentMediaTime();
    BOOL check = recording && now >= self.nextVisibilityCheck;
    if (check) self.nextVisibilityCheck = now + 0.5;
    if (!self.panel.isVisible || (check && (!self.panel.isOnActiveSpace ||
        !(self.panel.occlusionState & NSWindowOcclusionStateVisible) || self.panel.alphaValue < 1))) {
        self.panel.alphaValue = 1;
        [self.panel orderFrontRegardless];
        [self.panel displayIfNeeded];
    }
}
- (void)showCountdown:(double)progress {
    self.active = YES;
    self.bubble.mode = VocoBubbleCountdown;
    self.bubble.progress = MAX(0, MIN(1, progress));
    self.bubble.frame = NSMakeRect(0, 0, 30, 30);
    self.bubble.needsDisplay = YES;
    [self moveNearCursor];
}
- (void)showMode:(VocoBubbleMode)mode title:(NSString *)title body:(NSString *)body accent:(NSColor *)accent {
    self.token += 1;
    self.active = YES;
    if (self.bubble.mode == VocoBubbleRecord && mode != VocoBubbleRecord) [self resetRecording];
    self.bubble.mode = mode;
    self.bubble.pasteHint = NO;
    self.bubble.titleText = title ?: @"";
    self.bubble.bodyText = body ?: @"";
    self.bubble.accent = accent;
    if (mode == VocoBubbleRecord && !vocoLivePreview) self.bubble.bodyText = @"";
    CGFloat w = 368;
    if (mode == VocoBubbleRecord) {
        self.bubble.allLines = voco_caption_lines(self.bubble.bodyText,w-30);
        [self.bubble layoutCaptions];
    }
    if (mode != VocoBubbleRecord) {
        NSString *raw = self.bubble.bodyText.length ? self.bubble.bodyText : self.bubble.titleText;
        NSString *disp = [[raw stringByReplacingOccurrencesOfString:@"\n" withString:@" "] stringByReplacingOccurrencesOfString:@"\r" withString:@" "];
        NSDictionary *attrs = @{NSFontAttributeName:[NSFont systemFontOfSize:13.5 weight:NSFontWeightMedium]};
        CGFloat extra = voco_processing_bubble(mode) ? 50 : 30;
        w = MAX(76, MIN(440, ceil([disp sizeWithAttributes:attrs].width) + extra + voco_hint_width(mode)));
    }
    if (mode != VocoBubbleRecord) self.bubble.frame = NSMakeRect(0,0,w,36);
    self.bubble.needsDisplay = YES;
    [self moveNearCursor];
    if (voco_processing_bubble(mode)) {
        if (!self.animTimer) {
            self.phaseStart = CACurrentMediaTime();
            __weak VocoHUD *ws = self;
            self.animTimer = [NSTimer scheduledTimerWithTimeInterval:1.0/30.0 repeats:YES block:^(NSTimer * _Nonnull t) {
                VocoHUD *s = ws;
                if (!s || !voco_processing_bubble(s.bubble.mode)) { [t invalidate]; if (s) s.animTimer = nil; return; }
                s.bubble.phase = CACurrentMediaTime() - s.phaseStart;
                s.bubble.needsDisplay = YES;
            }];
            [[NSRunLoop mainRunLoop] addTimer:self.animTimer forMode:NSRunLoopCommonModes];
        }
    } else if (self.animTimer) {
        [self.animTimer invalidate];
        self.animTimer = nil;
    }
}
- (void)pushLevel:(double)rms {
    [self.bubble.levels removeObjectAtIndex:0];
    double scaled = MIN(1.0, sqrt(rms * 10.0));
    [self.bubble.levels addObject:@(scaled)];
    self.bubble.needsDisplay = YES;
}
- (void)setReadyOverEditable:(BOOL)over {
    if (self.bubble.mode != VocoBubbleReady) return;
    BOOL hasAccent = (self.bubble.accent != nil);
    if (hasAccent == over) return;
    self.bubble.accent = over ? voco_emphasis() : nil;
    self.bubble.needsDisplay = YES;
}
- (void)resetRecording {
    self.bubble.collapsed = self.bubble.reviewing = NO;
    self.bubble.wheel = 0;
    self.bubble.inputNotice = self.bubble.microphone = nil;
    self.bubble.bodyText = @"";
    self.bubble.allLines = self.bubble.captionLines = @[];
    self.bubble.pickMicrophone = self.bubble.resumePreview = nil;
    self.panel.ignoresMouseEvents = YES;
}
- (void)hide {
    if (self.bubble.mode == VocoBubbleRecord) [self resetRecording];
    self.token += 1;
    self.active = NO;
    if (self.animTimer) { [self.animTimer invalidate]; self.animTimer = nil; }
    [self.panel orderOut:nil];
}
- (void)toast:(NSString *)msg {
    [self showMode:VocoBubbleNotice title:msg body:@"" accent:nil];
    NSUInteger myTok = self.token;
    dispatch_after(dispatch_time(DISPATCH_TIME_NOW, (int64_t)(2.8 * NSEC_PER_SEC)), dispatch_get_main_queue(), ^{
        if (self.token == myTok) [self hide];
    });
}
@end
