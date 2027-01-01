// [INPUT]: 使用 Blood 的写作规则、前台应用标识和 AX 局部文字。
// [OUTPUT]: 生成单句输出方案。校验原输入框、光标与上次交付的范围。
// [POS]: 原生层只保存运行快照。持久化、模型调用由 Blood 负责。
// [PROTOCOL]: Update this header on change, then check AGENTS.md
#pragma once

static NSDictionary *g_writing;
static NSArray *voco_languages(void) {
    return @[@"英语",@"日语",@"韩语",@"法语",@"德语",@"西班牙语",@"简体中文",@"繁體中文",@"意大利语",@"葡萄牙语",@"俄语",@"泰语"];
}
static NSString *voco_language(NSString *name) {
    return name.length && [voco_languages() containsObject:name] ? name : nil;
}
void voco_writing_sync(const char *json) {
    id data=[NSJSONSerialization JSONObjectWithData:[@(json ?: "") dataUsingEncoding:NSUTF8StringEncoding] options:0 error:nil];
    if ([data isKindOfClass:NSDictionary.class]) g_writing=data;
}
int32_t voco_pick_application(char *out, int32_t cap) {
    if (!out || cap<2) return 0;
    NSOpenPanel *panel=[NSOpenPanel openPanel];
    panel.title=@"选择要应用规则的应用";
    panel.directoryURL=[NSURL fileURLWithPath:@"/Applications"];
    panel.allowsMultipleSelection=NO;
    panel.canChooseDirectories=NO;
    panel.allowedContentTypes=@[UTTypeApplicationBundle];
    if ([panel runModal]!=NSModalResponseOK) return 0;
    NSString *bid=[NSBundle bundleWithURL:panel.URL].bundleIdentifier;
    if (!bid.length) return 0;
    NSString *name=panel.URL.lastPathComponent.stringByDeletingPathExtension;
    NSString *result=[NSString stringWithFormat:@"%@\n%@",name,bid];
    if (![result getCString:out maxLength:cap encoding:NSUTF8StringEncoding]) return 0;
    return (int32_t)strlen(out);
}

// ==== 只有完整口令才展开。长句中的相同词组不触发 ====
static NSString *voco_phrase_key(NSString *text) {
    NSCharacterSet *end=[NSCharacterSet characterSetWithCharactersInString:@" \t\r\n。！？.!?，,"];
    return [text stringByTrimmingCharactersInSet:end].lowercaseString;
}
static NSString *voco_phrase(NSString *text) {
    NSString *key=voco_phrase_key(text);
    if (!key.length) return nil;
    for (NSDictionary *item in g_writing[@"rules"]) {
        if ([item[@"kind"] intValue]==0 && [voco_phrase_key(item[@"name"]) isEqual:key]) return item[@"value"];
    }
    return nil;
}

@interface VocoOutputPlan : NSObject
@property(nonatomic,copy) NSString *target,*style,*input,*instruction;
@property(nonatomic) BOOL preview, translating, editing, literal;
@end
@implementation VocoOutputPlan
@end

static VocoOutputPlan *voco_output_plan(NSString *bid, BOOL translate) {
    VocoOutputPlan *plan=[VocoOutputPlan new];
    plan.translating=translate;
    if (translate) plan.target=voco_language(g_writing[@"target"]) ?: @"英语";
    for (NSDictionary *rule in g_writing[@"rules"]) {
        if ([rule[@"kind"] intValue]!=1 || !bid.length || ![rule[@"value"] isEqual:bid]) continue;
        if (!translate) plan.target=voco_language(rule[@"target"]);
        NSString *style=rule[@"style"];
        if (style.length && [@[@"简洁",@"正式",@"要点列表"] containsObject:style]) plan.style=style;
        break;
    }
    return plan;
}

