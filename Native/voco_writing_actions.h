// [INPUT]: 接收快捷键、听写草稿、朗读选区和带会话编号的模型响应。
// [OUTPUT]: 风格稿偏离关键信息时回退。支持翻译输入选择 Option 侧键。仅本机时禁止选文翻译。选中翻译按原选区进程解析模型。翻译切换区仅覆盖标题左侧。触发翻译和重贴。译文先预览，原文核验后才能替换。
// [POS]: 由 VocoNative 引入。复用原有录音、终稿交付与播放器。
// [PROTOCOL]: Update this header on change, then check AGENTS.md

- (void)closePreview {
    [self.previewPanel orderOut:nil];
    self.previewPanel=nil;
    self.previewText=nil;
    self.previewSpan=nil;
    self.previewPlan=nil;
}

- (void)copyPreview {
    voco_clipboard_set(self.previewText.UTF8String);
    [self closePreview];
    [self.hud toast:@"已复制"];
}

- (void)replacePreview {
    if (![self.previewSpan replace:self.previewText]) {
        [self.hud toast:@"无法安全替换，请复制译文"];
        return;
    }
    [self closePreview];
}

- (void)speakPreview:(NSButton *)button {
    if (self.reader.active) [self.reader finish:nil];
    self.reader.active=YES;
    self.reader.selection=button.tag ? self.previewText : self.previewPlan.input;
    voco_push_event(VOCO_EV_SPEAK_LAST,NULL,NULL,++self.reader.epoch);
}

- (void)showPreview:(NSString *)text error:(NSString *)error {
    [self closePreview];
    [self.hud hide];
    self.previewPlan=self.plan;
    self.previewSpan=self.translationSpan;
    self.previewText=text;
    self.finishing=self.capturing=NO;
    [self.speechTask cancel]; self.speechTask=nil; self.speechReq=nil;
    self.rawDraft=self.localDraft=nil;
    self.plan=nil;
    self.translationSpan=nil;
    [VocoShelfPanel.shared setReceiving:NO];
    [self updateMenuIcon];
    CGFloat w=376;
    NSFont *font=[NSFont systemFontOfSize:15];
    CGFloat height=[text boundingRectWithSize:NSMakeSize(w-42,CGFLOAT_MAX)
        options:NSStringDrawingUsesLineFragmentOrigin attributes:@{NSFontAttributeName:font}].size.height;
    CGFloat h=MAX(148,MIN(360,ceil(height)+112));
    NSRect frame=NSMakeRect(0,0,w,h);
    NSPanel *panel=[[NSPanel alloc] initWithContentRect:frame
        styleMask:NSWindowStyleMaskNonactivatingPanel|NSWindowStyleMaskBorderless backing:NSBackingStoreBuffered defer:NO];
    self.previewPanel=panel;
    panel.level=NSFloatingWindowLevel;
    panel.hidesOnDeactivate=NO;
    panel.movableByWindowBackground=YES;
    panel.collectionBehavior=NSWindowCollectionBehaviorCanJoinAllSpaces|NSWindowCollectionBehaviorFullScreenAuxiliary;
    panel.opaque=NO; panel.backgroundColor=NSColor.clearColor; panel.hasShadow=YES;
    panel.appearance=[NSAppearance appearanceNamed:g_dark_theme ? NSAppearanceNameDarkAqua : NSAppearanceNameAqua];
    NSView *root=panel.contentView;
    root.wantsLayer=YES;
    root.layer.cornerRadius=14;
    root.layer.masksToBounds=YES;
    root.layer.backgroundColor=[NSColor colorWithWhite:g_dark_theme ? 0.105 : 1 alpha:1].CGColor;
    NSString *title=error.length ? error : @"选中翻译";
    NSTextField *heading=[NSTextField labelWithString:title];
    heading.font=[NSFont systemFontOfSize:12 weight:NSFontWeightMedium];
    heading.textColor=NSColor.secondaryLabelColor;
    heading.frame=NSMakeRect(18,h-33,w-65,18);
    heading.lineBreakMode=NSLineBreakByTruncatingTail;
    heading.toolTip=title;
    [root addSubview:heading];
    NSButton *close=[NSButton buttonWithImage:[NSImage imageWithSystemSymbolName:@"xmark" accessibilityDescription:@"关闭"] target:self action:@selector(closePreview)];
    close.bordered=NO; close.frame=NSMakeRect(w-40,h-38,28,28);
    [root addSubview:close];
    NSScrollView *scroll=[[NSScrollView alloc] initWithFrame:NSMakeRect(18,52,w-36,h-98)];
    scroll.hasVerticalScroller=YES; scroll.autohidesScrollers=YES; scroll.drawsBackground=NO;
    NSTextField *body=[NSTextField wrappingLabelWithString:text];
    body.font=font; body.frame=NSMakeRect(0,0,w-42,ceil(height)+10);
    body.selectable=NO;
    scroll.documentView=body;
    [root addSubview:scroll];
    CGFloat x=14;
    NSArray *labels=error.length ? @[@"复制原文",@"重试"] : @[@"朗读原文",@"朗读译文",@"复制",@"替换"];
    SEL actions[]={@selector(speakPreview:),@selector(speakPreview:),@selector(copyPreview),@selector(replacePreview)};
    for (NSUInteger i=0;i<labels.count;i++) {
        SEL act=error.length ? (i ? @selector(retryOutput) : @selector(copyPreview)) : actions[i];
        NSButton *button=[NSButton buttonWithTitle:labels[i] target:self action:act];
        button.tag=i;
        button.bezelStyle=NSBezelStyleRounded;
        button.frame=NSMakeRect(x,11,i<2 ? 92 : 73,31);
        button.enabled=i!=3 || self.previewSpan!=nil;
        if (!button.enabled) button.toolTip=@"此选区不支持安全替换";
        x+=button.frame.size.width+3;
        [root addSubview:button];
    }
    NSPoint mouse=NSEvent.mouseLocation;
    NSScreen *screen=NSScreen.mainScreen;
    for (NSScreen *s in NSScreen.screens) if (NSPointInRect(mouse,s.frame)) screen=s;
    NSRect box=NSInsetRect(screen.visibleFrame,8,8);
    frame.origin.x=MAX(NSMinX(box),MIN(mouse.x+10,NSMaxX(box)-w));
    frame.origin.y=MAX(NSMinY(box),MIN(mouse.y-h-12,NSMaxY(box)-h));
    [panel setFrame:frame display:YES];
    [panel orderFrontRegardless];
}

