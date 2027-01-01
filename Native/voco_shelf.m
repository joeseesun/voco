// [INPUT]: 读取 Blood 的收纳快照、显隐偏好和当前听写状态。使用本机私有文件写入接口。
// [OUTPUT]: 逆序显示收纳条目。支持拖出、单条复制和正序合并。
// [POS]: 主线程驱动贴边浮窗、自动隐藏和动效。条目索引始终来自 Blood。
// [PROTOCOL]: Update this header on change, then check AGENTS.md
#import "voco_shelf.h"
#import "voco_shelf_edge.h"
#import "voco_private.h"
#import <QuartzCore/QuartzCore.h>
#include <unistd.h>
#include <sys/stat.h>

// ==== 面板与控件 ====
@interface VocoFloatingPanel : NSPanel
@property(nonatomic,weak) VocoShelfPanel *shelf;
@property(nonatomic) BOOL showingMenu;
@end
@implementation VocoFloatingPanel
- (void)sendEvent:(NSEvent *)event {
    if (event.type != NSEventTypeRightMouseDown) { [super sendEvent:event]; return; }
    NSMenu *menu = [NSMenu new];
    [self.shelf appendVisibilityItemToMenu:menu];
    self.showingMenu = YES;
    [NSMenu popUpContextMenu:menu withEvent:event forView:self.contentView];
    self.showingMenu = NO;
}
- (BOOL)canBecomeKeyWindow { return NO; }
- (BOOL)canBecomeMainWindow { return NO; }
@end

@interface VocoTopDown : NSView
@end
@implementation VocoTopDown
- (BOOL)isFlipped { return YES; }
@end

@interface VocoShelfButton : NSButton
@property(nonatomic,strong) NSColor *base;
@property(nonatomic,strong) NSColor *hover;
@property(nonatomic,strong) NSTrackingArea *area;
@end
@implementation VocoShelfButton
- (BOOL)acceptsFirstMouse:(NSEvent *)event { return YES; }
- (void)drawRect:(NSRect)dirty {
    if (!self.image || !self.title.length) { [super drawRect:dirty]; return; }
    BOOL stack = self.imagePosition == NSImageAbove;
    NSColor *fg = self.contentTintColor ?: NSColor.labelColor;
    CGFloat alpha = self.highlighted ? 0.68 : 1;
    NSImage *image = [self.image imageWithSymbolConfiguration:
        [NSImageSymbolConfiguration configurationWithPaletteColors:@[fg]]];
    NSSize sz = image.size;
    NSAttributedString *title = self.attributedTitle;
    CGFloat gap = stack ? 3 : 7;
    CGFloat x = NSMidX(self.bounds), y = NSMidY(self.bounds);
    CGFloat left = x - (sz.width + title.size.width + gap) / 2;
    CGFloat top = y - (sz.height + title.size.height + gap) / 2;
    NSRect box = NSMakeRect(round(stack ? x-sz.width/2 : left), round(stack ? top : y-sz.height/2), sz.width,sz.height);
    [image drawInRect:box fromRect:NSZeroRect operation:NSCompositingOperationSourceOver fraction:alpha respectFlipped:YES hints:nil];
    [title drawAtPoint:NSMakePoint(round(stack ? x-title.size.width/2 : NSMaxX(box)+gap),
                                   round(stack ? NSMaxY(box)+gap : y-title.size.height/2))];
}
- (void)updateTrackingAreas {
    [super updateTrackingAreas];
    if (self.area) [self removeTrackingArea:self.area];
    self.area = [[NSTrackingArea alloc] initWithRect:NSZeroRect
        options:NSTrackingMouseEnteredAndExited | NSTrackingActiveAlways | NSTrackingInVisibleRect owner:self userInfo:nil];
    [self addTrackingArea:self.area];
}
- (void)mouseEntered:(NSEvent *)event { if (self.hover) self.layer.backgroundColor = self.hover.CGColor; }
- (void)mouseExited:(NSEvent *)event { self.layer.backgroundColor = self.base.CGColor; }
- (void)resetCursorRects { [self addCursorRect:self.bounds cursor:NSCursor.pointingHandCursor]; }
@end

static NSColor *ink(unsigned hex) {
    return [NSColor colorWithSRGBRed:(hex>>16)/255.0 green:((hex>>8)&255)/255.0 blue:(hex&255)/255.0 alpha:1];
}
static NSImage *symbol(NSString *name, CGFloat size) {
    return [[NSImage imageWithSystemSymbolName:name accessibilityDescription:nil]
        imageWithSymbolConfiguration:[NSImageSymbolConfiguration configurationWithPointSize:size weight:NSFontWeightMedium]];
}
static VocoFloatingPanel *surface(void) {
    VocoFloatingPanel *p = [[VocoFloatingPanel alloc] initWithContentRect:NSMakeRect(0,0,100,60)
        styleMask:NSWindowStyleMaskBorderless|NSWindowStyleMaskNonactivatingPanel backing:NSBackingStoreBuffered defer:NO];
    p.level = NSFloatingWindowLevel + 2;
    p.opaque = NO;
    p.backgroundColor = NSColor.clearColor;
    p.hasShadow = YES;
    p.hidesOnDeactivate = NO;
    p.releasedWhenClosed = NO;
    p.animationBehavior = NSWindowAnimationBehaviorNone;
    p.collectionBehavior = NSWindowCollectionBehaviorCanJoinAllSpaces | NSWindowCollectionBehaviorFullScreenAuxiliary |
                           NSWindowCollectionBehaviorIgnoresCycle;
    return p;
}
static const CGFloat shelfBorder = 0.6;
static VocoTopDown *canvas(NSPanel *p, NSColor *color, CGFloat radius) {
    VocoTopDown *root = [[VocoTopDown alloc] initWithFrame:(NSRect){NSZeroPoint,p.frame.size}];
    root.wantsLayer = YES;
    root.layer.backgroundColor = color.CGColor;
    root.layer.cornerRadius = radius;
    root.layer.cornerCurve = kCACornerCurveContinuous;
    root.layer.masksToBounds = YES;
    root.layer.borderWidth = shelfBorder;
    root.layer.borderColor = [NSColor colorWithWhite:0.53 alpha:0.28].CGColor;
    return root;
}
static NSTextField *label(NSView *v, NSRect frame, NSString *s, CGFloat size, CGFloat weight, NSColor *color) {
    NSTextField *field = [NSTextField labelWithString:s];
    field.frame = frame;
    field.font = [NSFont systemFontOfSize:size weight:weight];
    field.textColor = color;
    field.lineBreakMode = NSLineBreakByTruncatingTail;
    [v addSubview:field];
    return field;
}
static void styleButton(VocoShelfButton *b, NSColor *base, NSColor *hover, NSColor *fg) {
    b.base = base;
    b.hover = hover;
    b.layer.backgroundColor = base.CGColor;
    b.contentTintColor = fg;
    if (b.title.length) {
        b.attributedTitle = [[NSAttributedString alloc] initWithString:b.title attributes:@{
            NSFontAttributeName:b.font, NSForegroundColorAttributeName:fg}];
    }
}

