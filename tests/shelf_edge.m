// [INPUT]: 用独立窗口、合成鼠标坐标和真实 NSMenu 驱动收纳篮。
// [OUTPUT]: 固定离屏用例的目标屏幕。验证右缘中段和自选原位。核对真实窗口不随应用隐藏。验证自动隐藏下的保存回执和遮挡恢复。拦截离屏菜单。校验点击展开、跨屏拖动、位置恢复、双屏接缝内侧唤出、跨屏收起、按钮复用和按下期间的延后刷新、移开折返和显隐偏好回传。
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

// ==== 右侧 Dock、相邻显示器、移动到屏幕内部 ====
static void testShelfRevealZone(void) {
    NSRect screen = NSMakeRect(-1440,0,1440,900);
    NSRect visible = NSMakeRect(-1440,0,1360,870);
    NSRect strip = shelfRightStrip(screen);
    for (NSInteger y = 0; y < 900; ++y) {
        BOOL middle = y >= 225 && y < 675;
        assert(NSPointInRect(NSMakePoint(-36,y),strip) == middle);
        assert(NSPointInRect(NSMakePoint(-0.5,y),strip) == middle);
        assert(!NSPointInRect(NSMakePoint(-36.5,y),strip));
        assert(!NSPointInRect(NSMakePoint(0,y),strip));
    }
    NSRect button = shelfFit(shelfCenter(nil,visible),NSMakeSize(46,60),visible);
    NSRect zone = shelfRevealZone(button,visible,screen);
    assert(NSMidY(button)==NSMidY(visible) && NSMaxX(button)==NSMaxX(visible)-shelfMarginX);
    NSPoint near = NSMakePoint(-1,NSMidY(button)+35);
    NSPoint home = NSMakePoint(NSMidX(button),NSMidY(button));
    assert(NSPointInRect(near,zone) && NSPointInRect(home,zone));
    assert(!NSPointInRect(NSMakePoint(1,home.y),zone));
    assert(!NSPointInRect(NSMakePoint(-1,home.y+160),zone));
    VocoShelfEdgeState state = {0};
    assert(!voco_shelf_track_edge(&state,near,ShelfRightEdge,NO,1));
    assert(voco_shelf_track_edge(&state,near,ShelfRightEdge,NO,1.1) && state.revealed);
    NSPoint away = NSMakePoint(-300,home.y);
    assert(!voco_shelf_track_edge(&state,away,ShelfOutside,NO,2));
    assert(!voco_shelf_track_edge(&state,home,ShelfNearButton,NO,2.35));
    assert(!voco_shelf_track_edge(&state,home,ShelfNearButton,NO,3) && state.revealed);
    // 自选位置允许靠近顶部。沿边的原位范围不能扩到周围工具栏。
    NSRect custom = shelfFit(NSMakePoint(-1,795),button.size,visible);
    NSRect saved = shelfRevealZone(custom,visible,screen);
    assert(NSPointInRect(NSMakePoint(-1,795),saved));
    assert(!NSPointInRect(NSMakePoint(-1,865),saved));
    button.origin.x = -700;
    zone = shelfRevealZone(button,visible,screen);
    assert(!NSPointInRect(near,zone) && !NSPointInRect(home,zone));
    assert(NSPointInRect(NSMakePoint(-716,home.y),zone));
    assert(!NSPointInRect(NSMakePoint(-716,home.y+95),zone));
}

