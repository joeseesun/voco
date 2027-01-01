// [INPUT]: 接收小入口或标题栏的左键事件，使用收纳篮的屏幕限位。
// [OUTPUT]: 绘制收纳按钮。单击发送按钮动作。拖动只移动窗口，松手提交位置。
// [POS]: 与正文拖放分离。右键仍由 VocoFloatingPanel 统一分发。
// [PROTOCOL]: Update this header on change, then check AGENTS.md
#pragma once
#import "voco_shelf_edge.h"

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

@interface VocoShelfHandle : VocoShelfButton
@property(nonatomic) NSPoint start;
@property(nonatomic) NSPoint offset;
@property(nonatomic) BOOL moving;
@property(nonatomic,copy) void (^didMove)(NSWindow *, NSScreen *);
@end

@implementation VocoShelfHandle
- (void)resetCursorRects {
    [self addCursorRect:self.bounds cursor:self.action ? NSCursor.pointingHandCursor : NSCursor.openHandCursor];
}
- (void)mouseDown:(NSEvent *)event {
    self.start = [self.window convertPointToScreen:event.locationInWindow];
    self.offset = event.locationInWindow;
    self.moving = NO;
    if (self.action) [self highlight:YES];
}
- (void)mouseDragged:(NSEvent *)event {
    NSPoint p = [self.window convertPointToScreen:event.locationInWindow];
    if (!self.moving && hypot(p.x-self.start.x,p.y-self.start.y) < 5) return;
    self.moving = YES;
    [self highlight:NO];
    NSSize size = self.window.frame.size;
    NSPoint center = NSMakePoint(p.x-self.offset.x+size.width/2,p.y-self.offset.y+size.height/2);
    [self.window setFrameOrigin:shelfFit(center,size,shelfScreenAt(p).visibleFrame).origin];
}
- (void)mouseUp:(NSEvent *)event {
    [self highlight:NO];
    if (self.moving) {
        self.moving = NO;
        if (self.window.screen && self.didMove) self.didMove(self.window,self.window.screen);
    } else if (self.action && NSPointInRect([self convertPoint:event.locationInWindow fromView:nil],self.bounds)) {
        [self sendAction:self.action to:self.target];
    }
}
@end