// ==== 条目。单击与拖动只提交一种操作 ====
@interface VocoShelfRowButton : VocoShelfButton <NSDraggingSource>
@property(nonatomic,copy) NSString *text;
@property(nonatomic) NSPoint origin;
@property(nonatomic) BOOL trackingClick;
@end

@implementation VocoShelfRowButton
- (void)mouseDown:(NSEvent *)event {
    self.origin = event.locationInWindow;
    self.trackingClick = YES;
    [self highlight:YES];
}
- (void)mouseUp:(NSEvent *)event {
    if (!self.trackingClick) return;
    self.trackingClick = NO;
    [self highlight:NO];
    if (NSPointInRect([self convertPoint:event.locationInWindow fromView:nil],self.bounds))
        [self sendAction:self.action to:self.target];
}
- (NSDragOperation)draggingSession:(NSDraggingSession *)session sourceOperationMaskForDraggingContext:(NSDraggingContext)context {
    return NSDragOperationCopy;
}
- (NSImage *)dragPreview {
    NSUInteger end;
    [self.text getLineStart:NULL end:NULL contentsEnd:&end forRange:NSMakeRange(0,0)];
    NSRange first = [self.text rangeOfComposedCharacterSequencesForRange:NSMakeRange(0,MIN(end,128))];
    NSString *line = [self.text substringWithRange:first];
    NSColor *fg = self.contentTintColor;
    NSColor *bg = [NSColor colorWithCGColor:self.superview.layer.backgroundColor];
    NSMutableParagraphStyle *style = [[NSMutableParagraphStyle alloc] init];
    style.lineBreakMode = NSLineBreakByTruncatingTail;
    NSDictionary *attrs = @{NSFontAttributeName:[NSFont systemFontOfSize:13 weight:NSFontWeightMedium],
        NSForegroundColorAttributeName:fg, NSParagraphStyleAttributeName:style};
    CGFloat width = MIN(246,MAX(72,ceil([line sizeWithAttributes:attrs].width)+44));
    return [NSImage imageWithSize:NSMakeSize(width,38) flipped:NO drawingHandler:^BOOL(NSRect r) {
        NSBezierPath *path = [NSBezierPath bezierPathWithRoundedRect:NSInsetRect(r,0.5,0.5) xRadius:11 yRadius:11];
        [bg setFill]; [path fill];
        [[fg colorWithAlphaComponent:0.18] setStroke]; [path stroke];
        NSImage *icon = [symbol(@"text.alignleft",13) imageWithSymbolConfiguration:
            [NSImageSymbolConfiguration configurationWithPaletteColors:@[fg]]];
        [icon drawInRect:NSMakeRect(11,12,14,14)];
        [line drawInRect:NSMakeRect(32,10,width-42,18) withAttributes:attrs];
        return YES;
    }];
}
- (void)mouseDragged:(NSEvent *)event {
    NSPoint point = event.locationInWindow;
    if (!self.trackingClick || hypot(point.x-self.origin.x,point.y-self.origin.y) < 5) return;
    self.trackingClick = NO;
    [self highlight:NO];
    // 交给拖放会话自己的粘贴板。取消或放下都不改系统剪贴板。
    NSPasteboardItem *payload = [[NSPasteboardItem alloc] init];
    [payload setString:self.text forType:NSPasteboardTypeString];
    NSDraggingItem *item = [[NSDraggingItem alloc] initWithPasteboardWriter:payload];
    NSImage *preview = [self dragPreview];
    NSPoint p = [self convertPoint:point fromView:nil];
    [item setDraggingFrame:NSMakeRect(p.x-16,p.y-19,preview.size.width,preview.size.height) contents:preview];
    [self beginDraggingSessionWithItems:@[item] event:event source:self];
}
@end

