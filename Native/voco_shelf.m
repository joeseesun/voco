// [INPUT]: 读取 Blood 的收纳快照、显隐偏好和当前听写状态。使用本机私有文件写入接口。
// [OUTPUT]: 展开或点按时接管设置快捷键。按落盘结果显示到达提示。逆序按需显示收纳条目。原位切换置顶。支持单条与整篮拖出。整篮拖出和复制共用正序合并稿。
// [POS]: 应用隐藏时独立显示入口和篮子。主线程优先保留指针下的按钮，分发单击与辅助点按。各屏右边缘中段按指针停留位置临时定位，拖动才保存位置。条目索引始终来自 Blood。
// [PROTOCOL]: Update this header on change, then check AGENTS.md
#import "voco_shelf.h"
#import "voco_shelf_handle.h"
#import "voco_private.h"
#import <QuartzCore/QuartzCore.h>
#include <unistd.h>
#include <sys/stat.h>

// ==== 面板与控件 ====
@interface VocoFloatingPanel : NSPanel
@property(nonatomic,weak) VocoShelfPanel *shelf;
@property(nonatomic) BOOL showingMenu;
@property(nonatomic) BOOL shortcutFocused;
@end
@implementation VocoFloatingPanel
- (void)sendEvent:(NSEvent *)event {
    if (event.type == NSEventTypeLeftMouseDown || event.type == NSEventTypeRightMouseDown)
        self.shortcutFocused = YES;
    BOOL controlClick = event.type == NSEventTypeLeftMouseDown && (event.modifierFlags & NSEventModifierFlagControl);
    if (!controlClick && event.type != NSEventTypeRightMouseDown) { [super sendEvent:event]; return; }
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
    // 后台登录或隐藏启动时，入口和展开面板都不能随设置窗口隐藏。
    p.canHide = NO;
    p.hidesOnDeactivate = NO;
    p.releasedWhenClosed = NO;
    p.animationBehavior = NSWindowAnimationBehaviorNone;
    p.collectionBehavior = NSWindowCollectionBehaviorCanJoinAllSpaces | NSWindowCollectionBehaviorFullScreenAuxiliary |
                           NSWindowCollectionBehaviorStationary | NSWindowCollectionBehaviorIgnoresCycle;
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

#import "voco_shelf_list.h"

// ==== 收纳篮 ====
@interface VocoShelfPanel ()
@property(nonatomic,strong) VocoFloatingPanel *panel;
@property(nonatomic,strong) VocoFloatingPanel *edge;
@property(nonatomic,weak) VocoShelfHandle *entryHandle;
@property(nonatomic) VocoShelfEdgeState edgeState;
@property(nonatomic,copy) NSArray<NSValue *> *rightStrips;
@property(nonatomic) NSRect homeZone;
@property(nonatomic) BOOL pendingEntry;
@property(nonatomic,strong) NSScreen *screen;
@property(nonatomic,strong) NSScrollView *list;
@property(nonatomic,strong) VocoShelfRows *rows;
@property(nonatomic,weak) VocoShelfButton *pinButton;
@property(nonatomic,copy) NSArray<NSString *> *items;
@property(nonatomic,strong) NSTextField *hint;
@property(nonatomic,strong) VocoShelfButton *clearButton;
@property(nonatomic,strong) VocoShelfRowButton *allButton;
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
@property(nonatomic) CFTimeInterval nextEdgeCheck;
@property(nonatomic,strong) NSValue *arrivalPoint;
@property(nonatomic,copy) NSDictionary *position;
@property(nonatomic,strong) NSValue *revealPoint;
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
        _position = [NSUserDefaults.standardUserDefaults dictionaryForKey:shelfPositionKey];
        [self selectScreen];
        _panel = surface();
        _edge = surface();
        _edge.level = NSStatusWindowLevel;
        _edge.shelf = _panel.shelf = self;
        _panel.title = @"Voco 收纳篮";
        _edge.title = @"Voco 收纳入口";
        [[NSNotificationCenter defaultCenter] addObserver:self selector:@selector(screensChanged:)
            name:NSApplicationDidChangeScreenParametersNotification object:nil];
        NSNotificationCenter *workspace = NSWorkspace.sharedWorkspace.notificationCenter;
        [workspace addObserver:self selector:@selector(workspaceChanged:)
            name:NSWorkspaceDidActivateApplicationNotification object:nil];
        [workspace addObserver:self selector:@selector(workspaceChanged:)
            name:NSWorkspaceActiveSpaceDidChangeNotification object:nil];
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
// 屏幕布局由系统通知失效。常规采样不查询 NSScreen 列表与 Dock 留白。
- (BOOL)atRightEdge:(NSPoint)point {
    if (!_rightStrips) {
        NSMutableArray *strips = [NSMutableArray array];
        for (NSScreen *screen in NSScreen.screens)
            [strips addObject:[NSValue valueWithRect:shelfRightStrip(screen.frame)]];
        _rightStrips = strips.copy;
    }
    for (NSValue *strip in _rightStrips) if (NSPointInRect(point,strip.rectValue)) return YES;
    return NO;
}
- (void)selectScreen {
    for (NSScreen *screen in NSScreen.screens) {
        if ([self.position[@"display"] isEqual:screen.deviceDescription[@"NSScreenNumber"]]) {
            self.screen = screen;
            return;
        }
    }
    self.screen = shelfScreenAt(NSEvent.mouseLocation);
}
- (NSScreen *)activeScreen {
    NSValue *anchor = self.revealPoint ?: self.arrivalPoint;
    return anchor ? shelfScreenAt(anchor.pointValue) : self.screen;
}
- (NSRect)frameFor:(NSSize)size {
    NSRect area = self.activeScreen.visibleFrame;
    NSValue *anchor = self.revealPoint ?: self.arrivalPoint;
    NSPoint center = anchor ? NSMakePoint(NSMaxX(area),anchor.pointValue.y) : shelfCenter(self.position,area);
    return shelfFit(center,size,area);
}
- (VocoShelfHandle *)handle:(NSRect)rect {
    VocoShelfHandle *handle = [[VocoShelfHandle alloc] initWithFrame:rect];
    __weak VocoShelfPanel *weak = self;
    handle.didFinish = ^(NSWindow *window, BOOL moved) {
        if (moved && window.screen) {
            weak.screen = window.screen;
            weak.homeZone = NSZeroRect;
            weak.revealPoint = nil;
            weak.arrivalPoint = nil;
            weak.position = shelfPosition(window.frame,window.screen);
            [NSUserDefaults.standardUserDefaults setObject:weak.position forKey:shelfPositionKey];
        }
        if (window == weak.edge && weak.pendingEntry) [weak refreshEdge];
    };
    return handle;
}
- (void)screensChanged:(NSNotification *)note {
    _rightStrips = nil;
    self.arrivalPoint = nil;
    [self finishMotion];
    [self selectScreen];
    self.revealPoint = nil;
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
    item.toolTip = self.autoHide ? @"让小篮子保持显示" : @"隐藏后，在屏幕右边缘中段或原位稍停即可唤出";
}
- (void)toggleVisibility:(id)sender {
    self.autoHide = !self.autoHide;
    if (self.onEdit) self.onEdit(VOCO_EV_SHELF_AUTO_HIDE,self.autoHide);
}
- (NSRect)revealZone {
    if (!NSIsEmptyRect(_homeZone)) return _homeZone;
    NSScreen *screen = self.activeScreen;
    NSRect button = self.edge.isVisible ? self.edge.frame : [self frameFor:self.entrySize];
    _homeZone = shelfRevealZone(button,screen.visibleFrame,screen.frame);
    return _homeZone;
}
// 在外面收起后，第一次移回就能唤出。指针仍在原位时避免立即弹回。
- (void)resetEdgeAt:(NSPoint)point {
    BOOL inside = [self atRightEdge:point] || NSPointInRect(point,[self revealZone]);
    _edgeState = (VocoShelfEdgeState){ .waitForExit = self.autoHide && inside, .candidate = point };
}
- (void)setAutoHide:(BOOL)value {
    if (_autoHide == value) return;
    _autoHide = value;
    self.arrived = NO;
    self.arrivalPoint = nil;
    ++self.arrival;
    self.revealPoint = nil;
    if (value) {
        self.pinned = NO;
        [self collapse];
        [self finishMotion];
    }
    [self resetEdgeAt:NSEvent.mouseLocation];
    [self refreshEdge];
}
- (void)checkScreenEdge {
    [self trackPointer:NSEvent.mouseLocation dragging:NSEvent.pressedMouseButtons != 0 now:CACurrentMediaTime()];
}
- (void)trackPointer:(NSPoint)point dragging:(BOOL)dragging now:(CFTimeInterval)now {
    if (self.expanded || self.motion || self.edge.showingMenu || self.panel.showingMenu) return;
    // 系统切换空间或遮挡入口时，逻辑上的“已显示”不能代替窗口状态。
    if (_edgeState.revealed && !dragging && ([self atRightEdge:point] || NSPointInRect(point,self.edge.frame))) {
        if (!self.edge.isVisible) [self refreshEdge];
        if (self.edge.alphaValue < 1 || now >= self.nextEdgeCheck) {
            self.nextEdgeCheck = now + 0.4;
            if (!self.edge.isOnActiveSpace || !(self.edge.occlusionState & NSWindowOcclusionStateVisible)
                || self.edge.alphaValue < 1) {
                self.edge.alphaValue = 1;
                [self.edge orderFrontRegardless];
            }
        }
    }
    // 常显和自动隐藏共用每块屏幕的右缘中段。
    VocoShelfHit hit = ShelfOutside;
    if (self.edge.isVisible && NSPointInRect(point,self.edge.frame)) {
        // 触发区覆盖按钮的一部分。此时保留原按钮，避免点击前移位或重建。
        hit = _edgeState.revealed ? ShelfNearButton : ShelfOutside;
    } else if ([self atRightEdge:point]) {
        BOOL moved = !self.revealPoint || shelfMoved(point,self.revealPoint.pointValue);
        hit = _edgeState.revealed && moved ? ShelfNewAnchor : ShelfRightEdge;
    } else if ((self.autoHide || _edgeState.revealed) && NSPointInRect(point,[self revealZone])) {
        hit = ShelfNearButton;
    }
    if (!voco_shelf_track_edge(&_edgeState,point,hit,dragging,now)) return;
    self.revealPoint = (hit == ShelfRightEdge || hit == ShelfNewAnchor) ? [NSValue valueWithPoint:point] : nil;
    // 换位只移动已有窗口，保留按钮、跟踪区、提示和辅助功能对象。
    if (self.edge.isVisible && (_edgeState.revealed || (!self.autoHide && !self.emptyEntry))) {
        _homeZone = NSZeroRect;
        [self.edge setFrameOrigin:[self frameFor:self.edge.frame.size].origin];
        if (_edgeState.revealed) [self.edge orderFrontRegardless];
    } else {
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
        self.arrivalPoint = nil;
        if (!self.autoHide) [self selectScreen];
        if (self.expanded) { [self collapse]; return; }
    }
    [self refreshEdge];
}
- (BOOL)wideEntry {
    return self.receiving || self.arrived || self.unsaved || (self.collecting && !self.count);
}
- (NSSize)entrySize {
    if (self.wideEntry) return NSMakeSize(self.receiving ? 92 : 130,40);
    return NSMakeSize(self.count < 100 ? 46 : 62,60);
}
- (BOOL)emptyEntry {
    return !self.count && !self.collecting && !self.receiving && !self.unsaved;
}
- (void)refreshEdge {
    _homeZone = NSZeroRect;
    _pendingEntry = self.entryHandle.trackingPress && !self.receiving && self.edge.isVisible;
    if (_pendingEntry) return;
    if (self.motion) [self finishMotion];
    self.edge.ignoresMouseEvents = NO;
    if (self.expanded || (!self.arrived && !_edgeState.revealed && (self.autoHide || self.emptyEntry))) {
        [self.edge orderOut:nil];
        return;
    }
    BOOL active = self.receiving || self.arrived || self.collecting;
    BOOL wide = self.wideEntry;
    NSString *text = self.receiving ? @"收下" : (self.unsaved ? @"未保存" :
        (self.arrived ? [NSString stringWithFormat:@"已收下 · %lu",self.count] : [NSString stringWithFormat:@"%lu",self.count]));
    if (self.collecting && !self.count && !self.unsaved && !self.receiving) text = @"连续收纳";
    NSString *icon = self.receiving ? @"tray.and.arrow.down.fill" : (self.arrived ? @"checkmark" : @"tray.full.fill");
    if (self.unsaved && !self.receiving) icon = @"exclamationmark.triangle";
    NSColor *base = active || self.unsaved ? self.accent : self.card;
    NSRect f = [self frameFor:self.entrySize];
    [self.edge setFrame:f display:NO];
    VocoTopDown *v = canvas(self.edge,base,wide ? 20 : 17);
    self.edge.contentView = v;
    NSString *help = self.receiving ? @"结束并收下这一句，不粘贴" : @"单击展开，拖动移位，右键设置自动隐藏";
    VocoShelfHandle *handle = self.receiving ? nil : [self handle:v.bounds];
    self.entryHandle = handle;
    VocoShelfButton *b = handle ?: [[VocoShelfButton alloc] initWithFrame:v.bounds];
    [self attach:b to:v title:text symbol:icon help:help action:@selector(edgeClick:)];
    b.layer.cornerRadius = v.layer.cornerRadius;
    b.imagePosition = wide ? NSImageLeading : NSImageAbove;
    b.image = symbol(icon,wide ? 16 : 18);
    styleButton(b,base,active || self.unsaved ? self.pressed : self.tint,active || self.unsaved ? self.contrast : self.primary);
    self.edge.alphaValue = 1;
    [self.edge orderFrontRegardless];
}
- (void)edgeClick:(id)sender {
    if (self.receiving) { if (self.onPin) self.onPin(); }
    else [self open];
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
        if (!_edgeState.revealed) self.revealPoint = nil;
        self.panel.contentView = nil;
        self.shell = nil;
        self.list = nil;
        self.hint = nil;
        self.clearButton = nil;
        self.confirmButton = nil;
        self.allButton = nil;
        ++self.feedback;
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
    NSRect target = self.edge.isVisible ? self.edge.frame : [self frameFor:self.compact];
    CGFloat dx = NSMinX(target)-NSMinX(self.panel.frame);
    CGFloat dy = NSMaxY(self.panel.frame)-NSMaxY(target);
    CATransform3D shift = CATransform3DMakeTranslation(dx*p,dy*p,0);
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
    CATransform3D inset = CATransform3DMakeTranslation(self.compact.width*press/2,self.compact.height*press/2,0);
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
// ==== 非激活面板保留原输入框。置顶只保留可见性 ====
- (void)workspaceChanged:(NSNotification *)note { self.panel.shortcutFocused = NO; }
- (BOOL)shortcutFocused { return self.panel.shortcutFocused && self.expanded; }
- (void)leaveShelf {
    self.panel.shortcutFocused = NO;
    if (!self.pinned) [self collapse];
}
- (void)open {
    if (self.receiving) return;
    self.panel.shortcutFocused = YES;
    if (self.expanded) { [self.panel orderFrontRegardless]; return; }
    if (self.arrivalPoint && !self.revealPoint) self.revealPoint = self.arrivalPoint;
    self.arrivalPoint = nil;
    self.arrived = NO;
    self.pendingEntry = NO;
    ++self.arrival;
    BOOL reversing = self.motion != nil;
    if (!self.edge.isVisible && !self.autoHide) [self selectScreen];
    BOOL fromEdge = self.edge.isVisible && [self.edge.screen isEqual:self.activeScreen];
    CGFloat start = reversing ? self.fold : (fromEdge ? 1 : 0.12);
    if (!reversing || self.confirming || !fromEdge) {
        self.compact = self.edge.isVisible ? self.edge.frame.size : self.entrySize;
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
        [weak leaveShelf];
    }];
    if (!self.localMonitor) self.localMonitor = [NSEvent addLocalMonitorForEventsMatchingMask:mask|NSEventMaskKeyDown handler:^NSEvent *(NSEvent *e) {
        if (e.type == NSEventTypeKeyDown) {
            if (e.keyCode == 53) { [weak collapse]; return nil; }
        } else if (e.window != weak.panel) [weak leaveShelf];
        return e;
    }];
}
- (void)collapse {
    self.panel.shortcutFocused = NO;
    if (!self.expanded) return;
    if (self.clickMonitor) [NSEvent removeMonitor:self.clickMonitor];
    if (self.localMonitor) [NSEvent removeMonitor:self.localMonitor];
    self.clickMonitor = self.localMonitor = nil;
    CGFloat start = self.fold;
    [self.motion invalidate];
    self.motion = nil;
    self.panel.ignoresMouseEvents = YES;
    // 跨屏唤出的面板先在本屏收起。常显入口等指针离开后再回到保存位置。
    [self resetEdgeAt:NSEvent.mouseLocation];
    if (!self.autoHide && self.revealPoint) _edgeState.revealed = YES;
    [self refreshEdge];
    self.compact = self.edge.isVisible ? self.edge.frame.size : self.entrySize;
    [self animateFrom:start];
}
- (void)togglePin:(id)sender {
    self.pinned = !self.pinned;
    [self updatePin];
}
- (void)updatePin {
    self.pinButton.image = symbol(self.pinned ? @"pin.fill" : @"pin",14);
    self.pinButton.toolTip = self.pinned ? @"取消置顶" : @"切换应用时保持展开";
    [self.pinButton setAccessibilityLabel:self.pinButton.toolTip];
    NSColor *base = self.pinned ? self.tint : NSColor.clearColor;
    styleButton(self.pinButton,base,self.tint,self.pinned ? self.primary : self.subtle);
}
- (void)toggleMode:(id)sender { if (self.onEdit) self.onEdit(VOCO_EV_SHELF_TOGGLE,0); }
- (void)apply:(NSArray<NSString *> *)items change:(NSInteger)change saved:(BOOL)saved {
    self.items = items;
    if (!self.expanded && self.rows.items != self.items) self.rows = nil;
    if (change != 1) { self.arrived = NO; self.arrivalPoint = nil; ++self.arrival; }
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
        if (self.autoHide && !_edgeState.revealed) {
            self.arrivalPoint = [NSValue valueWithPoint:NSEvent.mouseLocation];
        }
        NSUInteger stamp = ++self.arrival;
        dispatch_after(dispatch_time(DISPATCH_TIME_NOW, 1200*NSEC_PER_MSEC),dispatch_get_main_queue(),^{
            if (self.arrival != stamp) return;
            self.arrived = NO;
            self.arrivalPoint = nil;
            if (!self.expanded) [self refreshEdge];
        });
    }
    [self refreshEdge];
    if (change == 1 && saved && self.edge.isVisible && !self.pendingEntry && !self.reduceMotion) {
        // 收下后向右落入，轻回弹。只变换图层，不移动实际点击区域。
        CAKeyframeAnimation *arrival = [CAKeyframeAnimation animationWithKeyPath:@"transform.translation.x"];
        arrival.values = @[@(-42), @4, @(-2), @0];
        arrival.keyTimes = @[@0, @0.58, @0.82, @1];
        arrival.duration = 0.38;
        arrival.calculationMode = kCAAnimationCubic;
        [self.edge.contentView.layer addAnimation:arrival forKey:@"shelfArrival"];
    }
}

