// [INPUT]: 接收合成音频、模拟识别结果与独立剪贴板。
// [OUTPUT]: 验证风格稿与长听写恢复。检查否定词断句与路径。验证应用建议的标识唯一且排除自身。验证系统图标、聊天终稿、历史与原文。验证列表符号、序号和原文校验。校验可保存的短词。验证删除最新记录后磁盘和重试队列。核对恢复目录权限变化后暂停写入。验证改口、原文、跨重启恢复、恢复目录入口、切换目标与超时回退。
// [POS]: 由 shelf.m 启动。所有文件留在临时目录。
// [PROTOCOL]: Update this header on change, then check AGENTS.md

static void checkDraft(NSString *input, NSString *expected) {
    NSString *draft = voco_organize(input);
    if (![draft isEqual:expected]) NSLog(@"%@ → %@，预期 %@",input,draft,expected);
    assert([draft isEqual:expected]);
    assert([voco_organize(draft) isEqual:draft]);
}
static void testCleanup(void) {
    checkDraft(@"跟小林说，周四下午三点，哦不对，周五下午三点，先别发版。",@"跟小林说，周五下午三点，先别发版。");
    checkDraft(@"周四下午三点，不对，周五三点",@"周五下午三点");
    checkDraft(@"明天下午两点，不对，三点开会",@"明天下午三点开会");
    checkDraft(@"改到周三下午两点，不对，周五。",@"改到周五下午两点。");
    checkDraft(@"订周五的票，不对，周六的票",@"订周六的票");
    checkDraft(@"明天下午三点开会，不对，改到四点",@"明天下午四点开会");
    checkDraft(@"今天不对明天开会",@"明天开会");
    checkDraft(@"预算 100 元，说错了，200 元",@"预算 200 元");
    checkDraft(@"用 v1.2.0，不对，v1.2.1",@"用 v1.2.1");
    checkDraft(@"我要去北京，不对，上海。",@"我要去上海。");
    checkDraft(@"发给小张，不对，发给小李",@"发给小李");
    checkDraft(@"我想，我想，我想先看看",@"我想先看看");
    checkDraft(@"先跑测试，先跑测试，别合并。",@"先跑测试，别合并。");
    checkDraft(@"先检查一下先检查一下。",@"先检查一下。");
    checkDraft(@"I think, I think this works.",@"I think this works.");
    checkDraft(@"两件事，第一，改颜色，第二，改字号。",@"两件事：\n1. 改颜色\n2. 改字号。");
    checkDraft(@"第一点调整字号，第二点保留按钮",@"1. 调整字号\n2. 保留按钮");
    for (NSString *text in @[@"周四不行，周五也不行",@"周四不对，周五也不对",@"如果周四不对，周五再改",@"从 1.2.0 升到 1.2.1，先别合并 PR",
        @"下午三点或下午四点都行",@"我没说不要发",@"非常非常好，哈哈",@"打开第一项，关闭第二项",
        @"他说「周四，不对，周五」",@"这不是要你删掉，不要执行。",@"先试试看，看看结果"]) checkDraft(text,text);
    assert(voco_style_matches("麻烦看一下","请看一下"));
    assert(!voco_style_matches("Do NOT send","Please send"));
    assert(!voco_style_matches("明天转账五百元","今天转账五百元"));
    assert(!voco_style_matches("今晚发版","今晚不发版"));
    assert(voco_style_matches("预算 200 元","预算 200 元。"));
    assert(!voco_safe_proofread(@"不要发布",@"不，要发布"));
    assert(!voco_safe_proofread(@"保留 /tmp/test",@"保留 /tmp/test。"));
    assert(voco_safe_proofread(@"先测试别发版",@"先测试，别发版。"));
    assert(!voco_safe_proofread(@"先测试别发版",@"先测试，发版。"));
    assert(!voco_safe_proofread(@"打包 v1.2.0",@"打包 v1.2.1"));
    assert(!voco_safe_proofread(@"联系小林",@"联系小明"));
    assert(!voco_safe_proofread(@"预算 500 元",@"预算 50 元"));
    assert(!voco_safe_proofread(@"我要去",@"我不要去"));
    assert(!voco_safe_proofread(@"改一个字",@"好的，我已经帮你改好了。"));
    assert(voco_safe_proofread(@"要做两件事检查声音测试字幕",@"要做两件事：\n• 检查声音\n• 测试字幕"));
    assert(voco_safe_proofread(@"先开机再录音",@"1. 先开机\n2. 再录音"));
    assert(voco_safe_proofread(@"keep these words together",@"Keep these words together")==NO);
    assert(voco_safe_proofread(@"one thing another thing",@"• one thing\n• another thing"));
    assert(!voco_safe_proofread(@"不换行，下一条也保留",@"不\n• 也保留"));
    assert(!voco_safe_proofread(@"先试试再决定",@"1. 先试试\n3. 再决定"));
    assert(!voco_safe_proofread(@"保留 20 元，不要退款",@"• 保留 2 元\n• 不要退款"));
    assert(!voco_safe_proofread(@"列表里有 1.0 和 2.0",@"列表里有 10 和 20"));
    puts("OK: corrections, repetition, lists, negation, quotation, amounts and version guards");
}