// ==== 右侧收纳篮 ====
@interface VocoShelfPanel ()
@property(nonatomic,strong) VocoFloatingPanel *panel;
@property(nonatomic,strong) VocoFloatingPanel *edge;
@property(nonatomic) VocoShelfEdgeState edgeState;
@property(nonatomic,strong) NSScreen *screen;
@property(nonatomic,strong) NSScrollView *list;
@property(nonatomic,copy) NSArray<NSString *> *items;
@property(nonatomic,strong) NSTextField *hint;
@property(nonatomic,strong) VocoShelfButton *clearButton;
@property(nonatomic,strong) VocoShelfButton *allButton;
@property(nonatomic,strong) VocoShelfButton *confirmButton;
@property(nonatomic,strong) id clickMonitor;
@property(nonatomic,strong) id localMonitor;
@property(nonatomic) BOOL pinned;
@property(nonatomic) BOOL collecting;
@property(nonatomic) BOOL receiving;
@property(nonatomic) BOOL dark;
@property(nonatomic) BOOL unsaved;
@property(nonatomic) BOOL confirming;
@property(nonatomic) BOOL waiting;
@property(nonatomic) NSUInteger feedback;
@property(nonatomic) NSUInteger arrival;
@property(nonatomic) BOOL arrived;
@property(nonatomic) BOOL previewing;
@property(nonatomic) BOOL waitForExit;
@property(nonatomic,strong) NSTimer *hoverTimer;
@property(nonatomic,strong) NSTrackingArea *edgeArea;
@property(nonatomic,strong) NSTrackingArea *panelArea;
@property(nonatomic,strong) CADisplayLink *motion;
@property(nonatomic) CFTimeInterval began;
@property(nonatomic) BOOL firstFrame;
@property(nonatomic) CGFloat fold;
@property(nonatomic) CGFloat fromFold;
@property(nonatomic) NSSize compact;
@property(nonatomic,strong) VocoTopDown *shell;
@end

