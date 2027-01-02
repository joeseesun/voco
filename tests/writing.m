// [INPUT]: 使用隔离的录音替身、假模型响应、局部文本与私有剪贴板。
// [OUTPUT]: 支持翻译输入选择 Option 侧键。检查应用暂停和原话模式。验证会话模型在切换应用后不变。验证组合键、规则、翻译重试、预览、重贴、旧键放行与译文替换校验。
// [POS]: 通过 shelf.m 运行。不启动录音，不调用外部服务。
// [PROTOCOL]: Update this header on change, then check AGENTS.md
@interface WritingTestNative : TestDelivery
@property(nonatomic) NSUInteger pasted,lookups;
@end
@implementation WritingTestNative
- (void)beginCaptureWithTrigger:(int32_t)trigger btn:(uint32_t)btn locked:(BOOL)locked allowCopy:(BOOL)copy {
    assert(trigger==VocoTriggerTranslate && locked && !copy);
    [self prepareCaptureWithTrigger:trigger btn:btn locked:locked];
    self.plan=voco_output_plan(@"test.app",YES);
    [self showRecordingStatus];
}
- (void)finishListening { [self hideLanguage]; self.finishing=YES; }
- (void)pasteRecent { self.pasted++; }
- (void)lookupSelection { self.lookups++; }
@end

static BOOL writingKey(VocoNative *s, int code, CGEventFlags mods) {
    CGEventRef e=CGEventCreateKeyboardEvent(NULL,code,true);
    CGEventSetFlags(e,mods);
    BOOL pass=[s handleEventType:kCGEventKeyDown event:e];
    CGEventSetIntegerValueField(e,kCGKeyboardEventAutorepeat,1);
    assert(pass==[s handleEventType:kCGEventKeyDown event:e]);
    assert(pass==[s handleEventType:kCGEventKeyUp event:e]);
    CFRelease(e);
    return !pass;
}
static void checkRender(NSString *text, NSString *lang, int32_t sid) {
    char a[256],b[512]; int32_t actual;
    assert(voco_poll_event(a,sizeof(a),b,sizeof(b),&actual)==VOCO_EV_RENDER);
    assert([@(a) isEqual:text] && [@(b) containsString:lang] && actual==sid);
}
// ==== 只向本地分派器注入事件，不发送全局按键 ====
@interface TranslationKeyProbe : WritingTestNative
@property(nonatomic) NSUInteger toggles;
@end
@implementation TranslationKeyProbe
- (void)toggleTranslation { self.toggles++; }
@end

static void testTranslationOptions(void) {
    NSDictionary *saved=g_writing;
    int oldKey=g_hotkey_mode, oldMark=g_annotation_hotkey;
    g_hotkey_mode=0;
    g_annotation_hotkey=1;
    TranslationKeyProbe *s=[TranslationKeyProbe alloc];
    CGEventFlags opt=kCGEventFlagMaskAlternate, shift=kCGEventFlagMaskShift;
    NSPoint p=NSZeroPoint;
    for (NSString *side in @[@"right",@"left",@"both",@"unknown",@"off"]) {
        g_writing=@{@"voice":@(![side isEqual:@"off"]),@"translation_option":side};
        for (int i=0;i<16;i++) {
            CGKeyCode o=i&1 ? kVK_Option : kVK_RightOption;
            CGKeyCode h=i&2 ? kVK_Shift : kVK_RightShift;
            BOOL allowed=[side isEqual:@"both"] || (![side isEqual:@"off"] && [side isEqual:@"left"]==(o==kVK_Option));
            NSUInteger before=s.toggles;
            modifier(s,i&4 ? o : h,i&4 ? opt : shift,p);
            modifier(s,i&4 ? h : o,opt|shift,p);
            assert(s.translationArmed==allowed && !s.annotationKeyArmed && s.toggles==before);
            modifier(s,i&8 ? o : h,i&8 ? shift : opt,p);
            modifier(s,i&8 ? h : o,0,p);
            assert(s.toggles==before+allowed && !s.translationArmed && !s.translationPrefix);
            assert(!s.capturing && !s.hotkeyDown && !s.annotationKeyArmed && !s.annotationTapTimer);
        }
    }
    g_writing=@{@"voice":@YES,@"translation_option":@"both"};
    NSUInteger before=s.toggles;
    modifier(s,kVK_Option,opt,p);
    modifier(s,kVK_Shift,opt|shift,p);
    assert(!writingKey(s,kVK_ANSI_C,opt|shift));
    modifier(s,kVK_Option,shift,p);
    modifier(s,kVK_Shift,0,p);
    modifier(s,kVK_Shift,shift,p);
    modifier(s,kVK_Option,opt|shift,p);
    modifier(s,kVK_RightOption,opt|shift,p);
    modifier(s,kVK_Option,opt|shift,p);
    modifier(s,kVK_RightOption,shift,p);
    modifier(s,kVK_Shift,0,p);
    assert(s.toggles==before && !s.translationArmed && !s.annotationKeyArmed && !s.hotkeyDown);
    modifier(s,kVK_Option,opt,p);
    for (int i=0;i<2;i++) {
        modifier(s,kVK_Shift,opt|shift,p);
        modifier(s,kVK_Shift,opt,p);
    }
    modifier(s,kVK_Option,0,p);
    assert(s.toggles==before+2 && !s.annotationKeyArmed && !s.translationPrefix);
    g_writing=saved;
    g_hotkey_mode=oldKey;
    g_annotation_hotkey=oldMark;
}

