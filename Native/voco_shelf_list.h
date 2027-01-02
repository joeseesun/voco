// [INPUT]: 使用 Blood 的不可变快照、可用列宽和面板提供的卡片工厂。
// [OUTPUT]: 单屏直接排版。长列表由 NSTableView 复用可见卡片。按原始索引保存行高与操作目标。
// [POS]: 收纳篮只反转显示顺序。每次复用同时刷新可见文字、拖放载荷和辅助功能。
// [PROTOCOL]: Update this header on change, then check AGENTS.md
#pragma once

// ==== 条目。单击与拖动只提交一种操作 ====
@interface VocoShelfRowButton : VocoShelfButton <NSDraggingSource>
@property(nonatomic,copy) NSString *text;
@property(nonatomic,copy) NSArray<NSString *> *batch;
@property(nonatomic) NSPoint origin;
@property(nonatomic) BOOL trackingClick;
@end

@implementation VocoShelfRowButton
@synthesize text = _text;
- (NSString *)text {
    if (!_text && _batch) _text = [_batch componentsJoinedByString:@"\n\n"];
    return _text;
}
- (void)mouseDown:(NSEvent *)event {
    if (!self.enabled || !self.text.length) return;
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
    NSColor *bg = self.base.alphaComponent ? self.base : [NSColor colorWithCGColor:self.superview.layer.backgroundColor];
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

// ==== 同一列宽下，追加条目保留已有行高。删除和替换从首个差异处重算 ====
static const CGFloat shelfMinHeight = 80, shelfRowGap = 8;
@interface VocoShelfRows : NSObject
@property(nonatomic,copy) NSArray<NSString *> *items;
@property(nonatomic) CGFloat width;
@property(nonatomic,strong) NSMutableData *heights;
@end
@implementation VocoShelfRows
- (instancetype)initWithItems:(NSArray<NSString *> *)items width:(CGFloat)width previous:(VocoShelfRows *)previous {
    if ((self = [super init])) {
        _items = [items copy];
        _width = width;
        _heights = [NSMutableData dataWithLength:items.count*sizeof(CGFloat)];
        if (previous.width == width) {
            NSUInteger n = 0, limit = MIN(items.count,previous.items.count);
            while (n < limit && [items[n] isEqualToString:previous.items[n]]) ++n;
            if (n) memcpy(_heights.mutableBytes,previous.heights.bytes,n*sizeof(CGFloat));
        }
    }
    return self;
}
- (CGFloat)heightAt:(NSUInteger)index {
    CGFloat *heights = self.heights.mutableBytes;
    if (!heights[index]) {
        CGFloat h = [self.items[index] boundingRectWithSize:NSMakeSize(self.width-71,CGFLOAT_MAX)
            options:NSStringDrawingUsesLineFragmentOrigin|NSStringDrawingUsesFontLeading
            attributes:@{NSFontAttributeName:[NSFont systemFontOfSize:14]}].size.height;
        heights[index] = MAX(shelfMinHeight,ceil(h)+53);
    }
    return heights[index];
}
- (BOOL)fitsHeight:(CGFloat)height {
    if (self.items.count*shelfMinHeight > height) return NO;
    CGFloat y = 0;
    for (NSUInteger i=0; i<self.items.count; ++i) {
        y += [self heightAt:i] + (i ? shelfRowGap : 0);
        if (y>height) return NO;
    }
    return YES;
}
@end

@interface VocoShelfCell : VocoTopDown
@property(nonatomic,strong) NSTextField *number;
@property(nonatomic,strong) NSTextField *body;
@property(nonatomic,strong) NSImageView *clipboardIcon;
@property(nonatomic,strong) VocoShelfRowButton *hit;
@property(nonatomic,strong) VocoShelfButton *remove;
@end
@implementation VocoShelfCell
- (void)bind:(VocoShelfRows *)rows index:(NSUInteger)i {
    NSString *text = rows.items[i];
    CGFloat w = rows.width, h = [rows heightAt:i];
    self.frame = NSMakeRect(0,0,w,h);
    self.number.stringValue = [NSString stringWithFormat:@"%02lu",i+1];
    self.body.frame = NSMakeRect(12,34,w-66,h-39);
    self.body.stringValue = text;
    self.clipboardIcon.frame = NSMakeRect(w-37,h-34,22,20);
    self.hit.frame = self.bounds;
    self.hit.text = text;
    self.remove.frame = NSMakeRect(w-40,3,30,28);
    self.hit.tag = self.remove.tag = i;
    [self.hit setAccessibilityLabel:[NSString stringWithFormat:@"复制第 %lu 条，%@",i+1,text]];
    [self.remove setAccessibilityLabel:[NSString stringWithFormat:@"移除第 %lu 条",i+1]];
}
- (void)prepareForReuse {
    [super prepareForReuse];
    self.hit.trackingClick = NO;
    for (VocoShelfButton *button in @[self.hit,self.remove]) {
        [button highlight:NO];
        button.layer.backgroundColor = button.base.CGColor;
    }
}
@end

// ==== 表格独占一份快照。旧表格退出窗口时不会访问新快照的索引 ====
@interface VocoShelfTable : NSTableView <NSTableViewDataSource,NSTableViewDelegate>
@property(nonatomic,strong) VocoShelfRows *rows;
@property(nonatomic,copy) VocoShelfCell *(^makeCell)(void);
@end
@implementation VocoShelfTable
- (instancetype)initWithRows:(VocoShelfRows *)rows factory:(VocoShelfCell *(^)(void))factory {
    if ((self = [super initWithFrame:NSMakeRect(0,0,rows.width,1)])) {
        _rows = rows;
        _makeCell = [factory copy];
        self.style = NSTableViewStylePlain;
        self.headerView = nil;
        self.backgroundColor = NSColor.clearColor;
        self.selectionHighlightStyle = NSTableViewSelectionHighlightStyleNone;
        self.intercellSpacing = NSMakeSize(0,shelfRowGap);
        self.columnAutoresizingStyle = NSTableViewNoColumnAutoresizing;
        NSTableColumn *column = [[NSTableColumn alloc] initWithIdentifier:@"entry"];
        column.width = rows.width;
        column.editable = NO;
        [self addTableColumn:column];
        self.delegate = self;
        self.dataSource = self;
    }
    return self;
}
- (NSInteger)numberOfRowsInTableView:(NSTableView *)table { return self.rows.items.count; }
- (BOOL)tableView:(NSTableView *)table shouldSelectRow:(NSInteger)row { return NO; }
- (CGFloat)tableView:(NSTableView *)table heightOfRow:(NSInteger)row {
    return [self.rows heightAt:self.rows.items.count-1-row];
}
- (NSView *)tableView:(NSTableView *)table viewForTableColumn:(NSTableColumn *)column row:(NSInteger)row {
    VocoShelfCell *cell = [table makeViewWithIdentifier:column.identifier owner:nil];
    if (!cell) {
        cell = self.makeCell();
        cell.identifier = column.identifier;
    }
    [cell bind:self.rows index:self.rows.items.count-1-row];
    return cell;
}
@end
