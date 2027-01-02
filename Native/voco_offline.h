// [INPUT]: 读取独立验签的 NeuTTS 插件。读取签名库与清单。复用本机缓存。NeuTTS 优先从 GitHub 下载。
// [OUTPUT]: 合成 24 kHz WAV。串行队列独占模型，播放取消后丢弃迟到结果。
// [POS]: 播放器按句调用。下载只请求模型文件，不携带朗读文本。
// [PROTOCOL]: Update this header on change, then check AGENTS.md
#pragma once
#import <dlfcn.h>
static NSString *voco_support_dir(void);
#import "voco_neutts.h"
static NSString *voco_sha256_file_hex(NSString *);
static NSURLSessionConfiguration *voco_ephemeral_config(int32_t);

static dispatch_queue_t voco_voice_queue(void) {
    static dispatch_queue_t queue;
    static dispatch_once_t once;
    dispatch_once(&once, ^{ queue = dispatch_queue_create("ai.qiaomu.voco.tts", DISPATCH_QUEUE_SERIAL); });
    return queue;
}

static NSString *voco_voice_resources(void) {
    return NSBundle.mainBundle.resourcePath;
}

// ==== Sip 与 Voco 各有独立目录。先验摘要再复制，避免运行库写回 Sip ====
static NSString *voco_voice_dir(BOOL pokka, BOOL sip) {
    NSString *base = sip ? [NSHomeDirectory() stringByAppendingPathComponent:@"Library/Application Support/ai.qiaomu.sip/media-core"] : voco_support_dir();
    return [base stringByAppendingPathComponent:pokka ? @"tts-models/pokka" : @"neutts-mini-1-554a5b36"];
}
// ==== 离线升级包沿用内置资源。标准包使用经校验的模型目录 ====
static NSString *voco_neu_assets(void) {
    return [voco_neu_plugin() stringByAppendingPathComponent:@"Contents/Resources"];
}
static NSString *voco_neu_resources(void) {
    NSString *root = [voco_neu_assets() stringByAppendingPathComponent:@"neutts"];
    if ([NSFileManager.defaultManager fileExistsAtPath:[root stringByAppendingPathComponent:@"neutts-data/zh_g2p.bin"]]) return root;
    return voco_voice_dir(NO,NO);
}
static NSArray *voco_neu_files(void) {
    return @[
        @{@"path":@"neutts-backbone-q8_0.gguf", @"sha256":@"03385d49ed39ff33cb560cb996b4d687c2bd504d9f9cc4bc1e829ee6deb7c119"},
        @{@"path":@"neutts-decoder-q8_0.gguf", @"sha256":@"3d08dd4dc9ba827b15aa14dc6e3f84bf5fee78d72f4e70ceb204090025bdc72d"}
    ];
}
static BOOL voco_voice_valid(NSString *dir, NSArray *files) {
    if (!files.count) return NO;
    for (NSDictionary *item in files)
        if (![voco_sha256_file_hex([dir stringByAppendingPathComponent:item[@"path"]]) isEqual:item[@"sha256"]]) return NO;
    return YES;
}

typedef BOOL (^VocoVoiceProgress)(NSString *);
static BOOL voco_voice_download(NSString *url, NSString *dest, VocoVoiceProgress progress) {
    NSURLSessionConfiguration *cfg = voco_ephemeral_config(45);
    cfg.timeoutIntervalForResource = 900;
    NSURLSession *session = [NSURLSession sessionWithConfiguration:cfg];
    dispatch_semaphore_t done = dispatch_semaphore_create(0);
    __block BOOL ok = NO;
    NSURLSessionDownloadTask *job = [session downloadTaskWithURL:[NSURL URLWithString:url]
        completionHandler:^(NSURL *tmp, NSURLResponse *r, NSError *err) {
            if (!err && [(NSHTTPURLResponse *)r statusCode] == 200 && tmp)
                ok = [NSFileManager.defaultManager moveItemAtURL:tmp toURL:[NSURL fileURLWithPath:dest] error:nil];
            dispatch_semaphore_signal(done);
        }];
    [job resume];
    while (dispatch_semaphore_wait(done,dispatch_time(DISPATCH_TIME_NOW,250*NSEC_PER_MSEC))) {
        NSString *note = [NSString stringWithFormat:@"下载 %.0f MB",job.countOfBytesReceived/1e6];
        if (!progress(note)) [job cancel];
    }
    [session finishTasksAndInvalidate];
    return ok;
}