// ==== 模型失败保留原稿，重试不依赖录音或当前选区 ====
- (void)requestOutput:(NSString *)draft {
    NSUInteger sid=self.sessionId;
    self.finishing=YES;
    self.plan.input=draft;
    self.plan.instruction=voco_output_instruction(self.plan);
    [self.hud showMode:VocoBubbleFinish title:self.plan.target.length ? @"翻译中…" : @"整理中…" body:@"" accent:nil];
    voco_push_event(VOCO_EV_RENDER,draft.UTF8String,self.plan.instruction.UTF8String,(int32_t)sid);
    dispatch_after(dispatch_time(DISPATCH_TIME_NOW,30*NSEC_PER_SEC),dispatch_get_main_queue(),^{
        if (self.sessionId!=sid || !self.finishing || !self.plan.instruction) return;
        voco_cancel_active_ai();
        [self finishOutput:nil error:@"请求超时"];
    });
}

- (void)retryOutput {
    if (self.capturing || self.finishing || !self.previewPlan.input.length || !g_enabled) return;
    self.plan=self.previewPlan; self.translationSpan=self.previewSpan;
    [self closePreview];
    self.sessionId++;
    self.sourcePID=0;
    self.finishStartedAt=CACurrentMediaTime();
    self.rawDraft=self.plan.input;
    [self requestOutput:self.plan.input];
}

- (void)confirmAudioWithText:(NSString *)text {
    if (!self.audioKey || !text.length || self.recognitionHint.length) return;
    if (g_recovery_dir && !self.collectSession) {
        if (!g_waiting_history) g_waiting_history=[NSMutableDictionary dictionary];
        g_waiting_history[self.audioKey]=text;
    } else voco_drop_recording(self.audioKey);
}

