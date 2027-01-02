// [INPUT]: 使用合成条目、私有粘贴板和离屏 AppKit 表格。
// [OUTPUT]: 核对行复用、滚动定位、置顶、单项操作、整篮内容、旧操作失效和开合释放。
// [POS]: 由 shelf.m 调用。禁止使用系统粘贴板与全局输入。
// [PROTOCOL]: Update this header on change, then check AGENTS.md
static void shelfSnapshot(VocoShelfPanel *s, NSString *name) {
    NSString *dir = NSProcessInfo.processInfo.environment[@"VOCO_SHELF_RENDER"];
    if (!dir.length) return;
    NSView *view = s.panel.contentView;
    [view layoutSubtreeIfNeeded];
    NSBitmapImageRep *rep = [view bitmapImageRepForCachingDisplayInRect:view.bounds];
    [view cacheDisplayInRect:view.bounds toBitmapImageRep:rep];
    NSData *data = [rep representationUsingType:NSBitmapImageFileTypePNG properties:@{}];
    assert([data writeToFile:[dir stringByAppendingPathComponent:name] atomically:YES]);
}

static void testShelfList(void) {
    StaticShelf *s = [StaticShelf new];
    s.edge = [TestShelfSurface new];
    s.panel = [TestShelfSurface new];
    s.panel.styleMask = NSWindowStyleMaskBorderless | NSWindowStyleMaskNonactivatingPanel;
    s.edge.styleMask = s.panel.styleMask;
    s.edge.shelf = s.panel.shelf = s;
    NSArray *shortList = @[@"第一条，明天上午见。",@"第二条\n记得带上材料。",@"第三条，下午三点开会。"];
    [s apply:shortList change:0 saved:YES];
    [s open];
    assert(![s.list.documentView isKindOfClass:NSTableView.class]);
    testOrder(s,shortList);
    testDrag(s);
    shelfSnapshot(s,@"shelf.png");
    [s configureCollect:YES dark:YES];
    shelfSnapshot(s,@"shelf-dark.png");
    NSString *longText = [@"很长的内容。\n" stringByPaddingToLength:280 withString:@"段落。\n" startingAtIndex:0];
    [s apply:@[longText] change:0 saved:YES];
    assert([s.list.documentView isKindOfClass:NSTableView.class]);
    assert(NSHeight(s.list.documentView.frame)>s.list.contentSize.height);
    testOrder(s,@[longText]);
    NSMutableArray *items = [NSMutableArray array];
    for (NSInteger i=0; i<1000; ++i) {
        [items addObject:[NSString stringWithFormat:@"第 %ld 条。%@",i+1,
            i%7 ? @"短句。" : @"中英混排。Example 👩🏽‍💻\n第一段。\n第二段。\n第三段。"]];
    }
    [s apply:items change:1 saved:YES];
    VocoShelfTable *table = (VocoShelfTable *)s.list.documentView;
    assert(table.numberOfRows == items.count && table.subviews.count<30);
    assert([s.allButton.text isEqual:[items componentsJoinedByString:@"\n\n"]]);
    for (NSNumber *num in @[@0,@501,@999,@20,@700,@1,@800]) {
        NSInteger row = num.integerValue, index = items.count-1-row;
        [table scrollRowToVisible:row];
        [table layoutSubtreeIfNeeded];
        NSRect rect = [table rectOfRow:row];
        assert(NSIntersectsRect(rect,s.list.contentView.bounds));
        VocoShelfCell *cell = [table viewAtColumn:0 row:row makeIfNecessary:NO];
        assert(cell && cell.hit.tag==index && cell.remove.tag==index);
        assert([cell.body.stringValue isEqual:items[index]] && [cell.hit.text isEqual:items[index]]);
        assert(NSHeight(cell.frame) >= 80 && NSHeight(cell.frame) == [s.rows heightAt:index]);
        assert([cell.hit.accessibilityLabel containsString:items[index]]);
        [cell.hit performClick:nil];
        assert([[testBoard stringForType:NSPasteboardTypeString] isEqual:items[index]]);
    }
    NSPoint before = s.list.contentView.bounds.origin;
    [s togglePin:nil];
    assert(s.pinned && s.list.documentView == table && NSEqualPoints(before,s.list.contentView.bounds.origin));
    assert([s.pinButton.toolTip isEqual:@"取消置顶"]);
    [s togglePin:nil];
    assert(!s.pinned && s.list.documentView == table);
    __block int edits = 0;
    s.onEdit = ^(int32_t kind, int32_t index) {
        assert(kind == VOCO_EV_SHELF_REMOVE && index == 199);
        edits++;
    };
    VocoShelfCell *cell = [table viewAtColumn:0 row:800 makeIfNecessary:NO];
    [cell.remove performClick:nil];
    [cell.remove performClick:nil];
    assert(edits==1);
    [items removeObjectAtIndex:199];
    VocoShelfRowButton *oldBatch = s.allButton;
    [s apply:items change:2 saved:YES];
    NSInteger writes = testBoard.changeCount;
    [s copyOne:cell.hit];
    [s copyAll:oldBatch];
    [s removeOne:cell.remove];
    assert(writes==testBoard.changeCount && edits==1);
    assert(!s.waiting && fabs(s.list.contentView.bounds.origin.y-before.y)<1);
    assert([s.allButton.text isEqual:[items componentsJoinedByString:@"\n\n"]]);
    [s apply:shortList change:1 saved:YES];
    testOrder(s,shortList);
    [s clear:nil];
    VocoShelfButton *oldConfirm = s.confirmButton;
    [s apply:shortList change:0 saved:YES];
    [s clear:nil];
    [s confirmClear:oldConfirm];
    assert(s.confirming && !s.waiting && edits==1);
    [s clear:nil];
    [s collapse];
    assert(!s.list && !s.allButton);
    [s apply:@[] change:2 saved:YES];
    assert(!s.rows);
    // 多次开合时不能遗留列表、回调或过期的拖放数据。
    for (int i=0; i<40; ++i) {
        __weak NSView *document;
        @autoreleasepool {
            [s apply:(i%2 ? items : shortList) change:0 saved:YES];
            [s open];
            document = s.list.documentView;
            assert(document && s.clickMonitor && s.localMonitor);
            [s collapse];
            assert(!s.clickMonitor && !s.localMonitor && !s.list && !s.panel.contentView);
        }
        assert(!document);
    }
    puts("OK: 40 open/close cycles, stale copy/remove/clear ignored");
    puts("OK: 1000 rows, scroll, reuse, layout, pin, remove, private copy, drag and clear");
}
