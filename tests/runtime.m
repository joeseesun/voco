// [INPUT]: 测试进程接收合成音频、私有剪贴板和固定的网络响应。
// [OUTPUT]: 离屏核对麦克风菜单、重复名称、断开、三行字幕和隐藏预览。验证纠错提取和暂停学习。覆盖右 Option 听写浮窗与本机字幕。验证音频隔离、外部引擎失败与清理、事件顺序、剪贴板版本及异步回执。
// [POS]: shelf.m 在独立进程内调用。拦截窗口展示，不启动麦克风或发送全局按键。
// [PROTOCOL]: Update this header on change, then check AGENTS.md
static void skipFront(id window, SEL cmd) {}

// ==== 模拟系统仍将被遮挡的窗口标记为已显示 ====
@interface OccludedHUDPanel : NSPanel
@property(nonatomic) NSUInteger orders;
@property(nonatomic) BOOL pretendVisible;
@end
@implementation OccludedHUDPanel
- (BOOL)isVisible { return self.pretendVisible || [super isVisible]; }
- (BOOL)isOnActiveSpace { return YES; }
- (NSWindowOcclusionState)occlusionState { return 0; }
- (void)orderFrontRegardless { self.orders++; }
@end

static void testInputMenu(void) {
    NSArray *items = @[@{@"uid":@"a",@"name":@"USB Mic",@"id":@15},
                       @{@"uid":@"b",@"name":@"USB Mic",@"id":@18}];
    voco_sync_input("b","USB Mic",1);
    NSMenu *menu = voco_input_menu(items,15);
    assert([menu.itemArray.firstObject.title containsString:@"USB Mic"]);
    assert(menu.itemArray.lastObject.state == NSControlStateValueOn);
    assert(![menu.itemArray[2].title isEqual:menu.itemArray[3].title]);
    assert([voco_find_mic(items,@"b")[@"id"] intValue] == 18);
    assert(!voco_find_mic(@[],@"b") && !voco_bind_mic(nil,0));
    assert([voco_input_menu(@[],0).itemArray.lastObject.title containsString:@"未连接"]);
    [(VocoMicMenu *)menu chooseInput:menu.itemArray.firstObject];
    char a[32],b[32]; int32_t v;
    assert(voco_poll_event(a,32,b,32,&v) == VOCO_EV_INPUT && !a[0] && !b[0]);
    [(VocoMicMenu *)menu chooseInput:menu.itemArray.lastObject];
    assert(voco_poll_event(a,32,b,32,&v) == VOCO_EV_INPUT && !strcmp(a,"b") && !strcmp(b,"USB Mic"));
    voco_sync_input("","",1);
    NSArray *actual = voco_microphones();
    for (NSDictionary *item in actual) assert([item[@"uid"] length] && [item[@"name"] length]);
    printf("OK: %lu input devices, stable identity, system route, disconnected device\n",actual.count);
}

