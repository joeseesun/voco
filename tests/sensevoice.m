// [INPUT]: 读取已校验的模型副本。用本地文件替代网络响应。
// [OUTPUT]: 验证断网、损坏、换源、取消、重启复用和识别选择。可传入中文 WAV。
// [POS]: 在临时目录运行真实 SherpaONNX，不访问麦克风或修改用户模型。
// [PROTOCOL]: Update this header on change, then check AGENTS.md
#import "../Native/voco_mac.m"
#import "../Native/voco_shelf.m"
#import "../Native/voco_annotations.m"
#include <assert.h>
uint64_t blood_ui_set_visible(uint64_t host,uint64_t visible) { return 0; }
uint64_t blood_ui_post_event(uint64_t host,uint64_t kind,uint64_t mods,int64_t a,int64_t b) { return 0; }

int main(int argc, const char **argv) {
    @autoreleasepool {
        assert(argc >= 3);
        NSString *dir = @(argv[1]), *src = @(argv[2]), *err = nil;
        NSFileManager *fm = NSFileManager.defaultManager;
        assert(voco_sv_valid(src,svModel) && voco_sv_valid(src,svTokens));
        assert(!voco_use_sensevoice());
        __block int requests = 0;
        VocoSVFetch offline = ^BOOL(NSString *url, NSString *path, NSString *label, int64_t size) {
            requests++;
            [fm removeItemAtPath:path error:nil];
            return NO;
        };
        assert(!voco_sv_prepare(dir,offline,&err) && requests == 3 && err.length);
        assert(![fm fileExistsAtPath:[dir stringByAppendingPathComponent:@".download"]]);
        g_dl_lock = [NSLock new];
        g_dl_cancelled = YES;
        assert(!voco_sv_prepare(dir,offline,&err) && requests == 3);
        g_dl_cancelled = NO;
        VocoSVFetch retry = ^BOOL(NSString *url, NSString *path, NSString *label, int64_t size) {
            requests++;
            [fm removeItemAtPath:path error:nil];
            if (![url hasPrefix:@"https://huggingface.co/"]) {
                return [@"bad" writeToFile:path atomically:YES encoding:NSUTF8StringEncoding error:nil];
            }
            return [fm copyItemAtPath:[src stringByAppendingPathComponent:path.lastPathComponent] toPath:path error:nil];
        };
        const void *handle = voco_sv_prepare(dir,retry,&err);
        assert(handle && requests == 8);
        g_sv_handle = handle;
        g_sv_ready = YES;
        assert(voco_use_sensevoice());
        g_asr_backend_mode = 1;
        assert(!voco_use_sensevoice());
        g_asr_backend_mode = 2;
        assert(!voco_use_sensevoice());
        g_sv_handle = NULL;
        g_sv_ready = NO;
        voco_asr_close(handle);
        handle = voco_sv_prepare(dir,offline,&err);
        assert(handle && requests == 8);
        if (argc == 4) {
            NSData *wav = [NSData dataWithContentsOfFile:@(argv[3])];
            assert(wav.length > 3244);
            NSData *pcm = [wav subdataWithRange:NSMakeRange(44,wav.length-44)];
            NSString *text = voco_decode_pcm16_chunked(handle,pcm);
            assert(text.length > 4);
            NSLog(@"SenseVoice 中文样本 %@",text);
        }
        voco_asr_close(handle);
        assert([@"broken" writeToFile:[dir stringByAppendingPathComponent:svTokens] atomically:YES encoding:NSUTF8StringEncoding error:nil]);
        handle = voco_sv_prepare(dir,retry,&err);
        assert(handle && requests == 10);
        voco_asr_close(handle);
        NSLog(@"SenseVoice 缓存、换源、取消与识别选择通过");
    }
}
