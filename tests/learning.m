// [INPUT]: 接收合成的输入框片段与测试标注的双击编辑事件。
// [OUTPUT]: 核对模型只收到命中句子。按出现位置检验语境选择、超时回退及原稿保护。可选计量本地纠错耗时。验证延迟粘贴确认和改词停顿。验证手动优先、空格和标点容错、词对提取、组字等待、关闭、取消、保存、重用和原文隔离。
// [POS]: 复用 shelf.m 的测试进程。只访问临时词典与测试窗口。
// [PROTOCOL]: Update this header on change, then check AGENTS.md
static void checkLearned(NSString *a, NSString *b, NSString *old, NSString *word) {
    NSArray *pair = voco_correction(a,b);
    if (![pair isEqual:@[old,word]]) NSLog(@"%@ → %@ 得到 %@",a,b,pair);
    assert(([pair isEqual:@[old,word]]));
}
static void checkTermEvent(void) {
    char old[128],word[128];
    int32_t unused;
    assert(voco_poll_event(old,128,word,128,&unused)==VOCO_EV_LEARN);
    assert(!strcmp(old,"维可") && !strcmp(word,"Voco"));
    checkDelivery(VOCO_EV_NONE,nil);
}
static VocoCorrectionProbe *syntheticProbe(void) {
    VocoCorrectionProbe *p=[VocoCorrectionProbe new];
    p.token=++g_probe_id;
    p.spoken=@"请打开维可设置。";
    p.confirmUntil=1.2;
    p.deadline=20;
    return p;
}
static void testTermLatency(void) {
    if (!getenv("VOCO_TERM_BENCH")) return;
    for (int n=5;n<=256;n+=251) {
        NSMutableArray *pairs=[NSMutableArray array];
        for (int i=0;i<n;i++) [pairs addObject:@{@"manual":@YES,@"wrong":[NSString stringWithFormat:@"错词%d例",i],@"right":@"示例"}];
        NSData *data=[NSJSONSerialization dataWithJSONObject:@{@"entries":pairs} options:0 error:nil];
        voco_set_learning(YES,[[NSString alloc] initWithData:data encoding:NSUTF8StringEncoding].UTF8String);
        NSString *line=@"今天先整理一下会议记录，明天把错词2例发给大家，发布之前再逐项检查一遍。";
        NSMutableArray *times=[NSMutableArray array];
        for (int j=0;j<501;j++) @autoreleasepool {
            double start=CACurrentMediaTime();
            NSString *result=voco_apply_learned(line);
            double us=(CACurrentMediaTime()-start)*1e6;
            assert([result containsString:@"示例"]);
            if(j) [times addObject:@(us)];
        }
        [times sortUsingSelector:@selector(compare:)];
        printf("terms=%d samples=500 median=%.2fus p95=%.2fus\n",n,[times[249] doubleValue],[times[474] doubleValue]);
    }
    voco_set_learning(NO,NULL);
}
static void testContextVotes(void) {
    char a[256],b[256];
    int32_t ticket;
    voco_set_learning(YES,"{\"entries\":[{\"manual\":true,\"wrong\":\"cloud\",\"right\":\"Claude\",\"judge\":true}]}");
    NSString *phrase=@"用 Cloud 写代码再上传到 cloud";
    assert([voco_match_terms(phrase,VOCO_PREVIEW,@"demo") isEqual:phrase]);
    NSString *extended=[NSString stringWithFormat:@"无关的第一句。%@。还有无关的最后一句。",phrase];
    assert([voco_match_terms(extended,VOCO_PREVIEW,@"demo") isEqual:extended]);
    double now=voco_context.changed;
    voco_context_tick(now+0.1,"demo");
    checkDelivery(VOCO_EV_NONE,nil);
    voco_context_tick(now+0.2,"demo");
    voco_context_tick(now+1.2,"demo");
    assert(voco_poll_event(a,256,b,256,&ticket)==VOCO_EV_CONTEXT);
    assert(!strcmp(a,phrase.UTF8String) && !strcmp(b,"demo\ncloud\ncloud"));
    assert([voco_match_terms(phrase,VOCO_FINAL,@"demo") isEqual:phrase]);
    checkDelivery(VOCO_EV_NONE,nil);
    assert(voco_context_reply(ticket,1));
    assert([voco_match_terms(phrase,VOCO_PREVIEW,@"demo") isEqual:@"用 Claude 写代码再上传到 cloud"]);
    assert([voco_match_terms(extended,VOCO_PREVIEW,@"demo") isEqual:@"无关的第一句。用 Claude 写代码再上传到 cloud。还有无关的最后一句。"]);
    assert(voco_context.ticket==ticket);
    assert([voco_match_terms(@"用cloud写代码再上传到cloud。",VOCO_FINAL,@"demo") isEqual:@"用Claude写代码再上传到cloud。"]);
    int32_t unused;
    assert(voco_poll_event(a,256,b,256,&unused)==VOCO_EV_TERM_USED && !strcmp(a,"cloud"));
    assert([voco_match_terms(@"Cloud storage",VOCO_PREVIEW,@"demo") isEqual:@"Cloud storage"]);
    assert(!voco_context_reply(ticket,1));
    assert([voco_match_terms(@"cloud.com /cloud/file",VOCO_PREVIEW,@"demo") isEqual:@"cloud.com /cloud/file"]);
    assert(!voco_context.ticket);
    voco_match_terms(@"开会。问 cloud 写代码！保密。再传到 cloud。结束",VOCO_PREVIEW,@"demo");
    assert(!strcmp(voco_context.text,"问 cloud 写代码\n再传到 cloud"));
    voco_set_learning(NO,NULL);
}
static void testLearningRules(void) {
    testContextVotes();
    testTermLatency();
    checkLearned(@"请打开维可设置。",@"请打开Voco设置。",@"维可",@"Voco");
    checkLearned(@"打开维可设置。",@"打开 voco 设置！",@"维可",@"voco");
    checkLearned(@"打开维可。",@"打开Voco！",@"维可",@"Voco");
    checkLearned(@"这个是乔母的项目",@"这个是乔木的项目",@"乔母",@"乔木");
    checkLearned(@"打开维可设置",@"打开唯可设置",@"维可",@"唯可");
    checkLearned(@"用Typeles转写",@"用Typeless转写",@"Typeles",@"Typeless");
    checkLearned(@"先打开voCo。",@"先打开Voco。",@"voCo",@"Voco");
    checkLearned(@"📝 修改扣戴克斯设置",@"📝 修改Codex设置",@"扣戴克斯",@"Codex");
    for (NSArray *bad in @[@[@"周四开会",@"周五开会"],@[@"先别发布",@"先发布"],
        @[@"三十元",@"四十元"],@[@"不是",@"是"],@[@"先发测试包",@"先别发正式版"],
        @[@"我觉得可以",@"我觉得可以！"],@[@"打开维可",@"打开维可，今天开会"],
        @[@"打开维可",@"打开"],@[@"维可",@"weike"],@[@"打开维可",@"打开Vo"],@[@"Voco",@"Vocos"],@[@"蓝色",@"红色"],
        @[@"这里太小",@"字号调大"],
        @[@"v1.2.3",@"v1.2.4"],@[@"joe@example.org",@"joey@example.org"],
        @[@"API Key",@"API secret"],@[@"打开维可",@"打开sk-example"],
        @[@"修改维可再开扣戴克斯",@"修改Voco再开Codex"]]) {
        assert(!voco_correction(bad.firstObject,bad.lastObject));
    }
    voco_set_learning(YES,NULL);
    VocoCorrectionProbe *p=syntheticProbe();
    assert(![p observe:@"错误输入框" at:.1]);
    p=syntheticProbe();
    assert(![p observe:nil at:.14]);
    p=syntheticProbe();
    assert([p observe:@"" at:.14]);
    assert(![p observe:p.spoken at:1.3]);
    p=syntheticProbe();
    assert([p observe:@"" at:.14]);
    assert([p observe:p.spoken at:.42]);
    assert([p observe:@"请打开Vo设置。" at:.8]);
    assert([p observe:@"请打开Vo设置。" at:2]);
    assert([p observe:@"请打开Vo设置。" at:2.4]);
    checkDelivery(VOCO_EV_NONE,nil);
    assert([p observe:@"请打开Voco设置。" at:3]);
    assert(![p observe:@"请打开Voco设置。" at:4.1]);
    checkTermEvent();
    voco_learn_edit(@"打开维可设置",@"打开Voco设置");
    checkTermEvent();
    p=syntheticProbe();
    assert([p observe:p.spoken at:.1]);
    assert([p observe:@"请打开Vo设置。" at:.3]);
    assert([p observe:@"请打开Voco设置。" at:.8]);
    assert([p observe:p.spoken at:1.4]);
    checkDelivery(VOCO_EV_NONE,nil);
    assert([p observe:@"请打开Voco设置。" at:2.0]);
    assert(![p observe:@"请打开Voco设置。" at:3.1]);
    checkTermEvent();
    p=syntheticProbe();
    assert([p observe:p.spoken at:.1]);
    assert([p observe:@"请打开Voco设置。" at:1]);
    g_probe_id++;
    assert(![p observe:@"请打开Voco设置。" at:2.5]);
    p=syntheticProbe();
    assert(![p observe:p.spoken at:21]);
    checkDelivery(VOCO_EV_NONE,nil);

    voco_set_learning(NO,"{\"entries\":[{\"wrong\":\"维可\",\"right\":\"Voco 2\",\"manual\":true},{\"wrong\":\"乔母\",\"right\":\"乔木\"}]}");
    assert([voco_apply_learned(@"维可和乔母") isEqual:@"Voco 2和乔母"]);
    voco_set_learning(NO,NULL);
    voco_learn_edit(@"维可",@"Voco");
    checkDelivery(VOCO_EV_NONE,nil);
}