@interface TestDelivery : VocoNative
@end
@implementation TestDelivery
- (void)scheduleReadyHoverProbe {}
@end
static void testDraftBridge(void) {
    uint8_t rgba[48*48*4]={0};
    char applicationList[65536];
    assert(!voco_rule_apps(applicationList,1));
    int appSize=voco_rule_apps(applicationList,sizeof applicationList);
    assert(appSize>0);
    NSArray *apps=[NSJSONSerialization JSONObjectWithData:[NSData dataWithBytes:applicationList length:appSize] options:0 error:nil];
    assert([apps isKindOfClass:NSArray.class] && apps.count<=48);
    NSMutableSet *seen=[NSMutableSet set];
    for (NSDictionary *row in apps) {
        NSString *bid=row[@"app"];
        assert(bid.length && [row[@"name"] length] && ![seen containsObject:bid] && ![bid isEqual:@"ai.qiaomu.voco"]);
        [seen addObject:bid];
    }
    puts("OK: installed application suggestions, unique identifiers, local names");
    assert(!voco_application_icon("com.apple.TextEdit",rgba,1));
    assert(!voco_application_icon("invalid.voco.no-app",rgba,sizeof rgba));
    assert(voco_application_icon("com.apple.TextEdit",rgba,sizeof rgba)==sizeof rgba);
    BOOL visible=NO;
    for (size_t i=3;i<sizeof rgba;i+=4) visible |= rgba[i]>0;
    assert(visible);
    // 测试不发送合成粘贴按键。无原输入框时只能进入待粘贴。
    VocoNative *s = [TestDelivery alloc];
    g_native = s;
    s.sessionId = 32;
    [s startOutputSession];
    s.finishing = YES;
    NSString *raw = @"周四，不对，周五开会。";
    [s finalizeTranscript:raw fallback:nil];
    checkDelivery(VOCO_EV_PREPARE,@"周五开会。");
    assert(!voco_accept_draft(31,"旧结果",0) && s.finishing);
    assert(voco_accept_draft(32,"周五开会。",1));
    voco_complete_ai_for_session(32,"周五不开会。",NULL);
    pump(.05);
    assert(s.ready && !s.finishing && [s.pendingReadyText isEqual:@"周五开会。"]);
    char final[512],original[512];
    int32_t value;
    assert(voco_poll_event(final,512,original,512,&value)==VOCO_EV_TRANSCRIPT);
    assert([@(final) isEqual:s.pendingReadyText] && [@(original) isEqual:raw]);
    [s takeReadyText];
    [s startOutputSession];
    s.finishing = YES;
    s.sessionId++;
    [s finalizeTranscript:@"原文" fallback:nil];
    checkDelivery(VOCO_EV_PREPARE,@"原文");
    assert(voco_accept_draft(33,"原文",1));
    [s cancelSessionWithToast:nil];
    voco_complete_ai_for_session(33,"原文。",NULL);
    pump(.04);
    checkDelivery(VOCO_EV_NONE,nil);
    [s startOutputSession];
    s.finishing = YES;
    [s finalizeTranscript:@"等不到模型也不能丢" fallback:nil];
    checkDelivery(VOCO_EV_PREPARE,@"等不到模型也不能丢");
    assert(voco_accept_draft(34,"等不到模型也不能丢",1));
    pump(4.15);
    checkDelivery(VOCO_EV_TRANSCRIPT,@"等不到模型也不能丢");
    assert(s.ready);
    [s takeReadyText];
    [s startOutputSession];
    s.finishing = YES;
    s.sessionId++;
    NSString *spoken = @"本周的安排确认选题整理素材";
    NSString *layout = @"本周的安排：\n• 确认选题\n• 整理素材";
    [s finalizeTranscript:spoken fallback:nil];
    checkDelivery(VOCO_EV_PREPARE,spoken);
    assert(voco_accept_draft((int32_t)s.sessionId,spoken.UTF8String,1));
    voco_complete_ai_for_session((int32_t)s.sessionId,layout.UTF8String,NULL);
    pump(.05);
    assert(voco_poll_event(final,512,original,512,&value)==VOCO_EV_TRANSCRIPT);
    assert([s.pendingReadyText isEqual:layout] && [@(final) isEqual:layout] && [@(original) isEqual:spoken]);
    [s takeReadyText];
    [s startOutputSession];
    s.sessionId++;
    s.finishing = YES;
    s.plan = voco_output_plan(@"test.chat", NO);
    [s finalizeTranscript:@"马上到。" fallback:nil];
    checkDelivery(VOCO_EV_PREPARE,@"马上到。");
    assert(voco_accept_draft((int32_t)s.sessionId,"马上到",VOCO_DRAFT_PROOFREAD | VOCO_DRAFT_CHAT));
    voco_complete_ai_for_session((int32_t)s.sessionId,"马上到。",NULL);
    pump(.05);
    assert(voco_poll_event(final,512,original,512,&value)==VOCO_EV_TRANSCRIPT);
    assert([s.pendingReadyText isEqual:@"马上到"] && [@(final) isEqual:@"马上到"] && [@(original) isEqual:@"马上到。"]);
    assert(!voco_chat_period("等等。。") && !voco_chat_period("到了吗？我到了。"));
    [s takeReadyText];
    g_native = nil;
    puts("OK: delivery matches history, unsafe AI rejected, stale response ignored, timeout fallback");
}

