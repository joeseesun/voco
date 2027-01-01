// [INPUT]: 用独立窗口、合成鼠标坐标和真实 NSMenu 驱动收纳篮。
// [OUTPUT]: 校验点击展开、跨屏拖动、位置恢复、原位唤出和显隐偏好回传。
// [POS]: shelf.m 调用。测试不移动用户的鼠标。
// [PROTOCOL]: Update this header on change, then check AGENTS.md
static void chooseVisibility(VocoShelfPanel *s, NSString *label) {
    NSMenu *menu = [NSMenu new];
    [s appendVisibilityItemToMenu:menu];
    [menu update];
    NSMenuItem *item = [menu itemWithTitle:label];
    assert(item.enabled && item.target == s && item.action == @selector(toggleVisibility:));
    [menu performActionForItemAtIndex:[menu indexOfItem:item]];
}

// ==== 直接向测试窗口递送右键。弹出后由测试选择菜单项 ====
static void hideWithRightClick(NSWindow *window) {
    __block NSMenu *shown = nil;
    NSNotificationCenter *center = NSNotificationCenter.defaultCenter;
    id observer = [center addObserverForName:NSMenuDidBeginTrackingNotification object:nil queue:nil usingBlock:^(NSNotification *note) {
        NSMenu *menu = note.object;
        if (![menu itemWithTitle:@"隐藏收纳篮"]) return;
        shown = menu;
        CFRunLoopPerformBlock(CFRunLoopGetMain(), kCFRunLoopCommonModes, ^{ [menu cancelTracking]; });
    }];
    NSEvent *click = [NSEvent mouseEventWithType:NSEventTypeRightMouseDown location:NSMakePoint(16,16)
        modifierFlags:0 timestamp:NSProcessInfo.processInfo.systemUptime windowNumber:window.windowNumber
        context:nil eventNumber:1 clickCount:1 pressure:1];
    [NSApp sendEvent:click];
    [center removeObserver:observer];
    assert(shown && [shown itemWithTitle:@"隐藏收纳篮"].enabled);
    [shown performActionForItemAtIndex:[shown indexOfItemWithTitle:@"隐藏收纳篮"]];
}

// ==== 按屏幕坐标分发。窗口移动后重新计算松手点 ====
static void shelfGesture(NSWindow *window, NSPoint from, NSPoint to) {
    [NSApp sendEvent:pointerEvent(NSEventTypeLeftMouseDown,window,from)];
    [NSApp sendEvent:pointerEvent(NSEventTypeLeftMouseDragged,window,[window convertPointFromScreen:to])];
    [NSApp sendEvent:pointerEvent(NSEventTypeLeftMouseUp,window,[window convertPointFromScreen:to])];
}

static void testShelfMove(VocoShelfPanel *s, NSArray *items) {
    NSRect old = s.edge.frame;
    for (NSScreen *screen in NSScreen.screens) {
        NSRect area = screen.visibleFrame;
        NSPoint corner = NSMakePoint(NSMinX(area)+2,NSMaxY(area)-2);
        shelfGesture(s.edge,NSMakePoint(23,30),corner);
        assert(NSContainsRect(area,s.edge.frame));
        [s open];
        assert(NSContainsRect(area,s.panel.frame));
        [s collapse];
        [s finishMotion];
        assert(NSPointInRect(corner,NSInsetRect(s.edge.frame,-shelfMarginX,-shelfMarginY)));
        NSPoint target = NSMakePoint(NSMidX(area),NSMidY(area)+40);
        shelfGesture(s.edge,NSMakePoint(23,30),target);
        assert(!s.expanded && s.edge.isVisible && [s.screen isEqual:screen]);
        assert(fabs(NSMidX(s.edge.frame)-target.x)<=1 && fabs(NSMidY(s.edge.frame)-target.y)<=1);
        assert(!NSEqualRects(old,s.edge.frame));
        old = s.edge.frame;
    }
    // 到达提示在拖动途中到期。保持拖动，松手才缩回数量。
    [s apply:items change:1 saved:YES];
    NSPoint start = NSMakePoint(65,20);
    NSPoint end = [s.edge convertPointToScreen:NSMakePoint(95,40)];
    [NSApp sendEvent:pointerEvent(NSEventTypeLeftMouseDown,s.edge,start)];
    [NSApp sendEvent:pointerEvent(NSEventTypeLeftMouseDragged,s.edge,NSMakePoint(95,40))];
    pump(1.35);
    assert(!s.arrived && s.entryHandle.moving && NSWidth(s.edge.frame)==130);
    [NSApp sendEvent:pointerEvent(NSEventTypeLeftMouseUp,s.edge,[s.edge convertPointFromScreen:end])];
    assert(!s.expanded && NSWidth(s.edge.frame)==46 && fabs(NSMidX(s.edge.frame)-end.x)<=1);
    capture(s.edge,@"shelf-entry");
    // 手抖仍算单击。拖标题不触发复制或置顶。
    shelfGesture(s.edge,NSMakePoint(23,30),[s.edge convertPointToScreen:NSMakePoint(25,31)]);
    pump(.30);
    assert(s.expanded && !s.edge.isVisible && !s.pinned);
    NSRect panel = s.panel.frame;
    NSPoint title = NSMakePoint(66,NSHeight(panel)-26);
    NSPoint moved = [s.panel convertPointToScreen:title];
    moved.x -= 90;
    shelfGesture(s.panel,title,moved);
    assert(s.expanded && !s.pinned && fabs(NSMinX(s.panel.frame)-NSMinX(panel)+90)<=1);
    [s collapse];
    pump(.40);
    assert(fabs(NSMidX(s.edge.frame)-NSMidX(s.panel.frame))<=1);
    assert(fabs(NSMidY(s.edge.frame)-NSMidY(s.panel.frame))<=1);
    StaticShelf *restored = [StaticShelf new];
    [restored apply:items change:0 saved:YES];
    assert(NSEqualRects(restored.edge.frame,s.edge.frame));
    [restored apply:@[] change:0 saved:YES];
    [s screensChanged:nil];
    assert(NSEqualRects(restored.edge.frame,s.edge.frame));
    printf("OK: basket drag across %lu displays, click, header drag, restore\n", NSScreen.screens.count);
}

