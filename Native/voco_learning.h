// [INPUT]: 接收已交付的听写、同一输入框的局部文本或标注保存前后的文字。
// [OUTPUT]: 预先确定查找选项。按 UTF-8 位置提交歧义词。按原文顺序收集候选，语境结论仅用于匹配的片段。同一输入框内短暂等待粘贴完成。组字后只复核新变化。只把可靠的错词与正词发送给 Blood。忽略中英文间空格和句末标点。暂停学习时仍应用手动词。
// [POS]: 原生层判断改词范围。Blood 保存词对并控制启用和忘记。
// [PROTOCOL]: Update this header on change, then check AGENTS.md
#pragma once

#define VOCO_TERM_EVENT voco_push_event
#import "voco_context.h"

static BOOL g_auto_learn;
// 加载词典时确定查找选项。逐帧匹配不再读取 JSON 字段。
@interface VocoTermRule : NSObject {
@public
    NSString *wrong, *right;
    NSStringCompareOptions options;
    BOOL judge;
}
@end
@implementation VocoTermRule
@end
static NSArray<VocoTermRule *> *g_learned;
static NSUInteger g_probe_id;

static BOOL voco_latin(unichar c) {
    return (c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z');
}
static BOOL voco_han(unichar c) {
    return c >= 0x4e00 && c <= 0x9fff;
}
static BOOL voco_letters(NSString *s, BOOL chinese) {
    if (!s.length) return NO;
    for (NSUInteger i=0;i<s.length;i++) {
        unichar c = [s characterAtIndex:i];
        if (!(chinese ? voco_han(c) : voco_latin(c))) return NO;
    }
    return YES;
}
static BOOL voco_joined_identifier(NSString *s, NSUInteger i) {
    if (i>=s.length) return NO;
    unichar c = [s characterAtIndex:i];
    return voco_latin(c) || (c>='0' && c<='9') || c=='_' || c=='/' || c=='@' || c=='-' || c=='#';
}

static BOOL voco_plausible_term(NSString *s) {
    if (s.length<2 || s.length>20) return NO;
    if (voco_letters(s,NO)) {
        NSArray *common = @[@"no",@"not",@"yes",@"true",@"false",@"never",@"don't",@"can",@"cannot",@"will",@"won't",@"and",@"the",@"you",@"are",@"for",@"from",@"to",@"on",@"off",@"do",@"go",@"is",@"in",@"of"];
        return ![common containsObject:s.lowercaseString];
    }
    if (s.length>6 || !voco_letters(s,YES)) return NO;
    NSCharacterSet *blocked = [NSCharacterSet characterSetWithCharactersInString:@"不别没无否要能有应该的是了把在给和或但我你他她它们这那请让去来很先再就才也都该和吗啊嗯吧年月日周点号元零一二三四五六七八九十百千万亿"];
    return [s rangeOfCharacterFromSet:blocked].location==NSNotFound;
}

static BOOL voco_similar_spelling(NSString *a, NSString *b) {
    a = a.lowercaseString;
    b = b.lowercaseString;
    if ([a isEqual:b]) return YES;
    if (MIN(a.length,b.length)<3) return NO;
    NSUInteger prev[21], row[21];
    for (NSUInteger j=0;j<=b.length;j++) prev[j]=j;
    for (NSUInteger i=1;i<=a.length;i++) {
        row[0]=i;
        for (NSUInteger j=1;j<=b.length;j++) {
            NSUInteger delta = [a characterAtIndex:i-1]!=[b characterAtIndex:j-1];
            row[j]=MIN(MIN(row[j-1],prev[j])+1,prev[j-1]+delta);
        }
        memcpy(prev,row,(b.length+1)*sizeof(*prev));
    }
    return prev[b.length] <= (MIN(a.length,b.length)>=6 ? 2 : 1);
}
static NSString *voco_pinyin(NSString *s) {
    NSString *latin = [s stringByApplyingTransform:NSStringTransformMandarinToLatin reverse:NO];
    return [latin stringByApplyingTransform:NSStringTransformStripDiacritics reverse:NO];
}

// 只忽略中英文交界处的空格和句末标点。保留英文词界、路径和数字。
static NSString *voco_term_context(NSString *s) {
    static NSRegularExpression *space;
    static NSCharacterSet *suffix;
    static dispatch_once_t once;
    dispatch_once(&once, ^{
        space = [NSRegularExpression regularExpressionWithPattern:
            @"(?<=[一-鿿])[ 　]+(?=[A-Za-z])|(?<=[A-Za-z])[ 　]+(?=[一-鿿])"
            options:0 error:nil];
        suffix = [NSCharacterSet characterSetWithCharactersInString:@" 　。！？!?.,，；;"];
    });
    NSUInteger end = s.length;
    while (end && [suffix characterIsMember:[s characterAtIndex:end-1]]) end--;
    NSString *body = [[s substringToIndex:end] stringByTrimmingCharactersInSet:NSCharacterSet.whitespaceCharacterSet];
    return [space stringByReplacingMatchesInString:body options:0 range:NSMakeRange(0,body.length) withTemplate:@""];
}

// 逐 UTF-16 单元寻找公共两端。最终词对仅允许汉字和拉丁字母。
static NSArray<NSString *> *voco_correction(NSString *a, NSString *b) {
    if (!a.length || !b.length || a.length>2048 || b.length>2048 || [a isEqual:b]) return nil;
    a = voco_term_context(a);
    b = voco_term_context(b);
    if (!a.length || !b.length || [a isEqual:b]) return nil;
    NSUInteger start=0, x=a.length, y=b.length;
    while (start<MIN(x,y) && [a characterAtIndex:start]==[b characterAtIndex:start]) start++;
    while (x>start && y>start && [a characterAtIndex:x-1]==[b characterAtIndex:y-1]) { x--; y--; }
    // 末尾继续打字和删去尾巴不属于纠错。允许补齐英文词尾的双写字母。
    if (start==MIN(a.length,b.length) &&
        !(start && start==a.length && b.length==start+1 && voco_latin([b characterAtIndex:start])
          && [b characterAtIndex:start]==[a characterAtIndex:start-1])) return nil;
    BOOL english = (x>start && voco_latin([a characterAtIndex:start])) ||
                   (y>start && voco_latin([b characterAtIndex:start]));
    if (english) {
        // 保留整个英文词。例如 Voco 改成 VoCo 时只差一个字母。
        while (start && voco_latin([a characterAtIndex:start-1])) start--;
        while (x<a.length && voco_latin([a characterAtIndex:x])) { x++; y++; }
    } else if (x-start==1 && y-start==1) {
        // 同音单字不能成为全局替换，用相邻字组成短词。
        BOOL startsWord = start && [@"开用叫找看搜说选写读" containsString:[a substringWithRange:NSMakeRange(start-1,1)]];
        if (!startsWord && start && voco_plausible_term([a substringWithRange:NSMakeRange(start-1,2)])) start--;
        else if (x<a.length) { x++; y++; }
    }
    if (start==x || start==y) return nil;
    NSString *old = [a substringWithRange:NSMakeRange(start,x-start)];
    NSString *word = [b substringWithRange:NSMakeRange(start,y-start)];
    if (!voco_plausible_term(old) || !voco_plausible_term(word)) return nil;
    if (voco_joined_identifier(a,start-1) || voco_joined_identifier(a,x)) return nil;
    BOOL oldHan = voco_letters(old,YES), newHan = voco_letters(word,YES);
    if (oldHan && newHan) {
        if (old.length!=word.length || ![voco_pinyin(old) isEqual:voco_pinyin(word)]) return nil;
    } else if (!oldHan && !newHan) {
        if (!voco_similar_spelling(old,word)) return nil;
    } else {
        // 跨语种允许小写英文专名。跳过拼音组字中间态。
        NSString *latin = oldHan ? word : old;
        NSString *han = oldHan ? old : word;
        if (han.length>5 || latin.length>16) return nil;
        if ([latin isEqual:latin.lowercaseString]) {
            NSString *spelling = [voco_pinyin(han) stringByReplacingOccurrencesOfString:@" " withString:@""];
            if (latin.length<3 || [latin isEqual:spelling]) return nil;
        }
        if (latin.length==2 && ![latin isEqual:latin.uppercaseString]) return nil;
        if ([han rangeOfString:@"今天|明天|后天|现在|刚才|删除|取消|打开|关闭|发送|确认|修改|保存|测试|发布|密码|密钥|账号" options:NSRegularExpressionSearch].location!=NSNotFound) return nil;
    }
    return @[old,word];
}

static void voco_learn_edit(NSString *before, NSString *after) {
    if (!g_auto_learn) return;
    NSArray *pair = voco_correction(before,after);
    if (pair) voco_push_event(VOCO_EV_LEARN,[pair[0] UTF8String],[pair[1] UTF8String],0);
}

static void voco_set_learning(BOOL enabled, const char *json) {
    if (!enabled) g_probe_id++;
    voco_context_clear();
    g_auto_learn = enabled;
    g_learned = nil;
    if (!json || !*json) return;
    id doc = [NSJSONSerialization JSONObjectWithData:[@(json) dataUsingEncoding:NSUTF8StringEncoding] options:0 error:nil];
    if (![doc isKindOfClass:NSDictionary.class] || ![doc[@"entries"] isKindOfClass:NSArray.class]) return;
    NSMutableArray *rules = [NSMutableArray array];
    for (id pair in doc[@"entries"]) {
        if (![pair isKindOfClass:NSDictionary.class]) continue;
        NSString *old = pair[@"wrong"], *word = pair[@"right"];
        if (![old isKindOfClass:NSString.class] || ![word isKindOfClass:NSString.class]) continue;
        if ([pair[@"manual"] isEqual:@YES]) {
            if (!old.length || old.length>96 || !word.length || word.length>96) continue;
        } else if (!enabled || !voco_plausible_term(old) || !voco_plausible_term(word)) continue;
        VocoTermRule *rule=[VocoTermRule new];
        rule->wrong=old;
        rule->right=word;
        rule->judge=[pair[@"judge"] boolValue];
        rule->options=rule->judge ? (NSLiteralSearch|NSCaseInsensitiveSearch) : NSLiteralSearch;
        [rules addObject:rule];
    }
    g_learned = rules;
}

static NSString *voco_match_terms(NSString *text, int phase, NSString *app) {
    if (!g_learned.count || !text.length) return text;
    // 只匹配原稿。新写入的词不参与下一条规则，避免连环替换。
    NSMutableString *result = [NSMutableString string];
    VocoTermScan scan;
    const char *raw=text.UTF8String;
    if (!raw) return text;
    voco_scan_start(&scan,phase,raw);
    NSUInteger start=0;
    while (start<text.length) {
        NSRange best = NSMakeRange(NSNotFound,0);
        VocoTermRule *winner = nil;
        for (VocoTermRule *pair in g_learned) {
            NSString *old = pair->wrong;
            NSStringCompareOptions flags = pair->options;
            NSUInteger cursor = start;
            while (cursor<text.length && cursor<=best.location) {
                NSRange r = [text rangeOfString:old options:flags range:NSMakeRange(cursor,text.length-cursor)];
                if (r.location==NSNotFound || r.location>best.location) break;
                cursor = NSMaxRange(r);
                if (voco_latin([old characterAtIndex:0]) &&
                    (voco_joined_identifier(text,r.location-1) || voco_joined_identifier(text,cursor) ||
                    (r.location && [text characterAtIndex:r.location-1]=='.') ||
                    (cursor+1<text.length && [text characterAtIndex:cursor]=='.' && voco_latin([text characterAtIndex:cursor+1])))) continue;
                if (r.location<best.location || r.length>best.length) {
                    best=r;
                    winner=pair;
                }
                break;
            }
        }
        if (!winner) { [result appendString:[text substringFromIndex:start]]; break; }
        [result appendString:[text substringWithRange:NSMakeRange(start,best.location-start)]];
        size_t offset=winner->judge ? [[text substringToIndex:best.location] lengthOfBytesUsingEncoding:NSUTF8StringEncoding] : 0;
        BOOL use=voco_use_term(&scan,winner->wrong.UTF8String,winner->judge,offset);
        [result appendString:use ? winner->right : [text substringWithRange:best]];
        start = NSMaxRange(best);
    }
    voco_scan_end(&scan,app.UTF8String,CACurrentMediaTime());
    return result;
}
static NSString *voco_apply_learned(NSString *text) {
    return voco_match_terms(text,VOCO_LOOKUP,nil);
}

// ==== 仅在实际粘贴的输入框内核对刚才那一段，不读全文或按键 ====
static BOOL voco_read_caret(AXUIElementRef field, CFRange *selection, CFIndex *count) {
    CFTypeRef range = NULL, size = NULL;
    BOOL ok = AXUIElementCopyAttributeValue(field,kAXSelectedTextRangeAttribute,&range)==kAXErrorSuccess &&
        range && CFGetTypeID(range)==AXValueGetTypeID() &&
        AXValueGetType(range)==kAXValueCFRangeType && AXValueGetValue(range,kAXValueCFRangeType,selection) &&
        AXUIElementCopyAttributeValue(field,kAXNumberOfCharactersAttribute,&size)==kAXErrorSuccess &&
        size && CFGetTypeID(size)==CFNumberGetTypeID() && CFNumberGetValue(size,kCFNumberCFIndexType,count) &&
        selection->location>=0 && selection->length>=0 && selection->location<=*count &&
        selection->length<=*count-selection->location;
    if (range) CFRelease(range);
    if (size) CFRelease(size);
    return ok;
}

static NSString *voco_read_span(AXUIElementRef field, CFIndex start, CFIndex length) {
    CFRange span = CFRangeMake(start,length);
    AXValueRef param = AXValueCreate(kAXValueCFRangeType,&span);
    if (!param) return nil;
    CFTypeRef value = NULL;
    AXError status = AXUIElementCopyParameterizedAttributeValue(field,kAXStringForRangeParameterizedAttribute,param,&value);
    CFRelease(param);
    id result = CFBridgingRelease(value);
    return status==kAXErrorSuccess && [result isKindOfClass:NSString.class] &&
        [result length]==length ? result : nil;
}

@interface VocoCorrectionProbe : NSObject
@property(nonatomic,strong) id field;
@property(nonatomic) pid_t pid;
@property(nonatomic) CFIndex start;
@property(nonatomic) CFIndex surroundingLength;
@property(nonatomic,copy) NSString *spoken;
@property(nonatomic,copy) NSString *pending;
@property(nonatomic) BOOL confirmed;
@property(nonatomic) NSUInteger token;
@property(nonatomic) double deadline;
@property(nonatomic) double confirmUntil;
@property(nonatomic) BOOL evaluated;
@property(nonatomic) double changedAt;
@end

@implementation VocoCorrectionProbe
+ (instancetype)beforePaste:(NSString *)text field:(AXUIElementRef)field pid:(pid_t)pid {
    g_probe_id++;
    if (!g_auto_learn || !field || text.length<2 || text.length>2048 ||
        voco_ax_pid(field)!=pid || voco_ax_is_blocked(field) ||
        !voco_ax_is_input_role(voco_ax_string_attr(field,kAXRoleAttribute))) return nil;
    CFRange selected;
    CFIndex count;
    if (!voco_read_caret(field,&selected,&count) || selected.length) return nil;
    VocoCorrectionProbe *probe = [self new];
    probe.token=g_probe_id;
    probe.pid=pid;
    probe.spoken=text;
    probe.field=(__bridge id)field;
    probe.start=selected.location;
    probe.surroundingLength=count;
    double now=CACurrentMediaTime();
    probe.confirmUntil=now+1.2;
    probe.deadline=now+20;
    return probe;
}
- (NSString *)sample {
    AXUIElementRef field = (__bridge AXUIElementRef)self.field;
    id focused = CFBridgingRelease(voco_focused_ax(self.pid));
    if (!focused || !CFEqual(field,(__bridge CFTypeRef)focused) || voco_ax_is_blocked(field)) return nil;
    CFRange caret;
    CFIndex count;
    if (!voco_read_caret(field,&caret,&count)) return self.confirmed ? nil : @"";
    CFIndex n = count-self.surroundingLength;
    // 粘贴和光标异步更新。原文完全一致后才接受修改。
    if (!self.confirmed && n>=0 && n<(CFIndex)self.spoken.length) return @"";
    if (n<0 || n>2048 || labs(n-(CFIndex)self.spoken.length)>20 ||
        caret.location<self.start || caret.location+caret.length>self.start+n) return nil;
    if (!self.confirmed && n!=(CFIndex)self.spoken.length) return nil;
    if (self.confirmed && (caret.length || !n)) return @""; // 选区、删除或组字期间暂缓判断。
    NSString *span=voco_read_span(field,self.start,n);
    return self.confirmed ? span : (span ?: @"");
}
- (BOOL)observe:(NSString *)value at:(double)now {
    if (!value || now>self.deadline || self.token!=g_probe_id || !g_auto_learn) return NO;
    if (!self.confirmed) {
        if (now>self.confirmUntil) return NO;
        if (!value.length) return YES;
        self.confirmed=[value isEqual:self.spoken];
        return self.confirmed;
    }
    if (!value.length || [value isEqual:self.spoken]) {
        self.pending=nil;
        return YES;
    }
    if (![value isEqual:self.pending]) {
        self.evaluated=NO;
        self.pending=value;
        self.changedAt=now;
        return YES;
    }
    if (self.evaluated || now-self.changedAt<1.0) return YES;
    self.evaluated=YES;
    NSArray *pair = voco_correction(self.spoken,value);
    if (!pair) return YES;
    voco_push_event(VOCO_EV_LEARN,[pair[0] UTF8String],[pair[1] UTF8String],0);
    return NO;
}
- (BOOL)current {
    return self.token==g_probe_id && g_auto_learn && CACurrentMediaTime()<self.deadline &&
        NSWorkspace.sharedWorkspace.frontmostApplication.processIdentifier==self.pid;
}
- (void)watch {
    dispatch_after(dispatch_time(DISPATCH_TIME_NOW,(self.confirmed ? 350 : 140)*NSEC_PER_MSEC),
                   dispatch_get_main_queue(), ^{
        if (![self current]) return;
        dispatch_async(dispatch_get_global_queue(QOS_CLASS_UTILITY,0), ^{
            NSString *value = [self sample];
            dispatch_async(dispatch_get_main_queue(), ^{
                if ([self current] && [self observe:value at:CACurrentMediaTime()]) [self watch];
            });
        });
    });
}
@end
