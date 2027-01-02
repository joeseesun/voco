// [INPUT]: 读取标准包内的 Sparkle 框架、签名清单配置和当前听写状态。
// [OUTPUT]: 菜单栏提供手动检查、后台开关和待安装提示。忙时延后重启。
// [POS]: 仅从自身签名包加载更新器。无框架的开发版与 NeuTTS 版不切换到标准版。
// [PROTOCOL]: Update this header on change, then check AGENTS.md
#pragma once

// ==== 只声明动态调用的接口。Blood 测试和本地包无需链接框架 ====
@protocol VocoUpdateItem <NSObject>
- (NSString *)displayVersionString;
@end
@protocol VocoUpdater <NSObject>
- (BOOL)startUpdater:(NSError **)error;
- (void)checkForUpdates;
- (void)checkForUpdateInformation;
@property(nonatomic) BOOL automaticallyChecksForUpdates;
@property(nonatomic) BOOL automaticallyDownloadsUpdates;
@end
@protocol VocoUpdateController <NSObject>
- (instancetype)initWithStartingUpdater:(BOOL)start updaterDelegate:(id)delegate userDriverDelegate:(id)driver;
@property(nonatomic,readonly) id<VocoUpdater> updater;
@end

@interface VocoUpdates : NSObject
@property(nonatomic,strong) id<VocoUpdateController> controller;
@property(nonatomic,copy) NSString *pendingVersion;
@property(nonatomic) BOOL trustedFeed;
@property(nonatomic,copy) void (^notify)(NSString *, int32_t);
@property(nonatomic,copy) void (^resumeInstall)(void);
- (BOOL)start;
- (void)addToMenu:(NSMenu *)menu;
- (void)check:(id)sender;
- (void)resumeWhenIdle;
- (void)refresh;
@end

static VocoUpdates *vocoUpdates;
static BOOL voco_update_busy(void) {
    return g_native.capturing || g_native.finishing || g_native.ready || g_native.reader.active;
}

@implementation VocoUpdates
- (BOOL)start {
    NSBundle *app = NSBundle.mainBundle;
    if (![app objectForInfoDictionaryKey:@"SUFeedURL"]) return NO;
    NSBundle *framework = [NSBundle bundleWithURL:[app.privateFrameworksURL URLByAppendingPathComponent:@"Sparkle.framework"]];
    NSError *error = nil;
    if (![framework loadAndReturnError:&error]) return NO;
    Class type = [framework classNamed:@"SPUStandardUpdaterController"];
    self.controller = [(id<VocoUpdateController>)[type alloc] initWithStartingUpdater:NO updaterDelegate:self userDriverDelegate:self];
    return [self.controller.updater startUpdater:&error];
}
- (void)addToMenu:(NSMenu *)menu {
    NSString *title = self.pendingVersion.length ? [NSString stringWithFormat:@"查看更新 · %@", self.pendingVersion] : @"检查更新…";
    [menu addItemWithTitle:title action:@selector(check:) keyEquivalent:@""].target = self;
    NSMenuItem *automatic = [menu addItemWithTitle:@"自动检查并下载更新" action:@selector(toggle:) keyEquivalent:@""];
    automatic.target = self;
    automatic.state = self.controller.updater.automaticallyChecksForUpdates && self.controller.updater.automaticallyDownloadsUpdates ? NSControlStateValueOn : NSControlStateValueOff;
}
- (void)refresh {
    id<VocoUpdater> updater = self.controller.updater;
    BOOL automatic = updater.automaticallyChecksForUpdates && updater.automaticallyDownloadsUpdates;
    NSString *message = self.pendingVersion.length ? [NSString stringWithFormat:@"发现新版本 %@",self.pendingVersion] :
        (automatic ? @"已开启自动更新" : @"仅手动检查");
    if (self.notify) self.notify(message, (automatic ? 16 : 0) | (self.pendingVersion.length ? 6 : 0));
}
- (void)toggle:(id)sender {
    id<VocoUpdater> updater = self.controller.updater;
    BOOL enabled = !(updater.automaticallyChecksForUpdates && updater.automaticallyDownloadsUpdates);
    updater.automaticallyChecksForUpdates = enabled;
    updater.automaticallyDownloadsUpdates = enabled;
    [self refresh];
}
- (void)check:(id)sender {
    [self.controller.updater checkForUpdates];
}
// Sparkle 允许签名错误时降级展示。Voco 只接受通过签名验证的本架构清单。
- (BOOL)updater:(id)updater mayPerformUpdateCheck:(NSInteger)check error:(NSError **)error {
    self.trustedFeed = NO;
    return YES;
}
- (void)updater:(id)updater didFinishLoadingAppcast:(id)feed {
    self.trustedFeed = [[feed valueForKey:@"signingValidationStatus"] integerValue] == 1;
}
- (BOOL)updater:(id)updater shouldProceedWithUpdate:(id)item updateCheck:(NSInteger)check error:(NSError **)error {
#if defined(__arm64__)
    NSString *arch = @"macos-arm64";
#else
    NSString *arch = @"macos-x86_64";
#endif
    NSString *version = [item displayVersionString];
    NSString *base = [NSString stringWithFormat:@"https://github.com/joeseesun/voco/releases/download/v%@/Voco-%@-%@",version,version,arch];
    NSString *url = [[item valueForKey:@"fileURL"] absoluteString];
    if (self.trustedFeed && ([url isEqual:[base stringByAppendingString:@".dmg"]] ||
        ([url hasPrefix:[base stringByAppendingString:@"-from-"]] && [url hasSuffix:@".delta"]))) return YES;
    if (error) *error = [NSError errorWithDomain:@"ai.qiaomu.voco.update" code:1
        userInfo:@{NSLocalizedDescriptionKey:@"更新清单签名或安装包架构不符"}];
    return NO;
}
- (BOOL)supportsGentleScheduledUpdateReminders { return YES; }
- (BOOL)standardUserDriverShouldHandleShowingScheduledUpdate:(id)item andInImmediateFocus:(BOOL)focus {
    return NO;
}
- (void)standardUserDriverWillHandleShowingUpdate:(BOOL)show forUpdate:(id)item state:(id)state {
    if (!show) self.pendingVersion = [item displayVersionString];
    [self refresh];
}
- (void)standardUserDriverWillFinishUpdateSession { self.pendingVersion = nil; [self refresh]; }
- (BOOL)updater:(id)updater willInstallUpdateOnQuit:(id)item immediateInstallationBlock:(void (^)(void))install {
    self.pendingVersion = [item displayVersionString];
    [self refresh];
    return NO;
}
- (BOOL)updater:(id)updater shouldPostponeRelaunchForUpdate:(id)item untilInvokingBlock:(void (^)(void))install {
    if (!voco_update_busy()) return NO;
    self.resumeInstall = install;
    return YES;
}
- (void)resumeWhenIdle {
    if (!self.resumeInstall || voco_update_busy() || g_quitting) return;
    void (^install)(void) = self.resumeInstall;
    self.resumeInstall = nil;
    install();
}
@end
