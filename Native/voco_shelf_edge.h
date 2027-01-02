// [INPUT]: 使用显示器边界、可用区、入口位置、指针按键和单调时钟。
// [OUTPUT]: 限制窗口边界，保存拖动位置，每屏右缘中间 50% 支持停留和换位。原位可单独唤出。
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
    NSPoint candidate;
    BOOL entering;
} VocoShelfEdgeState;

// ==== 用物理屏幕边缘触发。入口和面板仍在可用区内绘制 ====
static NSRect shelfRightStrip(NSRect screen) {
    const CGFloat width = 36;
    // 纵向避开工具栏和底部控件。双屏接缝保留横向容差。
    CGFloat height = NSHeight(screen) * 0.5;
    return NSMakeRect(NSMaxX(screen)-width,NSMidY(screen)-height/2,width,height);
}

// ==== 原位只覆盖按钮附近。贴边时横向跨过 Dock 留白，止于本屏 ====
static NSRect shelfRevealZone(NSRect button, NSRect visible, NSRect screen) {
    NSRect zone = NSInsetRect(button,-20,-22);
    BOOL right = NSMaxX(button) >= NSMaxX(visible)-shelfMarginX-1;
    BOOL left = NSMinX(button) <= NSMinX(visible)+shelfMarginX+1;
    if (right || left) {
        CGFloat x = left ? NSMinX(screen) : NSMinX(zone);
        CGFloat end = right ? NSMaxX(screen) : NSMaxX(zone);
        zone = NSMakeRect(x,NSMinY(zone),end-x,NSHeight(zone));
    }
    return NSIntersectionRect(zone,screen);
}

// ==== 沿边换位与初次唤出共用停留时间。进入按钮后固定位置 ====
static BOOL shelfMoved(NSPoint point, NSPoint from) {
    return fabs(point.y-from.y) > 12 || fabs(point.x-from.x) > 12;
}

typedef NS_ENUM(NSUInteger, VocoShelfHit) {
    ShelfOutside, ShelfNearButton, ShelfRightEdge, ShelfNewAnchor
};

static BOOL voco_shelf_track_edge(VocoShelfEdgeState *state, NSPoint point, VocoShelfHit hit,
                                  BOOL dragging, CFTimeInterval now) {
    BOOL inside = hit != ShelfOutside;
    if (!inside || (hit == ShelfRightEdge && shelfMoved(point,state->candidate))) state->waitForExit = NO;
    if (dragging || state->waitForExit || (hit != ShelfNewAnchor && inside == state->revealed)) {
        state->since = 0;
        if (dragging && inside && !state->revealed) {
            state->waitForExit = YES;
            state->candidate = point;
        }
        return NO;
    }
    if (!state->since || state->entering != inside || (inside && shelfMoved(point,state->candidate))) {
        state->candidate = point;
        state->since = now;
        state->entering = inside;
    }
    if (now-state->since < (inside ? 0.09 : 0.45)) return NO;
    state->revealed = inside;
    state->since = 0;
    return YES;
}
