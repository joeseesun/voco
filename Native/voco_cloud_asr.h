// [INPUT]: 读取 Blood 选定的协议、地址、密钥、模型和本句 WAV。
// [OUTPUT]: 构造识别请求。按协议提取转写文本或可公开的错误提示。
// [POS]: 仅转换协议。voco_mac.m 持有会话并控制请求生命周期。
// [PROTOCOL]: Update this header on change, then check AGENTS.md
#import <Foundation/Foundation.h>

static NSData *voco_asr_multipart(NSData *wav, NSString *model, NSString *boundary) {
    NSMutableData *body = [NSMutableData data];
    if (model.length) {
        NSString *part = [NSString stringWithFormat:@"--%@\r\nContent-Disposition: form-data; name=\"model\"\r\n\r\n%@\r\n", boundary, model];
        [body appendData:[part dataUsingEncoding:NSUTF8StringEncoding]];
    }
    NSString *hdr = [NSString stringWithFormat:@"--%@\r\nContent-Disposition: form-data; name=\"file\"; filename=\"speech.wav\"\r\nContent-Type: audio/wav\r\n\r\n", boundary];
    [body appendData:[hdr dataUsingEncoding:NSUTF8StringEncoding]];
    [body appendData:wav];
    NSString *end = [NSString stringWithFormat:@"\r\n--%@--\r\n", boundary];
    [body appendData:[end dataUsingEncoding:NSUTF8StringEncoding]];
    return body;
}

static NSURLRequest *voco_asr_request(NSURL *url, NSString *proto, NSString *key, NSString *model, NSData *wav) {
    BOOL local = [url.host isEqualToString:@"127.0.0.1"] && [url.scheme isEqualToString:@"http"];
    if (!url.host.length || wav.length <= 44 || (!local && (![url.scheme isEqualToString:@"https"] || !key.length))) return nil;
    if ([key rangeOfCharacterFromSet:NSCharacterSet.whitespaceAndNewlineCharacterSet].location != NSNotFound) return nil;
    NSMutableURLRequest *req = [NSMutableURLRequest requestWithURL:url];
    req.HTTPMethod = @"POST";
    BOOL doubao = [proto isEqualToString:@"doubao"];
    if (!doubao && !local) {
        [req setValue:[@"Bearer " stringByAppendingString:key] forHTTPHeaderField:@"Authorization"];
    }
    if ([proto isEqualToString:@"openai"] || [proto isEqualToString:@"deepseek"]) {
        NSString *boundary = [@"voco" stringByAppendingString:NSUUID.UUID.UUIDString];
        [req setValue:[@"multipart/form-data; boundary=" stringByAppendingString:boundary] forHTTPHeaderField:@"Content-Type"];
        req.HTTPBody = voco_asr_multipart(wav, [proto isEqualToString:@"deepseek"] ? nil : model, boundary);
        return req;
    }
    if (local) return nil;
    [req setValue:@"application/json" forHTTPHeaderField:@"Content-Type"];
    NSString *audio = [wav base64EncodedStringWithOptions:0];
    NSDictionary *payload;
    if (doubao) {
        [req setValue:key forHTTPHeaderField:@"X-Api-Key"];
        [req setValue:@"volc.bigasr.auc_turbo" forHTTPHeaderField:@"X-Api-Resource-Id"];
        [req setValue:NSUUID.UUID.UUIDString forHTTPHeaderField:@"X-Api-Request-Id"];
        [req setValue:@"-1" forHTTPHeaderField:@"X-Api-Sequence"];
        payload = @{@"user": @{@"uid": @"voco"}, @"audio": @{@"data": audio},
                    @"request": @{@"model_name": model, @"enable_itn": @YES, @"enable_punc": @YES, @"show_utterances": @YES}};
    } else if ([proto isEqualToString:@"qwen-asr"]) {
        NSDictionary *part = @{@"type": @"input_audio", @"input_audio": @{@"data": [@"data:audio/wav;base64," stringByAppendingString:audio]}};
        payload = @{@"model": model, @"messages": @[@{@"role": @"user", @"content": @[part]}], @"stream": @NO};
    } else { return nil; }
    req.HTTPBody = [NSJSONSerialization dataWithJSONObject:payload options:0 error:nil];
    return req.HTTPBody ? req : nil;
}

static NSString *voco_asr_text(id text) {
    return [text isKindOfClass:NSString.class] ? [text stringByTrimmingCharactersInSet:NSCharacterSet.whitespaceAndNewlineCharacterSet] : @"";
}

static NSString *voco_asr_response(NSString *proto, NSHTTPURLResponse *response, NSData *data, NSString **error) {
    *error = nil;
    switch (response.statusCode) {
        case 200: break;
        case 401: case 403: *error = @"请检查识别密钥和服务权限"; return nil;
        case 402: *error = @"识别服务余额不足"; return nil;
        case 429: *error = @"识别请求过于频繁"; return nil;
        default: *error = @"无法连接识别服务"; return nil;
    }
    BOOL doubao = [proto isEqualToString:@"doubao"];
    if (doubao) {
        NSString *code = [response valueForHTTPHeaderField:@"X-Api-Status-Code"];
        if ([code isEqualToString:@"20000003"]) { *error = @"未检测到语音"; return nil; }
        if (code.length && ![code isEqualToString:@"20000000"]) {
            *error = @"请检查豆包语音密钥和极速版权限";
            return nil;
        }
    }
    id body = data.length ? [NSJSONSerialization JSONObjectWithData:data options:0 error:nil] : nil;
    if (![body isKindOfClass:NSDictionary.class]) { *error = @"无法解析识别结果"; return nil; }
    NSString *text = nil;
    if (doubao) {
        id result = body[@"result"];
        if ([result isKindOfClass:NSDictionary.class]) {
            text = voco_asr_text(result[@"text"]);
            if (!text.length && [result[@"utterances"] isKindOfClass:NSArray.class]) {
                NSMutableString *all = [NSMutableString string];
                for (id item in result[@"utterances"]) {
                    if ([item isKindOfClass:NSDictionary.class]) [all appendString:voco_asr_text(item[@"text"])];
                }
                text = all;
            }
        }
    } else if ([proto isEqualToString:@"qwen-asr"]) {
        id choices = body[@"choices"];
        id first = [choices isKindOfClass:NSArray.class] ? [choices firstObject] : nil;
        id message = [first isKindOfClass:NSDictionary.class] ? first[@"message"] : nil;
        if ([message isKindOfClass:NSDictionary.class]) text = voco_asr_text(message[@"content"]);
    } else {
        text = voco_asr_text(body[@"text"]);
    }
    if (text.length) return text;
    *error = @"未识别到文字";
    return nil;
}
