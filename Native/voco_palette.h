// [INPUT]: install.h 校验面板包。Carbon 提供面板状态。终稿附带前台进程、录音起点或点击落点。
// [OUTPUT]: 默认安装并请求启用签名面板。停用后不再自动连接。用同一编号记录投递与回执。核验面板类别，提交一次，区分缺失、拒绝和回执丢失。
// [POS]: 仅主应用选择面板。键盘和其他面板保持原状。
// [PROTOCOL]: Update this header on change, then check AGENTS.md
#import "Palette/transport.h"
#import "Palette/install.h"
static NSString *const paletteID=@"ai.qiaomu.voco.palette";
static NSString *const paletteOff=@"VocoPaletteDisabled";
static NSString *const paletteRequested=@"VocoPaletteEnableRequested";
static BOOL paletteSelected;
static BOOL paletteVerified;
static id paletteProperty(id source, CFStringRef key) {
    return source ? (__bridge id)TISGetInputSourceProperty((__bridge TISInputSourceRef)source,key) : nil;
}
static id vocoPaletteSource(void) {
    NSDictionary *filter=@{(__bridge NSString *)kTISPropertyInputSourceID:paletteID};
    NSArray *sources=CFBridgingRelease(TISCreateInputSourceList((__bridge CFDictionaryRef)filter,true));
    for (id source in sources) {
        if ([paletteProperty(source,kTISPropertyBundleID) isEqual:paletteID] &&
            [paletteProperty(source,kTISPropertyInputSourceID) isEqual:paletteID] &&
            [paletteProperty(source,kTISPropertyInputSourceCategory) isEqual:(__bridge id)kTISCategoryPaletteInputSource])
            return source;
    }
    return nil;
}

static void vocoPaletteRefresh(void) {
    id source=vocoPaletteSource();
    paletteSelected=NO;
    if (!paletteVerified || !source || [NSUserDefaults.standardUserDefaults boolForKey:paletteOff]) return;
    if (![paletteProperty(source,kTISPropertyInputSourceIsEnabled) boolValue]) {
        voco_diag(@"palette permission pending");
        return;
    }
    if (![paletteProperty(source,kTISPropertyInputSourceIsSelected) boolValue] &&
        TISSelectInputSource((__bridge TISInputSourceRef)source)!=noErr) {
        voco_diag(@"palette selection unavailable");
        return;
    }
    paletteSelected=[paletteProperty(vocoPaletteSource(),kTISPropertyInputSourceIsSelected) boolValue];
    if (!paletteSelected) { voco_diag(@"palette selection pending"); return; }
    dispatch_after(dispatch_time(DISPATCH_TIME_NOW,NSEC_PER_SEC),dispatch_get_global_queue(QOS_CLASS_UTILITY,0),^{
        uint64_t token=clock_gettime_nsec_np(CLOCK_UPTIME_RAW);
        paletteTrace(token,@"send=ping");
        voco_diag(paletteExchange(@{@"ping":@YES,@"trace":@(token)})==VocoPaletteOnline ? @"palette connected" : @"palette not connected");
    });
}

// ==== 首次启动与菜单共用安装和授权路径。系统决定是否需要用户确认。 ====
static void vocoPaletteConnect(void) {
    NSUserDefaults *prefs=NSUserDefaults.standardUserDefaults;
    if (!paletteVerified || [prefs boolForKey:paletteOff]) return;
    id source=vocoPaletteSource();
    if (source && ![paletteProperty(source,kTISPropertyInputSourceIsEnabled) boolValue] &&
        ![prefs boolForKey:paletteRequested]) {
        // 拒绝授权或在系统中停用后，不在每次登录时重复请求。
        [prefs setBool:YES forKey:paletteRequested];
        if (TISEnableInputSource((__bridge TISInputSourceRef)source)!=noErr) {
            voco_diag(@"palette enable unavailable");
            return;
        }
    }
    vocoPaletteRefresh();
}

static BOOL vocoPalettePrepare(NSURL *app, NSURL *folder, BOOL manual) {
    NSUserDefaults *prefs=NSUserDefaults.standardUserDefaults;
    if (!manual && [prefs boolForKey:paletteOff]) return YES;
    NSURL *installed=[folder URLByAppendingPathComponent:@"Voco Palette.app"];
    BOOL registered=vocoPaletteSource()!=nil;
    paletteVerified=paletteSelected=NO;
    if (!registered || !paletteVersion(installed) || paletteVersion(installed)<paletteVersion(app)) {
        if (!paletteInstall(app,folder,^BOOL(NSURL *url){
            return TISRegisterInputSource((__bridge CFURLRef)url)==noErr;
        })) return NO;
    } else if (!paletteSigned(installed)) return NO;
    paletteVerified=YES;
    if (manual) [prefs setBool:NO forKey:paletteOff];
    if (manual || !registered) [prefs removeObjectForKey:paletteRequested];
    vocoPaletteConnect();
    if (!paletteSelected) {
        // 系统注册和启用可能延后可见。每次授权最多请求一次，不重复弹出授权。
        for (int seconds=2;seconds<=60;seconds+=2) {
            dispatch_after(dispatch_time(DISPATCH_TIME_NOW,seconds*NSEC_PER_SEC),dispatch_get_main_queue(),^{
                if (!paletteSelected) vocoPaletteConnect();
            });
        }
    }
    return YES;
}

static void vocoPaletteWatch(void) {
    if (![NSBundle.mainBundle.bundleIdentifier isEqual:@"ai.qiaomu.voco"]) return;
    [NSDistributedNotificationCenter.defaultCenter addObserverForName:(__bridge NSString *)kTISNotifyEnabledKeyboardInputSourcesChanged
        object:nil queue:NSOperationQueue.mainQueue usingBlock:^(NSNotification *note){ vocoPaletteConnect(); }];
    BOOL manual=[NSProcessInfo.processInfo.arguments containsObject:@"--enable-palette"];
    if (!vocoPalettePrepare(paletteEmbedded(),paletteFolder(),manual))
        voco_diag(@"palette installation unavailable");
}

static VocoPaletteResult vocoPaletteSubmit(uint64_t token,NSString *text,pid_t pid,double since,const CGPoint *point) {
    if (!paletteSelected) { paletteTrace(token,@"skip=not_selected"); return VocoPaletteAbsent; }
    if (IsSecureEventInputEnabled()) { paletteTrace(token,@"skip=secure_input"); return VocoPaletteBlocked; }
    if (pid<=0 || pid==getpid() || NSWorkspace.sharedWorkspace.frontmostApplication.processIdentifier!=pid) {
        paletteTrace(token,@"skip=focus_changed"); return VocoPaletteBlocked;
    }
    NSMutableDictionary *r=[@{@"trace":@(token),@"text":text,@"pid":@(pid),@"since":@(since),
        @"until":@(paletteClock()+paletteLifetime)} mutableCopy];
    if (point) {
        r[@"x"]=@(point->x);
        r[@"y"]=@(voco_flip_screen_point(*point).y);
    }
    VocoPaletteResult result=paletteExchange(r);
    voco_diag([NSString stringWithFormat:@"palette result=%u",result]);
    return result;
}