@implementation VocoShelfPanel
+ (instancetype)shared {
    static VocoShelfPanel *instance;
    static dispatch_once_t token;
    dispatch_once(&token, ^{ instance = [[VocoShelfPanel alloc] init]; });
    return instance;
}
- (instancetype)init {
    if ((self = [super init])) {
        _items = @[];
        _panel = surface();
        _edge = surface();
        _edge.shelf = _panel.shelf = self;
        _panel.title = @"Voco 收纳篮";
        _edge.title = @"Voco 收纳入口";
        [[NSNotificationCenter defaultCenter] addObserver:self selector:@selector(screensChanged:)
            name:NSApplicationDidChangeScreenParametersNotification object:nil];
    }
    return self;
}
- (NSUInteger)count { return self.items.count; }
- (BOOL)expanded { return self.panel.isVisible && !self.panel.ignoresMouseEvents; }
- (BOOL)containsWindow:(NSInteger)n {
    return n > 0 && ((self.expanded && n == self.panel.windowNumber) || (self.edge.isVisible && !self.edge.ignoresMouseEvents && n == self.edge.windowNumber));
}
- (BOOL)overTarget {
    return self.receiving && self.edge.isVisible && NSPointInRect(NSEvent.mouseLocation, self.edge.frame);
}
- (NSColor *)primary { return ink(self.dark ? 0xf5f5f5 : 0x171717); }
- (NSColor *)subtle { return ink(self.dark ? 0xb4b4b4 : 0x616161); }
- (NSColor *)accent { return ink(self.dark ? 0xffffff : 0x101010); }
- (NSColor *)tint { return ink(self.dark ? 0x373737 : 0xe4e4e4); }
- (NSColor *)card { return ink(self.dark ? 0x202020 : 0xffffff); }
- (NSColor *)contrast { return self.dark ? NSColor.blackColor : NSColor.whiteColor; }
- (NSColor *)pressed { return ink(self.dark ? 0xd4d4d4 : 0x343434); }
- (NSScreen *)pointerScreen {
    for (NSScreen *s in NSScreen.screens) if (NSPointInRect(NSEvent.mouseLocation,s.frame)) return s;
    return NSScreen.mainScreen;
}
- (NSRect)frameFor:(NSSize)size {
    if (!self.screen || ![NSScreen.screens containsObject:self.screen]) self.screen = self.pointerScreen;
    NSRect area = self.screen.visibleFrame;
    CGFloat y = _edgeState.revealed ? _edgeState.anchorY : NSMidY(area);
    y = MAX(NSMinY(area)+8, MIN(y-size.height/2, NSMaxY(area)-size.height-8));
    return NSMakeRect(NSMaxX(area)-size.width-10,round(y),size.width,size.height);
}
- (void)screensChanged:(NSNotification *)note {
    [self finishMotion];
    self.screen = self.pointerScreen;
    _edgeState = (VocoShelfEdgeState){0};
    if (self.expanded) [self render:NO]; else [self refreshEdge];
}
- (VocoShelfButton *)button:(NSView *)parent rect:(NSRect)r title:(NSString *)text
                    symbol:(NSString *)icon help:(NSString *)hint action:(SEL)action {
    VocoShelfButton *b = [[VocoShelfButton alloc] initWithFrame:r];
    [self attach:b to:parent title:text symbol:icon help:hint action:action];
    return b;
}
- (void)attach:(VocoShelfButton *)b to:(NSView *)parent title:(NSString *)text
        symbol:(NSString *)icon help:(NSString *)hint action:(SEL)action {
    b.target = self;
    b.action = action;
    b.bordered = NO;
    b.title = text;
    b.font = [NSFont systemFontOfSize:13 weight:NSFontWeightMedium];
    b.wantsLayer = YES;
    b.layer.cornerRadius = 8;
    if (icon) {
        b.image = symbol(icon,14);
        b.imagePosition = text.length ? NSImageLeading : NSImageOnly;
    }
    [b setAccessibilityLabel:hint];
    b.toolTip = hint;
    [b setButtonType:NSButtonTypeMomentaryChange];
    styleButton(b,NSColor.clearColor,self.tint,self.subtle);
    [parent addSubview:b];
}
// ==== 小入口和整个面板共用右键菜单。右键不会触发正文复制 ====
- (void)appendVisibilityItemToMenu:(NSMenu *)menu {
    NSMenuItem *item = [menu addItemWithTitle:self.autoHide ? @"取消自动隐藏" : @"隐藏收纳篮"
        action:@selector(toggleVisibility:) keyEquivalent:@""];
    item.target = self;
    item.toolTip = self.autoHide ? @"恢复右侧常驻入口" : @"隐藏后，将鼠标移到屏幕右边缘即可唤出";
}
- (void)toggleVisibility:(id)sender {
    self.autoHide = !self.autoHide;
    if (self.onEdit) self.onEdit(VOCO_EV_SHELF_AUTO_HIDE,self.autoHide);
}
- (void)setAutoHide:(BOOL)value {
    if (_autoHide == value) return;
    _autoHide = value;
    [self cancelHover];
    _edgeState = (VocoShelfEdgeState){ .waitForExit = value };
    if (value) {
        self.pinned = NO;
        [self collapse];
        [self finishMotion];
    }
    [self refreshEdge];
}
- (void)checkScreenEdge {
    if (!self.autoHide || self.expanded || self.motion || self.edge.showingMenu) return;
    NSScreen *screen = self.pointerScreen;
    if (!screen) return;
    if (_edgeState.revealed && ![self.screen isEqual:screen]) {
        _edgeState = (VocoShelfEdgeState){0};
        [self refreshEdge];
    }
    if (voco_shelf_track_edge(&_edgeState,NSEvent.mouseLocation,screen,self.edge.frame,
                              NSEvent.pressedMouseButtons != 0,CACurrentMediaTime())) {
        self.screen = screen;
        [self refreshEdge];
    }
}
- (void)configureCollect:(BOOL)collect dark:(BOOL)dark {
    if (_collecting == collect && _dark == dark) return;
    _dark = dark;
    _collecting = collect;
    if (self.expanded) [self render:NO]; else [self refreshEdge];
}
- (void)setReceiving:(BOOL)value {
    if (_receiving == value) return;
    if (self.motion) [self finishMotion];
    _receiving = value;
    if (value) {
        self.arrived = NO;
        self.screen = self.pointerScreen;
        if (self.expanded) { [self collapse]; return; }
    }
    [self refreshEdge];
}
- (void)refreshEdge {
    if (self.motion) [self finishMotion];
    [self cancelHover];
    self.edge.ignoresMouseEvents = NO;
    BOOL empty = !self.count && !self.collecting && !self.receiving && !self.unsaved;
    if (self.expanded || (self.autoHide ? !_edgeState.revealed : empty)) {
        [self.edge orderOut:nil];
        return;
    }
    BOOL active = self.receiving || self.arrived || self.collecting;
    BOOL wide = self.receiving || self.arrived || self.unsaved || (self.collecting && !self.count);
    NSString *text = self.receiving ? @"收下" : (self.unsaved ? @"未保存" :
        (self.arrived ? [NSString stringWithFormat:@"已收下 · %lu",self.count] : [NSString stringWithFormat:@"%lu",self.count]));
    if (self.collecting && !self.count && !self.unsaved && !self.receiving) text = @"连续收纳";
    NSString *icon = self.receiving ? @"tray.and.arrow.down.fill" : (self.arrived ? @"checkmark" : @"tray.full.fill");
    if (self.unsaved && !self.receiving) icon = @"exclamationmark.triangle";
    NSColor *base = active || self.unsaved ? self.accent : self.card;
    CGFloat width = wide ? (self.receiving ? 92 : 130) : (self.count < 100 ? 46 : 62);
    NSRect f = [self frameFor:NSMakeSize(width,wide ? 40 : 60)];
    [self.edge setFrame:f display:NO];
    VocoTopDown *v = canvas(self.edge,base,wide ? 20 : 17);
    self.edge.contentView = v;
    NSString *help = self.receiving ? @"结束并收下这一句，不粘贴" : @"悬停展开，右键可设置自动隐藏";
    VocoShelfButton *b = [self button:v rect:v.bounds title:text symbol:icon help:help action:@selector(edgeClick:)];
    b.layer.cornerRadius = v.layer.cornerRadius;
    b.imagePosition = wide ? NSImageLeading : NSImageAbove;
    b.image = symbol(icon,wide ? 16 : 18);
    styleButton(b,base,active || self.unsaved ? self.pressed : self.tint,active || self.unsaved ? self.contrast : self.primary);
    // 入口刚好出现在指针下时，等指针离开再启用悬停。
    self.waitForExit = NSPointInRect(NSEvent.mouseLocation,f);
    self.edgeArea = [self track:v];
    [self.edge orderFrontRegardless];
}
- (void)edgeClick:(id)sender {
    if (self.receiving) { if (self.onPin) self.onPin(); }
    else [self open];
}
// ==== 悬停预览。只对预览自动收起 ====
- (NSTrackingArea *)track:(NSView *)view {
    NSTrackingArea *area = [[NSTrackingArea alloc] initWithRect:NSZeroRect
        options:NSTrackingMouseEnteredAndExited|NSTrackingActiveAlways|NSTrackingInVisibleRect owner:self userInfo:nil];
    [view addTrackingArea:area];
    return area;
}
- (void)cancelHover {
    [self.hoverTimer invalidate];
    self.hoverTimer = nil;
}
- (void)mouseEntered:(NSEvent *)event {
    if (event.trackingArea == self.panelArea) { [self cancelHover]; return; }
    if (event.trackingArea != self.edgeArea || self.waitForExit || self.expanded || self.receiving || NSEvent.pressedMouseButtons) return;
    [self cancelHover];
    self.hoverTimer = [NSTimer scheduledTimerWithTimeInterval:0.20 target:self selector:@selector(preview:) userInfo:nil repeats:NO];
}
- (void)preview:(NSTimer *)timer {
    if (!self.edge.isVisible || self.expanded || self.receiving || self.edge.showingMenu || NSEvent.pressedMouseButtons ||
        !NSPointInRect(NSEvent.mouseLocation,self.edge.frame)) return;
    [self open];
    self.previewing = YES;
}
- (void)mouseExited:(NSEvent *)event {
    if (event.trackingArea == self.edgeArea) {
        // 「收下」切回数量时，重建视图也会发送退出事件。
        if (NSPointInRect(NSEvent.mouseLocation,self.edge.frame)) return;
        self.waitForExit = NO;
        [self cancelHover];
        return;
    }
    if (event.trackingArea == self.panelArea) [self scheduleReturn];
}
- (void)scheduleReturn {
    if (!self.previewing || self.pinned || !self.expanded) return;
    [self cancelHover];
    self.hoverTimer = [NSTimer scheduledTimerWithTimeInterval:0.36 target:self selector:@selector(returnPreview:) userInfo:nil repeats:NO];
}
- (void)returnPreview:(NSTimer *)timer {
    if (!self.previewing || self.pinned || !self.expanded || NSPointInRect(NSEvent.mouseLocation,self.panel.frame)) return;
    if (self.panel.showingMenu || NSEvent.pressedMouseButtons) { [self scheduleReturn]; return; }
    [self collapse];
}