// ==== 两个来源必须提供同一文件。取消时停止换源，校验失败先清理临时文件 ====
static NSArray<NSString *> *voco_neu_urls(void) {
    return @[
        @"https://github.com/joeseesun/sip-models/releases/download/neutts-2.0.1/NeuTTS-Mini-1.sipvoice",
        @"https://sip.qiaomu.ai/models/neutts/2.0.1/NeuTTS-Mini-1.sipvoice"
    ];
}

typedef BOOL (*VocoVoiceFetch)(NSString *, NSString *, VocoVoiceProgress);
static BOOL voco_voice_verified_download(NSArray<NSString *> *urls, NSString *dest, NSString *hash,
                                         VocoVoiceProgress progress, VocoVoiceFetch fetch) {
    for (NSString *url in urls) {
        if (!progress(@"下载模型")) return NO;
        if (fetch(url,dest,progress) && [voco_sha256_file_hex(dest) isEqual:hash]) return YES;
        [NSFileManager.defaultManager removeItemAtPath:dest error:nil];
    }
    return NO;
}

static BOOL voco_prepare_voice_at(BOOL pokka, NSString *dir, NSString *source, VocoVoiceProgress progress) {
    NSFileManager *fm = NSFileManager.defaultManager;
    NSString *name = pokka ? @"pokka.json" : @"neutts.json";
    NSString *assets = pokka ? voco_voice_resources() : voco_neu_assets();
    if (!assets) return NO;
    NSData *data = [NSData dataWithContentsOfFile:[assets stringByAppendingPathComponent:name]];
    NSDictionary *manifest = data ? [NSJSONSerialization JSONObjectWithData:data options:0 error:nil] : nil;
    NSArray *files = manifest[@"files"];
    if (!files) return NO;
    if (!pokka) files = [voco_neu_files() arrayByAddingObjectsFromArray:files];
    if (!files.count || !progress(@"校验模型")) return NO;
    if (voco_voice_valid(dir,files)) return YES;
    if (![fm createDirectoryAtPath:dir withIntermediateDirectories:YES attributes:nil error:nil]) return NO;
    NSString *stage = [dir stringByAppendingPathComponent:NSUUID.UUID.UUIDString];
    if (![fm createDirectoryAtPath:stage withIntermediateDirectories:NO attributes:nil error:nil]) return NO;
    @try {
        for (NSDictionary *item in files) {
            NSString *path = item[@"path"], *hash = item[@"sha256"];
            NSString *dest = [dir stringByAppendingPathComponent:path];
            if ([voco_sha256_file_hex(dest) isEqual:hash]) continue;
            if (!progress(@"准备模型")) return NO;
            NSString *cached = [source stringByAppendingPathComponent:path];
            NSString *tmp = [stage stringByAppendingPathComponent:path];
            if (![fm createDirectoryAtPath:tmp.stringByDeletingLastPathComponent withIntermediateDirectories:YES attributes:nil error:nil]) return NO;
            // 整包已解压时直接校验，避免重复下载或覆盖同名词表。
            BOOL staged = [fm fileExistsAtPath:tmp];
            if (!staged && [voco_sha256_file_hex(cached) isEqual:hash]) {
                if (![fm copyItemAtPath:cached toPath:tmp error:nil]) return NO;
            } else if (!staged && pokka) {
                NSString *suffix = [NSString stringWithFormat:@"%@/resolve/%@/%@",manifest[@"repo"],manifest[@"revision"],path];
                NSArray *urls = @[[@"https://huggingface.co/" stringByAppendingString:suffix],
                                  [@"https://hf-mirror.com/" stringByAppendingString:suffix]];
                if (!voco_voice_verified_download(urls,tmp,hash,progress,voco_voice_download)) return NO;
            } else if (!staged) {
                NSString *zip = [stage stringByAppendingPathComponent:@"model.zip"];
                NSString *digest = @"554a5b363beb5c7937691e5645939b93d84c1a37a0e50a91a8d0cbe3e8db802c";
                if (!voco_voice_verified_download(voco_neu_urls(),zip,digest,progress,voco_voice_download)) return NO;
                NSTask *task = [NSTask new];
                task.executableURL = [NSURL fileURLWithPath:@"/usr/bin/unzip"];
                task.arguments = @[@"-oq",zip,@"*.gguf",@"model/*",@"neutts-data/*",@"voices/*",@"-d",stage];
                if (![task launchAndReturnError:nil]) return NO;
                [task waitUntilExit];
                if (task.terminationStatus) return NO;
                [fm moveItemAtPath:[stage stringByAppendingPathComponent:@"model"] toPath:[dir stringByAppendingPathComponent:@"model"] error:nil];
            }
            if (![voco_sha256_file_hex(tmp) isEqual:hash] || !progress(@"加载模型")) return NO;
            if (![fm createDirectoryAtPath:dest.stringByDeletingLastPathComponent withIntermediateDirectories:YES attributes:nil error:nil]) return NO;
            if (rename(tmp.fileSystemRepresentation,dest.fileSystemRepresentation)) return NO;
        }
        return YES;
    } @finally { [fm removeItemAtPath:stage error:nil]; }
}