static void testCaptionLayout(VocoNative *s) {
    BOOL dark = g_dark_theme;
    VocoBubbleView *view = s.hud.bubble;
    view.microphone = @"MacBook Pro 麦克风";
    for (int i=0;i<7;i++) [s.hud pushLevel:0.004+0.052*pow(sin(i*1.2),2)];
    for (int i=0;i<3;i++) {
        g_dark_theme = i==1;
        if (i==1) view.microphone = @"Studio Pro USB Condenser Microphone · 外置";
        s.liveText = i==0 ? @"今天早上，我们去公园散步吧。" :
          @"这是一句比三行更长的测试，用来验证开头会自动移出视野，最末一行始终可见。前面的内容已经说完了。我们可以先沿着湖边散步，再从南门出发，去街角的咖啡店坐一会儿。对了，记得带上昨天刚收到的那本书。";
        if (i==2) voco_sync_input("","",0);
        [s showRecordingStatus];
        assert(view.captionLines.count == (i==0 ? 1 : i==1 ? 3 : 0));
        assert(view.bounds.size.height == (i==0 ? 63 : i==1 ? 105 : 36));
        assert(NSEqualSizes(view.bounds.size,s.hud.panel.frame.size));
        if (i==1) {
            assert([view.captionLines.lastObject hasSuffix:@"书。"]);
            assert(![view.captionLines.firstObject hasPrefix:@"这是一句"]);
        }
        if (i==2) assert(!view.bodyText.length && s.liveText.length);
        if (getenv("VOCO_CAPTION_SHOTS")) {
            NSBitmapImageRep *rep=[view bitmapImageRepForCachingDisplayInRect:view.bounds];
            [view cacheDisplayInRect:view.bounds toBitmapImageRep:rep];
            NSString *name = @[@"light.png",@"dark.png",@"compact.png"][i];
            NSString *path = [@(getenv("VOCO_CAPTION_SHOTS")) stringByAppendingPathComponent:name];
            assert([[rep representationUsingType:NSBitmapImageFileTypePNG properties:@{}] writeToFile:path atomically:YES]);
        }
    }
    voco_sync_input("","",1);
    g_dark_theme = dark;
}

static void testRecordingHUD(void) {
    int32_t key = g_hotkey_mode, annotation = g_annotation_hotkey;
    BOOL single = g_hotkey_single_tap, enabled = g_enabled;
    g_hotkey_mode=0; g_annotation_hotkey=1; g_hotkey_single_tap=YES; g_enabled=YES;
    AnnotationDictation *s=[AnnotationDictation alloc];
    s.hud=[VocoHUD new];
    assert(!s.hud.panel.canHide && !s.hud.panel.canBecomeKeyWindow);
    assert(!s.hud.panel.hidesOnDeactivate && s.hud.panel.ignoresMouseEvents);
    modifier(s,61,kCGEventFlagMaskAlternate,NSZeroPoint);
    modifier(s,61,0,NSZeroPoint);
    assert(s.capturing && s.locked && s.activeTrigger==2);
    assert(s.hud.active && s.hud.bubble.mode==VocoBubbleRecord && s.hud.bubble.titleText.length);
    assert(s.hud.panel.frame.size.height==36 && s.hud.panel.frame.size.width>100);
    assert(!s.hud.panel.isVisible);
    s.liveText=@"";
    [s acceptCaption:@"过期" session:s.sessionId-1];
    assert(!s.hud.bubble.bodyText.length);
    [s acceptCaption:@"本地临时字幕" session:s.sessionId];
    assert(!s.liveText.length && [s.hud.bubble.bodyText isEqual:@"本地临时字幕"]);
    testCaptionLayout(s);
    s.liveText=@"系统实时字幕";
    [s showRecordingStatus];
    [s acceptCaption:@"迟到" session:s.sessionId];
    assert([s.hud.bubble.bodyText isEqual:s.liveText]);
    s.appleFinished=YES;
    [s acceptCaption:@"新一段预览" session:s.sessionId];
    assert([s.hud.bubble.bodyText isEqual:@"新一段预览"] && [s.liveText isEqual:@"系统实时字幕"]);
    s.finishing=YES; s.liveText=@"";
    [s acceptCaption:@"停录" session:s.sessionId];
    assert([s.hud.bubble.bodyText isEqual:@"新一段预览"]);
    NSRect screens[]={NSMakeRect(-1920,80,1920,980),NSMakeRect(1512,-98,1920,1080)};
    for (int i=0;i<2;i++) {
        NSRect box=screens[i];
        NSPoint p=NSMakePoint(NSMaxX(box)-1,NSMinY(box)+1);
        NSRect frame=voco_bubble_rect(p,box,NSMakeSize(440,36),NSZeroRect);
        assert(NSContainsRect(box,frame));
        assert(NSContainsRect(box,voco_bubble_rect(p,box,NSMakeSize(440,36),screens[1-i])));
    }
    OccludedHUDPanel *occluded=[[OccludedHUDPanel alloc] initWithContentRect:s.hud.panel.frame
        styleMask:NSWindowStyleMaskNonactivatingPanel backing:NSBackingStoreBuffered defer:YES];
    occluded.pretendVisible=YES;
    s.hud.panel=occluded;
    s.hud.nextVisibilityCheck=0;
    [s.hud moveNearCursor];
    assert(occluded.orders==1);
    [s.hud moveNearCursor];
    assert(occluded.orders==1);
    occluded.pretendVisible=NO;
    assert(!occluded.visible);
    s.hud.panel=nil;
    g_hotkey_mode=key; g_annotation_hotkey=annotation; g_hotkey_single_tap=single; g_enabled=enabled;
    puts("OK: right Option HUD before audio, visibility recovery, dual displays, fallback isolation");
}

