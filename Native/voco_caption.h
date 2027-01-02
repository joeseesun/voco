// [INPUT]: 主队列传入同一次录音的识别片段、时间范围与语音停顿。
// [OUTPUT]: 保留前句，替换当前句。识别器恢复全文时去掉已拼接的前缀。
// [POS]: 只供录音条预览。停录时释放。终稿仍由原识别流程选择。
// [PROTOCOL]: Update this header on change, then check AGENTS.md
#pragma once

// 不同轮次会重新补标点。只在比较前缀时忽略空白和句读。
static NSString *voco_caption_key(NSString *text) {
    NSCharacterSet *skip=[NSCharacterSet characterSetWithCharactersInString:@" \t\r\n，。？！、：；,.?!:;"];
    return [[text.lowercaseString componentsSeparatedByCharactersInSet:skip] componentsJoinedByString:@""];
}

@interface VocoCaptionStream : NSObject
@property(nonatomic,copy) NSString *prefix;
@property(nonatomic,copy) NSString *partial;
@property(nonatomic,copy) NSString *text;
@property(nonatomic) double endTime;
@property(nonatomic) BOOL resumed;
- (void)resumeAfter:(double)gap;
- (void)accept:(NSString *)incoming start:(double)start end:(double)end;
@end

@implementation VocoCaptionStream
- (void)resumeAfter:(double)gap {
    if (gap>=0.55 && self.partial.length) self.resumed=YES;
}
- (void)accept:(NSString *)incoming start:(double)start end:(double)end {
    if (!incoming.length) return;
    // 系统有时只回传新句，有时从头回传。首个字相同时先等下一个字。
    // 部分识别器在换句后把时间重新从零算起。倒退的时间不能证明同段。
    BOOL timed = end>start && self.endTime>0 && end>=self.endTime;
    BOOL separate = timed && start>=self.endTime;
    if (!separate && [incoming isEqual:self.partial]) {
        self.endTime=MAX(self.endTime,end);
        return;
    }
    if (separate) {
        self.prefix=self.text;
    } else if (self.prefix.length || (self.resumed && !timed)) {
        NSString *next=voco_caption_key(incoming);
        NSString *prior=voco_caption_key(self.partial);
        NSString *prefix=voco_caption_key(self.prefix);
        if (prefix.length && [next hasPrefix:prefix]) {
            self.prefix=nil;
        } else if (self.resumed && !timed && prior.length) {
            if ([prior hasPrefix:next]) return;
            if (![next hasPrefix:prior]) self.prefix=self.text;
        }
    }
    self.resumed=NO;
    self.endTime=end;
    self.partial=incoming;
    self.text=self.prefix.length ? [NSString stringWithFormat:@"%@\n%@",self.prefix,incoming] : incoming;
}
@end
