// [INPUT]: 使用可见屏幕、入口位置、指针按键和单调时钟。
// [OUTPUT]: 限制窗口边界，保存拖动位置，判断原位唤出和移开隐藏。
// [POS]: 收纳篮复用主循环采样。隐藏时没有透明窗口拦截点击。
// [PROTOCOL]: Update this header on change, then check AGENTS.md
#pragma once
#import <AppKit/AppKit.h>

// ==== 入口和面板共用中心点。分别限位，展开时不改写入口位置 ====
static const CGFloat shelfMarginX = 10, shelfMarginY = 8;
static NSRect shelfFit(NSPoint center, NSSize size, NSRect area) {
    CGFloat x = MAX(NSMinX(area)+shelfMarginX,MIN(center.x-size.width/2,NSMaxX(area)-size.width-shelfMarginX));
    CGFloat y = MAX(NSMinY(area)+shelfMarginY,MIN(center.y-size.height/2,NSMaxY(area)-size.height-shelfMarginY));
    return NSMakeRect(round(x),round(y),size.width,size.height);
}

static NSScreen *shelfScreenAt(NSPoint point) {
    for (NSScreen *screen in NSScreen.screens) if (NSPointInRect(point,screen.frame)) return screen;
    return NSScreen.mainScreen;
}

static NSString *const shelfPositionKey = @"VocoShelfPosition";
static NSDictionary *shelfPosition(NSRect frame, NSScreen *screen) {
    NSRect area = screen.visibleFrame;
    return @{@"display":screen.deviceDescription[@"NSScreenNumber"],
             @"x":@((NSMidX(frame)-NSMinX(area))/NSWidth(area)),
             @"y":@((NSMidY(frame)-NSMinY(area))/NSHeight(area))};
}

static NSPoint shelfCenter(NSDictionary *position, NSRect area) {
    if (!position) return NSMakePoint(NSMaxX(area),NSMidY(area));
    return NSMakePoint(NSMinX(area)+NSWidth(area)*[position[@"x"] doubleValue],
                       NSMinY(area)+NSHeight(area)*[position[@"y"] doubleValue]);
}

typedef struct {
    BOOL revealed;
    BOOL waitForExit;
    CFTimeInterval since;
} VocoShelfEdgeState;

// ==== 只在入口周围停留才唤出。拖过后必须先离开 ====
static BOOL voco_shelf_track_edge(VocoShelfEdgeState *state, NSPoint point, NSRect button,
                                  BOOL dragging, CFTimeInterval now) {
    BOOL inside = NSPointInRect(point,NSInsetRect(button,-shelfMarginX,-shelfMarginY));
    if (!inside) state->waitForExit = NO;
    if (dragging || state->waitForExit || inside == state->revealed) {
        state->since = 0;
        if (dragging && inside && !state->revealed) state->waitForExit = YES;
        return NO;
    }
    if (!state->since) state->since = now;
    if (now-state->since < (inside ? 0.09 : 0.25)) return NO;
    state->revealed = inside;
    state->since = 0;
    return YES;
}
