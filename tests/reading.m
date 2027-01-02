// [INPUT]: 使用独立的 VocoNative、私有剪贴板与合成 WAV。
// [OUTPUT]: 验证暂停按钮的辅助功能名称和过期按钮。检查录入、按键拦截、取消、最近终稿、选区优先、播控、分句与云协议。
// [POS]: 复用 shelf.m 图形会话。不发全局事件，不连接付费服务。
// [PROTOCOL]: Update this header on change, then check AGENTS.md
static void testCloudVoice(void) {
    for (NSString *engine in @[@"doubao",@"deepseek",@"qwen",@"mimo",@"openai",@"siliconflow",@"minimax",@"elevenlabs",@"custom"]) {
        NSDictionary *cfg=@{@"engine":engine,@"model":@"mini",@"voice":@"anna",@"url":@"https://example.org/v1"};
        NSURLRequest *request=voco_voice_request(cfg,@"demo-key",@"测试");
        NSDictionary *body=voco_voice_json(request.HTTPBody);
        assert(body.count && [request.HTTPMethod isEqual:@"POST"]);
        NSString *header=(@{@"doubao":@"X-Api-Key",@"mimo":@"api-key",@"elevenlabs":@"xi-api-key"})[engine] ?: @"Authorization";
        assert([[request valueForHTTPHeaderField:header] hasSuffix:@"demo-key"]);
        if ([engine isEqual:@"siliconflow"]) assert([body[@"voice"] isEqual:@"mini:anna"]);
        if ([engine isEqual:@"deepseek"]) assert([body[@"voice_id"] isEqual:@"anna"]);
        if ([engine isEqual:@"elevenlabs"]) assert([request.URL.path hasSuffix:@"/text-to-speech/anna"]);
        if ([engine isEqual:@"mimo"]) assert([request.URL.path hasSuffix:@"/chat/completions"]);
    }
    NSDictionary *sample=@{@"mimo":@{@"choices":@[@{@"message":@{@"audio":@{@"data":@"YWJj"}}}]},
        @"qwen":@{@"output":@{@"audio":@{@"data":@"YWJj"}}},@"minimax":@{@"data":@{@"audio":@"616263"}}};
    NSURL *link=nil;
    for (NSString *engine in sample) {
        NSData *json=[NSJSONSerialization dataWithJSONObject:sample[engine] options:0 error:nil];
        assert([voco_decode_voice(engine,json,&link) isEqual:[@"abc" dataUsingEncoding:NSUTF8StringEncoding]]);
    }
    NSData *lines=[@"{\"code\":0,\"data\":\"AQI=\"}\n{\"code\":20000000}" dataUsingEncoding:NSUTF8StringEncoding];
    assert(voco_decode_voice(@"doubao",lines,&link).length==46);
    assert(!voco_voice_request(@{@"url":@"http://localhost.evil.test"},@"key",@"文本"));
}
static void saveReadPNG(NSImage *img,NSString *name) {
    if (!getenv("VOCO_READ_SNAPSHOTS")) return;
    NSBitmapImageRep *rep=[[NSBitmapImageRep alloc] initWithData:img.TIFFRepresentation];
    NSString *dir=@(getenv("VOCO_READ_SNAPSHOTS"));
    assert([[rep representationUsingType:NSBitmapImageFileTypePNG properties:@{}] writeToFile:[dir stringByAppendingPathComponent:name] atomically:YES]);
}
static void snapReading(VocoReader *r,BOOL dark) {
    if (!getenv("VOCO_READ_SNAPSHOTS")) return;
    g_dark_theme=dark;
    NSView *v=r.hud.bubble;
    [v display];
    NSBitmapImageRep *rep=[v bitmapImageRepForCachingDisplayInRect:v.bounds];
    [v cacheDisplayInRect:v.bounds toBitmapImageRep:rep];
    NSImage *img=[[NSImage alloc] initWithSize:v.bounds.size];
    [img addRepresentation:rep];
    saveReadPNG(img,dark ? @"dark.png" : @"light.png");
}
@interface TestReadNative : VocoNative
@end
@implementation TestReadNative
- (void)requestRead:(BOOL)selection { [super requestRead:NO]; }
@end

