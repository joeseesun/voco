// [INPUT]: IMK 提供当前编辑会话。签名的 Voco 提供终稿、进程和交付时限。
// [OUTPUT]: 按编号记录会话和拒绝原因。用 insertText 提交一次。组字、失焦、安全输入时不修改客户端。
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
static NSString *paletteInvalid(NSDictionary *request, VocoPaletteController *owner, double activation) {
    if (owner!=activeController || activation!=activated) return @"session_changed";
    if (IsSecureEventInputEnabled()) return @"secure_input";
    if ([request[@"pid"] intValue]!=NSWorkspace.sharedWorkspace.frontmostApplication.processIdentifier)
        return @"focus_changed";
    return paletteClock()>=[request[@"until"] doubleValue] ? @"expired" : nil;
}
static VocoPaletteResult paletteDeliver(NSDictionary *request) {
    uint64_t token=[request[@"trace"] unsignedLongLongValue];
    VocoPaletteResult (^finish)(VocoPaletteResult,NSString *)=^VocoPaletteResult(VocoPaletteResult code,NSString *reason){
        paletteTrace(token,[NSString stringWithFormat:@"result=%u reason=%@",code,reason]);
        return code;
    };
    if ([request[@"ping"] boolValue]) return finish(VocoPaletteOnline,@"ping");
    NSString *text=request[@"text"];
    if (![text isKindOfClass:NSString.class] || !text.length) return finish(VocoPaletteBlocked,@"empty_text");
    VocoPaletteController *owner=activeController;
    double activation=activated;
    if (!owner) return finish(VocoPaletteAbsent,activation>0 ? @"session_inactive" : @"session_never_activated");
    NSString *reason=paletteInvalid(request,owner,activation);
    if (reason) return finish(VocoPaletteBlocked,reason);
    double since=[request[@"since"] doubleValue];
    if (since>0 && activation>since) return finish(VocoPaletteBlocked,@"session_after_recording");
    NSString *step=@"client";
    @try {
        id<IMKTextInput,NSObject> client=owner.client;
        if (!client) return finish(VocoPaletteAbsent,@"no_client");
        NSString *bid=NSWorkspace.sharedWorkspace.frontmostApplication.bundleIdentifier;
        if (!bid.length) return finish(VocoPaletteAbsent,@"no_front_bundle");
        if (![[client bundleIdentifier] isEqual:bid]) return finish(VocoPaletteAbsent,@"client_mismatch");
        step=@"marked_range";
        NSRange marked=client.markedRange;
        if (marked.location!=NSNotFound && marked.length) return finish(VocoPaletteBlocked,@"composing");
        step=@"selection";
        NSRange selection=client.selectedRange;
        if (selection.location==NSNotFound) return finish(VocoPaletteAbsent,@"no_selection");
        if (request[@"x"]) {
            step=@"caret";
            NSRect caret=NSZeroRect;
            [client attributesForCharacterIndex:selection.location lineHeightRectangle:&caret];
            NSPoint click=NSMakePoint([request[@"x"] doubleValue],[request[@"y"] doubleValue]);
            if (caret.size.height<=0 || caret.size.height>90) return finish(VocoPaletteBlocked,@"invalid_caret");
            if (fabs(NSMidY(caret)-click.y)>MAX(30,caret.size.height*1.6) || click.x<NSMinX(caret)-48)
                return finish(VocoPaletteBlocked,@"click_missed_caret");
        }
        reason=paletteInvalid(request,owner,activation);
        if (reason) return finish(VocoPaletteBlocked,[@"before_insert_" stringByAppendingString:reason]);
        step=@"insert";
        [client insertText:text replacementRange:NSMakeRange(NSNotFound,0)];
        return finish(VocoPaletteSubmitted,@"insert_returned");
    } @catch (NSException *exception) {
        return finish([step isEqual:@"insert"] ? VocoPaletteUncertain : VocoPaletteBlocked,
                      [step stringByAppendingString:@"_exception"]);
    }
}
#ifndef VOCO_PALETTE_TEST
static void paletteServe(int fd) {
    uint32_t length=0;
    if (!paletteLimits(fd) || !palettePeer(fd,@"ai.qiaomu.voco") ||
        !paletteBytes(fd,&length,sizeof(length),NO) || !length || length>paletteLimit) { paletteTrace(0,@"receive=peer_or_header_failed"); return; }
    NSMutableData *data=[NSMutableData dataWithLength:length];
    if (!paletteBytes(fd,data.mutableBytes,length,NO)) { paletteTrace(0,@"receive=body_failed"); return; }
    id request=[NSJSONSerialization JSONObjectWithData:data options:0 error:nil];
    if (![request isKindOfClass:NSDictionary.class]) { paletteTrace(0,@"receive=bad_json"); return; }
    uint64_t token=[request[@"trace"] unsignedLongLongValue];
    paletteTrace(token,@"receive=authenticated");
    __block VocoPaletteResult result=VocoPaletteBlocked;
    dispatch_sync(dispatch_get_main_queue(),^{ result=paletteDeliver(request); });
    if (!paletteBytes(fd,&result,sizeof(result),YES)) paletteTrace(token,@"reply=failed");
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
        paletteTrace(0,@"server=listening");
        [NSApp run];
    }
    return 0;
}
#endif
