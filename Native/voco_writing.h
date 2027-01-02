// [INPUT]: 使用 Blood 的写作规则、前台应用标识和 AX 局部文字。
// [OUTPUT]: 同步暂停录音的应用标识。忠实原话仅用于普通听写。列出正在运行的桌面应用和已安装常用工具。锁定本句场景、转写模型和翻译模型。按应用标识从系统取图标。记录本句的聊天标点偏好。生成单句输出方案。替换译文前核验原输入框和选区。
// [POS]: 原生层只保存运行快照。持久化、模型调用由 Blood 负责。
// [PROTOCOL]: Update this header on change, then check AGENTS.md
#pragma once

static NSDictionary *g_writing;
static NSSet<NSString *> *vocoPausedApps;
static BOOL voco_input_paused(void) {
    return vocoPausedApps.count && [vocoPausedApps containsObject:NSWorkspace.sharedWorkspace.frontmostApplication.bundleIdentifier ?: @""];
}
static NSArray *voco_languages(void) {
    return @[@"英语",@"日语",@"韩语",@"法语",@"德语",@"西班牙语",@"简体中文",@"繁體中文",@"意大利语",@"葡萄牙语",@"俄语",@"泰语"];
}
static NSString *voco_language(NSString *name) {
    return name.length && [voco_languages() containsObject:name] ? name : nil;
}
void voco_writing_sync(const char *json) {
    id data=[NSJSONSerialization JSONObjectWithData:[@(json ?: "") dataUsingEncoding:NSUTF8StringEncoding] options:0 error:nil];
    if (![data isKindOfClass:NSDictionary.class]) return;
    g_writing=data;
    NSMutableSet *names=[NSMutableSet set];
    for (NSDictionary *rule in g_writing[@"rules"]) {
        if ([rule[@"kind"] intValue]==1 && [rule[@"paused"] boolValue] && [rule[@"value"] length])
            [names addObject:rule[@"value"]];
    }
    vocoPausedApps=names.copy;
}
// ==== 仅查询本机应用注册信息。排除后台进程，不启动应用 ====
int32_t voco_rule_apps(char *out, int32_t cap) {
    if (!out || cap<2) return 0;
    NSWorkspace *ws=NSWorkspace.sharedWorkspace;
    NSArray *common=@[@"com.tencent.xinWeChat",@"com.openai.codex",@"com.electron.lark",
        @"com.google.Chrome",@"com.google.antigravity",@"com.microsoft.VSCode",@"com.anthropic.claudefordesktop",
        @"com.tencent.WeWorkMac",@"com.tinyspeck.slackmacgap",@"com.microsoft.teams2",@"com.apple.Safari",
        @"com.microsoft.edgemac",@"org.mozilla.firefox",@"md.obsidian",@"notion.id",@"com.openai.chat",
        @"com.todesktop.230313mzl4w4u92",@"com.apple.Notes",@"com.microsoft.Word",@"com.apple.mail"];
    NSDictionary *labels=@{@"com.tencent.xinWeChat":@"微信",@"com.openai.codex":@"Codex",
        @"com.electron.lark":@"飞书",@"com.google.Chrome":@"Chrome",@"com.microsoft.VSCode":@"VS Code"};
    NSMutableOrderedSet *running=[NSMutableOrderedSet orderedSet];
    for (NSRunningApplication *app in ws.runningApplications) {
        NSString *bid=app.bundleIdentifier;
        if (!bid.length || app.activationPolicy!=NSApplicationActivationPolicyRegular || app.processIdentifier==getpid() ||
            [bid isEqual:@"ai.qiaomu.voco"] || [bid isEqual:@"com.apple.finder"] ||
            [bid isEqual:@"com.apple.systempreferences"] || app.terminated) continue;
        [running addObject:bid];
    }
    NSMutableOrderedSet *ordered=[NSMutableOrderedSet orderedSet];
    for (NSString *bid in common) if ([running containsObject:bid]) [ordered addObject:bid];
    [ordered unionOrderedSet:running];
    [ordered addObjectsFromArray:common];
    NSMutableArray *apps=[NSMutableArray array];
    for (NSString *bid in ordered) {
        NSURL *url=[ws URLForApplicationWithBundleIdentifier:bid];
        if (!url.isFileURL || ![NSFileManager.defaultManager fileExistsAtPath:url.path]) continue;
        NSString *name=labels[bid] ?: [NSFileManager.defaultManager displayNameAtPath:url.path];
        if ([name hasSuffix:@".app"]) name=name.stringByDeletingPathExtension;
        if (name.length) [apps addObject:@{@"app":bid,@"name":name}];
        if (apps.count>=48) break;
    }
    NSData *data=[NSJSONSerialization dataWithJSONObject:apps options:0 error:nil];
    if (!data || data.length>=(NSUInteger)cap) return 0;
    memcpy(out,data.bytes,data.length);
    out[data.length]=0;
    return (int32_t)data.length;
}

