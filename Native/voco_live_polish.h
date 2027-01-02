// [INPUT]: 录音条提供连续识别稿。Blood 只为当前片段组装文本请求。
// [OUTPUT]: 相邻短片段共用上下文。稳定前文独立保留。拼接已润色前文、流式片段和新口述。取消或失败时保留原文。
// [POS]: 主队列独占本句预览。与终稿、粘贴、历史和音频相互隔离。
// [PROTOCOL]: Update this header on change, then check AGENTS.md
#pragma once

static BOOL vocoLivePolish;
static NSURLSessionConfiguration *voco_ephemeral_config(int32_t timeout);
static BOOL voco_valid_endpoint(NSURL *url);
static NSMutableURLRequest *voco_json_request(NSURL *url, NSString *headers, NSString *body, int32_t timeout);
@interface VocoNoRedirect : NSObject <NSURLSessionTaskDelegate>
@end

// ==== 只接收回答正文。忽略推理过程、工具参数和保活消息 ====
static NSString *voco_stream_content(NSDictionary *event) {
    if (![event isKindOfClass:NSDictionary.class]) return nil;
    id choices = event[@"choices"];
    id choice = [choices isKindOfClass:NSArray.class] ? [choices firstObject] : nil;
    id delta = [choice isKindOfClass:NSDictionary.class] ? choice[@"delta"] : event[@"delta"];
    if (![delta isKindOfClass:NSDictionary.class]) return nil;
    id value = choice ? delta[@"content"] : ([delta[@"type"] isEqual:@"text_delta"] ? delta[@"text"] : nil);
    return [value isKindOfClass:NSString.class] ? value : nil;
}

// ==== 前文按词对齐后才替换。模型改写词语时等整段收齐，避免尾部消失或重复 ====
static NSString *voco_join_partial(NSString *raw, NSString *part) {
    if (!part.length) return raw;
    NSCharacterSet *skip = [NSCharacterSet characterSetWithCharactersInString:@" \t\n\r，。！？、；：,.!?;:"];
    NSUInteger i=0;
    for (NSUInteger j=0; j<part.length; j++) {
        if ([skip characterIsMember:[part characterAtIndex:j]]) continue;
        while (i<raw.length && [skip characterIsMember:[raw characterAtIndex:i]]) i++;
        if (i==raw.length || [raw characterAtIndex:i++] != [part characterAtIndex:j]) return raw;
    }
    if (!i) return raw;
    if ([skip characterIsMember:[part characterAtIndex:part.length-1]]) {
        while (i<raw.length && [skip characterIsMember:[raw characterAtIndex:i]] &&
               [raw characterAtIndex:i]!=' ') i++;
    }
    return [part stringByAppendingString:[raw substringFromIndex:i]];
}

@interface VocoLivePolish : VocoNoRedirect <NSURLSessionDataDelegate>
@property(nonatomic,copy) void (^refresh)(void);
@property(nonatomic,copy) NSString *raw,*source,*edited,*pending,*part;
@property(nonatomic,copy) NSString *stableSource,*stableText;
@property(nonatomic,strong) NSMutableData *wire;
@property(nonatomic,strong) NSURLSession *connection;
@property(nonatomic) int32_t ticket;
@property(nonatomic) double changedAt, nextAt, startedAt, paintedAt;
@property(nonatomic) BOOL unavailable;
@end

