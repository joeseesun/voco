// [INPUT]: 离屏 NSTextView、模拟 IMK 会话和安全输入状态。
// [OUTPUT]: 验证文本插入、组字保留、失焦、时限和光标落点。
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
@end
@implementation Fixture
- (id)client { return self; }
- (pid_t)processIdentifier { return 1412; }
- (NSRange)selectedRange { return self.editor.selectedRange; }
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
        NSMutableDictionary *r=[@{@"text":@"中文🎙️\nVoco",@"pid":@1412,@"until":@(paletteClock()+10)} mutableCopy];
        assert(paletteDeliver(r)==VocoPaletteAbsent);
        activeController=(id)f;
        activated=paletteClock();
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
        r[@"until"]=@0;
        assert(paletteDeliver(r)==VocoPaletteBlocked && f.writes==1);
        assert(![VocoPaletteController.alloc recognizedEvents:nil]);
        assert(![VocoPaletteController.alloc handleEvent:nil client:nil]);
        assert(!NSApp.keyWindow);
        puts("OK: offscreen native insertion, composition, secure input, target change, caret, expiry, passthrough");
    }
}
