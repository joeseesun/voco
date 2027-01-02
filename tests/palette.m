// [INPUT]: 离屏 NSTextView、模拟 IMK 会话和安全输入状态。
// [OUTPUT]: 区分面板连通与会话激活。核对诊断原因和正文隔离。验证文本插入、组字保留、失焦、时限和光标落点。
// [POS]: 不注册系统输入源，不向前台发送事件。
// [PROTOCOL]: Update this header on change, then check AGENTS.md
#import <AppKit/AppKit.h>
#import <Carbon/Carbon.h>
#import <objc/runtime.h>
#include <assert.h>
static BOOL secure;
#define IsSecureEventInputEnabled() secure
#define VOCO_PALETTE_TEST
#import "../Native/Palette/main.m"
@interface Fixture : NSObject
@property(nonatomic,strong) NSTextView *editor;
@property(nonatomic,copy) NSString *bundleIdentifier;
@property(nonatomic) NSRange markedRange;
@property(nonatomic) NSUInteger writes;
@property(nonatomic) BOOL noClient;
@property(nonatomic) BOOL noSelection;
@end
@implementation Fixture
- (id)client { return self.noClient ? nil : self; }
- (pid_t)processIdentifier { return 1412; }
- (NSRange)selectedRange { return self.noSelection ? NSMakeRange(NSNotFound,0) : self.editor.selectedRange; }
- (NSDictionary *)attributesForCharacterIndex:(NSUInteger)i lineHeightRectangle:(NSRect *)r {
    *r=NSMakeRect(77,150,1,20); return @{};
}
- (void)insertText:(NSString *)text replacementRange:(NSRange)range {
    self.writes++;
    [self.editor insertText:text replacementRange:range];
}
@end
static Fixture *fakeApp;
static id front(id obj, SEL cmd) { return fakeApp; }
int main(void) {
    @autoreleasepool {
        [NSApplication sharedApplication];
        [NSApp setActivationPolicy:NSApplicationActivationPolicyProhibited];
        fakeApp=[Fixture new];
        fakeApp.bundleIdentifier=@"test.editor";
        method_setImplementation(class_getInstanceMethod(NSWorkspace.class,@selector(frontmostApplication)),(IMP)front);
        Fixture *f=[Fixture new];
        f.bundleIdentifier=fakeApp.bundleIdentifier;
        f.editor=[[NSTextView alloc] initWithFrame:NSMakeRect(0,0,400,120)];
        f.editor.string=@"前后";
        f.editor.selectedRange=NSMakeRange(1,0);
        NSMutableDictionary *r=[@{@"trace":@1234,@"text":@"中文🎙️\nVoco",@"pid":@1412,@"until":@(paletteClock()+10)} mutableCopy];
        assert(paletteDeliver(r)==VocoPaletteAbsent);
        activeController=(id)f;
        activated=paletteClock();
        f.noClient=YES;
        assert(paletteDeliver(r)==VocoPaletteAbsent);
        f.noClient=NO;
        f.noSelection=YES;
        assert(paletteDeliver(r)==VocoPaletteAbsent);
        f.noSelection=NO;
        f.markedRange=NSMakeRange(1,2);
        assert(paletteDeliver(r)==VocoPaletteBlocked);
        f.markedRange=NSMakeRange(NSNotFound,0);
        secure=YES;
        assert(paletteDeliver(r)==VocoPaletteBlocked);
        secure=NO;
        r[@"since"]=@(activated-1);
        assert(paletteDeliver(r)==VocoPaletteBlocked);
        r[@"since"]=@(activated+0.01);
        r[@"pid"]=@555;
        assert(paletteDeliver(r)==VocoPaletteBlocked);
        r[@"pid"]=@1412;
        f.bundleIdentifier=@"test.old";
        assert(paletteDeliver(r)==VocoPaletteAbsent);
        f.bundleIdentifier=fakeApp.bundleIdentifier;
        r[@"x"]=@100; r[@"y"]=@500;
        assert(paletteDeliver(r)==VocoPaletteBlocked);
        r[@"y"]=@158;
        assert(paletteDeliver(r)==VocoPaletteSubmitted);
        assert([f.editor.string isEqual:@"前中文🎙️\nVoco后"]);
        // ==== 已连通的面板失去会话。重开应用后仅接受新录音 ====
        activeController=nil;
        [r removeObjectsForKeys:@[@"x",@"y"]];
        r[@"since"]=@(paletteClock());
        assert(paletteDeliver(@{@"ping":@YES})==VocoPaletteOnline);
        assert(paletteDeliver(r)==VocoPaletteAbsent && f.writes==1);
        Fixture *fresh=[Fixture new];
        fresh.bundleIdentifier=fakeApp.bundleIdentifier;
        fresh.editor=[[NSTextView alloc] initWithFrame:NSMakeRect(0,0,400,120)];
        fresh.markedRange=NSMakeRange(NSNotFound,0);
        activeController=(id)fresh;
        activated=paletteClock();
        assert(paletteDeliver(r)==VocoPaletteBlocked && fresh.writes==0);
        r[@"since"]=@(paletteClock());
        assert(paletteDeliver(r)==VocoPaletteSubmitted && fresh.writes==1);
        assert([fresh.editor.string isEqual:r[@"text"]] && f.writes==1);
        r[@"until"]=@0;
        assert(paletteDeliver(r)==VocoPaletteBlocked && fresh.writes==1);
        assert(![VocoPaletteController.alloc recognizedEvents:nil]);
        assert(![VocoPaletteController.alloc handleEvent:nil client:nil]);
        assert(!NSApp.keyWindow);
        dispatch_sync(paletteTraceQueue(),^{});
        NSString *path=[NSHomeDirectory() stringByAppendingPathComponent:@"Library/Logs/voco-palette.log"];
        NSString *trace=[NSString stringWithContentsOfFile:path encoding:NSUTF8StringEncoding error:nil];
        assert([trace containsString:@"id=00000000000004d2"]);
        for (NSString *reason in @[@"ping",@"session_inactive",@"session_never_activated",@"no_client",@"no_selection",@"composing",
              @"secure_input",@"session_after_recording",@"focus_changed",@"client_mismatch",
              @"click_missed_caret",@"insert_returned",@"expired"]) {
            assert([trace containsString:[@"reason=" stringByAppendingString:reason]]);
        }
        assert(![trace containsString:@"中文"] && ![trace containsString:@"test.editor"]);
        assert([NSFileManager.defaultManager attributesOfItemAtPath:path error:nil].filePosixPermissions==0600);
        puts("OK: correlated IMK diagnostics, 13 paths including session recovery, private file, no payload");
        puts("OK: offscreen native insertion, composition, secure input, target change, caret, expiry, passthrough");
    }
}
