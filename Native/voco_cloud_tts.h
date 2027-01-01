// [INPUT]: 读取 Blood 确认的地址、引擎、音色和单句文本。
// [OUTPUT]: 构造各家鉴权与请求。把分片、十六进制、链接或二进制响应统一成音频。
// [POS]: 串行合成队列专用。临时会话不缓存正文，下载音频时不转发密钥。
// [PROTOCOL]: Update this header on change, then check AGENTS.md
#pragma once

static NSMutableURLRequest *voco_voice_request(NSDictionary *config,NSString *key,NSString *text) {
    NSString *engine = config[@"engine"], *model = config[@"model"], *voice = config[@"voice"];
    NSString *url = config[@"url"];
    if ([engine isEqual:@"elevenlabs"]) url = [url stringByAppendingFormat:@"/text-to-speech/%@",voice];
    if ([engine isEqual:@"mimo"] && ![url hasSuffix:@"/chat/completions"]) url = [url stringByAppendingString:@"/chat/completions"];
    NSURL *endpoint = [NSURL URLWithString:url];
    if (!endpoint.host.length || endpoint.user || endpoint.password) return nil;
    if (![endpoint.scheme isEqual:@"https"] && !([endpoint.scheme isEqual:@"http"] &&
         [@[@"localhost",@"127.0.0.1"] containsObject:endpoint.host.lowercaseString])) return nil;
    NSMutableURLRequest *req = [NSMutableURLRequest requestWithURL:endpoint];
    req.HTTPMethod = @"POST";
    [req setValue:@"application/json" forHTTPHeaderField:@"Content-Type"];
    NSDictionary *headers = @{@"doubao":@"X-Api-Key",@"elevenlabs":@"xi-api-key",@"mimo":@"api-key"};
    if (key.length) {
        NSString *header = headers[engine];
        [req setValue:header ? key : [@"Bearer " stringByAppendingString:key] forHTTPHeaderField:header ?: @"Authorization"];
    } else if (![engine isEqual:@"custom"]) return nil;
    NSDictionary *payload;
    if ([engine isEqual:@"doubao"]) {
        [req setValue:model forHTTPHeaderField:@"X-Api-Resource-Id"];
        [req setValue:NSUUID.UUID.UUIDString forHTTPHeaderField:@"X-Api-Request-Id"];
        payload = @{@"req_params":@{@"speaker":voice,@"text":text,@"audio_params":@{@"format":@"pcm",@"sample_rate":@24000}}};
    } else if ([engine isEqual:@"deepseek"]) {
        payload = @{@"voice_id":voice,@"text":text,@"format":@"wav",@"filter_markdown":@YES};
    } else if ([engine isEqual:@"qwen"]) {
        payload = @{@"model":model,@"input":@{@"voice":voice,@"text":text,@"language_type":@"Auto"}};
    } else if ([engine isEqual:@"mimo"]) {
        payload = @{@"model":model,@"messages":@[@{@"role":@"user",@"content":@"自然清晰地朗读。"},
            @{@"role":@"assistant",@"content":text}],@"audio":@{@"format":@"wav",@"voice":voice}};
    } else if ([engine isEqual:@"elevenlabs"]) {
        payload = @{@"model_id":model,@"text":text};
    } else if ([engine isEqual:@"minimax"]) {
        payload = @{@"model":model,@"text":text,@"stream":@NO,@"output_format":@"hex",
            @"voice_setting":@{@"voice_id":voice},@"audio_setting":@{@"format":@"mp3",@"sample_rate":@32000,@"bitrate":@128000,@"channel":@1}};
    } else {
        BOOL silicon = [engine isEqual:@"siliconflow"];
        if (silicon && ![voice containsString:@":"]) voice = [model stringByAppendingFormat:@":%@",voice];
        NSMutableDictionary *body = [@{@"model":model,@"voice":voice,@"input":text,@"response_format":@"mp3"} mutableCopy];
        if (silicon) body[@"sample_rate"] = @32000;
        payload = body;
    }
    req.HTTPBody = [NSJSONSerialization dataWithJSONObject:payload options:0 error:nil];
    return req;
}

