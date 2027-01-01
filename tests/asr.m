// [INPUT]: 使用合成 WAV、虚构凭据和本地构造的 HTTP 响应。
// [OUTPUT]: 检查四种协议的认证、请求体、文本提取和错误分流。
// [POS]: 由 shelf.m 引入。不联网，不读取设备录音和凭据库。
// [PROTOCOL]: Update this header on change, then check AGENTS.md

static NSHTTPURLResponse *asrResponse(NSInteger status, NSString *code) {
    return [[NSHTTPURLResponse alloc] initWithURL:[NSURL URLWithString:@"https://example.invalid"]
                                     statusCode:status HTTPVersion:@"HTTP/1.1"
                                   headerFields:code ? @{@"x-api-status-code":code} : @{}];
}

static NSData *asrData(NSDictionary *json) {
    return [NSJSONSerialization dataWithJSONObject:json options:0 error:nil];
}

static void testAsrProtocols(void) {
    NSURL *url = [NSURL URLWithString:@"https://example.invalid"];
    NSURL *local = [NSURL URLWithString:@"http://127.0.0.1:8765/v1/audio/transcriptions"];
    NSData *wav = voco_make_wav([NSMutableData dataWithLength:32000]);
    NSString *audio = [wav base64EncodedStringWithOptions:0];
    assert(!voco_asr_request(url, @"doubao", @"", @"bigmodel", wav));
    assert(!voco_asr_request(url, @"openai", @"a\nb", @"model", wav));
    NSURLRequest *req = voco_asr_request(url, @"doubao", @"fake-key", @"bigmodel", wav);
    assert([req.HTTPMethod isEqual:@"POST"]);
    assert(![req valueForHTTPHeaderField:@"Authorization"] && ![req valueForHTTPHeaderField:@"X-Api-App-Key"]);
    assert([[req valueForHTTPHeaderField:@"X-Api-Key"] isEqual:@"fake-key"]);
    assert([[req valueForHTTPHeaderField:@"X-Api-Resource-Id"] isEqual:@"volc.bigasr.auc_turbo"]);
    assert([[req valueForHTTPHeaderField:@"X-Api-Sequence"] isEqual:@"-1"]);
    assert([[NSUUID alloc] initWithUUIDString:[req valueForHTTPHeaderField:@"X-Api-Request-Id"]]);
    NSDictionary *json = [NSJSONSerialization JSONObjectWithData:req.HTTPBody options:0 error:nil];
    assert([json[@"audio"][@"data"] isEqual:audio] && [json[@"request"][@"model_name"] isEqual:@"bigmodel"]);
    NSString *error = nil;
    NSHTTPURLResponse *ok = asrResponse(200, @"20000000");
    NSData *data = asrData(@{@"result":@{@"text":@" 这是测试。 "}});
    assert([voco_asr_response(@"doubao",ok,data,&error) isEqual:@"这是测试。"] && !error);
    assert(!voco_asr_response(@"doubao",asrResponse(200,@"20000003"),data,&error) && [error isEqual:@"未检测到语音"]);
    assert(!voco_asr_response(@"doubao",asrResponse(200,@"45000000"),data,&error) && error);
    data = asrData(@{@"result":@{@"utterances":@[@{@"text":@"一"},@{@"text":@"二"}]}});
    assert([voco_asr_response(@"doubao",ok,data,&error) isEqual:@"一二"]);
    assert(!voco_asr_response(@"doubao",ok,asrData(@{@"result":NSNull.null}),&error) && error);

    req = voco_asr_request(url, @"qwen-asr", @"fake-key", @"qwen3-asr-flash", wav);
    assert([[req valueForHTTPHeaderField:@"Authorization"] isEqual:@"Bearer fake-key"]);
    json = [NSJSONSerialization JSONObjectWithData:req.HTTPBody options:0 error:nil];
    NSString *uri = json[@"messages"][0][@"content"][0][@"input_audio"][@"data"];
    assert([uri isEqual:[@"data:audio/wav;base64," stringByAppendingString:audio]]);
    assert([json[@"model"] isEqual:@"qwen3-asr-flash"] && [json[@"stream"] isEqual:@NO]);
    data = asrData(@{@"choices":@[@{@"message":@{@"content":@"  测试语音 "}}]});
    assert([voco_asr_response(@"qwen-asr",ok,data,&error) isEqual:@"测试语音"]);

    for (NSString *proto in @[@"deepseek", @"openai"]) {
        req = voco_asr_request(url, proto, @"fake-key", @"model-id", wav);
        assert([[req valueForHTTPHeaderField:@"Authorization"] isEqual:@"Bearer fake-key"]);
        assert([[req valueForHTTPHeaderField:@"Content-Type"] hasPrefix:@"multipart/form-data; boundary="]);
        NSString *body = [[NSString alloc] initWithData:req.HTTPBody encoding:NSISOLatin1StringEncoding];
        assert([body containsString:@"name=\"file\"; filename=\"speech.wav\""]);
        assert([body containsString:@"name=\"model\""] == [proto isEqual:@"openai"]);
        assert([body containsString:@"model-id"] == [proto isEqual:@"openai"]);
        assert([req.HTTPBody rangeOfData:wav options:0 range:NSMakeRange(0,req.HTTPBody.length)].location != NSNotFound);
        data = asrData(@{@"text":@" 测试转写 "});
        assert([voco_asr_response(proto,ok,data,&error) isEqual:@"测试转写"]);
        assert(!voco_asr_response(proto,asrResponse(401,nil),data,&error) && error);
        assert(!voco_asr_response(proto,ok,wav,&error) && error);
    }
    req = voco_asr_request(local, @"openai", @"", @"local", wav);
    assert(req && ![req valueForHTTPHeaderField:@"Authorization"]);
    assert(!voco_asr_request(url, @"openai", @"", @"local", wav));
    puts("ASR protocol fixtures passed");
}
