// [INPUT]: IMK 提供当前编辑会话。签名的 Voco 提供终稿、进程和交付时限。
// [OUTPUT]: 用 insertText 提交一次。组字、失焦、安全输入时不修改客户端。
// [POS]: 独立面板进程。放行所有键盘事件，不启动录音或读取正文。
// [PROTOCOL]: Update this header on change, then check AGENTS.md
#import <InputMethodKit/InputMethodKit.h>
#import <Carbon/Carbon.h>
#define VOCO_PALETTE_SERVER
#import "transport.h"

@interface VocoPaletteController : IMKInputController
@end
static __weak VocoPaletteController *activeController;
static double activated;
@implementation VocoPaletteController
- (NSUInteger)recognizedEvents:(id)sender { return 0; }
- (BOOL)handleEvent:(NSEvent *)event client:(id)sender { return NO; }
- (void)commitComposition:(id)sender {}
- (void)activateServer:(id)sender {
    [super activateServer:sender];
    activeController=self;
    activated=paletteClock();
}
- (void)deactivateServer:(id)sender {
    if (activeController==self) activeController=nil;
    [super deactivateServer:sender];
}
@end

// ==== 只查询选区长度和插入点。保留其他输入法正在组字的内容 ====
static BOOL paletteCurrent(NSDictionary *request, VocoPaletteController *owner, double activation) {
    return owner && owner==activeController && activation==activated && !IsSecureEventInputEnabled() &&
        [request[@"pid"] intValue]==NSWorkspace.sharedWorkspace.frontmostApplication.processIdentifier &&
        paletteClock()<[request[@"until"] doubleValue];
}
static VocoPaletteResult paletteDeliver(NSDictionary *request) {
    if ([request[@"ping"] boolValue]) return VocoPaletteOnline;
    NSString *text=request[@"text"];
    if (![text isKindOfClass:NSString.class] || !text.length) return VocoPaletteBlocked;
    VocoPaletteController *owner=activeController;
    double activation=activated;
    if (!owner) return VocoPaletteAbsent;
    if (!paletteCurrent(request,owner,activation)) return VocoPaletteBlocked;
    double since=[request[@"since"] doubleValue];
    if (since>0 && activation>since) return VocoPaletteBlocked;
    BOOL attempted=NO;
    @try {
        id<IMKTextInput,NSObject> client=owner.client;
        NSString *bid=NSWorkspace.sharedWorkspace.frontmostApplication.bundleIdentifier;
        if (!client || !bid.length || ![[client bundleIdentifier] isEqual:bid]) return VocoPaletteAbsent;
        NSRange marked=client.markedRange;
        if (marked.location!=NSNotFound && marked.length) return VocoPaletteBlocked;
        NSRange selection=client.selectedRange;
        if (selection.location==NSNotFound) return VocoPaletteAbsent;
        if (request[@"x"]) {
            NSRect caret=NSZeroRect;
            [client attributesForCharacterIndex:selection.location lineHeightRectangle:&caret];
            NSPoint click=NSMakePoint([request[@"x"] doubleValue],[request[@"y"] doubleValue]);
            // 自绘控件不提供 AX 输入框。点击需贴近光标所在行。
            if (caret.size.height<=0 || caret.size.height>90 ||
                fabs(NSMidY(caret)-click.y)>MAX(30,caret.size.height*1.6) ||
                click.x<NSMinX(caret)-48) return VocoPaletteBlocked;
        }
        if (!paletteCurrent(request,owner,activation)) return VocoPaletteBlocked;
        attempted=YES;
        [client insertText:text replacementRange:NSMakeRange(NSNotFound,0)];
        return VocoPaletteSubmitted;
    } @catch (NSException *exception) {
        return attempted ? VocoPaletteUncertain : VocoPaletteBlocked;
    }
}
#ifndef VOCO_PALETTE_TEST
static void paletteServe(int fd) {
    uint32_t length=0;
    if (!paletteLimits(fd) || !palettePeer(fd,@"ai.qiaomu.voco") ||
        !paletteBytes(fd,&length,sizeof(length),NO) || !length || length>paletteLimit) return;
    NSMutableData *data=[NSMutableData dataWithLength:length];
    if (!paletteBytes(fd,data.mutableBytes,length,NO)) return;
    id request=[NSJSONSerialization JSONObjectWithData:data options:0 error:nil];
    if (![request isKindOfClass:NSDictionary.class]) return;
    __block VocoPaletteResult result=VocoPaletteBlocked;
    dispatch_sync(dispatch_get_main_queue(),^{ result=paletteDeliver(request); });
    paletteBytes(fd,&result,sizeof(result),YES);
}
static BOOL paletteListen(void) {
    struct sockaddr_un address={0};
    if (!paletteAddress(&address)) return NO;
    int fd=socket(AF_UNIX,SOCK_STREAM,0);
    if (fd<0) return NO;
    struct stat st;
    if (!lstat(address.sun_path,&st)) {
        if (!S_ISSOCK(st.st_mode) || st.st_uid!=geteuid() ||
            !connect(fd,(struct sockaddr *)&address,sizeof(address)) || errno!=ECONNREFUSED) {
            close(fd); return NO;
        }
        unlink(address.sun_path);
        close(fd);
        fd=socket(AF_UNIX,SOCK_STREAM,0);
    }
    if (fd<0 || bind(fd,(struct sockaddr *)&address,sizeof(address)) ||
        chmod(address.sun_path,0600) || listen(fd,4)) { if (fd>=0) close(fd); return NO; }
    dispatch_async(dispatch_get_global_queue(QOS_CLASS_USER_INITIATED,0),^{
        for (;;) @autoreleasepool {
            int client=accept(fd,NULL,NULL);
            if (client<0) { if (errno==EINTR) continue; break; }
            paletteServe(client);
            close(client);
        }
        close(fd);
    });
    return YES;
}
int main(void) {
    @autoreleasepool {
        [NSApplication sharedApplication];
        NSBundle *bundle=NSBundle.mainBundle;
        static IMKServer *server;
        server=[[IMKServer alloc] initWithName:bundle.infoDictionary[@"InputMethodConnectionName"]
                              bundleIdentifier:bundle.bundleIdentifier];
        if (!server || !paletteListen()) return 1;
        [NSApp run];
    }
    return 0;
}
#endif
