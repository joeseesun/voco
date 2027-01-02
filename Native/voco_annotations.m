// [INPUT]: 接收本次听写结果、屏幕布局和定位时的鼠标坐标。
// [OUTPUT]: 定位时保留窗口编号，截图时固定当前范围。合成带标注的截屏。绘制文字和箭头，双击原地编辑。右键菜单支持移除与清屏。
// [POS]: 保存时回传前后文字。保留箭头落点和初始转写记录。
// [PROTOCOL]: Update this header on change, then check AGENTS.md
#import "voco_annotations.h"
#import <QuartzCore/QuartzCore.h>
#import <ScreenCaptureKit/ScreenCaptureKit.h>

// ==== 坐标与非激活窗口 ====
static NSScreen *markScreen(NSPoint point) {
    for (NSScreen *screen in NSScreen.screens) if (NSPointInRect(point,screen.frame)) return screen;
    return NSScreen.mainScreen;
}
static NSRect markFit(NSRect rect,NSRect area) {
    rect.origin.x = round(MAX(NSMinX(area),MIN(NSMinX(rect),NSMaxX(area)-NSWidth(rect))));
    rect.origin.y = round(MAX(NSMinY(area),MIN(NSMinY(rect),NSMaxY(area)-NSHeight(rect))));
    return rect;
}
static NSColor *previewInk(BOOL dark,CGFloat light,CGFloat night) {
    return [NSColor colorWithWhite:dark ? night : light alpha:1];
}
@interface VocoMarkPanel : NSPanel
@end
@implementation VocoMarkPanel
- (instancetype)init {
    self = [super initWithContentRect:NSMakeRect(0,0,180,80)
        styleMask:NSWindowStyleMaskNonactivatingPanel|NSWindowStyleMaskBorderless
        backing:NSBackingStoreBuffered defer:NO];
    if (self) {
        self.opaque = NO;
        self.backgroundColor = NSColor.clearColor;
        self.hasShadow = NO;
        self.hidesOnDeactivate = NO;
        self.releasedWhenClosed = NO;
        // 从弹出菜单下方依次放置文字和箭头，避开置顶图片的浮窗层。
        self.level = NSPopUpMenuWindowLevel - 1;
        self.animationBehavior = NSWindowAnimationBehaviorNone;
        self.collectionBehavior = NSWindowCollectionBehaviorFullScreenAuxiliary | NSWindowCollectionBehaviorIgnoresCycle;
    }
    return self;
}
- (BOOL)canBecomeKeyWindow { return NO; }
- (BOOL)canBecomeMainWindow { return NO; }
@end

// ==== 高对比文字和箭头。轮廓与阴影由标注自身绘制 ====
static NSArray<NSString *> *inkNames(void) {
    return @[@"红色",@"橙色",@"紫色",@"黑色",@"白色"];
}
static NSColor *markInk(NSInteger index) {
    static const unsigned colors[] = {0xec202b,0xf56803,0x922bea,0x111111,0xffffff};
    unsigned value = colors[index];
    return [NSColor colorWithSRGBRed:(value>>16)/255.0 green:((value>>8)&255)/255.0 blue:(value&255)/255.0 alpha:1];
}
static NSColor *markOutline(NSInteger index) {
    return index == 4 ? NSColor.blackColor : NSColor.whiteColor;
}
static void inkShadow(void) {
    NSShadow *shadow = [NSShadow new];
    shadow.shadowColor = [NSColor colorWithWhite:0 alpha:0.44];
    shadow.shadowOffset = NSMakeSize(0,-1.5);
    shadow.shadowBlurRadius = 3.0;
    [shadow set];
}
static NSDictionary *markStyle(void) {
    NSMutableParagraphStyle *style = [NSMutableParagraphStyle new];
    style.lineBreakMode = NSLineBreakByWordWrapping;
    style.lineSpacing = 3;
    return @{NSFontAttributeName:[NSFont systemFontOfSize:19 weight:NSFontWeightBold],
             NSParagraphStyleAttributeName:style};
}
static const NSStringDrawingOptions markOptions = NSStringDrawingUsesLineFragmentOrigin | NSStringDrawingUsesFontLeading;