static void testLearning(void) {
    testLearningRules();
    voco_set_learning(YES,NULL);
    VocoAnnotationBoard *board=VocoAnnotationBoard.shared;
    board.onCorrection=^(NSString *a, NSString *b){ voco_learn_edit(a,b); };
    NSRect area=NSScreen.screens.firstObject.visibleFrame;
    NSPoint point=NSMakePoint(NSMidX(area),NSMidY(area));
    [board lockAt:point];
    [board acceptText:@"打开维可设置" onPlacement:nil];
    VocoAnnotation *note=board.notes.lastObject;
    [note editText:nil];
    [note.editor insertText:@"打开Voco设置" replacementRange:note.editor.selectedRange];
    [note cancelText:nil];
    checkDelivery(VOCO_EV_NONE,nil);
    NSPoint hit=NSMakePoint(36,NSMidY(note.contentView.bounds));
    markMouse(note,NSEventTypeLeftMouseDown,hit,2);
    assert(note.editor);
    [note.editor insertText:@"Voco" replacementRange:NSMakeRange(2,2)];
    [note saveText:nil];
    assert([note.label.text isEqual:@"打开Voco设置"] && NSEqualPoints(note.anchor,point));
    checkTermEvent();
    [board clearAll:nil];

    const char *json="{\"entries\":[{\"wrong\":\"维可\",\"right\":\"Voco\"},{\"wrong\":\"Github\",\"right\":\"GitHub\"}]}";
    NSString *dir=[NSTemporaryDirectory() stringByAppendingPathComponent:NSUUID.UUID.UUIDString];
    NSString *path=[dir stringByAppendingPathComponent:@"dictionary.json"];
    assert(voco_save_dictionary(path.fileSystemRepresentation,json));
    struct stat st;
    assert(!stat(path.fileSystemRepresentation,&st) && (st.st_mode & 0777)==0600);
    NSString *snapshot=[NSString stringWithContentsOfFile:path encoding:NSUTF8StringEncoding error:nil];
    voco_set_learning(YES,snapshot.UTF8String);
    assert([voco_apply_learned(@"维可和Github，维可") isEqual:@"Voco和GitHub，Voco"]);
    assert([voco_apply_learned(@"GithubTools /Github/file Github.com") isEqual:@"GithubTools /Github/file Github.com"]);
    assert(!unlink(path.fileSystemRepresentation) && !rmdir(dir.fileSystemRepresentation));
    VocoNative *native=[TestDelivery alloc];
    [native startOutputSession];
    native.annotationSession=native.finishing=YES;
    [board lockAt:point];
    [native finalizeTranscript:@"打开维可" fallback:nil];
    assert([board.notes.lastObject.label.text isEqual:@"打开Voco"]);
    char text[64],raw[64];
    int32_t elapsed;
    assert(voco_poll_event(text,64,raw,64,&elapsed)==VOCO_EV_TRANSCRIPT);
    assert(!strcmp(text,"打开Voco") && !strcmp(raw,"打开维可"));
    [board clearAll:nil];
    voco_set_learning(NO,json);
    assert([voco_apply_learned(@"维可") isEqual:@"维可"]);
    board.onCorrection=nil;
    puts("OK: correction pairs, stable edits, double click, cancel, raw text, local dictionary, disable");
}