// ==== 内容与操作 ====
- (NSString *)footnote {
    if (self.unsaved) return @"未写入磁盘，请先复制";
    return self.count ? @"拖一条到输入框，或拖动「全部复制」带走整篮" : @"收下的文字仅保存在这台 Mac 上";
}
- (VocoShelfCell *)newCell {
    VocoShelfCell *row = [[VocoShelfCell alloc] initWithFrame:NSZeroRect];
    row.wantsLayer = YES;
    row.layer.cornerRadius = 13;
    row.layer.backgroundColor = self.card.CGColor;
    row.number = label(row,NSMakeRect(12,12,58,18),@"",12,NSFontWeightMedium,self.accent);
    row.number.font = [NSFont monospacedDigitSystemFontOfSize:12 weight:NSFontWeightSemibold];
    row.body = label(row,NSZeroRect,@"",14,NSFontWeightRegular,self.primary);
    row.body.lineBreakMode = NSLineBreakByWordWrapping;
    row.body.maximumNumberOfLines = 0;
    row.body.cell.wraps = YES;
    row.body.cell.scrollable = NO;
    row.clipboardIcon = [NSImageView imageViewWithImage:symbol(@"doc.on.doc",14)];
    row.clipboardIcon.contentTintColor = self.accent;
    [row addSubview:row.clipboardIcon];
    row.hit = [[VocoShelfRowButton alloc] initWithFrame:NSZeroRect];
    [self attach:row.hit to:row title:@"" symbol:nil help:@"单击复制，或拖到输入框" action:@selector(copyOne:)];
    row.hit.layer.cornerRadius = 13;
    styleButton(row.hit,NSColor.clearColor,[self.accent colorWithAlphaComponent:0.07],self.accent);
    row.remove = [self button:row rect:NSZeroRect title:@"" symbol:@"xmark" help:@"从收纳篮移除" action:@selector(removeOne:)];
    row.remove.image = symbol(@"xmark",11);
    return row;
}
- (void)render:(BOOL)latest {
    if (self.motion) [self finishMotion];
    ++self.feedback;
    self.confirming = NO;
    CGFloat old = latest ? 0 : self.list.contentView.bounds.origin.y;
    CGFloat height = MIN(484, self.activeScreen.visibleFrame.size.height-32);
    [self.panel setFrame:[self frameFor:NSMakeSize(360,height)] display:NO];
    self.panel.appearance = [NSAppearance appearanceNamed:self.dark ? NSAppearanceNameDarkAqua : NSAppearanceNameAqua];
    VocoTopDown *host = [[VocoTopDown alloc] initWithFrame:(NSRect){NSZeroPoint,self.panel.frame.size}];
    host.wantsLayer = YES;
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
    VocoShelfHandle *title = [self handle:NSMakeRect(0,0,270,54)];
    title.bordered = NO;
    title.title = @"";
    title.toolTip = @"拖动标题栏移动收纳篮";
    [title setAccessibilityElement:NO];
    [root addSubview:title];
    self.pinButton = [self button:root rect:NSMakeRect(277,14,31,31) title:@""
        symbol:nil help:@"" action:@selector(togglePin:)];
    self.pinButton.imagePosition = NSImageOnly;
    [self updatePin];
    [self button:root rect:NSMakeRect(314,14,31,31) title:@"" symbol:@"chevron.down" help:@"收起收纳篮" action:@selector(collapse)];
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
    if (self.count) {
        if (self.rows.items != self.items || self.rows.width != w)
            self.rows = [[VocoShelfRows alloc] initWithItems:self.items width:w previous:self.rows];
        if ([self.rows fitsHeight:self.list.contentSize.height]) {
            VocoTopDown *doc = [[VocoTopDown alloc] initWithFrame:(NSRect){NSZeroPoint,self.list.contentSize}];
            CGFloat y = 0;
            for (NSUInteger n=self.count; n>0; --n) {
                VocoShelfCell *cell = [self newCell];
                [cell bind:self.rows index:n-1];
                [cell setFrameOrigin:NSMakePoint(0,y)];
                [doc addSubview:cell];
                y += NSHeight(cell.frame)+shelfRowGap;
            }
            self.list.documentView = doc;
        } else {
            __weak VocoShelfPanel *weak = self;
            VocoShelfTable *table = [[VocoShelfTable alloc] initWithRows:self.rows factory:^{ return [weak newCell]; }];
            self.list.documentView = table;
            [table scrollPoint:NSMakePoint(0,MIN(old,MAX(0,NSHeight(table.frame)-self.list.contentSize.height)))];
            [table layoutSubtreeIfNeeded];
        }
    } else {
        self.rows = nil;
        VocoTopDown *doc = [[VocoTopDown alloc] initWithFrame:(NSRect){NSZeroPoint,self.list.contentSize}];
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
        self.list.documentView = doc;
    }
    self.hint = label(root,NSMakeRect(18,height-78,322,20),[self footnote],12,NSFontWeightRegular,
        self.unsaved ? self.primary : self.subtle);
    self.clearButton = [self button:root rect:NSMakeRect(12,height-54,74,38) title:@"清空" symbol:nil help:@"清空收纳篮" action:@selector(clear:)];
    self.clearButton.hidden = !self.count;
    self.confirmButton = [self button:root rect:NSMakeRect(86,height-54,84,38) title:@"确认清空" symbol:nil help:@"确认删除所有条目" action:@selector(confirmClear:)];
    self.confirmButton.hidden = YES;
    styleButton(self.confirmButton,self.primary,self.pressed,self.contrast);
    self.allButton = [[VocoShelfRowButton alloc] initWithFrame:NSMakeRect(174,height-54,172,38)];
    [self attach:self.allButton to:root title:@"全部复制" symbol:@"doc.on.doc" help:@"单击复制或拖出全部，按收纳顺序分段" action:@selector(copyAll:)];
    self.allButton.batch = self.items;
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
    if (!self.list || ![button isDescendantOf:self.list] || button.tag < 0 || button.tag >= self.count) return;
    if (self.confirming) [self clear:nil];
    [self copyText:self.items[button.tag] message:[NSString stringWithFormat:@"已复制第 %ld 条",button.tag+1]];
}
- (void)copyAll:(id)sender {
    if (self.confirming || sender != self.allButton) return;
    if (self.count) [self copyText:self.allButton.text
        message:[NSString stringWithFormat:@"已复制全部 %lu 条",self.count]];
}
- (void)removeOne:(NSButton *)sender {
    if (!self.waiting && self.onEdit && self.list && [sender isDescendantOf:self.list] && sender.tag >= 0 && sender.tag < self.count) {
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
    if (sender != self.confirmButton || !self.confirming || self.waiting || !self.onEdit) return;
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