@implementation VocoLivePolish
- (void)cancel {
    [self.connection invalidateAndCancel];
    self.connection = nil;
    self.wire = nil;
    self.pending = self.part = nil;
    self.ticket = 0;
}
- (void)fallback {
    [self cancel];
    self.unavailable = YES;
    if (self.refresh) self.refresh();
}
- (NSString *)display:(NSString *)text {
    if (![text isEqual:self.raw]) {
        self.changedAt = CACurrentMediaTime();
        self.raw = text;
        if (self.source.length && ![text hasPrefix:self.source]) {
            if (self.stableSource.length && ![text hasPrefix:self.stableSource]) {
                self.stableSource = self.stableText = nil;
            }
            self.source = self.stableSource;
            self.edited = self.stableText;
            [self cancel];
        }
        if (self.ticket && ![[text substringFromIndex:self.stableSource.length] hasPrefix:self.pending]) [self cancel];
    }
    // 同一段重排期间保留旧排版和新口述，避免先退回原文再逐字重画。
    if (!self.part.length || self.source.length>self.stableSource.length) {
        if (!self.edited.length) return text;
        return [self.edited stringByAppendingString:[text substringFromIndex:self.source.length]];
    }
    NSString *tail = [text substringFromIndex:self.stableSource.length+self.pending.length];
    NSString *live = voco_join_partial(self.pending,self.part);
    if ([self.pending hasPrefix:@" "] && ![live hasPrefix:@" "]) live = [@" " stringByAppendingString:live];
    return [NSString stringWithFormat:@"%@%@%@",self.stableText ?: @"",live ?: @"",tail];
}
- (void)tick:(double)now bundle:(NSString *)bid {
    if (self.ticket && now-self.startedAt > 9) [self fallback];
    if (self.unavailable || self.ticket || now<self.nextAt || self.raw.length<=self.source.length) return;
    NSString *tail = [self.raw substringFromIndex:self.source.length];
    if (tail.length<6 && (!self.source.length || tail.length<2 || now-self.changedAt<0.8)) return;
    // 保留短片段的上下文，下一次可一起判断是否成段、成列。长录音不反复回传全文。
    NSUInteger overlap = self.source.length-self.stableSource.length;
    if (overlap>=96 || tail.length+overlap>240) {
        self.stableSource = self.source;
        self.stableText = self.edited;
        overlap = 0;
    }
    // 停顿半秒后发送。连续说话时留出仍在变化的末尾，单次最多约 240 字。
    NSUInteger end = tail.length;
    if (now-self.changedAt<0.55) {
        if (end<24) return;
        end -= 6;
    }
    if (end<tail.length || end>240) {
        end = MIN(end,240u);
        NSRange split = [tail rangeOfCharacterFromSet:[NSCharacterSet characterSetWithCharactersInString:@"，。！？、；,!?; \n"]
            options:NSBackwardsSearch range:NSMakeRange(end/2,end-end/2)];
        if (split.location!=NSNotFound) {
            end = [tail characterAtIndex:split.location]==' ' ? split.location : NSMaxRange(split);
        } else {
            end = [tail rangeOfComposedCharacterSequenceAtIndex:end].location;
        }
        if (!end) return;
    }
    static int32_t serial;
    serial = serial==INT32_MAX ? 1 : serial+1;
    self.ticket = serial;
    self.pending = [self.raw substringWithRange:NSMakeRange(self.stableSource.length,overlap+end)];
    self.startedAt = now;
    self.nextAt = now+2.5;
    voco_push_event(VOCO_EV_LIVE_POLISH,self.pending.UTF8String,bid.UTF8String,self.ticket);
}
- (void)start:(int32_t)ticket url:(NSString *)url headers:(NSString *)headers body:(NSString *)body {
    if (!ticket || self.ticket!=ticket || self.connection) return;
    NSURL *endpoint = [NSURL URLWithString:url];
    if (!voco_valid_endpoint(endpoint)) { [self fallback]; return; }
    id json = [NSJSONSerialization JSONObjectWithData:[body dataUsingEncoding:NSUTF8StringEncoding]
        options:NSJSONReadingMutableContainers error:nil];
    if (![json isKindOfClass:NSMutableDictionary.class]) { [self fallback]; return; }
    json[@"stream"] = @YES;
    if ([endpoint.host.lowercaseString isEqual:@"api.deepseek.com"]) json[@"thinking"] = @{@"type":@"disabled"};
    NSMutableURLRequest *request = voco_json_request(endpoint,headers,body,7);
    request.HTTPBody = [NSJSONSerialization dataWithJSONObject:json options:0 error:nil];
    [request setValue:@"text/event-stream" forHTTPHeaderField:@"Accept"];
    self.wire = [NSMutableData data];
    self.part = @"";
    self.connection = [NSURLSession sessionWithConfiguration:voco_ephemeral_config(7)
        delegate:self delegateQueue:NSOperationQueue.mainQueue];
    [[self.connection dataTaskWithRequest:request] resume];
}
- (void)URLSession:(NSURLSession *)session dataTask:(NSURLSessionDataTask *)task
didReceiveResponse:(NSURLResponse *)response completionHandler:(void (^)(NSURLSessionResponseDisposition))reply {
    BOOL ok = session==self.connection && [response isKindOfClass:NSHTTPURLResponse.class] &&
        [(NSHTTPURLResponse *)response statusCode]==200;
    reply(ok ? NSURLSessionResponseAllow : NSURLSessionResponseCancel);
    if (!ok && session==self.connection) [self fallback];
}
- (void)complete {
    NSString *value = [self.part stringByTrimmingCharactersInSet:NSCharacterSet.whitespaceAndNewlineCharacterSet];
    if (!value.length || value.length>self.pending.length*2+8 || [value containsString:@"<think>"] ||
        [value containsString:@"<transcript>"]) {
        [self fallback];
        return;
    }
    NSCharacterSet *space = NSCharacterSet.whitespaceAndNewlineCharacterSet;
    NSString *gap = self.stableText.length && ([space characterIsMember:[self.pending characterAtIndex:0]] ||
        [space characterIsMember:[self.stableSource characterAtIndex:self.stableSource.length-1]]) ? @" " : @"";
    self.edited = [NSString stringWithFormat:@"%@%@%@",self.stableText ?: @"",gap,value];
    self.source = [self.raw substringToIndex:self.stableSource.length+self.pending.length];
    [self cancel];
    if (self.refresh) self.refresh();
}
- (void)URLSession:(NSURLSession *)session dataTask:(NSURLSessionDataTask *)task didReceiveData:(NSData *)data {
    if (session!=self.connection) return;
    if (data.length+self.wire.length>65536) { [self fallback]; return; }
    [self.wire appendData:data];
    // 网络分片能落在中文字符内部。先找完整行，再解码 UTF-8。
    NSUInteger offset = 0;
    const uint8_t *bytes = self.wire.bytes;
    for (NSUInteger i=0; i<self.wire.length; i++) {
        if (bytes[i]!='\n') continue;
        NSUInteger start = offset;
        offset = i+1;
        if (i-start<5 || memcmp(bytes+start,"data:",5)) continue;
        NSData *payload = [self.wire subdataWithRange:NSMakeRange(start+5,i-start-5)];
        NSString *line = [[[NSString alloc] initWithData:payload encoding:NSUTF8StringEncoding]
            stringByTrimmingCharactersInSet:NSCharacterSet.whitespaceAndNewlineCharacterSet];
        if ([line isEqual:@"[DONE]"]) { [self complete]; return; }
        id event = [NSJSONSerialization JSONObjectWithData:payload options:0 error:nil];
        if (![event isKindOfClass:NSDictionary.class] || event[@"error"]) { [self fallback]; return; }
        if ([event[@"type"] isEqual:@"message_stop"]) { [self complete]; return; }
        NSString *delta = voco_stream_content(event);
        if (delta.length) self.part = [self.part stringByAppendingString:delta];
        if (self.part.length>self.pending.length*2+8) { [self fallback]; return; }
    }
    if (offset) [self.wire replaceBytesInRange:NSMakeRange(0,offset) withBytes:NULL length:0];
    double now = CACurrentMediaTime();
    if (self.part.length && now-self.paintedAt>0.09 && self.refresh) {
        self.paintedAt = now;
        self.refresh();
    }
}
- (void)URLSession:(NSURLSession *)session task:(NSURLSessionTask *)task didCompleteWithError:(NSError *)error {
    if (session==self.connection) [self fallback];
}
@end