static void testCapture(void) {
    for (NSNumber *rate in @[@16000,@44100,@48000]) {
        AVAudioFormat *format = [[AVAudioFormat alloc] initStandardFormatWithSampleRate:rate.doubleValue channels:1];
        VocoCaptureBuffer *capture = [[VocoCaptureBuffer alloc] initWithInput:format speech:nil];
        AVAudioPCMBuffer *chunk = [[AVAudioPCMBuffer alloc] initWithPCMFormat:format frameCapacity:2048];
        NSUInteger frames = 0;
        for (int j=0; j<100; j++) {
            chunk.frameLength = j%2 ? 2048 : 512;
            for (int i=0;i<chunk.frameLength;i++) chunk.floatChannelData[0][i] = 0.25*sin(2*M_PI*440*(frames+i)/rate.doubleValue);
            frames += chunk.frameLength;
            double level = [capture consume:chunk];
            assert(level>0.12 && level<0.22);
        }
        NSData *preview = [capture previewPCM];
        NSData *pcm = [capture close];
        assert(preview.length && preview.length <= 6*32000 && ![capture previewPCM]);
        assert([preview isEqual:[pcm subdataWithRange:NSMakeRange(pcm.length-preview.length,preview.length)]]);
        assert(fabs(pcm.length/2.0 - frames*16000.0/rate.doubleValue)<100);
        assert([capture consume:chunk]<0 && ![capture close]);
    }
    puts("OK: PCM 16/44.1/48 kHz, 300 variable batches, late input ignored");
}