static void testWriting(void) {
    voco_writing_sync("{\"rules\":[{\"kind\":1,\"value\":\"demo\",\"paused\":true,\"verbatim\":true}]}");
    assert([vocoPausedApps containsObject:@"demo"] && voco_output_plan(@"demo",NO).verbatim);
    assert(!voco_output_plan(@"demo",YES).verbatim);
    voco_writing_sync("{}");
    assert(!vocoPausedApps.count);
    if (getenv("VOCO_WRITE_SHOTS")) setenv("VOCO_SNAPSHOTS",getenv("VOCO_WRITE_SHOTS"),1);
    voco_tts_hotkey("⌥ R");
    g_enabled=YES;
    g_collect=NO;
    g_native=nil;
    testTranslationOptions();
    voco_writing_sync("{\"voice\":true,\"target\":\"英语\",\"paste\":true,\"edit\":true,\"rules\":[{\"kind\":0,\"name\":\"我的邮箱\",\"value\":\"a@example.com\"},{\"kind\":1,\"value\":\"test.app\",\"style\":\"正式\",\"target\":\"法语\"}]}");
    assert([voco_phrase(@"我的邮箱。") isEqual:@"a@example.com"]);
    assert(!voco_phrase(@"请不要公开我的邮箱"));
    assert([voco_output_plan(@"test.app",NO).target isEqual:@"法语"]);
    assert(!voco_output_plan(@"other",NO).target);
    assert([voco_output_plan(@"test.app",YES).target isEqual:@"英语"]);
    WritingTestNative *s=[WritingTestNative alloc];
    s.hud=[VocoHUD new];
    g_native=s;
    NSDictionary *saved=g_writing;
    g_writing=@{@"rules":@[@{@"kind":@1,@"value":@"test.app",@"scene":@"chat",
        @"asr":@{@"provider":@"local",@"model":@"tinyasr-zh"},
        @"translation":@{@"provider":@"deepseek",@"model":@"deepseek-flash"}}]};
    s.plan=voco_output_plan(@"test.app",YES);
    s.finishing=YES;
    g_writing=saved;
    char choice[512]={0};
    assert(s.plan.backend==2 && s.plan.scene==1);
    assert(voco_session_model((int)s.sessionId+1,0,choice,sizeof choice)<0);
    assert(voco_session_model((int)s.sessionId,0,choice,sizeof choice)>0 && strstr(choice,"tinyasr-zh"));
    assert(voco_session_model((int)s.sessionId,1,choice,sizeof choice)>0 && strstr(choice,"deepseek-flash"));
    s.plan.target=nil;
    assert(voco_session_model((int)s.sessionId,1,choice,sizeof choice)==0);
    s.plan=nil; s.finishing=NO;
    CGEventFlags opt=kCGEventFlagMaskAlternate, shift=kCGEventFlagMaskShift, ctrl=kCGEventFlagMaskControl;
    NSPoint point=NSZeroPoint;
    modifier(s,56,shift,point); modifier(s,61,opt|shift,point);
    assert(!writingKey(s,8,opt|shift));
    modifier(s,61,shift,point); modifier(s,56,0,point);
    assert(!s.capturing && !s.hotkeyDown && !s.annotationKeyArmed);
    assert(!writingKey(s,17,opt));
    assert(writingKey(s,9,opt|ctrl) && s.pasted==1);
    // ==== 旧配置仍含 edit 时，按下、重复与抬起均交还前台应用 ====
    assert(!writingKey(s,kVK_ANSI_E,opt|ctrl) && !s.capturing);
    NSMenu *menu=[NSMenu new];
    [s appendWritingMenu:menu];
    NSMenu *tools=[menu itemAtIndex:0].submenu;
    assert(tools.numberOfItems==3 && [tools itemWithTitle:@"重新粘贴上一句"]);
    modifier(s,61,opt,point); modifier(s,56,opt|shift,point);
    modifier(s,56,opt,point); modifier(s,61,0,point);
    assert(s.capturing && s.plan.translating && s.hud.anchored && !s.hotkeyDown);
    [s chooseTarget:[[NSMenuItem alloc] initWithTitle:@"日语" action:nil keyEquivalent:@""]];
    assert([s.plan.target isEqual:@"日语"] && [g_writing[@"target"] isEqual:@"英语"]);
    if (getenv("VOCO_WRITE_SHOTS")) capture(s.hud.panel,@"voice-target");
    modifier(s,56,shift,point); modifier(s,61,opt|shift,point);
    modifier(s,61,shift,point); modifier(s,56,0,point);
    assert(s.finishing && !s.hud.anchored);
    [s finalizeTranscript:@"周五见" fallback:nil];
    checkDelivery(VOCO_EV_PREPARE,@"周五见");
    int32_t sid=(int32_t)s.sessionId;
    assert(!voco_accept_draft(sid,"周五见",1));
    checkRender(@"周五见",@"日语",sid);
    voco_complete_ai_for_session(sid,"","请求失败");
    pump(.05);
    checkDelivery(VOCO_EV_TRANSCRIPT,@"周五见");
    assert(!s.ready && s.previewPanel && [s.previewText isEqual:@"周五见"]);
    [s retryOutput];
    checkRender(@"周五见",@"日语",sid+1);
    voco_complete_ai_for_session(sid,"旧结果",NULL);
    voco_complete_ai_for_session(sid+1,"金曜日に会いましょう。",NULL);
    pump(.06);
    assert(s.ready && !s.readyLearns);
    checkDelivery(VOCO_EV_TRANSCRIPT,@"金曜日に会いましょう。");
    [s takeReadyText];
    voco_writing_sync("{\"selection\":true,\"target\":\"英语\"}");
    assert(writingKey(s,17,opt) && s.lookups==1);
    [s translateSelection:@"" pid:0];
    assert(!s.finishing);
    for (int dark=0;dark<2;dark++) {
        g_dark_theme=dark;
        [s translateSelection:@"See you on Friday." pid:getpid()];
        checkRender(@"See you on Friday.",@"Simplified Chinese",(int32_t)s.sessionId);
        voco_complete_ai_for_session((int32_t)s.sessionId,"我们周五见。",NULL);
        pump(.05);
        assert(s.previewPanel && !s.ready && !s.previewSpan);
        if (getenv("VOCO_WRITE_SHOTS")) capture(s.previewPanel,dark ? @"translated-dark" : @"translated-light");
        [s copyPreview];
        pump(.04);
        assert([[testBoard stringForType:NSPasteboardTypeString] isEqual:@"我们周五见。"]);
        checkDelivery(VOCO_EV_NONE,nil);
    }
    VocoSpan *span=[VocoSpan new];
    span.start=2; span.text=@"你好"; span.count=6;
    assert(![span matches:@"你好" count:6 caret:CFRangeMake(4,0)]);
    assert(![span matches:@"你们" count:6 caret:CFRangeMake(2,2)]);
    assert(![span matches:@"你好" count:6 caret:CFRangeMake(3,2)]);
    assert(![span matches:@"你好" count:7 caret:CFRangeMake(2,2)]);
    assert([span matches:@"你好" count:6 caret:CFRangeMake(2,2)]);
    assert(![span valid]);
    if (getenv("VOCO_WRITE_SHOTS")) unsetenv("VOCO_SNAPSHOTS");
    g_dark_theme=NO; g_writing=nil; g_native=nil;
    [s.hud hide];
    [testBoard clearContents];
    puts("OK: writing shortcuts, chords, phrases, app styles, language switch, retry, stale results, preview and exact span");
}