static NSString *voco_output_instruction(VocoOutputPlan *plan) {
    NSString *target=plan.target;
    NSString *direction=target.length ? [@"Translate into " stringByAppendingString:target] : @"Keep the original language";
    if (plan.preview) {
        direction=[NSString stringWithFormat:@"Translate Chinese into %@ and other languages into Simplified Chinese",
            [target containsString:@"中文"] ? @"英语" : target];
    }
    return [NSString stringWithFormat:@"output:%@. Style: %@.",direction,plan.style ?: @"natural, preserving the speaker's tone"];
}

// ==== 仅保存最近一句的局部范围。改写前后都要求焦点、原文与光标一致 ====
@interface VocoSpan : NSObject
@property(nonatomic,strong) id field;
@property(nonatomic) pid_t pid;
@property(nonatomic,copy) NSString *text;
@property(nonatomic) CFIndex start, count;
@property(nonatomic) double deadline;
@property(nonatomic) BOOL selected;
@end
static VocoSpan *g_recent_span;
@implementation VocoSpan
+ (instancetype)span:(NSString *)text field:(AXUIElementRef)field pid:(pid_t)pid selected:(BOOL)selected {
    if (!field || !text.length || text.length>16000 || voco_ax_is_blocked(field) ||
        voco_ax_pid(field)!=pid || !voco_ax_is_input_role(voco_ax_string_attr(field,kAXRoleAttribute))) return nil;
    CFRange caret; CFIndex count;
    if (!voco_read_caret(field,&caret,&count)) return nil;
    if (selected && (caret.length!=text.length || ![voco_read_span(field,caret.location,caret.length) isEqual:text])) return nil;
    VocoSpan *span=[self new];
    span.pid=pid; span.field=(__bridge id)field; span.text=text; span.selected=selected;
    span.start=caret.location; span.count=count-caret.length+text.length;
    span.deadline=CACurrentMediaTime()+30;
    return span;
}
- (BOOL)matches:(NSString *)text count:(CFIndex)count caret:(CFRange)caret {
    return count==self.count && [text isEqual:self.text] &&
        caret.location==self.start+(self.selected ? 0 : self.text.length) &&
        caret.length==(self.selected ? self.text.length : 0);
}
- (BOOL)valid {
    if (CACurrentMediaTime()>self.deadline || NSWorkspace.sharedWorkspace.frontmostApplication.processIdentifier!=self.pid) return NO;
    id current=CFBridgingRelease(voco_focused_ax(self.pid));
    AXUIElementRef field=(__bridge AXUIElementRef)self.field;
    if (!current || !CFEqual((__bridge CFTypeRef)current,field) || voco_ax_is_blocked(field)) return NO;
    CFRange caret; CFIndex count;
    if (!voco_read_caret(field,&caret,&count)) return NO;
    return [self matches:voco_read_span(field,self.start,self.text.length) count:count caret:caret];
}
- (BOOL)replace:(NSString *)value {
    if (!value.length || ![self valid]) return NO;
    AXUIElementRef field=(__bridge AXUIElementRef)self.field;
    Boolean writable=false;
    if (AXUIElementIsAttributeSettable(field,kAXSelectedTextAttribute,&writable)!=kAXErrorSuccess || !writable) return NO;
    if (!self.selected) {
        CFRange range=CFRangeMake(self.start,self.text.length);
        AXValueRef v=AXValueCreate(kAXValueCFRangeType,&range);
        AXError err=AXUIElementSetAttributeValue(field,kAXSelectedTextRangeAttribute,v);
        CFRelease(v);
        if (err!=kAXErrorSuccess) return NO;
        self.selected=YES;
    }
    if (![self valid] || AXUIElementSetAttributeValue(field,kAXSelectedTextAttribute,(__bridge CFStringRef)value)!=kAXErrorSuccess) return NO;
    self.count=self.count-(CFIndex)self.text.length+(CFIndex)value.length;
    self.text=value; self.selected=NO; self.deadline=CACurrentMediaTime()+30;
    return YES;
}
@end
