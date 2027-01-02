// [INPUT]: 读取已校验的模型副本。用本地文件替代网络响应。
// [OUTPUT]: 模拟切麦，逐字节核对交接后的录音。分批输入样本，核对停录前的本机预览。验证断网、损坏、换源、取消、重启复用和识别选择。可传入中文 WAV。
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
            // ==== 按录音时间逐段喂入，验证停录前就有文字 ====
            AVAudioFormat *format = [[AVAudioFormat alloc] initWithCommonFormat:AVAudioPCMFormatInt16
                sampleRate:16000 channels:1 interleaved:NO];
            VocoCaptureBuffer *capture = [[VocoCaptureBuffer alloc] initWithInput:format speech:nil];
            AVAudioPCMBuffer *batch = [[AVAudioPCMBuffer alloc] initWithPCMFormat:format frameCapacity:1600];
            batch.frameLength = 1600;
            NSUInteger hits = 0, offset = 0;
            NSMutableString *prefix = [NSMutableString string];
            for (NSUInteger off=0; off+3200<=pcm.length; off+=3200) {
                memcpy(batch.int16ChannelData[0],(const char *)pcm.bytes+off,3200);
                if (off == 4*32000) {
                    // 模拟切麦。候选首包与已录入的最后一包重叠。
                    VocoCaptureBuffer *next = [[VocoCaptureBuffer alloc] initWithInput:format speech:nil];
                    [next consume:batch];
                    assert([next takeOver:capture]);
                    capture = next;
                }
                [capture consume:batch];
                if ((off+3200)%32000) continue;
                NSData *part = [capture previewFrom:offset];
                assert(part.length <= 6*32000);
                NSString *caption = voco_decode_pcm16_chunked(handle,part);
                if (caption.length && off+3200 < pcm.length) hits++;
                if (part.length==6*32000) {
                    offset+=part.length;
                    if (caption.length) [prefix appendString:caption];
                }
                if (off+3200==pcm.length/32000*32000 && part.length<6*32000 && caption.length)
                    [prefix appendString:caption];
            }
            assert(hits || pcm.length <= 32000);
            NSData *combined=[capture close];
            assert(combined.length == pcm.length/3200*3200);
            assert([combined isEqual:[pcm subdataWithRange:NSMakeRange(0,combined.length)]]);
            NSLog(@"分段预览 %@",prefix);
            NSLog(@"停录前收到 %lu 次非空预览",hits);
            NSString *text = voco_decode_pcm16_chunked(handle,combined);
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