// ==== 开合共用一条阻尼曲线。只变换窗口内的图层，命中区立即切换 ====
- (BOOL)reduceMotion { return NSWorkspace.sharedWorkspace.accessibilityDisplayShouldReduceMotion; }
- (void)finishMotion {
    [self.motion invalidate];
    self.motion = nil;
    self.edge.hasShadow = YES;
    self.edge.contentView.layer.borderWidth = shelfBorder;
    self.edge.contentView.alphaValue = 1;
    self.edge.contentView.layer.transform = CATransform3DIdentity;
    if (self.expanded) {
        [self.edge orderOut:nil];
        [self drawFold:0];
    } else {
        [self.panel orderOut:nil];
        self.panel.contentView = nil;
        self.shell = nil;
        self.list = nil;
        self.panelArea = nil;
        self.confirming = NO;
    }
}
- (void)drawFold:(CGFloat)p {
    self.fold = p;
    NSSize size = self.panel.frame.size;
    CGFloat w = size.width + (self.compact.width-size.width)*p;
    CGFloat h = size.height + (self.compact.height-size.height)*p;
    CGFloat sx = w/size.width, sy = h/size.height;
    CGFloat reveal = MIN(1,MAX(0,(p-0.87)/0.13));
    [CATransaction begin];
    [CATransaction setDisableActions:YES];
    // 固定视图布局，避免 AppKit 按缩小后的可见区提前裁掉按钮。
    CGFloat dy = (size.height-h)/2;
    if (_edgeState.revealed && self.edge.isVisible) {
        dy += (NSMidY(self.panel.frame)-NSMidY(self.edge.frame))*p;
    }
    CATransform3D shift = CATransform3DMakeTranslation(size.width-w,dy,0);
    self.panel.contentView.layer.sublayerTransform = CATransform3DScale(shift,sx,sy,1);
    CGFloat radius = self.edge.isVisible ? self.edge.contentView.layer.cornerRadius : 17;
    self.shell.layer.cornerRadius = (21+(radius-21)*p)/MAX(sx,sy);
    self.shell.layer.sublayerTransform = CATransform3DMakeScale(MIN(1,sy/sx),MIN(1,sx/sy),1);
    self.shell.subviews.firstObject.alphaValue = MIN(1,MAX(0,(0.91-p)/0.48));
    self.shell.alphaValue = 1-reveal;
    self.edge.contentView.alphaValue = reveal;
    // 两个窗口交叠时只留一圈轮廓和阴影。
    if (self.edge.hasShadow != (p >= 0.985)) {
        self.edge.hasShadow = p >= 0.985;
        self.edge.contentView.layer.borderWidth = self.edge.hasShadow ? shelfBorder : 0;
    }
    // 到达后入口轻压约两点。真实点击区域不移动。
    CGFloat press = MAX(0,p-1)*5;
    CATransform3D inset = CATransform3DMakeTranslation(self.compact.width*press,self.compact.height*press/2,0);
    self.edge.contentView.layer.transform = CATransform3DScale(inset,1-press,1-press,1);
    [CATransaction commit];
}
- (void)advanceMotion:(CADisplayLink *)link {
    if (link != self.motion) return;
    BOOL opening = self.expanded;
    double now = CACurrentMediaTime();
    // 首次建窗会延迟第一个刷新回调，避免跳过弹簧的加速段。
    if (self.firstFrame) {
        self.firstFrame = NO;
        self.began = MAX(self.began,now-0.016);
    }
    double t = now-self.began;
    if (t >= (opening ? 0.17 : 0.32) || self.reduceMotion) { [self finishMotion]; return; }
    // 单位质量弹簧的解析解。用真实时间采样，刷新率不改变轨迹。
    double residual = exp(-21*t)*(cos(14*t)+1.5*sin(14*t));
    CGFloat p = opening ? self.fromFold*residual : 1-(1-self.fromFold)*residual;
    [self drawFold:MAX(0,p)];
}
- (void)animateFrom:(CGFloat)start {
    [self.motion invalidate];
    self.began = CACurrentMediaTime();
    if (self.receiving || self.reduceMotion || start == (self.expanded ? 0 : 1)) {
        [self finishMotion];
        return;
    }
    self.firstFrame = YES;
    self.fromFold = start;
    [self drawFold:start];
    self.motion = [self.panel displayLinkWithTarget:self selector:@selector(advanceMotion:)];
    [self.motion addToRunLoop:NSRunLoop.mainRunLoop forMode:NSRunLoopCommonModes];
}
- (void)open {
    if (self.receiving) return;
    [self cancelHover];
    self.previewing = NO;
    if (self.expanded) { [self.panel orderFrontRegardless]; return; }
    self.arrived = NO;
    ++self.arrival;
    BOOL reversing = self.motion != nil;
    self.screen = self.pointerScreen;
    BOOL fromEdge = self.edge.isVisible && [self.edge.screen isEqual:self.screen];
    CGFloat start = reversing ? self.fold : (fromEdge ? 1 : 0.12);
    if (!reversing || self.confirming || !fromEdge) {
        self.compact = self.edge.isVisible ? self.edge.frame.size : NSMakeSize(46,60);
        [self render:YES];
    }
    if (!fromEdge) [self.edge orderOut:nil];
    self.edge.ignoresMouseEvents = YES;
    self.panel.ignoresMouseEvents = NO;
    [self.panel orderFrontRegardless];
    [self animateFrom:start];
    __weak VocoShelfPanel *weak = self;
    NSEventMask mask = NSEventMaskLeftMouseDown|NSEventMaskRightMouseDown;
    if (!self.clickMonitor) self.clickMonitor = [NSEvent addGlobalMonitorForEventsMatchingMask:mask handler:^(NSEvent *e) {
        if (!weak.pinned) [weak collapse];
    }];
    if (!self.localMonitor) self.localMonitor = [NSEvent addLocalMonitorForEventsMatchingMask:mask|NSEventMaskKeyDown handler:^NSEvent *(NSEvent *e) {
        if (e.type == NSEventTypeKeyDown) {
            if (e.keyCode == 53) { [weak collapse]; return nil; }
        } else if (e.window != weak.panel && !weak.pinned) [weak collapse];
        else if (weak.previewing && e.type == NSEventTypeLeftMouseDown &&
                 CACurrentMediaTime()-weak.began < 0.35 && NSPointInRect(NSEvent.mouseLocation,weak.edge.frame)) {
            // 悬停刚触发展开时，补点入口不能误删或复制下方的条目。
            weak.previewing = NO;
            return nil;
        }
        return e;
    }];
}
- (void)collapse {
    if (!self.expanded) return;
    [self cancelHover];
    self.previewing = NO;
    if (self.clickMonitor) [NSEvent removeMonitor:self.clickMonitor];
    if (self.localMonitor) [NSEvent removeMonitor:self.localMonitor];
    self.clickMonitor = self.localMonitor = nil;
    CGFloat start = self.fold;
    [self.motion invalidate];
    self.motion = nil;
    self.panel.ignoresMouseEvents = YES;
    _edgeState = (VocoShelfEdgeState){ .waitForExit = self.autoHide };
    [self refreshEdge];
    self.compact = self.edge.isVisible ? self.edge.frame.size : NSMakeSize(46,60);
    [self animateFrom:start];
}
- (void)togglePin:(id)sender { self.pinned = !self.pinned; [self render:NO]; }
- (void)toggleMode:(id)sender { if (self.onEdit) self.onEdit(VOCO_EV_SHELF_TOGGLE,0); }
- (void)apply:(NSArray<NSString *> *)items change:(NSInteger)change saved:(BOOL)saved {
    self.items = items;
    self.unsaved = !saved;
    self.confirming = NO;
    self.waiting = NO;
    if (self.expanded) {
        [self render:change==1];
        if (!self.unsaved && change == 1) [self feedback:[NSString stringWithFormat:@"已收下第 %lu 条",self.count]];
        return;
    }
    if (change == 1) {
        self.arrived = YES;
        NSUInteger stamp = ++self.arrival;
        dispatch_after(dispatch_time(DISPATCH_TIME_NOW, 1200*NSEC_PER_MSEC),dispatch_get_main_queue(),^{
            if (self.arrival != stamp) return;
            self.arrived = NO;
            if (!self.expanded) [self refreshEdge];
        });
    }
    [self refreshEdge];
}