// ==== 只读取系统图标，不启动应用 ====
int32_t voco_application_icon(const char *app, uint8_t *rgba, int32_t cap) {
    const int side=48, bytes=side*side*4;
    if (!app || !*app || !rgba || cap<bytes) return 0;
    @autoreleasepool {
        NSWorkspace *ws=NSWorkspace.sharedWorkspace;
        NSURL *url=[ws URLForApplicationWithBundleIdentifier:@(app)];
        if (!url.isFileURL) return 0;
        NSImage *icon=[ws iconForFile:url.path];
        NSRect rect=NSMakeRect(0,0,side,side);
        CGImageRef img=[icon CGImageForProposedRect:&rect context:nil hints:nil];
        if (!img) return 0;
        CGColorSpaceRef cs=CGColorSpaceCreateDeviceRGB();
        CGContextRef ctx=CGBitmapContextCreate(rgba,side,side,8,side*4,cs,
            kCGImageAlphaPremultipliedLast | kCGBitmapByteOrder32Big);
        CGColorSpaceRelease(cs);
        if (!ctx) return 0;
        CGContextClearRect(ctx,CGRectMake(0,0,side,side));
        CGContextSetInterpolationQuality(ctx,kCGInterpolationHigh);
        CGContextDrawImage(ctx,CGRectMake(0,0,side,side),img);
        CGContextRelease(ctx);
        return bytes;
    }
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
@property(nonatomic) BOOL preview, translating, literal, chat, verbatim;
@property(nonatomic,copy) NSDictionary *asr,*translation;
@property(nonatomic) NSInteger scene;
@property(nonatomic) int backend;
@end
@implementation VocoOutputPlan
@end

static VocoOutputPlan *voco_output_plan(NSString *bid, BOOL translate) {
    VocoOutputPlan *plan=[VocoOutputPlan new];
    plan.translating=translate;
    plan.backend=g_asr_backend_mode;
    if (translate) plan.target=voco_language(g_writing[@"target"]) ?: @"英语";
    for (NSDictionary *rule in g_writing[@"rules"]) {
        if ([rule[@"kind"] intValue]!=1 || !bid.length || ![rule[@"value"] isEqual:bid]) continue;
        plan.asr=rule[@"asr"];
        plan.translation=rule[@"translation"];
        NSUInteger scene=[@[@"",@"chat",@"writing",@"code"] indexOfObject:rule[@"scene"] ?: @""];
        plan.scene=scene==NSNotFound ? 0 : scene;
        NSString *provider=plan.asr[@"provider"], *model=plan.asr[@"model"];
        if (provider.length) {
            plan.backend=2;
            if ([provider isEqual:@"local"]) {
                if ([model isEqual:@"sensevoice-builtin"]) plan.backend=0;
                if ([model isEqual:@"apple"]) plan.backend=1;
            }
        }
        if (!translate && [rule[@"verbatim"] boolValue]) { plan.verbatim=YES; break; }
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

// ==== 仅在选中翻译时记录选区。替换前核对焦点、原文和范围 ====
@interface VocoSpan : NSObject
@property(nonatomic,strong) id field;
@property(nonatomic) pid_t pid;
@property(nonatomic,copy) NSString *text;
@property(nonatomic) CFIndex start, count;
@property(nonatomic) double deadline;
@end
@implementation VocoSpan
+ (instancetype)span:(NSString *)text field:(AXUIElementRef)field pid:(pid_t)pid {
    if (!field || !text.length || text.length>16000 || voco_ax_is_blocked(field) ||
        voco_ax_pid(field)!=pid || !voco_ax_is_input_role(voco_ax_string_attr(field,kAXRoleAttribute))) return nil;
    CFRange caret; CFIndex count;
    if (!voco_read_caret(field,&caret,&count)) return nil;
    if (caret.length!=text.length || ![voco_read_span(field,caret.location,caret.length) isEqual:text]) return nil;
    VocoSpan *span=[self new];
    span.pid=pid; span.field=(__bridge id)field; span.text=text;
    span.start=caret.location; span.count=count;
    span.deadline=CACurrentMediaTime()+30;
    return span;
}
- (BOOL)matches:(NSString *)text count:(CFIndex)count caret:(CFRange)caret {
    return count==self.count && [text isEqual:self.text] &&
        caret.location==self.start && caret.length==self.text.length;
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
    if (![self valid] || AXUIElementSetAttributeValue(field,kAXSelectedTextAttribute,(__bridge CFStringRef)value)!=kAXErrorSuccess) return NO;
    return YES;
}
@end
