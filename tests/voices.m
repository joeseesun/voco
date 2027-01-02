// [INPUT]: 读取测试应用的运行库和校验后的模型。
// [OUTPUT]: 验证 GitHub 下载与换源、模型复用、缓存修复、合成与卸载。
// [POS]: 使用本机权重和合成文本，不播放声音。
// [PROTOCOL]: Update this header on change, then check AGENTS.md
#import "../Native/voco_mac.m"
#import "../Native/voco_shelf.m"
#import "../Native/voco_annotations.m"
#include <assert.h>
uint64_t blood_ui_set_visible(uint64_t host,uint64_t visible) { return 0; }
uint64_t blood_ui_post_event(uint64_t host,uint64_t kind,uint64_t mods,int64_t a,int64_t b) { return 0; }
// ==== 主源返回损坏内容。备用源必须拿到干净路径 ====
static BOOL mock_voice_source(NSString *url, NSString *dest, VocoVoiceProgress progress) {
    assert(![NSFileManager.defaultManager fileExistsAtPath:dest]);
    NSString *value = [url hasPrefix:@"https://github.com/"] ? @"bad" : @"abc";
    return [value writeToFile:dest atomically:YES encoding:NSUTF8StringEncoding error:nil];
}

static void verify_neu_sources(NSString *root) {
    NSArray<NSString *> *urls = voco_neu_urls();
    assert(urls.count == 2 && [urls.firstObject hasPrefix:@"https://github.com/joeseesun/sip-models/releases/download/"]);
    assert([urls.lastObject hasPrefix:@"https://sip.qiaomu.ai/"]);
    NSString *dest = [root stringByAppendingPathComponent:@"download"];
    NSString *hash = @"ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad";
    __block int attempts = 0;
    VocoVoiceProgress cancel = ^BOOL(NSString *note){ return ++attempts == 1; };
    assert(!voco_voice_verified_download(urls,dest,hash,cancel,mock_voice_source));
    assert(attempts == 2 && ![NSFileManager.defaultManager fileExistsAtPath:dest]);
    VocoVoiceProgress proceed = ^BOOL(NSString *note){ return YES; };
    assert(!voco_voice_verified_download(urls,dest,@"invalid",proceed,mock_voice_source));
    assert(voco_voice_verified_download(urls,dest,hash,proceed,mock_voice_source));
    assert([voco_sha256_file_hex(dest) isEqual:hash]);
}

// ==== 独立目录模拟旧版仅有权重、缓存损坏、离线重启和首次下载 ====
static void verify_neu_cache(void) {
    NSFileManager *fm = NSFileManager.defaultManager;
    NSString *root = [NSTemporaryDirectory() stringByAppendingPathComponent:NSUUID.UUID.UUIDString];
    NSString *empty = [root stringByAppendingPathComponent:@"empty"];
    NSString *dir = [root stringByAppendingPathComponent:@"models"];
    NSString *source = voco_voice_dir(NO,NO);
    VocoVoiceProgress offline = ^BOOL(NSString *note) { return ![note hasPrefix:@"下载"]; };
    assert([fm createDirectoryAtPath:dir withIntermediateDirectories:YES attributes:nil error:nil]);
    @try {
        verify_neu_sources(root);
        for (NSDictionary *item in voco_neu_files()) {
            NSString *file = item[@"path"];
            assert([fm copyItemAtPath:[source stringByAppendingPathComponent:file]
                              toPath:[dir stringByAppendingPathComponent:file] error:nil]);
        }
        BOOL bundled = ![voco_neu_resources() isEqual:source];
        assert(voco_prepare_voice_at(NO,dir,empty,offline) == bundled);
        if (bundled) return;
        assert(voco_prepare_voice_at(NO,dir,source,offline));
        assert(voco_prepare_voice_at(NO,dir,empty,offline));
        NSString *voice = [dir stringByAppendingPathComponent:@"voices/mei.mtv"];
        assert([NSData.data writeToFile:voice atomically:YES]);
        assert(!voco_prepare_voice_at(NO,dir,empty,offline));
        assert(voco_prepare_voice_at(NO,dir,source,offline));
        assert(voco_prepare_voice_at(NO,dir,empty,offline));
        if (getenv("VOCO_TEST_NEUTTS_DOWNLOAD")) {
            NSString *fresh = [root stringByAppendingPathComponent:@"fresh"];
            __block int requests = 0;
            assert(voco_prepare_voice_at(NO,fresh,empty,^BOOL(NSString *note) {
                if ([note isEqual:@"下载模型"]) requests++;
                return YES;
            }));
            assert(requests == 1 && voco_prepare_voice_at(NO,fresh,empty,offline));
            NSLog(@"NeuTTS GitHub 首次下载和离线复用通过");
        }
    } @finally { [fm removeItemAtPath:root error:nil]; }
}

int main(void) {
    @autoreleasepool {
        BOOL hasNeu = [NSFileManager.defaultManager fileExistsAtPath:[NSBundle.mainBundle.privateFrameworksPath stringByAppendingPathComponent:@"libneutts.dylib"]];
        for (int k=hasNeu ? 0 : 1;k<2;k++) {
            double t = CACurrentMediaTime();
            assert(voco_voice_load(k, ^BOOL(NSString *note){ return YES; }));
            for (NSString *text in @[@"你好，这是一次离线朗读测试。",@"I can read this sentence aloud.",@"今天下午三点，记得把 PDF 发给我。"]) {
                NSData *wav = voco_local_audio(k,k ? @"en-us-f" : @"mei",text);
                AVAudioPlayer *p = [[AVAudioPlayer alloc] initWithData:wav error:nil];
                assert(p.duration > 0.3 && p.format.sampleRate == 24000);
                int16_t peak = 0;
                for(size_t i=22;i<wav.length/2;i++) peak=MAX(peak,((const int16_t *)wav.bytes)[i]);
                assert(peak > 500);
                NSLog(@"%@ %.3fs → %.2fs, peak %d", k ? @"Pokka" : @"NeuTTS", CACurrentMediaTime()-t,p.duration,peak);
                NSString *path = [NSString stringWithFormat:@"%@/%@-%@.wav",NSProcessInfo.processInfo.environment[@"VOCO_SAMPLES"],k ? @"Pokka" : @"NeuTTS",[text hasPrefix:@"I"] ? @"English" : [text substringToIndex:2]];
                assert([wav writeToFile:path atomically:YES]);
                t = CACurrentMediaTime();
            }
            if (!k) {
                for (NSString *voice in @[@"hao", @"wei"]) {
                    assert(voco_local_audio(NO,voice,@"早上好。").length > 44);
                    assert(voco_local_audio(NO,voice,@"Good morning.").length > 44);
                }
                verify_neu_cache();
            }
            voco_voice_unload();
        }
    }
}