@interface VocoMarkText : NSView
@property(nonatomic,copy) void (^onEdit)(NSPoint);
@property(nonatomic) NSPoint dragStart;
@property(nonatomic) NSPoint initialOrigin;
@property(nonatomic,copy) NSString *text;
@property(nonatomic) NSInteger colorIndex;
@end
@implementation VocoMarkText
- (BOOL)isFlipped { return YES; }
- (BOOL)acceptsFirstMouse:(NSEvent *)event { return YES; }
- (void)resetCursorRects { [self addCursorRect:self.bounds cursor:NSCursor.openHandCursor]; }
- (void)mouseDown:(NSEvent *)event {
    [self.window orderFrontRegardless];
    if (event.clickCount == 2) {
        self.onEdit([self convertPoint:event.locationInWindow fromView:nil]);
        return;
    }
    self.dragStart = [self.window convertPointToScreen:event.locationInWindow];
    self.initialOrigin = self.window.frame.origin;
}
- (void)mouseDragged:(NSEvent *)event {
    NSPoint p = [self.window convertPointToScreen:event.locationInWindow];
    CGFloat dx = p.x-self.dragStart.x, dy = p.y-self.dragStart.y;
    if (hypot(dx,dy) < 3) return;
    [self.window setFrameOrigin:NSMakePoint(self.initialOrigin.x+dx,self.initialOrigin.y+dy)];
}
- (void)drawRect:(NSRect)dirty {
    NSRect r = NSInsetRect(self.bounds,7,6);
    NSMutableDictionary *attrs = [markStyle() mutableCopy];
    attrs[NSForegroundColorAttributeName] = markOutline(self.colorIndex);
    attrs[NSStrokeColorAttributeName] = markOutline(self.colorIndex);
    attrs[NSStrokeWidthAttributeName] = @(-17);
    [NSGraphicsContext saveGraphicsState];
    inkShadow();
    [self.text drawWithRect:r options:markOptions attributes:attrs];
    [NSGraphicsContext restoreGraphicsState];
    [attrs removeObjectForKey:NSStrokeWidthAttributeName];
    attrs[NSForegroundColorAttributeName] = markInk(self.colorIndex);
    [self.text drawWithRect:r options:markOptions attributes:attrs];
}
@end

// ==== 箭头独占穿透鼠标的透明窗口，线段下的原界面仍可操作 ====
@interface VocoMarkArrow : NSView
@property(nonatomic) NSPoint start;
@property(nonatomic) NSPoint tip;
@property(nonatomic) NSInteger colorIndex;
@end
@implementation VocoMarkArrow
- (void)drawRect:(NSRect)dirty {
    NSRectFillUsingOperation(dirty,NSCompositingOperationClear);
    NSPoint a = self.start, b = self.tip;
    CGFloat dx = b.x-a.x, dy = b.y-a.y, length = hypot(dx,dy);
    if (length < 8) return;
    CGFloat bend = MIN(13,length*0.20);
    NSPoint c = NSMakePoint(a.x+dx*.55,a.y+dy*.55+copysign(bend,dy));
    CGFloat d = hypot(b.x-c.x,b.y-c.y);
    CGFloat ux = (b.x-c.x)/d, uy = (b.y-c.y)/d;
    NSBezierPath *path = [NSBezierPath bezierPath];
    path.lineCapStyle = NSLineCapStyleRound;
    path.lineJoinStyle = NSLineJoinStyleRound;
    [path moveToPoint:a];
    [path curveToPoint:b controlPoint1:c controlPoint2:c];
    CGFloat head = MIN(10,length*.38);
    [path moveToPoint:NSMakePoint(b.x-head*(ux+uy*.58),b.y-head*(uy-ux*.58))];
    [path lineToPoint:b];
    [path lineToPoint:NSMakePoint(b.x-head*(ux-uy*.58),b.y-head*(uy+ux*.58))];
    [NSGraphicsContext saveGraphicsState];
    inkShadow();
    [markOutline(self.colorIndex) setStroke];
    path.lineWidth = 5.6;
    [path stroke];
    [NSGraphicsContext restoreGraphicsState];
    [markInk(self.colorIndex) setStroke];
    path.lineWidth = 2.8;
    [path stroke];
}
@end