// ==== 内容与操作 ====
- (NSString *)footnote {
    if (self.unsaved) return @"未写入磁盘，请先复制";
    return self.count ? @"单击复制或拖到输入框 · 全部复制按收纳顺序" : @"收下的文字仅保存在这台 Mac 上";
}
- (void)render:(BOOL)latest {
    if (self.motion) [self finishMotion];
    self.confirming = NO;
    CGFloat old = latest ? 0 : self.list.contentView.bounds.origin.y;
    CGFloat height = MIN(484, self.screen.visibleFrame.size.height-32);
    [self.panel setFrame:[self frameFor:NSMakeSize(360,height)] display:NO];
    self.panel.appearance = [NSAppearance appearanceNamed:self.dark ? NSAppearanceNameDarkAqua : NSAppearanceNameAqua];
    VocoTopDown *host = [[VocoTopDown alloc] initWithFrame:(NSRect){NSZeroPoint,self.panel.frame.size}];
    host.wantsLayer = YES;
    self.panelArea = [self track:host];
    self.shell = canvas(self.panel,ink(self.dark ? 0x111111 : 0xf5f5f5),21);
    self.panel.contentView = host;
    [host addSubview:self.shell];
    VocoTopDown *root = [[VocoTopDown alloc] initWithFrame:host.bounds];
    root.wantsLayer = YES;
    [self.shell addSubview:root];
    NSImageView *mark = [NSImageView imageViewWithImage:symbol(@"tray.full.fill",19)];
    mark.frame = NSMakeRect(17,18,25,24);
    mark.contentTintColor = self.accent;
    [root addSubview:mark];
    label(root,NSMakeRect(49,17,70,26),@"收纳篮",18,NSFontWeightSemibold,self.primary);
    label(root,NSMakeRect(115,20,90,21),[NSString stringWithFormat:@"%lu 条",self.count],13,NSFontWeightMedium,self.subtle);
    VocoShelfButton *pin = [self button:root rect:NSMakeRect(277,14,31,31) title:@""
        symbol:self.pinned ? @"pin.fill" : @"pin" help:self.pinned ? @"取消置顶" : @"切换应用时保持展开" action:@selector(togglePin:)];
    if (self.pinned) styleButton(pin,self.tint,self.tint,self.accent);
    [self button:root rect:NSMakeRect(314,14,31,31) title:@"" symbol:@"chevron.right" help:@"收起到右侧" action:@selector(collapse)];
    label(root,NSMakeRect(18,60,218,21),@"连续收纳",14,NSFontWeightMedium,self.collecting ? self.accent : self.primary);
    label(root,NSMakeRect(18,81,274,19),self.collecting ? @"每句都进篮子，不粘贴到输入框" : @"听写时按 Tab，只收下这一句",12,NSFontWeightRegular,self.subtle);
    VocoShelfButton *toggle = [self button:root rect:NSMakeRect(298,67,44,24) title:@"" symbol:nil
                                     help:@"连续收纳" action:@selector(toggleMode:)];
    toggle.layer.cornerRadius = 12;
    NSColor *track = self.collecting ? self.primary : ink(self.dark ? 0x444444 : 0xcccccc);
    styleButton(toggle,track,track,NSColor.whiteColor);
    [toggle setButtonType:NSButtonTypePushOnPushOff];
    [toggle setAccessibilityRole:NSAccessibilityCheckBoxRole];
    CALayer *thumb = [CALayer layer];
    thumb.frame = NSMakeRect(self.collecting ? 22 : 2, 2, 20, 20);
    thumb.backgroundColor = self.collecting ? self.contrast.CGColor : NSColor.whiteColor.CGColor;
    thumb.cornerRadius = 10;
    thumb.shadowOpacity = 0.14;
    thumb.shadowOffset = CGSizeMake(0,-1);
    thumb.shadowRadius = 2;
    [toggle.layer addSublayer:thumb];
    toggle.state = self.collecting ? NSControlStateValueOn : NSControlStateValueOff;


    self.list = [[NSScrollView alloc] initWithFrame:NSMakeRect(12,112,336,height-200)];
    self.list.hasVerticalScroller = YES;
    self.list.autohidesScrollers = YES;
    self.list.drawsBackground = NO;
    self.list.borderType = NSNoBorder;
    [root addSubview:self.list];
    CGFloat w = self.list.contentSize.width;
    VocoTopDown *doc = [[VocoTopDown alloc] initWithFrame:NSMakeRect(0,0,w,1)];
    CGFloat y = 0;
    // 只反转显示次序。复制、删除与序号共用原始索引。
    for (NSUInteger remaining = self.count; remaining > 0; --remaining) {
        NSUInteger i = remaining - 1;
        NSString *s = self.items[i];
        CGFloat lineWidth = w-66;
        NSFont *font = [NSFont systemFontOfSize:14];
        CGFloat h = ceil([s boundingRectWithSize:NSMakeSize(lineWidth-5,CGFLOAT_MAX)
            options:NSStringDrawingUsesLineFragmentOrigin|NSStringDrawingUsesFontLeading
            attributes:@{NSFontAttributeName:font}].size.height);
        CGFloat cellH = MAX(80,h+53);
        VocoTopDown *row = [[VocoTopDown alloc] initWithFrame:NSMakeRect(0,y,w,cellH)];
        row.wantsLayer = YES;
        row.layer.cornerRadius = 13;
        row.layer.backgroundColor = self.card.CGColor;
        [doc addSubview:row];
        NSTextField *seq = label(row,NSMakeRect(12,12,50,18),[NSString stringWithFormat:@"%02lu",i+1],12,NSFontWeightMedium,self.accent);
        seq.font = [NSFont monospacedDigitSystemFontOfSize:12 weight:NSFontWeightSemibold];
        NSTextField *body = label(row,NSMakeRect(12,34,lineWidth,cellH-39),s,14,NSFontWeightRegular,self.primary);
        body.lineBreakMode = NSLineBreakByWordWrapping;
        body.maximumNumberOfLines = 0;
        body.cell.wraps = YES;
        body.cell.scrollable = NO;
        NSImageView *copy = [NSImageView imageViewWithImage:symbol(@"doc.on.doc",14)];
        copy.frame = NSMakeRect(w-37,cellH-34,22,20);
        copy.contentTintColor = self.accent;
        [row addSubview:copy];
        VocoShelfRowButton *hit = [[VocoShelfRowButton alloc] initWithFrame:row.bounds];
        [self attach:hit to:row title:@"" symbol:nil help:@"单击复制，或拖到输入框" action:@selector(copyOne:)];
        hit.text = s;
        hit.tag = i;
        hit.layer.cornerRadius = 13;
        [hit setAccessibilityLabel:[NSString stringWithFormat:@"复制第 %lu 条，%@",i+1,s]];
        styleButton(hit,NSColor.clearColor,[self.accent colorWithAlphaComponent:0.07],self.accent);
        VocoShelfButton *remove = [self button:row rect:NSMakeRect(w-40,3,30,28) title:@"" symbol:@"xmark" help:@"从收纳篮移除" action:@selector(removeOne:)];
        remove.image = symbol(@"xmark",11);
        remove.tag = i;
        y += cellH+8;
    }
    if (!self.count) {
        CGFloat mid = self.list.contentSize.height/2;
        for (int i=-1;i<=1;i++) {
            NSImageView *sheet = [NSImageView imageViewWithImage:symbol(@"text.bubble.fill",39)];
            sheet.frame = NSMakeRect(w/2-28+24*i,mid-61+abs(i)*8,56,52);
            sheet.frameCenterRotation = -i*13;
            sheet.contentTintColor = i ? [self.accent colorWithAlphaComponent:0.26] : self.accent;
            [doc addSubview:sheet];
        }
        label(doc,NSMakeRect(0,mid+6,w,24),@"想稍后再发的话，先放在这里",15,NSFontWeightMedium,self.primary).alignment = NSTextAlignmentCenter;
        label(doc,NSMakeRect(0,mid+34,w,22),@"点一条复制，也可以一次复制全部",13,NSFontWeightRegular,self.subtle).alignment = NSTextAlignmentCenter;
    }
    CGFloat contentH = MAX(y-8,self.list.contentSize.height);
    doc.frame = NSMakeRect(0,0,w,contentH);
    self.list.documentView = doc;
    [doc scrollPoint:NSMakePoint(0,MIN(old,contentH-self.list.contentSize.height))];
    self.hint = label(root,NSMakeRect(18,height-78,322,20),[self footnote],12,NSFontWeightRegular,
        self.unsaved ? self.primary : self.subtle);
    self.clearButton = [self button:root rect:NSMakeRect(12,height-54,74,38) title:@"清空" symbol:nil help:@"清空收纳篮" action:@selector(clear:)];
    self.clearButton.hidden = !self.count;
    self.confirmButton = [self button:root rect:NSMakeRect(86,height-54,84,38) title:@"确认清空" symbol:nil help:@"确认删除所有条目" action:@selector(confirmClear:)];
    self.confirmButton.hidden = YES;
    styleButton(self.confirmButton,self.primary,self.pressed,self.contrast);
    self.allButton = [self button:root rect:NSMakeRect(174,height-54,172,38) title:@"全部复制" symbol:@"doc.on.doc" help:@"从最早到最新，按段落复制全部" action:@selector(copyAll:)];
    self.allButton.enabled = self.count > 0;
    styleButton(self.allButton,self.count ? self.primary : self.subtle,self.pressed,self.contrast);
}
- (void)feedback:(NSString *)message {
    NSUInteger ticket = ++self.feedback;
    self.hint.stringValue = message;
    self.hint.textColor = self.accent;
    dispatch_after(dispatch_time(DISPATCH_TIME_NOW, 1700*NSEC_PER_MSEC),dispatch_get_main_queue(),^{
        if (self.feedback != ticket || self.confirming) return;
        self.hint.stringValue = self.footnote;
        self.hint.textColor = self.unsaved ? self.primary : self.subtle;
    });
}
- (void)copyText:(NSString *)text message:(NSString *)message {
    NSPasteboard *pb = NSPasteboard.generalPasteboard;
    [pb clearContents];
    [self feedback:[pb setString:text forType:NSPasteboardTypeString] ? message : @"复制失败，请重试"];
}
- (void)copyOne:(NSButton *)button {
    if (button.tag < 0 || button.tag >= self.count) return;
    if (self.confirming) [self clear:nil];
    [self copyText:self.items[button.tag] message:[NSString stringWithFormat:@"已复制第 %ld 条",button.tag+1]];
}
- (void)copyAll:(id)sender {
    if (self.confirming) return;
    if (self.count) [self copyText:[self.items componentsJoinedByString:@"\n\n"]
        message:[NSString stringWithFormat:@"已复制全部 %lu 条",self.count]];
}
- (void)removeOne:(NSButton *)sender {
    if (!self.waiting && self.onEdit && sender.tag >= 0 && sender.tag < self.count) {
        self.waiting = YES;
        self.onEdit(VOCO_EV_SHELF_REMOVE,(int32_t)sender.tag);
    }
}
- (void)clear:(id)sender {
    self.confirming = !self.confirming;
    ++self.feedback;
    self.hint.stringValue = self.confirming ? @"清空后无法恢复，确定清空吗？" : self.footnote;
    self.hint.textColor = self.confirming ? self.primary : self.subtle;
    self.clearButton.title = self.confirming ? @"取消" : @"清空";
    self.clearButton.toolTip = self.clearButton.title;
    [self.clearButton setAccessibilityLabel:self.clearButton.title];
    self.allButton.hidden = self.confirming;
    self.confirmButton.hidden = !self.confirming;
    styleButton(self.clearButton,NSColor.clearColor,self.tint,self.subtle);
}
- (void)confirmClear:(id)sender {
    if (!self.confirming || self.waiting || !self.onEdit) return;
    self.waiting = YES;
    self.onEdit(VOCO_EV_SHELF_CLEAR,(int32_t)self.count);
}
@end

void voco_shelf_sync(const char *path, const char *json, int32_t change) {
    NSData *data = [NSData dataWithBytes:json length:strlen(json)];
    id obj = [NSJSONSerialization JSONObjectWithData:data options:0 error:nil];
    if (![obj isKindOfClass:NSDictionary.class] || ![obj[@"entries"] isKindOfClass:NSArray.class]) return;
    NSArray *items = obj[@"entries"];
    for (id item in items) if (![item isKindOfClass:NSString.class]) return;
    BOOL saved = path && *path && (!change || voco_save_private(@(path),data));
    dispatch_async(dispatch_get_main_queue(),^{
        [VocoShelfPanel.shared apply:items change:change saved:saved];
    });
}
void voco_shelf_open(void) {
    dispatch_async(dispatch_get_main_queue(),^{ [VocoShelfPanel.shared open]; });
}
