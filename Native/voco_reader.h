// [INPUT]: 接收选区或最近终稿、引擎配置与语音输入浮窗。
// [OUTPUT]: 播控与辅助功能同步状态。仅响应当前会话的按钮。在原面板播放、暂停、跳句、变速、停止，结束时恢复鼠标穿透。
// [POS]: 主线程驱动播放。每次导航使旧任务失效。后台最多提前合成下一句。
// [PROTOCOL]: Update this header on change, then check AGENTS.md
#pragma once
#import "voco_cloud_tts.h"

static NSArray<NSString *> *voco_sentences(NSString *text) {
    NSMutableArray *lines = [NSMutableArray array];
    NSCharacterSet *space = NSCharacterSet.whitespaceAndNewlineCharacterSet;
    NSCharacterSet *end = [NSCharacterSet characterSetWithCharactersInString:@"。！？!?\r\n；;"];
    NSUInteger start = 0, split = 0, han = 0;
    for (NSUInteger i=0;i<text.length;) {
        NSRange unit = [text rangeOfComposedCharacterSequenceAtIndex:i];
        unichar c = [text characterAtIndex:i];
        i = NSMaxRange(unit);
        if (c>=0x3400 && c<=0x9fff) ++han;
        if ([space characterIsMember:c] || c==0xFF0C || c==',' || c==0x3001) split=i;
        BOOL boundary = [end characterIsMember:c] || (c=='.' && (i==text.length || [space characterIsMember:[text characterAtIndex:i]]));
        if (i<text.length && !boundary && han<56 && i-start<180) continue;
        if (!boundary && i<text.length && split>start+(i-start)/2) i=split;
        while (i<text.length && [@"！。？!?…’”」』" rangeOfString:[text substringWithRange:NSMakeRange(i,1)]].location!=NSNotFound) ++i;
        NSString *part = [[text substringWithRange:NSMakeRange(start,i-start)] stringByTrimmingCharactersInSet:space];
        if ([part rangeOfCharacterFromSet:NSCharacterSet.alphanumericCharacterSet].location!=NSNotFound) [lines addObject:part];
        start=split=i; han=0;
    }
    return lines;
}

@interface VocoReader : NSObject <AVAudioPlayerDelegate>
@property(nonatomic,strong) VocoHUD *hud;
@property(nonatomic,copy) void (^changed)(void);
@property(nonatomic,strong) NSView *controls;
@property(nonatomic,strong) NSTextField *label;
@property(nonatomic,strong) NSArray<NSButton *> *buttons;
@property(nonatomic,strong) AVAudioPlayer *player;
@property(nonatomic,strong) NSArray<NSString *> *lines;
@property(nonatomic,strong) NSDictionary *config;
@property(nonatomic,copy) NSString *key;
@property(nonatomic,copy) NSString *source;
@property(nonatomic,copy) NSString *selection;
@property(nonatomic) NSUInteger index;
@property(nonatomic) float rate;
@property(nonatomic) BOOL paused, active;
@property(atomic) int32_t epoch;
@property(nonatomic,strong) NSMutableDictionary<NSNumber *,NSData *> *clips;
@property(nonatomic) NSInteger inFlight;
- (void)finish:(NSString *)message;
- (void)playCurrent;
@end