// ==== 用原生文本系统接收中文组字、选区、撤销和粘贴 ====
@interface VocoMarkEditor : NSTextView
@property(nonatomic,copy) void (^onFinish)(BOOL save);
@end
@implementation VocoMarkEditor
- (void)keyDown:(NSEvent *)event {
    // 候选词尚未确认时，回车和 Esc 由输入法先处理。
    if (!self.hasMarkedText) {
        if (event.keyCode == 53) { self.onFinish(NO); return; }
        if (event.keyCode == 36 || event.keyCode == 76) {
            if (event.modifierFlags & NSEventModifierFlagShift)
                [self insertText:@"\n" replacementRange:self.selectedRange];
            else self.onFinish(YES);
            return;
        }
    }
    [super keyDown:event];
}
- (BOOL)performKeyEquivalent:(NSEvent *)event {
    NSEventModifierFlags flags = event.modifierFlags & (NSEventModifierFlagCommand | NSEventModifierFlagControl |
        NSEventModifierFlagOption | NSEventModifierFlagShift);
    if (flags == NSEventModifierFlagCommand || flags == (NSEventModifierFlagCommand | NSEventModifierFlagShift)) {
        NSString *key = event.charactersIgnoringModifiers.lowercaseString;
        if ([key isEqual:@"z"]) {
            if (flags & NSEventModifierFlagShift) [self.undoManager redo]; else [self.undoManager undo];
            return YES;
        }
        if (flags == NSEventModifierFlagCommand) {
            if ([key isEqual:@"a"]) { [self selectAll:nil]; return YES; }
            if ([key isEqual:@"c"]) { [self copy:nil]; return YES; }
            if ([key isEqual:@"x"]) { [self cut:nil]; return YES; }
            if ([key isEqual:@"v"]) { [self pasteAsPlainText:nil]; return YES; }
        }
    }
    return [super performKeyEquivalent:event];
}
@end

static NSSize markTextSize(NSString *text, NSRect area) {
    NSDictionary *style = markStyle();
    CGFloat w = MIN(MIN(NSWidth(area),368),MAX(54,ceil([text sizeWithAttributes:style].width)+18));
    CGFloat full = ceil([text boundingRectWithSize:NSMakeSize(w-14,CGFLOAT_MAX) options:markOptions attributes:style].size.height)+15;
    return NSMakeSize(w,full);
}

// 靠近箭头的一侧不动，较长的文字向外展开。
static NSRect markResized(NSRect original, NSSize size, NSPoint anchor, NSRect area) {
    CGFloat x = NSMidX(original) < anchor.x ? NSMaxX(original)-size.width : NSMinX(original);
    CGFloat y = NSMidY(original) < anchor.y ? NSMaxY(original)-size.height : NSMinY(original);
    return markFit(NSMakeRect(x,y,size.width,size.height),area);
}

@class VocoAnnotation;
@interface VocoAnnotationBoard ()
@property(nonatomic,weak) VocoAnnotation *editingNote;
@end

@interface VocoAnnotation : VocoMarkPanel <NSWindowDelegate,NSTextViewDelegate>
@property(nonatomic,copy) void (^onClose)(VocoAnnotation *);
@property(nonatomic,copy) void (^onColor)(NSInteger);
@property(nonatomic) NSPoint anchor;
@property(nonatomic) CGWindowID shotWindow;
@property(nonatomic,strong) VocoMarkText *label;
@property(nonatomic,strong) NSScrollView *scroll;
@property(nonatomic,strong) VocoMarkPanel *linePanel;
@property(nonatomic,strong) VocoMarkArrow *line;
@property(nonatomic) BOOL hideArrow;
@property(nonatomic,strong) VocoMarkEditor *editor;
@property(nonatomic) NSRect displayFrame;
@property(nonatomic,strong) id outsideMonitor;
@property(nonatomic,strong) id insideMonitor;
- (void)beginEditAt:(NSPoint)point selectAll:(BOOL)selectAll;
- (void)finishEdit:(BOOL)save;
@end