- (void)finishOutput:(NSString *)value error:(NSString *)error {
    NSString *result=[value stringByTrimmingCharactersInSet:NSCharacterSet.whitespaceAndNewlineCharacterSet];
    if (result.length && !error.length && self.plan.style.length && !self.plan.target.length &&
        !self.plan.preview && !self.plan.translating && self.plan.input.length &&
        !voco_style_matches(self.plan.input.UTF8String,result.UTF8String)) {
        [self deliverFinalText:self.plan.input fallback:@"已保留本地稿"];
        return;
    }
    if (!result.length || error.length) {
        if (!self.plan.preview) {
            NSString *raw=self.rawDraft ?: self.plan.input;
            if (self.collectSession) [self sendToShelf:raw elapsed:0];
            else voco_push_event(VOCO_EV_TRANSCRIPT,raw.UTF8String,NULL,self.route<<16);
            [self confirmAudioWithText:raw];
        }
        self.audioKey=self.rawDraft=self.localDraft=nil;
        [self showPreview:self.plan.input error:error.length ? error : @"没有收到译文"];
    } else if (self.plan.preview) {
        [self showPreview:result error:nil];
    } else {
        [self deliverFinalText:result fallback:self.recognitionHint];
    }
}

- (void)translateSelection:(NSString *)selected pid:(pid_t)pid {
    if (vocoLocalOnly) { [self.hud toast:@"仅本机处理，未翻译"]; return; }
    if (![selected stringByTrimmingCharactersInSet:NSCharacterSet.whitespaceAndNewlineCharacterSet].length || selected.length>12000) {
        [self.hud toast:selected.length>12000 ? @"选文过长，请分段翻译" : @"请先选中文字"];
        return;
    }
    if (self.finishing || self.capturing || self.ready || !g_enabled) return;
    [self closePreview];
    self.sessionId++;
    self.collectSession=NO;
    NSString *bid=[NSRunningApplication runningApplicationWithProcessIdentifier:pid].bundleIdentifier;
    self.plan=voco_output_plan(bid,YES);
    self.plan.style=nil;
    self.plan.preview=YES;
    id field=CFBridgingRelease(voco_focused_ax(pid));
    self.translationSpan=[VocoSpan span:selected field:(__bridge AXUIElementRef)field pid:pid];
    [self requestOutput:selected];
}

- (void)lookupSelection {
    if (!g_enabled || self.finishing || self.capturing || self.ready) return;
    if (self.reader.active) [self.reader finish:nil];
    [self requestRead:YES translate:YES];
}

- (void)chooseTarget:(NSMenuItem *)item {
    if (!self.capturing || self.finishing || !self.plan.translating) return;
    self.plan.target=item.title;
    [self showRecordingStatus];
}

- (void)languageMenu {
    NSMenu *menu=[NSMenu new];
    for (NSString *name in voco_languages()) {
        NSMenuItem *item=[menu addItemWithTitle:name action:@selector(chooseTarget:) keyEquivalent:@""];
        item.target=self;
        if ([self.plan.target isEqual:name]) item.state=NSControlStateValueOn;
    }
    [menu popUpMenuPositioningItem:nil atLocation:NSMakePoint(36,-3) inView:self.hud.bubble];
}
- (void)hideLanguage {
    if (!self.languageButton) return;
    [self.languageButton removeFromSuperview];
    self.languageButton=nil;
    self.hud.panel.ignoresMouseEvents=YES;
    self.hud.anchored=NO;
}
- (void)showLanguage {
    if (!self.languageButton) {
        self.languageButton=[NSButton buttonWithTitle:@"" target:self action:@selector(languageMenu)];
        self.languageButton.transparent=YES;
        self.languageButton.toolTip=@"仅切换这一次的语言";
        [self.languageButton setAccessibilityLabel:@"切换翻译语言"];
        [self.hud.bubble addSubview:self.languageButton];
        self.hud.anchored=YES;
    }
    self.languageButton.frame=NSMakeRect(0,NSHeight(self.hud.bubble.bounds)-34,148,34);
}

- (void)toggleTranslation {
    if (!g_enabled || self.finishing || self.ready || VocoAnnotationBoard.shared.pending) return;
    if (self.capturing) {
        if (self.activeTrigger==VocoTriggerTranslate) [self finishListening];
        return;
    }
    [self beginCaptureWithTrigger:VocoTriggerTranslate btn:0 locked:YES allowCopy:NO];
}

