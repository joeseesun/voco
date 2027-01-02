// [INPUT]: 接收本句的 WAV、程序路径、引擎参数和取消标记。
// [OUTPUT]: 正常退出后返回 Whisper 文本或 CrispASR JSON。结束时清理本次目录。
// [POS]: 只在离线队列运行。Blood 解析 JSON。主线程按会话编号接收结果。
// [PROTOCOL]: Update this header on change, then check AGENTS.md
#pragma once
#import "voco_private.h"

static NSString *voco_external_asr(NSString *engine, NSString *exe, NSString *model, NSString *lang,
    NSString *terms, NSData *wav, NSProgress *job, NSString **failure) {
    NSFileManager *fm = NSFileManager.defaultManager;
    BOOL whisper = [engine isEqual:@"whisper"];
    BOOL sense = [engine isEqual:@"sensevoice-gguf"];
    if (!whisper && !sense && ![engine isEqual:@"qwen3"]) {
        *failure = @"不支持的离线引擎";
        return nil;
    }
    if (!model.length || !exe.isAbsolutePath || ![fm isExecutableFileAtPath:exe]) {
        *failure = @"找不到识别程序或模型，请到「语音识别」重新选择";
        return nil;
    }
    if (job.cancelled) return nil;
    NSString *dir = [NSTemporaryDirectory() stringByAppendingPathComponent:NSUUID.UUID.UUIDString];
    if (![fm createDirectoryAtPath:dir withIntermediateDirectories:NO attributes:@{NSFilePosixPermissions:@0700} error:nil]) {
        *failure = @"无法创建临时录音目录";
        return nil;
    }
    @try {
        NSString *input = [dir stringByAppendingPathComponent:@"input.wav"];
        NSString *base = [dir stringByAppendingPathComponent:@"result"];
        NSString *output = whisper ? base : [base stringByAppendingPathExtension:@"json"];
        if (!voco_save_private(input,wav)) { *failure = @"写入临时音频失败"; return nil; }
        NSTask *task = [NSTask new];
        task.executableURL = [NSURL fileURLWithPath:exe];
        task.standardInput = task.standardError = task.standardOutput = NSFileHandle.fileHandleWithNullDevice;
        NSMutableArray *args = [NSMutableArray array];
        if (sense) [args addObjectsFromArray:@[@"--backend",@"sensevoice"]];
        [args addObjectsFromArray:@[@"-m",model,@"-f",input]];
        if (whisper) {
            [args addObjectsFromArray:@[@"-l",lang.length ? lang : @"zh",@"-nt",@"-np"]];
            if (![fm createFileAtPath:output contents:nil attributes:@{NSFilePosixPermissions:@0600}]) {
                *failure = @"无法创建识别结果文件"; return nil;
            }
            NSFileHandle *writer = [NSFileHandle fileHandleForWritingAtPath:output];
            if (!writer) { *failure = @"无法写入识别结果"; return nil; }
            task.standardOutput = writer;
        } else {
            [args addObjectsFromArray:@[@"-oj",@"-np",@"-of",base,@"-t",@"4"]];
            if (lang.length) [args addObjectsFromArray:@[@"-l",lang]];
            NSString *context = [terms stringByTrimmingCharactersInSet:NSCharacterSet.whitespaceAndNewlineCharacterSet];
            if (!sense && context.length) [args addObjectsFromArray:@[@"--context",context]];
        }
        task.arguments = args;
        dispatch_semaphore_t done = dispatch_semaphore_create(0);
        task.terminationHandler = ^(NSTask *t) { dispatch_semaphore_signal(done); };
        if (job.cancelled) return nil;
        if (![task launchAndReturnError:nil]) { *failure = @"无法启动离线识别程序"; return nil; }
        double deadline = CACurrentMediaTime()+30;
        while (dispatch_semaphore_wait(done,dispatch_time(DISPATCH_TIME_NOW,100*NSEC_PER_MSEC))) {
            if (!job.cancelled && CACurrentMediaTime()<deadline) continue;
            if (task.running) [task terminate];
            if (dispatch_semaphore_wait(done,dispatch_time(DISPATCH_TIME_NOW,NSEC_PER_SEC)) && task.running) {
                kill(task.processIdentifier,SIGKILL);
            }
            *failure = @"离线识别超时";
            return nil;
        }
        if (job.cancelled) return nil;
        if (task.terminationReason != NSTaskTerminationReasonExit || task.terminationStatus != 0) {
            *failure = @"离线识别失败，请检查模型";
            return nil;
        }
        struct stat st;
        if (lstat(output.fileSystemRepresentation,&st) || !S_ISREG(st.st_mode) || st.st_size > 4*1024*1024) {
            *failure = @"识别结果缺失或过大"; return nil;
        }
        NSData *data = [NSData dataWithContentsOfFile:output];
        NSString *text = [[NSString alloc] initWithData:data encoding:NSUTF8StringEncoding];
        if (!text || strlen(text.UTF8String) != data.length) { *failure = @"识别结果编码无效"; return nil; }
        text = [text stringByTrimmingCharactersInSet:NSCharacterSet.whitespaceAndNewlineCharacterSet];
        if (!text.length) { *failure = @"未识别到文字"; return nil; }
        return text;
    } @finally {
        [fm removeItemAtPath:dir error:nil];
    }
}