@implementation VocoAnnotation
- (void)showText:(NSString *)text at:(NSPoint)point ink:(NSInteger)ink others:(NSArray<VocoAnnotation *> *)others {
    self.title = @"Voco 屏幕标注";
    self.anchor = point;
    NSRect area = NSInsetRect(markScreen(point).visibleFrame,4,4);
    NSSize measured = markTextSize(text,area);
    CGFloat w = measured.width, full = measured.height;
    CGFloat h = MIN(full,MIN(260,NSHeight(area)));
    // 从目标右上方开始找位置。避开目标和已有标注，边缘优先向内展开。
    NSRect best = NSZeroRect;
    CGFloat score = CGFLOAT_MAX;
    for (int i=0;i<8;i++) {
        CGFloat x = i&1 ? point.x-w-26 : point.x+26;
        CGFloat gap = 16+(i/4)*(h+8);
        CGFloat y = i&2 ? point.y-h-gap : point.y+gap;
        NSRect candidate = NSMakeRect(x,y,w,h);
        NSRect f = markFit(candidate,area);
        CGFloat cost = hypot(f.origin.x-x,f.origin.y-y)+i*0.75;
        if (NSPointInRect(point,NSInsetRect(f,-6,-6))) cost += 5000;
        for (NSPanel *other in others) if (NSIntersectsRect(f,other.frame)) cost += 900;
        if (cost < score) { best = f; score = cost; }
    }
    [self setFrame:best display:NO];
    self.label = [[VocoMarkText alloc] initWithFrame:NSMakeRect(0,0,w,full)];
    __weak VocoAnnotation *weak = self;
    self.label.onEdit = ^(NSPoint hit){ [weak beginEditAt:hit selectAll:NO]; };
    [self.label setAccessibilityHelp:@"双击编辑文字，拖动移动标注"];
    self.label.text = text;
    self.label.colorIndex = ink;
    [self.label setAccessibilityElement:YES];
    [self.label setAccessibilityRole:NSAccessibilityStaticTextRole];
    [self.label setAccessibilityValue:text];
    self.scroll = [[NSScrollView alloc] initWithFrame:(NSRect){NSZeroPoint,best.size}];
    self.scroll.drawsBackground = NO;
    self.scroll.borderType = NSNoBorder;
    self.scroll.documentView = self.label;
    self.contentView = self.scroll;
    [self.label scrollPoint:NSZeroPoint];
    self.linePanel = [VocoMarkPanel new];
    self.linePanel.ignoresMouseEvents = YES;
    self.linePanel.level = self.level - 1;
    self.line = [[VocoMarkArrow alloc] initWithFrame:self.linePanel.contentView.bounds];
    self.line.colorIndex = ink;
    self.linePanel.contentView = self.line;
    self.delegate = self;
    [self buildMenu];
    [self redrawArrow];
    [self orderFrontRegardless];
}
// ==== 仅在编辑期间接收键盘。退出时恢复原来的非激活浮窗 ====
- (BOOL)canBecomeKeyWindow { return self.editor != nil; }
- (void)windowDidResignKey:(NSNotification *)note { [self finishEdit:YES]; }
- (void)editText:(id)sender { [self beginEditAt:NSZeroPoint selectAll:YES]; }
- (void)saveText:(id)sender { [self finishEdit:YES]; }
- (void)cancelText:(id)sender { [self finishEdit:NO]; }
- (void)beginEditAt:(NSPoint)point selectAll:(BOOL)selectAll {
    if (self.editor || !self.isVisible) return;
    VocoAnnotationBoard *board = VocoAnnotationBoard.shared;
    [board.editingNote finishEdit:YES];
    board.editingNote = self;
    self.displayFrame = self.frame;
    NSRect area = NSInsetRect((self.screen ?: markScreen(self.anchor)).visibleFrame,6,6);
    CGFloat w = MIN(NSWidth(area),MAX(240,NSWidth(self.frame)+12));
    CGFloat h = MIN(NSHeight(area),MAX(86,MIN(244,NSHeight(self.frame)+48)));
    NSRect frame = markResized(self.frame,NSMakeSize(w,h),self.anchor,area);
    BOOL dark = board.dark;
    NSColor *fg = previewInk(dark,0.09,0.96);
    NSColor *bg = previewInk(dark,1,0.10);
    NSView *card = [[NSView alloc] initWithFrame:NSMakeRect(0,0,w,h)];
    card.wantsLayer = YES;
    card.layer.backgroundColor = bg.CGColor;
    card.layer.cornerRadius = 13;
    card.layer.cornerCurve = kCACornerCurveContinuous;
    card.layer.borderWidth = 1;
    card.layer.borderColor = [fg colorWithAlphaComponent:.18].CGColor;

    NSScrollView *clip = [[NSScrollView alloc] initWithFrame:NSMakeRect(6,39,w-12,h-44)];
    clip.drawsBackground = NO;
    clip.borderType = NSNoBorder;
    clip.hasVerticalScroller = YES;
    clip.autohidesScrollers = YES;
    clip.scrollerStyle = NSScrollerStyleOverlay;
    VocoMarkEditor *editor = [[VocoMarkEditor alloc] initWithFrame:(NSRect){NSZeroPoint,clip.contentSize}];
    self.editor = editor;
    editor.richText = NO;
    editor.importsGraphics = NO;
    editor.allowsUndo = YES;
    editor.drawsBackground = NO;
    editor.focusRingType = NSFocusRingTypeNone;
    editor.automaticQuoteSubstitutionEnabled = NO;
    editor.automaticDashSubstitutionEnabled = NO;
    editor.automaticTextReplacementEnabled = NO;
    editor.automaticSpellingCorrectionEnabled = NO;
    editor.textContainer.lineFragmentPadding = 0;
    editor.textContainerInset = NSMakeSize(7,6);
    editor.verticallyResizable = YES;
    editor.horizontallyResizable = NO;
    editor.minSize = NSMakeSize(clip.contentSize.width,0);
    editor.maxSize = NSMakeSize(clip.contentSize.width,CGFLOAT_MAX);
    editor.textContainer.widthTracksTextView = YES;
    editor.font = markStyle()[NSFontAttributeName];
    editor.defaultParagraphStyle = markStyle()[NSParagraphStyleAttributeName];
    editor.textColor = fg;
    editor.insertionPointColor = fg;
    editor.selectedTextAttributes = @{NSBackgroundColorAttributeName:[fg colorWithAlphaComponent:0.18],NSForegroundColorAttributeName:fg};
    editor.string = self.label.text;
    [editor setAccessibilityLabel:@"编辑标注文字"];
    clip.documentView = editor;
    [card addSubview:clip];
    __weak VocoAnnotation *weak = self;
    editor.onFinish = ^(BOOL save){ [weak finishEdit:save]; };
    NSTextField *hint = [NSTextField labelWithString:@"⇧↩ 换行"];
    hint.font = [NSFont systemFontOfSize:12 weight:NSFontWeightMedium];
    hint.textColor = [fg colorWithAlphaComponent:0.64];
    hint.frame = NSMakeRect(14,12,86,18);
    [card addSubview:hint];
    for (int i=0;i<2;i++) {
        NSString *title = i ? @"完成 ↵" : @"取消";
        NSButton *button = [NSButton buttonWithTitle:title target:self action:i ? @selector(saveText:) : @selector(cancelText:)];
        button.bordered = NO;
        button.frame = i ? NSMakeRect(w-74,8,65,26) : NSMakeRect(w-131,8,51,26);
        button.wantsLayer = YES;
        button.layer.cornerRadius = 7;
        button.layer.backgroundColor = i ? fg.CGColor : NSColor.clearColor.CGColor;
        button.attributedTitle = [[NSAttributedString alloc] initWithString:title attributes:@{
            NSFontAttributeName:[NSFont systemFontOfSize:12.5 weight:NSFontWeightMedium],
            NSForegroundColorAttributeName:i ? bg : fg}];
        [card addSubview:button];
    }
    self.contentView = card;
    self.hasShadow = YES;
    [self setFrame:frame display:YES];
    clip.autoresizingMask = NSViewHeightSizable;
    editor.delegate = self;
    [self redrawArrow];
    [self makeKeyAndOrderFront:nil];
    [self makeFirstResponder:editor];
    if (selectAll) [editor selectAll:nil];
    else {
        [editor.layoutManager ensureLayoutForTextContainer:editor.textContainer];
        NSUInteger pos = [editor characterIndexForInsertionAtPoint:point];
        editor.selectedRange = NSMakeRange(MIN(pos,editor.string.length),0);
    }
    [editor scrollRangeToVisible:editor.selectedRange];
    NSEventMask down = NSEventMaskLeftMouseDown | NSEventMaskRightMouseDown | NSEventMaskOtherMouseDown;
    self.outsideMonitor = [NSEvent addGlobalMonitorForEventsMatchingMask:down handler:^(NSEvent *event) {
        if (!weak.editor.hasMarkedText) [weak finishEdit:YES];
    }];
    self.insideMonitor = [NSEvent addLocalMonitorForEventsMatchingMask:down handler:^NSEvent *(NSEvent *event) {
        if (event.window != weak && !weak.editor.hasMarkedText) [weak finishEdit:YES];
        return event;
    }];
}
- (void)textDidChange:(NSNotification *)notification {
    VocoMarkEditor *editor = self.editor;
    if (notification.object != editor) return;
    // 让换行后的空行也有空间。达到高度上限后，交给滚动视图。
    NSLayoutManager *layout = editor.layoutManager;
    [layout ensureLayoutForTextContainer:editor.textContainer];
    CGFloat bottom = MAX(NSMaxY([layout usedRectForTextContainer:editor.textContainer]),
                         NSMaxY(layout.extraLineFragmentRect));
    NSRect area = NSInsetRect((self.screen ?: markScreen(self.anchor)).visibleFrame,6,6);
    CGFloat h = MIN(NSHeight(area),MAX(86,MIN(244,ceil(bottom) + 2*editor.textContainerInset.height + 44)));
    if (h == NSHeight(self.frame)) return;
    NSRect frame = markResized(self.displayFrame,NSMakeSize(NSWidth(self.frame),h),self.anchor,area);
    [self setFrame:frame display:YES];
    [self redrawArrow];
    [editor scrollRangeToVisible:editor.selectedRange];
}
- (void)finishEdit:(BOOL)save {
    VocoMarkEditor *editor = self.editor;
    if (!editor) return;
    BOOL composing = editor.hasMarkedText;
    editor.delegate = nil;
    self.editor = nil;
    VocoAnnotationBoard.shared.editingNote = nil;
    if (self.outsideMonitor) [NSEvent removeMonitor:self.outsideMonitor];
    if (self.insideMonitor) [NSEvent removeMonitor:self.insideMonitor];
    self.outsideMonitor = self.insideMonitor = nil;
    [editor.undoManager removeAllActions];
    [self makeFirstResponder:nil];
    BOOL wasKey = self.isKeyWindow;
    if (wasKey) [self orderOut:nil];
    NSRect frame = self.displayFrame;
    NSRect area = NSInsetRect((self.screen ?: markScreen(self.anchor)).visibleFrame,4,4);
    NSString *text = editor.string;
    BOOL changed = save && ![text isEqual:self.label.text] &&
        [text stringByTrimmingCharactersInSet:NSCharacterSet.whitespaceAndNewlineCharacterSet].length;
    if (changed) {
        void (^correct)(NSString *,NSString *) = VocoAnnotationBoard.shared.onCorrection;
        if (correct && !composing) correct(self.label.text,text);
        NSSize full = markTextSize(text,area);
        NSSize visible = NSMakeSize(full.width,MIN(full.height,MIN(260,NSHeight(area))));
        frame = markResized(frame,visible,self.anchor,area);
        self.label.text = text;
        [self.label setAccessibilityValue:text];
        [self.label setFrameSize:full];
        self.label.needsDisplay = YES;
    }
    self.hasShadow = NO;
    self.contentView = self.scroll;
    [self setFrame:markFit(frame,area) display:YES];
    if (changed) [self.label scrollPoint:NSZeroPoint];
    [self redrawArrow];
    if (wasKey) [self orderFrontRegardless];
}
- (void)windowDidMove:(NSNotification *)note { [self redrawArrow]; }
- (void)redrawArrow {
    NSRect labelBox = NSInsetRect(self.frame,4,5);
    NSPoint b = self.anchor;
    NSPoint a = NSMakePoint(MAX(NSMinX(labelBox),MIN(b.x,NSMaxX(labelBox))),
                            MAX(NSMinY(labelBox),MIN(b.y,NSMaxY(labelBox))));
    if (self.hideArrow || hypot(a.x-b.x,a.y-b.y)<8) {
        [self.linePanel orderOut:nil];
        return;
    }
    NSRect box = NSMakeRect(floor(MIN(a.x,b.x))-20,floor(MIN(a.y,b.y))-20,
                            ceil(fabs(a.x-b.x))+40,ceil(fabs(a.y-b.y))+40);
    self.line.start = NSMakePoint(a.x-NSMinX(box),a.y-NSMinY(box));
    self.line.tip = NSMakePoint(b.x-NSMinX(box),b.y-NSMinY(box));
    [self.linePanel setFrame:box display:NO];
    self.line.needsDisplay = YES;
    if (!self.linePanel.isVisible) [self.linePanel orderFrontRegardless];
}
- (void)buildMenu {
    NSMenu *menu = [NSMenu new];
    NSArray *names = inkNames();
    for (NSInteger i=0;i<names.count;i++) {
        NSMenuItem *choice = [menu addItemWithTitle:names[i] action:@selector(chooseInk:) keyEquivalent:@""];
        choice.tag = i;
        choice.target = self;
        choice.state = i == self.label.colorIndex ? NSControlStateValueOn : NSControlStateValueOff;
        choice.image = [NSImage imageWithSize:NSMakeSize(16,16) flipped:NO drawingHandler:^BOOL(NSRect r) {
            NSBezierPath *dot = [NSBezierPath bezierPathWithOvalInRect:NSInsetRect(r,2,2)];
            [markInk(i) setFill]; [dot fill];
            [[NSColor.labelColor colorWithAlphaComponent:0.2] setStroke]; [dot stroke];
            return YES;
        }];
    }
    [menu addItem:NSMenuItem.separatorItem];
    NSMenuItem *arrow = [menu addItemWithTitle:@"显示箭头" action:@selector(toggleArrow:) keyEquivalent:@""];
    arrow.target = self;
    arrow.state = self.hideArrow ? NSControlStateValueOff : NSControlStateValueOn;
    [menu addItemWithTitle:@"编辑文字" action:@selector(editText:) keyEquivalent:@""].target = self;
    [menu addItemWithTitle:@"复制文字" action:@selector(copyText:) keyEquivalent:@""].target = self;
    [menu addItemWithTitle:@"移除这条标注" action:@selector(dismiss:) keyEquivalent:@""].target = self;
    [menu addItem:NSMenuItem.separatorItem];
    [VocoAnnotationBoard.shared appendClearAllToMenu:menu];
    self.label.menu = menu;
}
- (void)chooseInk:(NSMenuItem *)sender {
    self.label.colorIndex = sender.tag;
    self.line.colorIndex = sender.tag;
    self.label.needsDisplay = self.line.needsDisplay = YES;
    self.onColor(sender.tag);
    [self buildMenu];
}
- (void)toggleArrow:(id)sender {
    self.hideArrow = !self.hideArrow;
    [self redrawArrow];
    [self buildMenu];
}
- (void)copyText:(id)sender {
    NSPasteboard *pb = NSPasteboard.generalPasteboard;
    [pb clearContents];
    [pb setString:self.label.text forType:NSPasteboardTypeString];
}
- (void)dismiss:(id)sender {
    [self finishEdit:NO];
    self.delegate = nil;
    [self.linePanel orderOut:nil];
    [self orderOut:nil];
    self.onClose(self);
}
@end