static void testShelfEdge(VocoShelfPanel *s, NSArray *items) {
    NSInteger before = testBoard.changeCount;
    __block int changes = 0;
    s.onEdit = ^(int32_t kind, int32_t value) {
        assert(kind == VOCO_EV_SHELF_AUTO_HIDE);
        assert(value == (changes % 2 == 0));
        changes++;
    };
    [s apply:items change:0 saved:YES];
    assert(!s.autoHide && s.edge.isVisible);
    NSRect original = s.edge.frame;
    testShelfMove(s,items);
    NSRect saved = s.edge.frame;
    hideWithRightClick(s.edge);
    assert(s.autoHide && !s.edge.isVisible && !s.expanded);
    chooseVisibility(s,@"取消自动隐藏");
    assert(!s.autoHide && NSEqualRects(s.edge.frame,saved));
    [s open];
    [s togglePin:nil];
    assert(s.expanded && s.pinned);
    hideWithRightClick(s.panel);
    assert(s.autoHide && !s.pinned && !s.panel.isVisible && !s.edge.isVisible && !s.motion);
    assert(!s.clickMonitor && !s.localMonitor);
    [s setReceiving:YES];
    assert(!s.edge.isVisible && !s.overTarget);
    [s setReceiving:NO];
    [s configureCollect:YES dark:NO];
    [s apply:items change:1 saved:YES];
    assert(!s.edge.isVisible && s.count==items.count);

    // 隐藏后先移开。旧位置、按住经过和快速划过均不唤出。
    NSPoint home = NSMakePoint(NSMidX(saved),NSMidY(saved));
    NSPoint away = NSMakePoint(NSMidX(original),NSMidY(original));
    [s trackPointer:home dragging:NO now:1];
    [s trackPointer:home dragging:NO now:1.2];
    assert(!s.edge.isVisible && s.edgeState.waitForExit);
    [s trackPointer:away dragging:NO now:2];
    [s trackPointer:away dragging:NO now:2.2];
    [s trackPointer:home dragging:YES now:3];
    [s trackPointer:home dragging:NO now:3.2];
    [s trackPointer:home dragging:NO now:3.4];
    assert(!s.edge.isVisible);
    [s trackPointer:away dragging:NO now:4];
    [s trackPointer:home dragging:NO now:4.1];
    [s trackPointer:away dragging:NO now:4.15];
    [s trackPointer:home dragging:NO now:5];
    assert(!s.edge.isVisible);
    [s trackPointer:home dragging:NO now:5.1];
    assert(s.edge.isVisible && [s containsWindow:s.edge.windowNumber]);
    [s trackPointer:home dragging:NO now:6];
    assert(!s.expanded && NSPointInRect(home,s.edge.frame));
    [s trackPointer:away dragging:NO now:7];
    [s trackPointer:away dragging:NO now:7.3];
    assert(!s.edge.isVisible && ![s containsWindow:s.edge.windowNumber]);
    [s trackPointer:home dragging:NO now:8];
    [s trackPointer:home dragging:NO now:8.1];
    assert(s.edge.isVisible && !s.expanded);
    shelfGesture(s.edge,NSMakePoint(23,20),[s.edge convertPointToScreen:NSMakePoint(23,20)]);
    assert(s.expanded);
    [s collapse];
    pump(.4);
    assert(!s.panel.isVisible && !s.edge.isVisible);
    chooseVisibility(s,@"取消自动隐藏");
    assert(!s.autoHide && s.edge.isVisible && changes == 4 && s.count == items.count);
    [s configureCollect:NO dark:NO];
    [s setReceiving:YES];
    VocoNative *native = [VocoNative alloc];
    native.ready = YES;
    native.pendingReadyText = @"保留当前听写";
    CGEventRef event = CGEventCreateMouseEvent(NULL,kCGEventRightMouseDown,CGPointZero,kCGMouseButtonRight);
    CGEventSetIntegerValueField(event,kCGMouseEventWindowUnderMousePointer,s.edge.windowNumber);
    assert([native handleEventType:kCGEventRightMouseDown event:event] && native.ready);
    CFRelease(event);
    hideWithRightClick(s.edge);
    assert(!s.edge.isVisible && native.ready && native.pendingReadyText.length);
    [s setReceiving:NO];
    [s apply:@[] change:2 saved:YES];
    chooseVisibility(s,@"取消自动隐藏");
    assert(changes==6 && !s.autoHide && !s.edge.isVisible && testBoard.changeCount==before);
    s.onEdit = nil;
    puts("OK: hide via menu, original position, mouse exit, drag guard, restored mode, dictation unaffected");
}