static void testRecovery(void) {
    assert(voco_valid_term("唯可") && voco_valid_term("VOCO") && !voco_valid_term("42"));
    NSString *dir = [NSTemporaryDirectory() stringByAppendingPathComponent:NSUUID.UUID.UUIDString];
    NSData *wav = voco_make_wav([NSMutableData dataWithLength:32500]);
    voco_configure_recovery(dir.UTF8String,0);
    assert(!voco_open_recovery_folder());
    voco_checkpoint(wav);
    assert(!vocoCheckpointKey);
    NSString *first = voco_stage_recording(wav);
    assert(![NSFileManager.defaultManager fileExistsAtPath:dir]);
    voco_configure_recovery(dir.UTF8String,1);
    assert([voco_recovery_folder_url().path isEqual:dir]);
    voco_checkpoint(wav);
    assert(!vocoCheckpointKey);
    voco_configure_recovery(dir.UTF8String,2);
    voco_checkpoint(wav);
    NSString *partial=vocoCheckpointKey;
    voco_checkpoint(wav);
    assert(partial && [vocoCheckpointKey isEqual:partial]);
    vocoCheckpointKey=nil;
    voco_configure_recovery(dir.UTF8String,2);
    assert([g_recordings[partial] isEqual:wav]);
    voco_drop_recording(partial);
    voco_checkpoint(wav);
    NSString *temp=[dir stringByAppendingPathComponent:vocoCheckpointKey];
    voco_configure_recovery(dir.UTF8String,1);
    assert(![NSFileManager.defaultManager fileExistsAtPath:temp]);
    assert(!chmod(dir.fileSystemRepresentation,0755));
    assert(!voco_recovery_folder_url() && !voco_private_write(@"unsafe",wav));
    assert(voco_recovery_error());
    voco_configure_recovery(dir.UTF8String,1);
    assert(voco_recovery_folder_url() && !voco_recovery_error());
    NSString *second = voco_stage_recording(voco_make_wav([NSMutableData dataWithLength:64000]));
    assert(voco_recovery_count()==2 && !voco_recovery_error());
    g_recordings = nil;
    voco_configure_recovery(dir.UTF8String,1);
    assert(voco_recovery_count()==2 && [g_recordings[first] isEqual:wav]);
    struct stat st;
    assert(!stat([dir stringByAppendingPathComponent:first].fileSystemRepresentation,&st) && (st.st_mode & 0777)==0600);
    VocoNative *s = [TestDelivery alloc];
    g_native = s;
    g_asr_backend_mode = 2;
    [s retryRecording:first];
    checkDelivery(VOCO_EV_CLOUD_ASR_REQ,@"");
    [s finalizeTranscript:@"" fallback:@"断网"];
    assert(!s.finishing && g_recordings[first] && g_recordings[second]);
    [s retryRecording:first];
    checkDelivery(VOCO_EV_CLOUD_ASR_REQ,@"");
    [s finalizeTranscript:@"第一段" fallback:nil];
    checkDelivery(VOCO_EV_PREPARE,@"第一段");
    voco_accept_draft((int32_t)s.sessionId,"第一段",0);
    checkDelivery(VOCO_EV_TRANSCRIPT,@"第一段");
    assert(voco_recovery_count()==2);
    voco_sync_history_json("{\"entries\":[\"第一段\",\"两行\\n一条\"],\"originals\":[\"第一段\",\"两行\\n一条\"]}");
    assert(g_history_items.count==2 && [g_history_items[1] isEqual:@"两行\n一条"]);
    assert(!g_recordings[first] && g_recordings[second]);
    [s takeReadyText];
    assert(voco_has_last_wav());
    voco_discard_latest("两行\n一条");
    voco_sync_history_json("{\"entries\":[\"两行\\n一条\"],\"originals\":[\"原文\"]}");
    NSString *path = [dir stringByAppendingPathComponent:kHistoryFile];
    NSDictionary *kept = [NSJSONSerialization JSONObjectWithData:[NSData dataWithContentsOfFile:path] options:0 error:nil];
    assert([kept[@"entries"] isEqual:@[@"两行\n一条"]] && [kept[@"originals"] isEqual:@[@"原文"]]);
    assert(!voco_has_last_wav() && voco_recovery_count()==1 && g_recordings[second]);
    voco_sync_history_json("{\"entries\":[],\"originals\":[]}");
    assert(![NSFileManager.defaultManager fileExistsAtPath:path] && g_recordings[second]);
    voco_configure_recovery(dir.UTF8String,0);
    assert(!voco_open_recovery_folder());
    assert(![NSFileManager.defaultManager contentsOfDirectoryAtPath:dir error:nil].count);
    assert(g_recordings[second]);
    voco_clear_audio();
    assert(!voco_recovery_count() && !voco_has_last_wav());
    assert(!rmdir(dir.fileSystemRepresentation));
    g_native = nil;
    g_asr_backend_mode = 0;
    puts("OK: two offline recordings, restart, retry, durable history before cleanup, privacy toggle");
}