// ==== 仅绑定已验签的 NeuTTS 2.0.1 与 Pokka CPU ABI ====
typedef struct { int threads; const char *data; int neural, telemetry, reserved[4]; } VocoNeuOptions;
typedef struct {
    const char *(*version)(void);
    VocoNeuOptions (*options_default)(void);
    int (*model_open)(const char *,const char *,const VocoNeuOptions *,void **);
    void (*model_close)(void *);
    int (*voice_open)(void *,const char *,const char *,const char *,void **);
    void (*voice_close)(void *);
    int (*synthesize)(void *,void *,const char *,const char *,uint64_t,void **);
    const float *(*audio_samples)(void *,size_t *);
    int (*audio_cut_short)(void *);
    void (*audio_free)(void *);
} VocoNeuAPI;
static VocoNeuAPI neu;
static void *neuModel;
static size_t (*pokkaPCM)(const char *,const char *,bool,bool,int16_t *,size_t);
static void (*pokkaRelease)(void);
static BOOL pokkaReady;
static void voco_voice_unload(void) {
    if (neuModel) neu.model_close(neuModel);
    if (pokkaReady) pokkaRelease();
    neuModel = NULL;
    pokkaReady = NO;
}
static BOOL voco_voice_load(BOOL pokka, VocoVoiceProgress progress) {
    if (pokka ? pokkaReady : neuModel != NULL) return YES;
    voco_voice_unload();
    if (!voco_prepare_voice_at(pokka,voco_voice_dir(pokka,NO),voco_voice_dir(pokka,YES),progress) || !progress(@"加载模型")) return NO;
    NSString *frameworks = [voco_voice_resources().stringByDeletingLastPathComponent stringByAppendingPathComponent:@"Frameworks"];
    static void *libs[2];
    NSString *path = pokka ? [frameworks stringByAppendingPathComponent:@"libvoco_pokka.dylib"] :
        [voco_neu_plugin() stringByAppendingPathComponent:@"Contents/MacOS/libneutts.dylib"];
    if (!path) return NO;
    if (!libs[pokka]) libs[pokka] = dlopen(path.fileSystemRepresentation,RTLD_NOW|RTLD_LOCAL);
    void *lib = libs[pokka];
    if (!lib) return NO;
    if (pokka) {
        pokkaPCM = dlsym(lib,"voco_pokka_pcm");
        pokkaRelease = dlsym(lib,"voco_pokka_release");
        pokkaReady = pokkaPCM && pokkaRelease;
        return pokkaReady;
    }
#define VOCO_NEU(name) if (!(neu.name = dlsym(lib,"neutts_" #name))) return NO
    VOCO_NEU(version); VOCO_NEU(options_default); VOCO_NEU(model_open); VOCO_NEU(model_close);
    VOCO_NEU(voice_open); VOCO_NEU(voice_close); VOCO_NEU(synthesize);
    VOCO_NEU(audio_samples); VOCO_NEU(audio_cut_short); VOCO_NEU(audio_free);
#undef VOCO_NEU
    if (strcmp(neu.version(),"2.0.1")) return NO;
    NSString *dir = voco_voice_dir(NO,NO);
    NSString *data = [voco_neu_resources() stringByAppendingPathComponent:@"neutts-data"];
    VocoNeuOptions opts = neu.options_default();
    opts.threads = 2; opts.neural = 2; opts.telemetry = 0;
    opts.data = data.fileSystemRepresentation;
    return !neu.model_open([dir stringByAppendingPathComponent:voco_neu_files()[0][@"path"]].fileSystemRepresentation,
                           [dir stringByAppendingPathComponent:voco_neu_files()[1][@"path"]].fileSystemRepresentation,&opts,&neuModel) && neuModel;
}