@implementation VocoReader
- (void)refresh {
    if (!self.controls) return;
    self.buttons[0].enabled = self.index>0;
    self.buttons[2].enabled = self.index+1<self.lines.count;
    NSButton *toggle = self.buttons[1];
    toggle.toolTip = self.paused ? @"继续" : @"暂停";
    toggle.accessibilityLabel = toggle.toolTip;
    toggle.image = [NSImage imageWithSystemSymbolName:self.paused ? @"play.fill" : @"pause.fill" accessibilityDescription:toggle.toolTip];
    self.buttons[3].title = [NSString stringWithFormat:@"%g×",self.rate];
    self.buttons[3].accessibilityLabel = [@"切换本次语速，当前 " stringByAppendingString:self.buttons[3].title];
    self.label.stringValue = self.paused ? @"已暂停" : !self.player ? @"合成中…" :
        [NSString stringWithFormat:@"%@  %lu/%lu",self.source,self.index+1,self.lines.count];
    self.label.toolTip = self.lines[self.index];
}
- (void)present {
    VocoHUD *hud = self.hud;
    [hud.animTimer invalidate]; hud.animTimer=nil; hud.token++;
    hud.bubble.mode = VocoBubbleNotice;
    hud.bubble.titleText = hud.bubble.bodyText = @"";
    hud.bubble.accent = nil;
    NSRect box = NSMakeRect(0,0,300,42);
    hud.bubble.frame = box;
    self.controls = [[NSView alloc] initWithFrame:box];
    [hud.bubble addSubview:self.controls];
    self.label = [NSTextField labelWithString:@""];
    self.label.frame = NSMakeRect(14,12,99,18);
    self.label.font = [NSFont monospacedDigitSystemFontOfSize:12 weight:NSFontWeightMedium];
    self.label.lineBreakMode = NSLineBreakByTruncatingTail;
    self.label.textColor = voco_emphasis();
    [self.controls addSubview:self.label];
    NSMutableArray *buttons = [NSMutableArray array];
    NSArray *names = @[@"backward.end.fill",@"pause.fill",@"forward.end.fill",@"",@"xmark"];
    NSArray *tips = @[@"上一句",@"暂停",@"下一句",@"切换本次语速",@"停止朗读 · Esc"];
    CGFloat x=114;
    for (NSInteger i=0;i<5;i++) {
        NSButton *btn = [NSButton buttonWithTitle:@"" target:self action:@selector(press:)];
        btn.tag=i; btn.bordered=NO; btn.focusRingType=NSFocusRingTypeNone;
        btn.toolTip=tips[i]; btn.accessibilityLabel=tips[i];
        btn.contentTintColor=voco_emphasis();
        btn.font=[NSFont monospacedDigitSystemFontOfSize:12 weight:NSFontWeightSemibold];
        if (i!=3) {
            btn.image=[NSImage imageWithSystemSymbolName:names[i] accessibilityDescription:tips[i]];
            btn.imagePosition=NSImageOnly;
            btn.symbolConfiguration=[NSImageSymbolConfiguration configurationWithPointSize:i==1 ? 16 : 12 weight:NSFontWeightSemibold];
        }
        btn.frame=NSMakeRect(x,4,i==3 ? 50 : 32,34);
        x=NSMaxX(btn.frame);
        [self.controls addSubview:btn];
        [buttons addObject:btn];
    }
    self.buttons=buttons;
    self.controls.appearance=[NSAppearance appearanceNamed:g_dark_theme ? NSAppearanceNameDarkAqua : NSAppearanceNameAqua];
    [self refresh];
    hud.active=YES;
    hud.panel.ignoresMouseEvents=NO;
    [hud moveNearCursor];
}
- (void)finish:(NSString *)message {
    if (!self.active) return;
    self.epoch++;
    self.active=NO;
    [self.player stop]; self.player=nil;
    self.lines=nil; self.config=nil; self.key=nil; self.selection=nil; self.clips=nil;
    if (self.controls) {
        [self.controls removeFromSuperview];
        self.controls=nil; self.buttons=nil; self.label=nil;
        self.hud.panel.ignoresMouseEvents=YES;
        [self.hud hide];
    }
    if (self.changed) self.changed();
    if (message.length) [self.hud toast:message];
    voco_push_event(VOCO_EV_TTS_DONE,message.UTF8String,NULL,0);
    int32_t stamp=self.epoch;
    dispatch_after(dispatch_time(DISPATCH_TIME_NOW,90*NSEC_PER_SEC),voco_voice_queue(),^{
        if (stamp==self.epoch) voco_voice_unload();
    });
}
- (void)press:(NSButton *)button {
    if (!self.active || (NSUInteger)button.tag >= self.buttons.count || self.buttons[button.tag] != button) return;
    switch (button.tag) {
        case 0: case 2: {
            NSInteger next=(NSInteger)self.index+(button.tag==0 ? -1 : 1);
            if (next<0 || next>=(NSInteger)self.lines.count) return;
            [self.player stop]; self.player=nil;
            self.epoch++; self.inFlight=-1;
            self.index=next;
            [self playCurrent]; return;
        }
        case 1:
            self.paused=!self.paused; if (self.changed) self.changed();
            if (self.paused) [self.player pause];
            else if (self.player && ![self.player play]) { [self finish:@"无法继续朗读"]; return; }
            break;
        case 3:
            self.rate=self.rate<1 ? 1 : self.rate<1.25 ? 1.25 : self.rate<1.5 ? 1.5 : self.rate<2 ? 2 : 0.75;
            self.player.rate=self.rate;
            break;
        case 4: [self finish:nil]; return;
    }
    [self refresh];
}
- (void)prepare:(NSUInteger)i {
    if (i>=self.lines.count || self.clips[@(i)] || self.inFlight==(NSInteger)i) return;
    self.inFlight=i;
    int32_t stamp=self.epoch;
    NSString *text=self.lines[i], *key=self.key;
    NSDictionary *cfg=self.config;
    dispatch_async(voco_voice_queue(), ^{ @autoreleasepool {
        if (stamp!=self.epoch) return;
        VocoVoiceProgress progress=^BOOL(NSString *note){
            if (stamp!=self.epoch) return NO;
            if (note) dispatch_async(dispatch_get_main_queue(),^{
                if (stamp==self.epoch && i==self.index && !self.paused) self.label.stringValue=note;
            });
            return YES;
        };
        NSString *error=nil;
        NSData *data=nil;
        BOOL pokka=[cfg[@"engine"] isEqual:@"pokka"];
        if (pokka || [cfg[@"engine"] isEqual:@"neutts"]) {
            if (!voco_voice_load(pokka,progress)) error=@"模型准备失败，请检查网络或本机文件";
            else if (progress(@"合成中…")) data=voco_local_audio(pokka,cfg[@"voice"],text);
        } else data=voco_cloud_audio(cfg,key,text,progress,&error);
        dispatch_async(dispatch_get_main_queue(),^{
            if (stamp!=self.epoch) return;
            self.inFlight=-1;
            if (data.length) self.clips[@(i)]=data;
            if (i!=self.index) return;
            if (!data.length) [self finish:error ?: @"未能合成该句，请检查音色与文本"];
            else [self playCurrent];
        });
    }});
}
- (void)playCurrent {
    for (NSNumber *n in self.clips.allKeys)
        if (labs(n.integerValue-(NSInteger)self.index)>1) [self.clips removeObjectForKey:n];
    NSData *audio=self.clips[@(self.index)];
    if (!audio) { [self refresh]; [self prepare:self.index]; return; }
    AVAudioPlayer *p=[[AVAudioPlayer alloc] initWithData:audio error:nil];
    self.player=p;
    p.delegate=self;
    p.enableRate=YES; p.rate=self.rate;
    if (![p prepareToPlay] || (!self.paused && ![p play])) { [self finish:@"无法播放朗读音频"]; return; }
    [self refresh];
    [self prepare:self.index+1];
}
- (void)audioPlayerDidFinishPlaying:(AVAudioPlayer *)player successfully:(BOOL)ok {
    if (player!=self.player) return;
    self.player=nil;
    if (!ok || ++self.index>=self.lines.count) [self finish:ok ? nil : @"播放失败"];
    else [self playCurrent];
}
- (void)audioPlayerDecodeErrorDidOccur:(AVAudioPlayer *)player error:(NSError *)error {
    if (player==self.player) [self finish:@"音频解码失败"];
}
- (void)begin:(NSString *)fallback config:(NSDictionary *)config key:(NSString *)key preview:(BOOL)preview {
    BOOL selected=self.selection.length>0;
    NSString *text=selected ? self.selection : fallback;
    self.selection=nil;
    if (text.length>100000) { [self finish:@"选文过长，请分段朗读"]; return; }
    self.lines=voco_sentences(text);
    if (!self.lines.count) { [self finish:text.length ? @"没有可朗读的文字" : @"请选中文字，或先听写一句"]; return; }
    self.config=config; self.key=key;
    self.rate=MAX(0.75,MIN(2,[config[@"rate"] floatValue]));
    self.source=preview ? @"试听" : selected ? @"选文" : @"最近";
    self.index=0; self.paused=NO; self.inFlight=-1;
    self.clips=[NSMutableDictionary dictionary];
    [self present];
    [self playCurrent];
}
@end