static void testReading(void) {
    testCloudVoice();
    NSArray *lines=voco_sentences(@"你好！第二句。\nThe rate is 1.25. Good.");
    assert(lines.count==4 && [lines[2] isEqual:@"The rate is 1.25."]);
    NSString *longText=[@"中👩🏽‍💻" stringByPaddingToLength:800 withString:@"测试" startingAtIndex:0];
    assert([[voco_sentences(longText) componentsJoinedByString:@""] isEqual:longText]);
    NSImage *icons=[NSImage imageWithSize:NSMakeSize(164,32) flipped:NO drawingHandler:^BOOL(NSRect box){
        [NSColor.whiteColor setFill]; NSRectFill(box);
        for (int i=0;i<4;i++) {
            NSImage *image=voco_make_menu_icon(i==1,NO,i>=2,i==3);
            assert(image.template);
            [image drawInRect:NSMakeRect(9+i*40,7,20,18)];
        }
        return YES;
    }];
    saveReadPNG(icons,@"menu.png");
    TestReadNative *s=[TestReadNative alloc];
    s.hud=[VocoHUD new]; s.reader=[VocoReader new]; s.reader.hud=s.hud;
    VocoReader *r=s.reader;
    NSInteger before=testBoard.changeCount;
    CGEventRef ev=CGEventCreateKeyboardEvent(NULL,15,true);
    CGEventSetFlags(ev,kCGEventFlagMaskAlternate);
    voco_tts_hotkey("⌥ R"); g_enabled=YES;
    assert([voco_read_chord(15,kCGEventFlagMaskAlternate) isEqual:@"⌥ R"]);
    assert(!voco_read_chord(15,0) && !voco_read_chord(15,kCGEventFlagMaskShift));
    assert(!voco_read_chord(8,kCGEventFlagMaskCommand));
    assert(!voco_read_chord(49,kCGEventFlagMaskAlternate));
    assert([voco_read_chord(122,kCGEventFlagMaskSecondaryFn) isEqual:@"F1"]);
    s.annotationKeyArmed=YES;
    assert(![s handleEventType:kCGEventKeyDown event:ev] && r.active && !s.annotationKeyArmed);
    CGEventSetIntegerValueField(ev,kCGKeyboardEventAutorepeat,1);
    assert(![s handleEventType:kCGEventKeyDown event:ev] && r.active);
    CGEventSetIntegerValueField(ev,kCGKeyboardEventAutorepeat,0);
    assert(![s handleEventType:kCGEventKeyUp event:ev]);
    assert(![s handleEventType:kCGEventKeyDown event:ev] && !r.active);
    assert(![s handleEventType:kCGEventKeyUp event:ev]);
    voco_tts_hotkey("⌥ ⇧ R");
    assert([s handleEventType:kCGEventKeyDown event:ev]);
    CGEventSetFlags(ev,kCGEventFlagMaskAlternate|kCGEventFlagMaskShift);
    assert(![s handleEventType:kCGEventKeyDown event:ev] && r.active);
    assert(![s handleEventType:kCGEventKeyUp event:ev]);
    [r finish:nil]; voco_tts_hotkey("off");
    assert([s handleEventType:kCGEventKeyDown event:ev]);
    int32_t value=0;
    char label[80];
    while (voco_poll_event(NULL,0,NULL,0,&value)) {}
    s.readRecordUntil=CACurrentMediaTime()+20;
    CGEventSetIntegerValueField(ev,kCGKeyboardEventKeycode,0);
    CGEventSetFlags(ev,0);
    [s captureReadKey:ev];
    assert(voco_poll_event(label,sizeof(label),NULL,0,&value)==VOCO_EV_READ_KEY && value==-1 && s.readRecordUntil);
    assert(![s handleEventType:kCGEventKeyUp event:ev]);
    CGEventSetFlags(ev,kCGEventFlagMaskControl|kCGEventFlagMaskShift);
    [s captureReadKey:ev];
    assert(voco_poll_event(label,sizeof(label),NULL,0,&value)==VOCO_EV_READ_KEY && value==1 && !s.readRecordUntil);
    assert(!strcmp(label,"⌃ ⇧ A"));
    assert(![s handleEventType:kCGEventKeyUp event:ev] && !r.active);
    voco_tts_hotkey(label);
    assert(![s handleEventType:kCGEventKeyDown event:ev] && r.active);
    CGEventSetFlags(ev,0);
    assert(![s handleEventType:kCGEventKeyUp event:ev]);
    [r finish:nil];
    assert([s handleEventType:kCGEventKeyDown event:ev]);
    s.readRecordUntil=CACurrentMediaTime()+20;
    CGEventSetIntegerValueField(ev,kCGKeyboardEventKeycode,53);
    [s captureReadKey:ev];
    assert(!s.readRecordUntil && [g_read_key isEqual:@"⌃ ⇧ A"]);
    assert(![s handleEventType:kCGEventKeyUp event:ev]);
    voco_tts_hotkey("⌥ R");
    CFRelease(ev);
    NSButton *oldStop = nil;
    for (int i=0;i<2;i++) {
        r.epoch++; r.active=YES;
        g_dark_theme=i;
        r.selection=i ? nil : @"我选中的文字。下一句。";
        // 队列首个任务由本测试占用，断言结束后再释放。不会发送任何请求。
        dispatch_semaphore_t gate=dispatch_semaphore_create(0);
        dispatch_async(voco_voice_queue(),^{ dispatch_semaphore_wait(gate,DISPATCH_TIME_FOREVER); });
        [r begin:@"最近一次输入。第二句。" config:@{@"engine":@"custom",@"rate":@1} key:@"" preview:NO];
        assert([r.lines.firstObject isEqual:i ? @"最近一次输入。" : @"我选中的文字。"]);
        assert(!s.hud.panel.ignoresMouseEvents && !s.hud.panel.canBecomeKeyWindow && r.controls.superview==s.hud.bubble);
        if (oldStop) { [r press:oldStop]; assert(r.active); }
        oldStop = r.buttons[4];
        [r press:r.buttons[1]]; assert(r.paused && [r.buttons[1].accessibilityLabel isEqual:@"继续"]);
        [r press:r.buttons[3]]; assert(r.rate==1.25);
        [r press:r.buttons[2]]; assert(r.index==1);
        [r press:r.buttons[0]]; assert(!r.index);
        if (!i) {
            r.player=[AVAudioPlayer alloc];
            r.paused=NO;
            [r refresh]; r.player=nil;
        }
        snapReading(r,i);
        if (i) [s startOutputSession]; else [r press:r.buttons[4]];
        assert(!r.active && s.hud.panel.ignoresMouseEvents && !s.hud.panel.isVisible && !r.controls);
        dispatch_semaphore_signal(gate);
    }
    assert(testBoard.changeCount==before);
    g_dark_theme=NO;
    puts("OK: reader routing, controls, cancellation, private clipboard and cloud formats");
}