- (void)pasteRecent {
    if (!g_enabled || self.capturing || self.finishing) return;
    [self.reader finish:nil];
    NSString *text=self.ready ? self.pendingReadyText : g_history_items.firstObject;
    if (!text.length) { [self.hud toast:@"还没有最近输入"]; return; }
    NSRunningApplication *app=NSWorkspace.sharedWorkspace.frontmostApplication;
    pid_t pid=app.processIdentifier;
    id field=CFBridgingRelease(voco_focused_ax(pid));
    if (!field || voco_ax_is_blocked((__bridge AXUIElementRef)field) || !voco_is_editable_focused(app,NULL,NULL)) {
        [self.hud toast:@"请先点击可编辑的输入框"];
        return;
    }
    NSUInteger sid=self.sessionId;
    dispatch_after(dispatch_time(DISPATCH_TIME_NOW,120*NSEC_PER_MSEC),dispatch_get_main_queue(),^{
        if (self.sessionId!=sid || self.capturing || self.finishing || !g_enabled) return;
        id focused=CFBridgingRelease(voco_focused_ax(pid));
        if (focused && CFEqual((__bridge CFTypeRef)focused,(__bridge CFTypeRef)field) &&
            voco_paste_text_frontmost(text,pid,NO)) {
            if (self.ready) [self takeReadyText];
        } else [self.hud toast:@"焦点已变，未粘贴"];
    });
}

- (BOOL)handleTranslationModifier:(CGKeyCode)code flags:(CGEventFlags)flags previous:(BOOL)previous {
    CGKeyCode first=self.translationPrefix;
    self.translationPrefix=0;
    if (![g_writing[@"voice"] boolValue] || (flags&kCGEventFlagMaskSecondaryFn)) {
        self.translationArmed=NO;
        return NO;
    }
    BOOL option=code==kVK_Option || code==kVK_RightOption;
    BOOL shift=code==kVK_Shift || code==kVK_RightShift;
    CGEventFlags mods=voco_read_modifiers(flags);
    if (self.translationArmed) {
        self.translationArmed=NO;
        // 首次松开才触发。叠按同类键或加入其他修饰键时撤销。
        if ((code==first && mods==kCGEventFlagMaskShift) || (shift && mods==kCGEventFlagMaskAlternate)) {
            // 保留按住 Option 连按两次 Shift 启停的用法。
            if (shift) self.translationPrefix=first;
            [self toggleTranslation];
            return YES;
        }
        return NO;
    }
    if (!previous) {
        if ((option && mods==kCGEventFlagMaskAlternate) || (shift && mods==kCGEventFlagMaskShift))
            self.translationPrefix=code;
        return NO;
    }
    if (!first || mods!=(kCGEventFlagMaskAlternate|kCGEventFlagMaskShift)) return NO;
    // 左右 Option 共用标志位，按两个键各自的键码判断顺序和侧别。
    BOOL optionFirst=first==kVK_Option || first==kVK_RightOption;
    if (!(optionFirst ? shift : option)) return NO;
    CGKeyCode side=optionFirst ? first : code;
    NSString *choice=g_writing[@"translation_option"];
    if (![choice isEqual:@"both"] && side!=([choice isEqual:@"left"] ? kVK_Option : kVK_RightOption)) return NO;
    [self markHotkeyChorded];
    self.hotkeyDown=NO;
    self.translationPrefix=side;
    self.translationArmed=YES;
    return YES;
}

- (BOOL)handleWritingKey:(CGKeyCode)code mods:(CGEventFlags)mods repeat:(BOOL)repeat {
    if (self.previewPanel && code==53 && !mods) { [self closePreview]; [self consumeReadDown:code]; return YES; }
    if (!g_enabled || self.voiceAnnotationActive) return NO;
    BOOL lookup=code==17 && mods==kCGEventFlagMaskAlternate && [g_writing[@"selection"] boolValue];
    BOOL chord=mods==(kCGEventFlagMaskControl|kCGEventFlagMaskAlternate);
    BOOL paste=chord && code==9 && [g_writing[@"paste"] boolValue];
    if (!lookup && !paste) return NO;
    [self consumeReadDown:code];
    if (!repeat) {
        if (lookup) [self lookupSelection];
        if (paste) [self pasteRecent];
    }
    return YES;
}

- (void)appendWritingMenu:(NSMenu *)menu {
    NSMenu *tools=[NSMenu new];
    [menu addItemWithTitle:@"写作工具" action:nil keyEquivalent:@""].submenu=tools;
    [tools addItemWithTitle:self.plan.translating && self.capturing ? @"结束翻译输入" : @"翻译输入" action:@selector(toggleTranslation) keyEquivalent:@""].target=self;
    [tools addItemWithTitle:@"翻译选中文字" action:@selector(lookupSelection) keyEquivalent:@""].target=self;
    [tools addItemWithTitle:@"重新粘贴上一句" action:@selector(pasteRecent) keyEquivalent:@""].target=self;
}