static void testExternal(void) {
    NSFileManager *fm = NSFileManager.defaultManager;
    NSString *root = [NSTemporaryDirectory() stringByAppendingPathComponent:NSUUID.UUID.UUIDString];
    assert([fm createDirectoryAtPath:root withIntermediateDirectories:NO attributes:nil error:nil]);
    NSString *exe = [root stringByAppendingPathComponent:@"fake"];
    NSString *script = @"#!/bin/sh\nset -eu\nwhile [ $# -gt 0 ]; do\n"
        "case $1 in -m) model=$2;; -f) input=$2;; -of) output=$2;; esac\nshift\ndone\n"
        "[ -s \"$input\" ] && [ \"$(stat -f %Lp \"$input\")\" = 600 ] || exit 10\n"
        "echo \"$input\" >> \"$0.paths\"\n"
        "case $model in whisper) echo 文本;; cancel) exec /bin/sleep 8;; stale) exit 0;; "
        "bad) echo partial > \"$output.json\"; exit 2;; good) echo sample > \"$output.json\";; esac\n";
    assert([script writeToFile:exe atomically:YES encoding:NSUTF8StringEncoding error:nil]);
    assert(!chmod(exe.fileSystemRepresentation,0700));
    NSData *wav = voco_make_wav([NSMutableData dataWithLength:6400]);
    for (NSString *model in @[@"good",@"stale",@"bad",@"whisper",@"cancel"]) {
        NSProgress *job = [NSProgress discreteProgressWithTotalUnitCount:1];
        NSString *engine = [model isEqual:@"whisper"] ? @"whisper" : @"qwen3";
        if ([model isEqual:@"cancel"]) dispatch_after(dispatch_time(DISPATCH_TIME_NOW,300*NSEC_PER_MSEC),
            dispatch_get_global_queue(QOS_CLASS_DEFAULT,0), ^{ [job cancel]; });
        NSString *error = nil;
        double t = CACurrentMediaTime();
        NSString *result = voco_external_asr(engine,exe,model,@"zh",@"",wav,job,&error);
        if ([model isEqual:@"good"]) assert([result isEqual:@"sample"]);
        else if ([model isEqual:@"whisper"]) assert([result isEqual:@"文本"]);
        else assert(!result && error.length);
        assert(CACurrentMediaTime()-t<3);
    }
    NSString *log = [NSString stringWithContentsOfFile:[exe stringByAppendingString:@".paths"] encoding:NSUTF8StringEncoding error:nil];
    NSArray *paths = [[log stringByTrimmingCharactersInSet:NSCharacterSet.newlineCharacterSet] componentsSeparatedByString:@"\n"];
    assert(paths.count==5 && [NSSet setWithArray:paths].count==5);
    for (NSString *file in paths) assert(![fm fileExistsAtPath:file.stringByDeletingLastPathComponent]);
    assert([fm removeItemAtPath:root error:nil]);
    puts("OK: separate private WAVs, success, missing output, nonzero exit, cancel, cleanup");
}

@interface TestHttp : NSURLProtocol
@end
@implementation TestHttp
+ (BOOL)canInitWithRequest:(NSURLRequest *)request { return YES; }
+ (NSURLRequest *)canonicalRequestForRequest:(NSURLRequest *)request { return request; }
- (void)startLoading {
    assert([self.request.URL.host isEqual:@"voco.invalid"]);
    assert([[self.request valueForHTTPHeaderField:@"Accept"] isEqual:@"application/json"]);
    [NSThread sleepForTimeInterval:0.15];
    NSHTTPURLResponse *res = [[NSHTTPURLResponse alloc] initWithURL:self.request.URL statusCode:200 HTTPVersion:nil headerFields:nil];
    [self.client URLProtocol:self didReceiveResponse:res cacheStoragePolicy:NSURLCacheStorageNotAllowed];
    [self.client URLProtocol:self didLoadData:[self.request.HTTPMethod dataUsingEncoding:NSUTF8StringEncoding]];
    [self.client URLProtocolDidFinishLoading:self];
}
- (void)stopLoading {}
@end
static IMP originalConfig;
static NSURLSessionConfiguration *fakeConfig(id cls, SEL cmd) {
    NSURLSessionConfiguration *cfg = ((id(*)(id,SEL))originalConfig)(cls,cmd);
    cfg.protocolClasses = @[TestHttp.class];
    return cfg;
}