static NSData *voco_local_audio(BOOL pokka, NSString *voice, NSString *text) {
    BOOL en = [text rangeOfString:@"[一-鿿㐀-䶿]" options:NSRegularExpressionSearch].location == NSNotFound &&
              [text rangeOfString:@"[A-Za-z]" options:NSRegularExpressionSearch].location != NSNotFound;
    size_t n = 0;
    NSMutableData *pcm = [NSMutableData data];
    if (pokka) {
        NSString *dir = [voco_voice_dir(YES,NO) stringByAppendingPathComponent:@"pokka-mini-web"];
        pcm.length = 2*24000*60;
        n = pokkaPCM(dir.fileSystemRepresentation,text.UTF8String,en,[voice isEqual:@"en-us-m"],pcm.mutableBytes,pcm.length/2);
        if (!n) return nil;
        pcm.length = n*2;
    } else {
        NSString *name = en ? ([voice isEqual:@"mei"] ? @"amelia" : @"oscar") : voice;
        NSString *dir = [voco_neu_resources() stringByAppendingPathComponent:@"voices"];
        NSData *json = [NSData dataWithContentsOfFile:[dir stringByAppendingPathComponent:@"voices.json"]];
        NSDictionary *stock = json ? [NSJSONSerialization JSONObjectWithData:json options:0 error:nil] : nil;
        if (!stock[name]) return nil;
        NSString *file = [dir stringByAppendingPathComponent:[name stringByAppendingPathExtension:@"mtv"]];
        void *speaker = NULL, *audio = NULL;
        const char *lang = en ? "en" : "zh";
        if (neu.voice_open(neuModel,file.fileSystemRepresentation,[stock[name][@"transcript"] UTF8String],lang,&speaker) || !speaker) return nil;
        int status = neu.synthesize(neuModel,speaker,text.UTF8String,lang,42,&audio);
        neu.voice_close(speaker);
        if (!audio) return nil;
        const float *raw = neu.audio_samples(audio,&n);
        if (!status && raw && n && n<=720000 && !neu.audio_cut_short(audio)) {
            pcm.length = 2*n;
            int16_t *samples = pcm.mutableBytes;
            for (size_t i=0;i<n;i++) samples[i] = (int16_t)(fmaxf(-1,fminf(1,raw[i]))*32767);
        }
        neu.audio_free(audio);
    }
    return pcm.length ? voco_wav_at_rate(pcm,24000) : nil;
}
