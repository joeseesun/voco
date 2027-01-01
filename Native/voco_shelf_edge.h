// [INPUT]: 使用当前屏幕边界、鼠标位置、按键状态和单调时钟。
// [OUTPUT]: 返回入口的显隐变化和初次唤出时的纵坐标。
// [POS]: 收纳篮复用主循环采样。隐藏时没有透明窗口拦截点击。
// [PROTOCOL]: Update this header on change, then check AGENTS.md
#pragma once
#import <AppKit/AppKit.h>

typedef struct {
    BOOL revealed;
    BOOL waitForExit;
    CGFloat anchorY;
    CFTimeInterval since;
    CGDirectDisplayID candidate;
} VocoShelfEdgeState;

// ==== 越过显示器接缝、拖动文件或经过热角时不展开 ====
static BOOL voco_shelf_track_edge(VocoShelfEdgeState *state, NSPoint point, NSScreen *screen,
                                  NSRect button, BOOL dragging, CFTimeInterval now) {
    NSRect frame = screen.frame, visible = screen.visibleFrame;
    CGFloat distance = NSMaxX(frame) - point.x;
    BOOL atEdge = distance >= 0 && distance <= 4 && point.y > NSMinY(visible)+12 && point.y < NSMaxY(visible)-12;
    if (!atEdge) state->waitForExit = NO;
    if (dragging) {
        state->since = 0;
        if (atEdge) state->waitForExit = YES;
        return NO;
    }
    if (state->revealed) {
        // 覆盖入口和屏幕边缘之间的空隙，包括右侧 Dock 占用的区域。
        NSRect bridge = NSInsetRect(button,-14,-18);
        bridge.size.width = MAX(NSWidth(bridge),NSMaxX(frame)-NSMinX(bridge));
        if (NSPointInRect(point,bridge)) { state->since = 0; return NO; }
        if (!state->since) state->since = now;
        if (now-state->since < 0.25) return NO;
        *state = (VocoShelfEdgeState){0};
        return YES;
    }
    if (!atEdge || state->waitForExit) { state->since = 0; return NO; }
    CGDirectDisplayID display = [screen.deviceDescription[@"NSScreenNumber"] unsignedIntValue];
    if (!state->since || state->candidate != display || fabs(point.y-state->anchorY) > 12) {
        state->candidate = display;
        state->anchorY = point.y;
        state->since = now;
        return NO;
    }
    if (now-state->since < 0.09) return NO;
    state->revealed = YES;
    state->since = 0;
    state->anchorY = point.y;
    return YES;
}