static void testQueueAndClipboard(void) {
    NSString *raw = [@"中文" stringByPaddingToLength:23000 withString:@"语音" startingAtIndex:0];
    voco_push_event(VOCO_EV_TRANSCRIPT,raw.UTF8String,raw.UTF8String,0);
    for (int i=0;i<180;i++) voco_push_event(VOCO_EV_DL_PROGRESS,NULL,NULL,i);
    char a[8],b[8];
    int32_t id;
    int size = -voco_poll_event(a,8,b,8,&id);
    assert(size>16384);
    char *text=malloc(size), *original=malloc(size);
    assert(voco_poll_event(text,size,original,size,&id)==VOCO_EV_TRANSCRIPT);
    assert(!strcmp(text,raw.UTF8String) && !strcmp(original,text));
    free(text); free(original);
    for (int i=0;i<180;i++) assert(voco_poll_event(a,8,b,8,&id)==VOCO_EV_DL_PROGRESS && id==i);
    [testBoard clearContents];
    [testBoard setString:@"用户原始剪贴板" forType:NSPasteboardTypeString];
    for (NSString *line in @[@"听写一",@"听写二",@"听写三"]) {
        NSArray *base = voco_original_clipboard(testBoard);
        [testBoard clearContents];
        [testBoard setString:line forType:NSPasteboardTypeString];
        voco_restore_after_paste(testBoard,base);
    }
    pump(.5);
    assert([[testBoard stringForType:NSPasteboardTypeString] isEqual:@"用户原始剪贴板"]);
    voco_restore_after_paste(testBoard,voco_original_clipboard(testBoard));
    [testBoard clearContents];
    [testBoard setString:@"用户随后主动复制" forType:NSPasteboardTypeString];
    pump(.5);
    assert([[testBoard stringForType:NSPasteboardTypeString] isEqual:@"用户随后主动复制"]);
    [testBoard clearContents];
    puts("OK: long UTF-8 and queue pressure, rapid pastes and user clipboard ownership");
}
