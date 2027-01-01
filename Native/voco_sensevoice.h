// [INPUT]: 使用 ASR 流式下载器、固定 SHA-256、系统 tar 和 SherpaONNX。
// [OUTPUT]: 从持久目录加载 SenseVoice。缺失时按源重试，校验后原子替换文件。
// [POS]: 仅在下载队列执行。主线程发布句柄，保留当前识别服务。
// [PROTOCOL]: Update this header on change, then check AGENTS.md
#pragma once
#include <sys/file.h>

static NSString *const svModel = @"model.int8.onnx";
static NSString *const svTokens = @"tokens.txt";
static NSString *const svArchive = @"sherpa-onnx-sense-voice-zh-en-ja-ko-yue-int8-2024-07-17";

static void voco_sv_phase(NSString *message) {
    voco_push_event(VOCO_EV_DL_PROGRESS, kSenseVoiceId.UTF8String, message.UTF8String, -1);
}

static BOOL voco_sv_valid(NSString *dir, NSString *file) {
    NSString *hash = [file isEqual:svModel]
        ? @"c71f0ce00bec95b07744e116345e33d8cbbe08cef896382cf907bf4b51a2cd51"
        : @"f449eb28dc567533d7fa59be34e2abca8784f771850c78a47fb731a31429a1dc";
    return [voco_sha256_file_hex([dir stringByAppendingPathComponent:file]) isEqual:hash];
}

static BOOL voco_sv_unpack(NSString *archive, NSString *stage) {
    if (![voco_sha256_file_hex(archive) isEqual:@"7d1efa2138a65b0b488df37f8b89e3d91a60676e416f515b952358d83dfd347e"]) return NO;
    NSTask *tar = [NSTask new];
    tar.executableURL = [NSURL fileURLWithPath:@"/usr/bin/tar"];
    tar.arguments = @[@"-xjf", archive, @"-C", stage, @"--strip-components", @"1",
                      [svArchive stringByAppendingPathComponent:svModel],
                      [svArchive stringByAppendingPathComponent:svTokens]];
    if (![tar launchAndReturnError:nil]) return NO;
    [tar waitUntilExit];
    return tar.terminationStatus == 0;
}

// ==== 压缩源优先。直链先取小词表，换源时复用已核验的文件 ====
typedef BOOL (^VocoSVFetch)(NSString *, NSString *, NSString *, int64_t);
static BOOL voco_sv_fetch(NSString *dir, NSString *stage, VocoSVFetch fetch, NSString **error) {
    NSFileManager *fm = NSFileManager.defaultManager;
    BOOL modelOK = voco_sv_valid(dir, svModel);
    BOOL tokensOK = voco_sv_valid(dir, svTokens);
    if (modelOK && tokensOK) return YES;
    if (![fm createDirectoryAtPath:stage withIntermediateDirectories:NO attributes:nil error:nil]) {
        *error = @"无法创建模型临时目录";
        return NO;
    }
    NSString *archive = [stage stringByAppendingPathComponent:@"sensevoice.tar.bz2"];
    NSString *url = [NSString stringWithFormat:@"https://github.com/k2-fsa/sherpa-onnx/releases/download/asr-models/%@.tar.bz2",svArchive];
    if (!modelOK && !voco_dl_is_cancelled() && fetch(url,archive,@"下载中",163002883)) {
        voco_sv_phase(@"校验并解压模型…");
        if (voco_dl_is_cancelled()) return NO;
        if (!voco_sv_unpack(archive,stage)) {
            for (NSString *file in @[svTokens, svModel])
                [fm removeItemAtPath:[stage stringByAppendingPathComponent:file] error:nil];
        }
    }
    [fm removeItemAtPath:archive error:nil];
    NSString *repo = @"csukuangfj/sherpa-onnx-sense-voice-zh-en-ja-ko-yue-2024-07-17/resolve/2365baeacb507f821a0c8120fcee3d484dba7a07";
    for (NSString *file in @[svTokens, svModel]) {
        BOOL model = [file isEqual:svModel];
        if (model ? modelOK : tokensOK) continue;
        NSString *path = [stage stringByAppendingPathComponent:file];
        BOOL valid = voco_sv_valid(stage,file);
        for (NSString *host in @[@"hf-mirror.com", @"huggingface.co"]) {
            if (valid || voco_dl_is_cancelled()) break;
            NSString *link = [NSString stringWithFormat:@"https://%@/%@/%@",host,repo,file];
            NSString *label = [host isEqual:@"hf-mirror.com"] ? @"备用源 1" : @"备用源 2";
            if (fetch(link,path,label,model ? 239233841 : 315894)) {
                voco_sv_phase(@"校验模型…");
                valid = voco_sv_valid(stage,file);
            }
        }
        if (!valid || voco_dl_is_cancelled()) {
            *error = @"模型下载或校验失败，请检查网络后重试";
            return NO;
        }
        NSString *dest = [dir stringByAppendingPathComponent:file];
        if (rename(path.fileSystemRepresentation,dest.fileSystemRepresentation) != 0) {
            *error = @"无法保存模型，请检查磁盘空间和目录权限";
            return NO;
        }
    }
    return YES;
}

static const void *voco_sv_prepare(NSString *dir, VocoSVFetch fetch, NSString **error) {
    NSFileManager *fm = NSFileManager.defaultManager;
    *error = @"无法打开模型目录，请检查磁盘空间和权限";
    if (![fm createDirectoryAtPath:dir withIntermediateDirectories:YES attributes:nil error:nil]) return NULL;
    int fd = open(dir.fileSystemRepresentation,O_RDONLY);
    if (fd < 0) return NULL;
    if (flock(fd,LOCK_EX | LOCK_NB) != 0) {
        close(fd);
        *error = @"另一份 Voco 正在准备模型，请稍后重试";
        return NULL;
    }
    NSString *stage = [dir stringByAppendingPathComponent:@".download"];
    @try {
        [fm removeItemAtPath:stage error:nil];
        BOOL ok = voco_sv_fetch(dir,stage,fetch,error);
        if (!ok || voco_dl_is_cancelled()) return NULL;
        voco_sv_phase(@"加载模型…");
        *error = @"模型加载失败，请重试";
        return voco_asr_open([dir stringByAppendingPathComponent:svModel].UTF8String,
                             [dir stringByAppendingPathComponent:svTokens].UTF8String,"auto");
    } @finally {
        [fm removeItemAtPath:stage error:nil];
        close(fd);
    }
}
