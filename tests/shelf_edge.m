// [INPUT]: 用独立窗口、合成鼠标坐标和真实 NSMenu 驱动收纳篮。
// [OUTPUT]: 校验自动隐藏、边缘唤出、防误触和显隐偏好回传。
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
    [s open];
    [s togglePin:nil];
    assert(s.expanded && s.pinned);
    hideWithRightClick(s.panel);
    assert(s.autoHide && !s.pinned && !s.panel.isVisible && !s.edge.isVisible && !s.motion);
    assert(!s.clickMonitor && !s.localMonitor && !s.hoverTimer);
    [s setReceiving:YES];
    assert(!s.edge.isVisible && !s.overTarget);
    [s setReceiving:NO];
    [s configureCollect:YES dark:NO];
    [s apply:items change:1 saved:YES];
    assert(!s.edge.isVisible && s.count==items.count);

    // 同一个显示器内，只有停在右边缘且未拖动时才唤出入口。
    VocoShelfEdgeState hidden = s.edgeState;
    assert(hidden.waitForExit);
    printf("Testing right edge across %lu displays.\n", NSScreen.screens.count);
    for (NSScreen *screen in NSScreen.screens) {
        NSRect bounds = screen.frame;
        NSPoint edge = NSMakePoint(NSMaxX(bounds)-1, NSMidY(bounds)+75);
        NSPoint away = NSMakePoint(NSMidX(bounds), NSMidY(bounds));
        NSPoint corner = NSMakePoint(edge.x, NSMaxY(bounds)-2);
        VocoShelfEdgeState state = hidden;
        assert(!voco_shelf_track_edge(&state,edge,screen,NSZeroRect,NO,1));
        assert(!voco_shelf_track_edge(&state,edge,screen,NSZeroRect,NO,1.4));
        assert(!voco_shelf_track_edge(&state,away,screen,NSZeroRect,NO,1.5));
        assert(!voco_shelf_track_edge(&state,corner,screen,NSZeroRect,NO,2));
        assert(!voco_shelf_track_edge(&state,corner,screen,NSZeroRect,NO,2.2));
        assert(!voco_shelf_track_edge(&state,edge,screen,NSZeroRect,YES,2.3));
        assert(!voco_shelf_track_edge(&state,edge,screen,NSZeroRect,NO,2.5));
        assert(!voco_shelf_track_edge(&state,away,screen,NSZeroRect,NO,2.6));
        assert(!voco_shelf_track_edge(&state,edge,screen,NSZeroRect,NO,3));
        assert(voco_shelf_track_edge(&state,edge,screen,NSZeroRect,NO,3.1) && state.revealed);
        s.screen = screen;
        s.edgeState = state;
        [s refreshEdge];
        assert(s.edge.isVisible && !s.expanded && [s containsWindow:s.edge.windowNumber]);
        NSRect button = s.edge.frame;
        assert(NSContainsRect(screen.visibleFrame,button) && fabs(NSMidY(button)-edge.y)<=1);
        assert(!voco_shelf_track_edge(&state,edge,screen,button,NO,4));
        assert(!voco_shelf_track_edge(&state,away,screen,button,NO,4.1));
        assert(voco_shelf_track_edge(&state,away,screen,button,NO,4.4) && !state.revealed);
        s.edgeState = state;
        [s refreshEdge];
        assert(!s.edge.isVisible && ![s containsWindow:s.edge.windowNumber]);
    }
    [s open];
    assert(s.expanded);
    [s collapse];
    pump(.4);
    assert(!s.panel.isVisible && !s.edge.isVisible);
    chooseVisibility(s,@"取消自动隐藏");
    assert(!s.autoHide && s.edge.isVisible && changes == 2 && s.count == items.count);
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
    assert(changes==4 && !s.autoHide && !s.edge.isVisible && testBoard.changeCount==before);
    s.onEdit = nil;
    puts("OK: hide via menu, edge dwell, mouse exit, drag and corner guards, restored mode, dictation unaffected");
}
