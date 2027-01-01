// [INPUT]: 读取测试应用的运行库和校验后的模型。
// [OUTPUT]: 验证包内引擎的中英文合成、采样率、非静音音频及卸载。
// [POS]: 使用本机权重和合成文本，不播放声音。
// [PROTOCOL]: Update this header on change, then check AGENTS.md
#import "../Native/voco_mac.m"
#import "../Native/voco_shelf.m"
#import "../Native/voco_annotations.m"
#include <assert.h>
uint64_t blood_ui_post_event(uint64_t host,uint64_t kind,uint64_t mods,int64_t a,int64_t b) { return 0; }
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
            voco_voice_unload();
        }
    }
}