static void testShelfEdge(VocoShelfPanel *s, NSArray *items) {
    testShelfRevealZone();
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
    // 旧位置中心已在中段触发区内。取原按钮内侧且不落入右侧触发区的点。
    NSPoint away = NSMakePoint(NSMinX(original)+4,NSMidY(original));
    [s resetEdgeAt:home];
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
    assert(s.edge.isVisible && !s.expanded);
    [s trackPointer:away dragging:NO now:7.5];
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

// ==== 离屏模式仅在独立测试进程运行。窗口不提交给桌面，菜单保留真实动作 ====
@interface TestShelfSurface : VocoFloatingPanel
@property(nonatomic) BOOL shown;
@end
@implementation TestShelfSurface
- (BOOL)isVisible { return self.shown; }
- (void)orderFrontRegardless { self.shown = YES; }
- (void)orderOut:(id)sender { self.shown = NO; }
@end

@interface AnimatedShelf : VocoShelfPanel
@end
@implementation AnimatedShelf
- (BOOL)reduceMotion { return NO; }
@end

// ==== 已保存和未保存必须可见。动画结束不得覆盖下一次到达 ====
static void testShelfArrival(void) {
    VocoShelfPanel *s=[AnimatedShelf new];
    // TestShelfSurface 替代真实面板前检查隐藏启动的关键属性。
    for (NSPanel *window in @[s.edge,s.panel]) {
        assert(!window.canHide && !window.hidesOnDeactivate);
        assert(window.collectionBehavior & NSWindowCollectionBehaviorCanJoinAllSpaces);
        assert(window.collectionBehavior & NSWindowCollectionBehaviorFullScreenAuxiliary);
    }
    s.edge=[TestShelfSurface new];
    s.panel=[TestShelfSurface new];
    s.autoHide=YES;
    [s apply:@[@"第一句"] change:0 saved:YES];
    assert(!s.edge.isVisible);
    VocoNative *native=[VocoNative alloc];
    native.ready=YES;
    native.pendingReadyText=@"第二句";
    pressTab(native,NSZeroPoint);
    checkDelivery(VOCO_EV_SHELF_ADD,@"第二句");
    assert(!native.ready && !native.pendingReadyText);
    [s apply:@[@"第一句",@"第二句"] change:1 saved:YES];
    assert(s.edge.isVisible && [s.entryHandle.title isEqual:@"已收下 · 2"]);
    assert([s.edge.contentView.layer animationForKey:@"shelfArrival"]);
    assert(NSContainsRect(shelfScreenAt(NSEvent.mouseLocation).visibleFrame,s.edge.frame));
    pump(.35);
    [s apply:@[@"第一句",@"第二句",@"第三句"] change:1 saved:NO];
    assert([s.entryHandle.title isEqual:@"未保存"]);
    assert(![s.edge.contentView.layer animationForKey:@"shelfArrival"]);
    pump(.95);
    assert(s.edge.isVisible);
    pump(.4);
    assert(!s.edge.isVisible);
    StaticShelf *still=[StaticShelf new];
    still.edge=[TestShelfSurface new];
    still.panel=[TestShelfSurface new];
    still.autoHide=YES;
    [still apply:@[@"静态提示"] change:1 saved:YES];
    assert(still.edge.isVisible && ![still.edge.contentView.layer animationForKey:@"shelfArrival"]);
    puts("OK: Tab, hidden basket arrival, count, failed save, repeat, reduce motion");
}

static NSMenu *capturedShelfMenu;
static void captureShelfMenu(id cls, SEL cmd, NSMenu *menu, NSEvent *event, NSView *view) {
    assert([(VocoFloatingPanel *)view.window showingMenu]);
    capturedShelfMenu = menu;
}

// ==== 直接向拖动控件发送局部坐标。在隔离偏好域重建篮子 ====
static void dragShelfHandle(VocoShelfHandle *handle, NSPoint to) {
    NSWindow *window = handle.window;
    NSPoint start = [handle convertPoint:NSMakePoint(NSMidX(handle.bounds),NSMidY(handle.bounds)) toView:nil];
    [handle mouseDown:pointerEvent(NSEventTypeLeftMouseDown,window,start)];
    [handle mouseDragged:pointerEvent(NSEventTypeLeftMouseDragged,window,[window convertPointFromScreen:to])];
    [handle mouseUp:pointerEvent(NSEventTypeLeftMouseUp,window,[window convertPointFromScreen:to])];
}

static void testShelfPlacement(void) {
    [NSUserDefaults.standardUserDefaults removeObjectForKey:shelfPositionKey];
    StaticShelf *s = [StaticShelf new];
    s.edge = [TestShelfSurface new];
    s.panel = [TestShelfSurface new];
    s.panel.styleMask = NSWindowStyleMaskBorderless | NSWindowStyleMaskNonactivatingPanel;
    s.edge.styleMask = s.panel.styleMask;
    [s apply:@[@"位置测试"] change:0 saved:YES];
    NSRect area = s.screen.visibleFrame;
    assert(!s.position && fabs(NSMidY(s.edge.frame)-NSMidY(area))<=1);
    assert(fabs(NSMaxX(area)-NSMaxX(s.edge.frame)-shelfMarginX)<=1);
    for (NSScreen *screen in NSScreen.screens) {
        area = screen.visibleFrame;
        NSPoint corner = NSMakePoint(NSMinX(area)+50,NSMaxY(area)-60);
        dragShelfHandle(s.entryHandle,corner);
        assert([s.screen isEqual:screen] && NSPointInRect(corner,s.edge.frame));
        assert(NSEqualRects([[StaticShelf new] frameFor:s.entrySize],s.edge.frame));
        [s open];
        VocoShelfHandle *title = (VocoShelfHandle *)[s.panel.contentView hitTest:NSMakePoint(66,NSHeight(s.panel.frame)-26)];
        assert([title isKindOfClass:VocoShelfHandle.class]);
        dragShelfHandle(title,NSMakePoint(NSMidX(area),NSMidY(area)+80));
        [s collapse];
        assert(fabs(NSMidX(s.edge.frame)-NSMidX(s.panel.frame))<=1);
        assert(fabs(NSMidY(s.edge.frame)-NSMidY(s.panel.frame))<=1);
        assert(NSEqualRects([[StaticShelf new] frameFor:s.entrySize],s.edge.frame));
    }
    [NSUserDefaults.standardUserDefaults removeObjectForKey:shelfPositionKey];
    puts("OK: default right center, cross-display handle and title drag, restored placement");
}

static void testShelfOffscreen(void) {
    testShelfPlacement();
    testShelfArrival();
    testShelfRevealZone();
    StaticShelf *s = [StaticShelf new];
    s.edge = [TestShelfSurface new];
    s.panel = [TestShelfSurface new];
    s.edge.shelf = s.panel.shelf = s;
    s.position = nil;
    s.screen = NSScreen.screens.firstObject;
    method_setImplementation(class_getClassMethod(NSMenu.class,@selector(popUpContextMenu:withEvent:forView:)),(IMP)captureShelfMenu);
    [s apply:@[@"测试条目"] change:0 saved:YES];
    NSRect original = s.edge.frame;
    NSPoint away = NSMakePoint(NSMidX(s.screen.frame),NSMidY(s.screen.frame));
    NSPoint near = NSMakePoint(NSMaxX(s.screen.frame)-36,NSMidY(s.screen.frame)+NSHeight(s.screen.frame)*0.125);
    NSPoint home = NSMakePoint(NSMidX(original),NSMidY(original));
    NSPoint click = NSMakePoint(20,20);
    // 常显和自动隐藏都要沿边重新定位。两次停靠之间不离开右侧。
    for (int mode = 0; mode <= 1; ++mode) {
        s.autoHide = mode;
        [s resetEdgeAt:away];
        CFTimeInterval time = 10;
        for (NSScreen *screen in NSScreen.screens) {
            NSRect area = screen.visibleFrame;
            NSPoint edge = NSMakePoint(NSMaxX(screen.frame)-30,NSMidY(screen.frame)-144);
            for (CGFloat fraction = 0.1; fraction < 1; fraction += 0.8) {
                NSPoint corner = NSMakePoint(edge.x,NSMinY(screen.frame)+NSHeight(screen.frame)*fraction);
                NSRect before = s.edge.frame;
                BOOL visible = s.edge.isVisible;
                [s trackPointer:corner dragging:NO now:time];
                [s trackPointer:corner dragging:NO now:time+0.15];
                assert(s.edge.isVisible == visible && NSEqualRects(s.edge.frame,before));
                time += 0.2;
            }
            for (int step = 0; step < 5; ++step) {
                NSView *previous = s.edge.isVisible ? s.edge.contentView : nil;
                edge.y += 36;
                [s trackPointer:edge dragging:NO now:time];
                [s trackPointer:edge dragging:NO now:time+0.12];
                assert(s.edge.isVisible && !s.expanded && NSContainsRect(area,s.edge.frame));
                assert(fabs(NSMidY(s.edge.frame)-edge.y)<=1);
                if (previous) assert(s.edge.contentView == previous);
                time += 0.3;
            }
            // 移到按钮上或停留在菜单时不能跟着跑。
            NSRect parked = s.edge.frame;
            NSPoint onButton = NSMakePoint(NSMidX(parked),NSMidY(parked)+19);
            VocoShelfHandle *handle = s.entryHandle;
            [s trackPointer:onButton dragging:NO now:time];
            [s trackPointer:onButton dragging:NO now:time+0.2];
            assert(NSEqualRects(parked,s.edge.frame) && s.entryHandle == handle);
            edge.y += 60;
            s.edge.showingMenu = YES;
            [s trackPointer:edge dragging:NO now:time+0.3];
            [s trackPointer:edge dragging:NO now:time+0.5];
            s.edge.showingMenu = NO;
            [s trackPointer:edge dragging:YES now:time+0.6];
            [s trackPointer:edge dragging:YES now:time+0.8];
            assert(NSEqualRects(parked,s.edge.frame));
            time += 1;
        }
        if (!mode) {
            NSRect temporary = s.edge.frame;
            [s open];
            assert(s.expanded && NSContainsRect(s.activeScreen.visibleFrame,s.panel.frame));
            [s collapse];
            assert(NSEqualRects(temporary,s.edge.frame));
        }
        [s trackPointer:away dragging:NO now:time];
        [s trackPointer:away dragging:NO now:time+0.6];
        assert(mode ? !s.edge.isVisible : NSEqualRects(original,s.edge.frame));
    }
    printf("OK: continuous edge retargeting in both modes on %lu screens\n",NSScreen.screens.count);
    s.autoHide = NO;
    [s screensChanged:nil];
    assert(s.rightStrips == nil);
    // 屏幕变化会按真实指针重选屏幕。余下合成坐标都属于首屏。
    s.screen = NSScreen.screens.firstObject;
    [s refreshEdge];
    assert(NSEqualRects(original,s.edge.frame));
    assert([s atRightEdge:near]);
    // 刚按下还没拖动时收到新快照。松手前保留原按钮，取消点击后才显示新数量。
    VocoShelfHandle *pressed = s.entryHandle;
    [pressed mouseDown:pointerEvent(NSEventTypeLeftMouseDown,s.edge,click)];
    [s apply:@[@"临时条目",@"新增"] change:0 saved:YES];
    assert(s.pendingEntry && s.entryHandle==pressed && pressed.trackingPress);
    [pressed mouseUp:pointerEvent(NSEventTypeLeftMouseUp,s.edge,NSMakePoint(-2,-2))];
    assert(!s.pendingEntry && !s.expanded && [s.entryHandle.title isEqual:@"2"]);
    [s apply:@[@"测试条目"] change:0 saved:YES];
    [s.edge sendEvent:pointerEvent(NSEventTypeRightMouseDown,s.edge,click)];
    assert(!s.expanded && !s.edge.showingMenu && [capturedShelfMenu itemWithTitle:@"隐藏收纳篮"]);
    [capturedShelfMenu performActionForItemAtIndex:0];
    assert(s.autoHide && !s.edge.isVisible);
    [s resetEdgeAt:home];
    [s trackPointer:home dragging:NO now:1];
    [s trackPointer:home dragging:NO now:1.2];
    assert(!s.edge.isVisible);
    // 收起后沿边换一个高度，无须先往屏幕内部绕一圈。
    [s resetEdgeAt:near];
    NSPoint above = NSMakePoint(near.x,near.y+40);
    [s trackPointer:above dragging:NO now:1.21];
    [s trackPointer:above dragging:NO now:1.32];
    assert(s.edge.isVisible && fabs(NSMidY(s.edge.frame)-above.y)<=1);
    [s trackPointer:away dragging:NO now:1.4];
    [s trackPointer:away dragging:NO now:1.9];
    assert(!s.edge.isVisible);
    // 在顶部或底部一直停留也不能唤出。中段内快速经过不触发。
    NSPoint top = NSMakePoint(near.x,NSMaxY(s.screen.frame)-1);
    NSPoint bottom = NSMakePoint(near.x,NSMinY(s.screen.frame));
    [s trackPointer:top dragging:NO now:2.01];
    [s trackPointer:top dragging:NO now:2.31];
    assert(!s.edge.isVisible);
    [s trackPointer:bottom dragging:NO now:2.4];
    [s trackPointer:bottom dragging:NO now:2.7];
    assert(!s.edge.isVisible && !s.revealPoint && !s.position);
    [s trackPointer:near dragging:NO now:3.61];
    [s trackPointer:away dragging:NO now:3.66];
    assert(!s.edge.isVisible);
    [s trackPointer:near dragging:YES now:3.7];
    [s trackPointer:near dragging:NO now:3.8];
    [s trackPointer:near dragging:NO now:3.95];
    assert(!s.edge.isVisible);
    [s trackPointer:away dragging:NO now:4];
    [s trackPointer:near dragging:NO now:4.1];
    [s trackPointer:near dragging:NO now:4.2];
    NSRect revealed = s.edge.frame;
    [s.edge orderOut:nil];
    [s trackPointer:near dragging:NO now:4.25];
    assert(s.edge.isVisible && NSEqualRects(s.edge.frame,revealed));
    s.edge.alphaValue = 0;
    [s trackPointer:near dragging:NO now:4.38];
    assert(s.edge.alphaValue == 1);
    assert(s.edge.isVisible && fabs(NSMidY(revealed)-near.y)<=1 && !s.position);
    [s trackPointer:NSMakePoint(near.x,near.y+26) dragging:NO now:4.4];
    assert(NSEqualRects(revealed,s.edge.frame));
    [s.entryHandle mouseEntered:[NSEvent enterExitEventWithType:NSEventTypeMouseEntered location:click
        modifierFlags:0 timestamp:0 windowNumber:s.edge.windowNumber context:nil eventNumber:1 trackingNumber:1 userData:NULL]];
    pump(.35);
    [s trackPointer:NSMakePoint(NSMidX(revealed),NSMidY(revealed)) dragging:NO now:5];
    assert(!s.expanded && NSEqualRects(revealed,s.edge.frame));
    [s.edge sendEvent:pointerEvent(NSEventTypeRightMouseDown,s.edge,click)];
    assert([capturedShelfMenu itemWithTitle:@"取消自动隐藏"] && !s.expanded);
    capturedShelfMenu = nil;
    [s.edge sendEvent:[NSEvent mouseEventWithType:NSEventTypeLeftMouseDown location:click
        modifierFlags:NSEventModifierFlagControl timestamp:0 windowNumber:s.edge.windowNumber
        context:nil eventNumber:2 clickCount:1 pressure:1]];
    [s.entryHandle mouseUp:pointerEvent(NSEventTypeLeftMouseUp,s.edge,click)];
    assert([capturedShelfMenu itemWithTitle:@"取消自动隐藏"] && !s.expanded);
    [capturedShelfMenu performActionForItemAtIndex:0];
    assert(!s.autoHide && s.edge.isVisible && NSEqualRects(original,s.edge.frame));
    [s.entryHandle mouseDown:pointerEvent(NSEventTypeLeftMouseDown,s.edge,click)];
    [s.entryHandle mouseUp:pointerEvent(NSEventTypeLeftMouseUp,s.edge,click)];
    assert(s.expanded && !s.edge.isVisible);
    [s.panel sendEvent:pointerEvent(NSEventTypeRightMouseDown,s.panel,click)];
    assert([capturedShelfMenu itemWithTitle:@"隐藏收纳篮"]);
    [capturedShelfMenu performActionForItemAtIndex:0];
    assert(s.autoHide && !s.expanded && !s.edge.isVisible && s.count == 1);
    // 中间拖放保存的位置不受临时唤出和展开影响。
    s.position = shelfPosition(shelfFit(away,s.entrySize,s.screen.visibleFrame),s.screen);
    NSRect saved = [s frameFor:s.entrySize];
    [s resetEdgeAt:home];
    [s trackPointer:near dragging:NO now:6];
    [s trackPointer:near dragging:NO now:6.1];
    [s.entryHandle mouseDown:pointerEvent(NSEventTypeLeftMouseDown,s.edge,click)];
    [s.entryHandle mouseUp:pointerEvent(NSEventTypeLeftMouseUp,s.edge,click)];
    assert(s.expanded && NSPointInRect(NSMakePoint(NSMidX(revealed),near.y),s.panel.frame));
    [s collapse];
    assert(!s.revealPoint && NSEqualRects(saved,[s frameFor:s.entrySize]));
    puts("OK: middle 50% strip (36pt wide), cursor position, bounds, restore, dwell, drag, hover, right/Control click, open and hide");
}