static NSDictionary *voco_voice_json(NSData *data) {
    id obj = data ? [NSJSONSerialization JSONObjectWithData:data options:0 error:nil] : nil;
    return [obj isKindOfClass:NSDictionary.class] ? obj : @{};
}
static id voco_voice_field(id object,NSString *key) {
    return [object isKindOfClass:NSDictionary.class] ? object[key] : nil;
}
static NSData *voco_decode_voice(NSString *engine, NSData *data, NSURL **link) {
    if ([engine isEqual:@"doubao"]) {
        NSMutableData *pcm = [NSMutableData data];
        NSString *body = [[NSString alloc] initWithData:data encoding:NSUTF8StringEncoding];
        for (NSString *line in [body componentsSeparatedByCharactersInSet:NSCharacterSet.newlineCharacterSet]) {
            if (!line.length) continue;
            NSDictionary *obj = voco_voice_json([line dataUsingEncoding:NSUTF8StringEncoding]);
            if (![obj[@"code"] isEqual:@0] && ![obj[@"code"] isEqual:@20000000]) return nil;
            if ([obj[@"data"] isKindOfClass:NSString.class]) {
                NSData *part = [[NSData alloc] initWithBase64EncodedString:obj[@"data"] options:0];
                if (!part) return nil;
                [pcm appendData:part];
            }
        }
        return pcm.length && !(pcm.length%2) ? voco_wav_at_rate(pcm,24000) : nil;
    }
    if ([engine isEqual:@"qwen"] || [engine isEqual:@"mimo"]) {
        NSDictionary *root = voco_voice_json(data);
        id node = root[@"output"], choices = root[@"choices"];
        if ([choices isKindOfClass:NSArray.class]) node = voco_voice_field([choices firstObject],@"message");
        id audio = voco_voice_field(node,@"audio");
        id b64 = voco_voice_field(audio,@"data"), url = voco_voice_field(audio,@"url");
        if ([b64 isKindOfClass:NSString.class] && [b64 length]) return [[NSData alloc] initWithBase64EncodedString:b64 options:0];
        if ([engine isEqual:@"qwen"] && [url isKindOfClass:NSString.class] && [url hasPrefix:@"https://"]) *link = [NSURL URLWithString:url];
        return nil;
    }
    if ([engine isEqual:@"minimax"]) {
        NSDictionary *obj = voco_voice_json(data);
        id code = voco_voice_field(obj[@"base_resp"],@"status_code");
        if (code && ![code isEqual:@0]) return nil;
        NSString *hex = voco_voice_field(obj[@"data"],@"audio");
        if (![hex isKindOfClass:NSString.class] || !hex.length || hex.length%2) return nil;
        NSMutableData *bytes = [NSMutableData dataWithLength:hex.length/2];
        uint8_t *out = bytes.mutableBytes;
        for (NSUInteger i=0; i<hex.length; i++) {
            unichar c = [hex characterAtIndex:i];
            int v = (c>='0' && c<='9') ? c-'0' : ((c|32)>='a' && (c|32)<='f') ? (c|32)-'a'+10 : -1;
            if (v<0) return nil;
            out[i/2] |= v << (i%2 ? 0 : 4);
        }
        return bytes;
    }
    if ([engine isEqual:@"deepseek"] && data.length>=44 && !memcmp(data.bytes,"RIFF",4)) {
        NSMutableData *fixed = data.mutableCopy;
        uint8_t *b = fixed.mutableBytes;
        for (NSUInteger i=12;i+8<=fixed.length;) {
            uint32_t n;
            memcpy(&n,b+i+4,4);
            if (!memcmp(b+i,"data",4)) {
                if (!n || n>fixed.length-i-8) {
                    uint32_t size = (uint32_t)fixed.length-8, count = size-(uint32_t)i;
                    memcpy(b+4,&size,4); memcpy(b+i+4,&count,4);
                }
                return fixed;
            }
            i += 8ULL + n + (n&1);
        }
    }
    return data;
}

// ==== 禁止携带鉴权或正文重定向。临时音频地址发独立 GET ====
@interface VocoVoiceTransport : NSObject <NSURLSessionTaskDelegate>
@end
@implementation VocoVoiceTransport
- (void)URLSession:(NSURLSession *)session task:(NSURLSessionTask *)task willPerformHTTPRedirection:(NSHTTPURLResponse *)response
        newRequest:(NSURLRequest *)request completionHandler:(void (^)(NSURLRequest *))completion {
    completion(nil);
}
@end
static NSData *voco_cloud_audio(NSDictionary *config, NSString *key, NSString *text,VocoVoiceProgress active,NSString **error) {
    NSURLRequest *request = voco_voice_request(config,key,text);
    if (!request) { *error = @"请检查朗读地址与密钥"; return nil; }
    NSURLSession *session = [NSURLSession sessionWithConfiguration:voco_ephemeral_config(45) delegate:[VocoVoiceTransport new] delegateQueue:nil];
    NSData *audio = nil;
    for (int i=0;i<2 && active(nil);i++) {
        dispatch_semaphore_t done = dispatch_semaphore_create(0);
        __block NSData *response;
        __block NSInteger status;
        NSURLSessionDataTask *task = [session dataTaskWithRequest:request completionHandler:^(NSData *bytes,NSURLResponse *r,NSError *err) {
            status = [(NSHTTPURLResponse *)r statusCode];
            if (!err && status==200) response=bytes;
            dispatch_semaphore_signal(done);
        }];
        [task resume];
        while (dispatch_semaphore_wait(done,dispatch_time(DISPATCH_TIME_NOW,100*NSEC_PER_MSEC))) {
            if (!active(nil)) [task cancel];
        }
        if (!response.length) {
            *error = status ? [NSString stringWithFormat:@"朗读失败 · HTTP %ld",(long)status] : @"连接朗读服务失败";
            break;
        }
        NSURL *link = nil;
        audio = i ? response : voco_decode_voice(config[@"engine"],response,&link);
        if (!link) break;
        request = [NSURLRequest requestWithURL:link];
    }
    [session finishTasksAndInvalidate];
    return audio;
}