// ==== 落点与识别结果可以先后到达。两者齐备才生成一条标注 ====
@interface VocoAnnotationBoard ()
@property(nonatomic,strong) NSMutableArray<VocoAnnotation *> *notes;
@property(nonatomic,strong) VocoMarkPanel *preview;
@property(nonatomic,copy) NSString *text;
@property(nonatomic) BOOL pending;
@property(nonatomic) BOOL located;
@property(nonatomic) NSPoint anchor;
@property(nonatomic,copy) void (^onPlacement)(void);
@property(nonatomic) NSInteger ink;
@property(nonatomic) BOOL takingShot;
@property(nonatomic) CGWindowID shotWindow;
@end

#import "voco_annotation_shot.h"

@implementation VocoAnnotationBoard
+ (instancetype)shared {
    static VocoAnnotationBoard *board;
    static dispatch_once_t once;
    dispatch_once(&once,^{ board = [VocoAnnotationBoard new]; });
    return board;
}
- (instancetype)init {
    if ((self = [super init])) {
        _notes = [NSMutableArray array];
        [[NSNotificationCenter defaultCenter] addObserver:self selector:@selector(screensChanged:)
            name:NSApplicationDidChangeScreenParametersNotification object:nil];
    }
    return self;
}
- (void)copyScreenshotWithCompletion:(void (^)(NSString *))completion {
    if (self.takingShot || self.pending || self.editing || !self.count) return;
    self.takingShot = YES;
    captureMarkedScreens(self.notes, self.shotScope, ^(NSString *message) {
        self.takingShot = NO;
        completion(message);
    });
}
- (BOOL)hasVisibleMarks {
    for (VocoAnnotation *note in self.notes) if (visibleMark(note)) return YES;
    return NO;
}
- (NSUInteger)count { return self.notes.count; }
- (BOOL)editing { return self.editingNote != nil; }
- (void)appendClearAllToMenu:(NSMenu *)menu {
    [menu addItemWithTitle:@"清空所有标注" action:@selector(clearAll:) keyEquivalent:@""].target = self;
}
- (void)clearAll:(id)sender {
    for (VocoAnnotation *mark in self.notes.copy) [mark dismiss:nil];
}
- (BOOL)containsWindow:(NSInteger)number {
    if (number <= 0) return NO;
    for (NSWindow *note in self.notes) if (note.windowNumber == number) return YES;
    return NO;
}
- (void)screensChanged:(NSNotification *)notification {
    for (VocoAnnotation *note in self.notes) {
        NSRect area = NSInsetRect((note.screen ?: NSScreen.mainScreen).visibleFrame,6,6);
        [note setFrame:markFit(note.frame,area) display:YES];
        if (!NSPointInRect(note.anchor,markScreen(note.anchor).frame)) {
            note.anchor = NSMakePoint(NSMinX(note.frame),NSMinY(note.frame));
            note.shotWindow = kCGNullWindowID;
            note.hideArrow = YES;
            [note buildMenu];
            [note redrawArrow];
        }
    }
    if (self.pending) [self movePreview:NSEvent.mouseLocation];
}
- (void)setDark:(BOOL)dark {
    if (_dark == dark) return;
    _dark = dark;
    if (self.pending) [self renderPreview];
}
- (void)movePreview:(NSPoint)point {
    if (self.located) point = self.anchor;
    NSRect area = NSInsetRect(markScreen(point).visibleFrame,6,6);
    NSRect frame = self.preview.frame;
    CGFloat w = NSWidth(frame), h = NSHeight(frame);
    frame.origin.x = point.x + w + 16 > NSMaxX(area) ? point.x-w-16 : point.x+16;
    frame.origin.y = point.y - h - 16 < NSMinY(area) ? point.y+16 : point.y-h-16;
    [self.preview setFrameOrigin:markFit(frame,area).origin];
}
- (void)renderPreview {
    if (!self.preview) {
        self.preview = [VocoMarkPanel new];
        self.preview.hasShadow = YES;
        self.preview.title = @"Voco 待放置";
        self.preview.ignoresMouseEvents = YES;
        self.preview.level = NSPopUpMenuWindowLevel;
        self.preview.collectionBehavior |= NSWindowCollectionBehaviorCanJoinAllSpaces;
    }
    NSString *verb = @"已定位";
    NSString *body = @"识别中…";
    NSFont *font = [NSFont systemFontOfSize:13];
    CGFloat w = MIN(390,MAX(192,ceil([body sizeWithAttributes:@{NSFontAttributeName:font}].width)+145));
    [self.preview setContentSize:NSMakeSize(w,40)];
    NSView *v = [[NSView alloc] initWithFrame:NSMakeRect(0,0,w,40)];
    v.wantsLayer = YES;
    v.layer.cornerRadius = 14;
    v.layer.cornerCurve = kCACornerCurveContinuous;
    v.layer.backgroundColor = previewInk(self.dark,0.09,0.97).CGColor;
    NSColor *ink = previewInk(self.dark,1,0.07);
    NSTextField *action = [NSTextField labelWithString:verb];
    action.frame = NSMakeRect(13,10,60,20);
    action.font = [NSFont systemFontOfSize:13 weight:NSFontWeightSemibold];
    action.textColor = ink;
    [v addSubview:action];
    NSTextField *text = [NSTextField labelWithString:body];
    text.frame = NSMakeRect(82,10,w-136,20);
    text.lineBreakMode = NSLineBreakByTruncatingTail;
    text.textColor = [ink colorWithAlphaComponent:0.8];
    text.font = font;
    [v addSubview:text];
    CALayer *rule = [CALayer layer];
    rule.frame = CGRectMake(75,13,1,14);
    rule.backgroundColor = [ink colorWithAlphaComponent:0.22].CGColor;
    [v.layer addSublayer:rule];
    NSTextField *esc = [NSTextField labelWithString:@"esc"];
    esc.frame = NSMakeRect(w-42,11,30,18);
    esc.alignment = NSTextAlignmentCenter;
    esc.font = [NSFont systemFontOfSize:11 weight:NSFontWeightMedium];
    esc.textColor = ink;
    esc.wantsLayer = YES;
    esc.layer.cornerRadius = 5;
    esc.layer.borderColor = [ink colorWithAlphaComponent:0.38].CGColor;
    esc.layer.borderWidth = 1;
    [v addSubview:esc];
    self.preview.contentView = v;
    [self movePreview:NSEvent.mouseLocation];
    [self.preview orderFrontRegardless];
}
- (void)lockAt:(NSPoint)point {
    if (self.located) return;
    self.pending = YES;
    self.located = YES;
    self.anchor = point;
    self.shotWindow = shotWindowAt(point,shotWindowList(),NSMaxY(NSScreen.screens.firstObject.frame));
    [self commitOrPreview];
}
- (void)acceptText:(NSString *)text onPlacement:(void (^)(void))onPlacement {
    self.pending = YES;
    self.text = text;
    self.onPlacement = onPlacement;
    [self commitOrPreview];
}
- (void)commitOrPreview {
    if (!self.located) return;
    if (!self.text.length) { [self renderPreview]; return; }
    VocoAnnotation *note = [VocoAnnotation new];
    __weak VocoAnnotationBoard *weak = self;
    note.shotWindow = self.shotWindow;
    note.onClose = ^(VocoAnnotation *closed){ [weak.notes removeObject:closed]; };
    note.onColor = ^(NSInteger ink){ weak.ink = ink; };
    [note showText:self.text at:self.anchor ink:self.ink others:self.notes];
    [self.notes addObject:note];
    void (^placed)(void) = self.onPlacement;
    [self cancel];
    if (placed) placed();
}
- (void)cancel {
    self.onPlacement = nil;
    [self.preview orderOut:nil];
    self.preview.contentView = nil;
    self.pending = NO;
    self.located = NO;
    self.text = nil;
}
@end