static void testRuntimeQueue(void) {
    char a[128],b[128];
    int32_t ticket;
    assert(!(voco_get_status_code() & (1<<18)));
    NSData *limited = voco_cli_read([NSFileHandle fileHandleForReadingAtPath:@"/dev/null"],4);
    assert(limited && !limited.length);
    NSPipe *pipe = [NSPipe pipe];
    [pipe.fileHandleForWriting writeData:[NSMutableData dataWithLength:300]];
    [pipe.fileHandleForWriting closeFile];
    assert(voco_cli_read(pipe.fileHandleForReading,4).length == 5);
    for (int i=0;i<10000;i++) voco_push_event(VOCO_EV_DL_PROGRESS,"a","downloading",i);
    voco_push_event(VOCO_EV_DL_PROGRESS,"b",NULL,9);
    voco_push_event(VOCO_EV_DL_DONE,"b",NULL,1);
    voco_push_event(VOCO_EV_TRANSCRIPT,"hello","raw",7);
    voco_push_event(VOCO_EV_DL_PROGRESS,"a","later",1);
    assert(voco_get_status_code() & (1<<18));
    assert(voco_poll_event(a,128,b,128,&ticket)==VOCO_EV_DL_PROGRESS && ticket==9999 && !strcmp(a,"a"));
    assert(voco_poll_event(a,128,b,128,&ticket)==VOCO_EV_DL_PROGRESS && ticket==9 && !strcmp(a,"b"));
    assert(voco_poll_event(a,128,b,128,&ticket)==VOCO_EV_DL_DONE);
    assert(voco_poll_event(a,128,b,128,&ticket)==VOCO_EV_TRANSCRIPT && ticket==7);
    assert(voco_poll_event(a,128,b,128,&ticket)==VOCO_EV_DL_PROGRESS && ticket==1);
    assert(!(voco_get_status_code() & (1<<18)));
    assert(!voco_valid_endpoint([NSURL URLWithString:@"http://localhost.example.org/"]));
    assert(voco_valid_endpoint([NSURL URLWithString:@"http://localhost:1234/"]));
    Method m = class_getClassMethod(NSURLSessionConfiguration.class,@selector(ephemeralSessionConfiguration));
    originalConfig = method_setImplementation(m,(IMP)fakeConfig);
    g_ai_active_sid = 321;
    voco_ui_http_async(123,"https://voco.invalid","Accept: application/json","");
    voco_ui_http_async(124,"https://voco.invalid","Accept: application/json","{}");
    assert(!voco_events_pending());
    method_setImplementation(m,originalConfig);
    BOOL get=NO,post=NO;
    for (int i=0;i<250 && !(get && post);i++) {
        int kind=voco_poll_event(a,128,b,128,&ticket);
        if (!kind) { pump(0.01); continue; }
        assert(kind==VOCO_EV_UI_HTTP && !strcmp(b,"200"));
        if (ticket==123) get=!strcmp(a,"GET");
        if (ticket==124) post=!strcmp(a,"POST");
    }
    assert(get && post && g_ai_active_sid==321);
    g_ai_active_sid=0;
    voco_ui_reply(11,[NSMutableData dataWithLength:524289],200,nil);
    assert(voco_poll_event(a,128,b,128,&ticket)==VOCO_EV_UI_HTTP && ticket==11 && !strcmp(b,"-2") && !*a);
    int32_t before = voco_clipboard_revision();
    assert(voco_copy_result("first",before) && !voco_copy_result("late",before));
    assert([[testBoard stringForType:NSPasteboardTypeString] isEqual:@"first"]);
    [testBoard clearContents];
    [testBoard setString:@"1" forType:@"com.microsoft.VSCode.CopiedFromEmptySelection"];
    assert(voco_line_copy(testBoard) && !voco_sensitive_clipboard(testBoard));
    [testBoard clearContents];
    [testBoard setString:@"1" forType:@"org.nspasteboard.ConcealedType"];
    assert(voco_sensitive_clipboard(testBoard));
    [testBoard clearContents];
    puts("OK: 10000 progress events, ordered completion, concurrent HTTP, isolated dictation, clipboard revision");
}

static void testRuntime(void) {
    method_setImplementation(class_getInstanceMethod(NSWindow.class,@selector(orderFrontRegardless)),(IMP)skipFront);
    testInputMenu(); testLearningRules(); testRecordingHUD(); testCapture(); testExternal(); testRuntimeQueue(); testCliProbe();
    testAsrProtocols(); testCleanup(); testDraftBridge(); testRecovery(); testQueueAndClipboard();
    testHistoryExport(); testSounds(); testInputRouting(); testTabRoutes(); testAnnotationKey(); testWriting(); testReading();
    for (NSWindow *w in NSApp.windows) assert(!w.visible);
}
