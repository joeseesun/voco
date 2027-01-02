// [INPUT]: 接收 Blood 生成的程序路径、参数、超时和编号。
// [OUTPUT]: 仅本机时禁止传递听写文字。限制输出缓存。启动前后核对听写任务身份。探测结果、运行失败和待核实的警告进入事件队列。
// [POS]: 在 voco_mac.m 内复用两个管道。仅听写任务占用取消槽。
// [PROTOCOL]: Update this header on change, then check AGENTS.md
// ==== 持续排空管道。超限后丢弃余量，禁止交付截断的正文 ====
static NSData *voco_cli_read(NSFileHandle *pipe, NSUInteger limit) {
    NSMutableData *data = [NSMutableData data];
    for (;;) {
        @autoreleasepool {
            NSError *error = nil;
            NSData *part = [pipe readDataUpToLength:16384 error:&error];
            if (error) return nil;
            if (!part.length) return data;
            if (data.length <= limit) [data appendBytes:part.bytes length:MIN(part.length,limit+1-data.length)];
        }
    }
}

static BOOL voco_cli_active(NSTask *task) {
    [g_ai_lock lock];
    BOOL current = g_ai_cli_task == task;
    [g_ai_lock unlock];
    return current;
}

void voco_ai_cli_async(
    int32_t session_id,
    const char *exe_path,
    const char *args_json,
    const char *fallback_text,
    int32_t timeout_sec,
    int32_t probe
) {
    if (!probe && vocoLocalOnly) return;
    if (!probe && (int32_t)g_native.sessionId==session_id) g_native.route |= 128;
    NSString *exe = exe_path ? [NSString stringWithUTF8String:exe_path] : @"";
    NSString *aj = args_json ? [NSString stringWithUTF8String:args_json] : @"[]";
    NSString *fb = fallback_text ? [NSString stringWithUTF8String:fallback_text] : @"";
    int32_t tsec = timeout_sec > 0 ? timeout_sec : 25;

    // 设置页使用独立请求编号。失败时只把诊断交给 Blood，不写入日志。
    void (^finish)(NSString *, NSString *) = ^(NSString *output, NSString *error) {
        if (probe) {
            voco_push_event(VOCO_EV_CLI_PROBE, output.UTF8String, error.UTF8String, session_id);
        } else if (error) {
            voco_push_event(VOCO_EV_CLI_FAILED, error.UTF8String, fb.UTF8String, session_id);
        } else {
            voco_complete_ai_for_session(session_id, output.UTF8String, NULL);
        }
    };
    if (exe.length == 0 || ![[NSFileManager defaultManager] isExecutableFileAtPath:exe]) {
        finish(nil, @"launch failed");
        return;
    }
    NSData *ajData = [aj dataUsingEncoding:NSUTF8StringEncoding];
    id parsedArgs = ajData ? [NSJSONSerialization JSONObjectWithData:ajData options:0 error:nil] : nil;
    if (![parsedArgs isKindOfClass:[NSArray class]]) {
        finish(nil, @"invalid arguments");
        return;
    }
    NSMutableArray<NSString *> *args = [NSMutableArray array];
    for (id item in (NSArray *)parsedArgs) {
        if ([item isKindOfClass:[NSString class]]) [args addObject:item];
    }

    NSTask *task = [NSTask new];
    if (!probe) {
        if (!g_native.finishing || (int32_t)g_native.sessionId != session_id) return;
        voco_cancel_active_ai();
        [g_ai_lock lock];
        g_ai_cli_task = task;
        g_ai_active_sid = session_id;
        [g_ai_lock unlock];
    }
    static dispatch_queue_t g_ai_cli_queue = nil;
    static dispatch_once_t once;
    dispatch_once(&once, ^{
        dispatch_queue_attr_t attr = dispatch_queue_attr_make_with_qos_class(DISPATCH_QUEUE_CONCURRENT, QOS_CLASS_USER_INITIATED, 0);
        g_ai_cli_queue = dispatch_queue_create("ai.qiaomu.voco.ai_cli", attr);
    });

    dispatch_async(g_ai_cli_queue, ^{
        if (!probe && !voco_cli_active(task)) return;
        task.executableURL = [NSURL fileURLWithPath:exe];
        task.arguments = args;
        NSMutableDictionary<NSString *, NSString *> *env = [[NSProcessInfo processInfo].environment mutableCopy] ?: [NSMutableDictionary dictionary];
        NSString *home = NSHomeDirectory();
        NSArray<NSString *> *extraDirs = @[
            @"/opt/homebrew/bin",
            @"/usr/local/bin",
            [home stringByAppendingPathComponent:@".local/bin"],
            [home stringByAppendingPathComponent:@".npm-global/bin"],
            [home stringByAppendingPathComponent:@".cargo/bin"],
            [home stringByAppendingPathComponent:@".bun/bin"],
            [home stringByAppendingPathComponent:@".volta/bin"],
            [home stringByAppendingPathComponent:@".nvm/current/bin"],
        ];
        NSString *curPath = env[@"PATH"] ?: @"/usr/bin:/bin:/usr/sbin:/sbin";
        env[@"PATH"] = [NSString stringWithFormat:@"%@:%@", [extraDirs componentsJoinedByString:@":"], curPath];
        if ([exe.lastPathComponent isEqualToString:@"agy"]) env[@"AGY_CLI_DISABLE_AUTO_UPDATE"] = @"1";
        task.environment = env;
        task.standardInput = [NSFileHandle fileHandleWithNullDevice];

        NSPipe *outPipe = [NSPipe pipe];
        NSPipe *errPipe = [NSPipe pipe];
        task.standardOutput = outPipe;
        task.standardError = errPipe;

        dispatch_semaphore_t doneSem = dispatch_semaphore_create(0);
        task.terminationHandler = ^(NSTask * _Nonnull t) {
            (void)t;
            dispatch_semaphore_signal(doneSem);
        };

        if (!probe && !voco_cli_active(task)) return;
        if (![task launchAndReturnError:nil]) {
            if (!probe) {
                [g_ai_lock lock];
                if (g_ai_cli_task == task) {
                    g_ai_cli_task = nil;
                    g_ai_active_sid = 0;
                }
                [g_ai_lock unlock];
            }
            finish(nil, @"launch failed");
            return;
        }
        if (!probe && !voco_cli_active(task)) {
            if (task.running) [task terminate];
            return;
        }
        voco_diag([NSString stringWithFormat:@"AI_CLI_START sid=%d exe=%@", session_id, exe.lastPathComponent]);

        NSUInteger limit = [args.firstObject isEqual:@"--version"] ? 4096 : 1024*1024;
        __block NSData *outData = nil;
        __block NSData *errData = nil;
        dispatch_group_t grp = dispatch_group_create();
        dispatch_group_async(grp, dispatch_get_global_queue(QOS_CLASS_USER_INITIATED, 0), ^{
            outData = voco_cli_read(outPipe.fileHandleForReading,limit);
        });
        dispatch_group_async(grp, dispatch_get_global_queue(QOS_CLASS_USER_INITIATED, 0), ^{
            errData = voco_cli_read(errPipe.fileHandleForReading,65536);
        });

        long waitRc = dispatch_semaphore_wait(doneSem, dispatch_time(DISPATCH_TIME_NOW, (int64_t)tsec * NSEC_PER_SEC));
        BOOL timedOut = (waitRc != 0);
        if (timedOut && task.isRunning) {
            [task terminate];
            dispatch_semaphore_wait(doneSem, dispatch_time(DISPATCH_TIME_NOW, (int64_t)(1.5 * NSEC_PER_SEC)));
        }
        long readRc = dispatch_group_wait(grp, dispatch_time(DISPATCH_TIME_NOW, (int64_t)(1.5 * NSEC_PER_SEC)));

        if (!probe) {
            [g_ai_lock lock];
            BOOL active = g_ai_active_sid == session_id && g_ai_cli_task == task;
            if (active) {
                g_ai_cli_task = nil;
                g_ai_active_sid = 0;
            }
            [g_ai_lock unlock];
            if (!active) return;
        }
        if (timedOut || readRc != 0) {
            voco_diag([NSString stringWithFormat:@"AI_CLI_TIMEOUT sid=%d", session_id]);
            finish(nil, @"timeout");
            return;
        }
        if (!outData || outData.length > limit || (outData.length && memchr(outData.bytes,0,outData.length))) {
            finish(nil, @"invalid or oversized output");
            return;
        }
        NSCharacterSet *ws = NSCharacterSet.whitespaceAndNewlineCharacterSet;
        NSString *out = [[[NSString alloc] initWithData:outData encoding:NSUTF8StringEncoding] stringByTrimmingCharactersInSet:ws] ?: @"";
        if (task.terminationStatus != 0 || !out.length) {
            NSString *err = [[NSString alloc] initWithData:errData encoding:NSUTF8StringEncoding] ?: @"";
            NSString *detail = [NSString stringWithFormat:@"%@\n%@", err, out];
            finish(nil, detail.length > 1 ? detail : @"empty output");
        } else if (!probe && [args.firstObject isEqualToString:@"--disable-slash-commands"] && [out containsString:@"⚠"]) {
            // agy 在额度不足时仍能正常退出。让 Blood 核对末行。
            voco_push_event(VOCO_EV_CLI_REVIEW, out.UTF8String, fb.UTF8String, session_id);
        } else {
            finish(out, nil);
        }
    });
}
