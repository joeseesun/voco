// [INPUT]: 使用标准包内的 Sparkle 框架与隔离配置。测试清单由本地或正式 HTTPS 提供。
// [OUTPUT]: 验证清单签名、架构、版本、偏好开关和忙时延后重启。
// [POS]: 只查询更新信息。禁止展示窗口、下载安装包或操作真实听写会话。
// [PROTOCOL]: Update this header on change, then check AGENTS.md
#import <AppKit/AppKit.h>
#include <assert.h>
@interface TestState : NSObject
@property BOOL capturing,finishing,ready,active;
@property(nonatomic,strong) TestState *reader;
@end
@implementation TestState
@end
static TestState *g_native;
static BOOL g_quitting;
#import "../Native/voco_updates.h"

@interface Probe : VocoUpdates
@property BOOL finished;
@property NSInteger signature;
@property(nonatomic,copy) NSString *version;
@end
@implementation Probe
- (void)updater:(id)updater didAbortWithError:(NSError *)error {
    if (self.finished) return;
    NSLog(@"Sparkle rejected %@ %ld",error.domain,(long)error.code);
    self.signature = -error.code;
    self.finished = YES;
}
- (void)updater:(id)updater didFinishLoadingAppcast:(id)feed {
    [super updater:updater didFinishLoadingAppcast:feed];
    self.signature = [[feed valueForKey:@"signingValidationStatus"] integerValue];
    id item = [[feed valueForKey:@"items"] firstObject];
    self.version = [item valueForKey:@"displayVersionString"];
    NSError *error = nil;
    if (self.trustedFeed) assert([self updater:updater shouldProceedWithUpdate:item updateCheck:2 error:&error]);
    self.finished = YES;
}
@end

int main(int argc, const char *argv[]) {
    @autoreleasepool {
        [NSApplication sharedApplication];
        [NSApp setActivationPolicy:NSApplicationActivationPolicyProhibited];
        g_native = [TestState new];
        Probe *probe = [Probe new];
        assert([probe start]);
        NSMenu *menu = [NSMenu new];
        [probe addToMenu:menu];
        assert(menu.numberOfItems == 2);
        assert(!probe.controller.updater.automaticallyChecksForUpdates);
        [probe toggle:nil];
        assert(probe.controller.updater.automaticallyChecksForUpdates && probe.controller.updater.automaticallyDownloadsUpdates);
        [probe toggle:nil];
        assert(!probe.controller.updater.automaticallyChecksForUpdates && !probe.controller.updater.automaticallyDownloadsUpdates);
        __block int count = 0;
        g_native.capturing = YES;
        assert([probe updater:nil shouldPostponeRelaunchForUpdate:nil untilInvokingBlock:^{count++;}]);
        [probe resumeWhenIdle];
        assert(count == 0);
        g_native.capturing = NO;
        [probe resumeWhenIdle];
        [probe resumeWhenIdle];
        assert(count == 1);
        if (argc==2) {
            [probe.controller.updater checkForUpdateInformation];
            NSDate *end = [NSDate dateWithTimeIntervalSinceNow:30];
            while (!probe.finished && end.timeIntervalSinceNow>0) {
                [NSRunLoop.mainRunLoop runUntilDate:[NSDate dateWithTimeIntervalSinceNow:0.05]];
            }
            NSLog(@"Sparkle loaded=%d signature=%ld version=%@",probe.finished,(long)probe.signature,probe.version);
            assert(probe.finished);
            if (strcmp(argv[1],"invalid")==0) assert(!probe.trustedFeed && (probe.signature==2 || probe.signature==-3001 || probe.signature==-1000));
            else assert(probe.trustedFeed && probe.signature==1 && [probe.version isEqual:@(argv[1])]);
        }
        puts("OK: update controller, hidden check, idle restart");
    }
    return 0;
}
