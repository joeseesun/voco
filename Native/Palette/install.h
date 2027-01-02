// [INPUT]: 主包内的面板、用户输入源目录和系统注册回调。
// [OUTPUT]: 校验签名后安装或升级。注册失败时还原原目录。
// [POS]: 只由菜单操作触发。启用与选择交给 voco_palette.h。
// [PROTOCOL]: Update this header on change, then check AGENTS.md
#import <Foundation/Foundation.h>
#import <Security/Security.h>
#include <stdio.h>

static NSURL *paletteEmbedded(void) {
    return [NSBundle.mainBundle.bundleURL URLByAppendingPathComponent:@"Contents/Helpers/Voco Palette.app"];
}
static NSURL *paletteFolder(void) {
    return [NSURL fileURLWithPath:[@"~/Library/Input Methods" stringByExpandingTildeInPath] isDirectory:YES];
}
static NSInteger paletteVersion(NSURL *app) {
    NSURL *info=[app URLByAppendingPathComponent:@"Contents/Info.plist"];
    NSDictionary *p=[NSDictionary dictionaryWithContentsOfURL:info error:nil];
    if (![p[@"CFBundleIdentifier"] isEqual:@"ai.qiaomu.voco.palette"] ||
        ![p[@"TISInputSourceID"] isEqual:@"ai.qiaomu.voco.palette"] ||
        ![p[@"InputMethodType"] isEqual:@"palette"]) return 0;
    return [p[@"CFBundleVersion"] integerValue];
}
static BOOL paletteSigned(NSURL *app) {
    SecStaticCodeRef code=NULL;
    SecRequirementRef rule=NULL;
    CFStringRef req=CFSTR("anchor apple generic and certificate leaf[subject.OU] = \"BRCU3DPFH4\" and identifier \"ai.qiaomu.voco.palette\"");
    BOOL ok=SecStaticCodeCreateWithPath((__bridge CFURLRef)app,0,&code)==errSecSuccess &&
        SecRequirementCreateWithString(req,0,&rule)==errSecSuccess &&
        SecStaticCodeCheckValidity(code,kSecCSStrictValidate|kSecCSCheckAllArchitectures,rule)==errSecSuccess;
    if (code) CFRelease(code);
    if (rule) CFRelease(rule);
    return ok;
}

static BOOL paletteInstall(NSURL *app, NSURL *folder, BOOL (^registerApp)(NSURL *)) {
    NSFileManager *fm=NSFileManager.defaultManager;
    if (!paletteSigned(app) || paletteVersion(app)<1 ||
        ![fm createDirectoryAtURL:folder withIntermediateDirectories:YES attributes:nil error:nil]) return NO;
    NSURL *dest=[folder URLByAppendingPathComponent:@"Voco Palette.app"];
    BOOL installed=[fm fileExistsAtPath:dest.path];
    if (installed) {
        if ([fm destinationOfSymbolicLinkAtPath:dest.path error:nil] ||
            !paletteSigned(dest) || paletteVersion(dest)<1) return NO;
        if (paletteVersion(dest)>=paletteVersion(app)) return registerApp(dest);
    }
    // 在同一卷暂存，首次安装禁止覆盖并发写入的文件。
    NSURL *dir=[fm URLForDirectory:NSItemReplacementDirectory inDomain:NSUserDomainMask
                 appropriateForURL:folder create:YES error:nil];
    if (!dir) return NO;
    NSURL *stage=[dir URLByAppendingPathComponent:@"Voco Palette.app"];
    BOOL ok=NO;
    if ([fm copyItemAtURL:app toURL:stage error:nil] && paletteSigned(stage) &&
        !renamex_np(stage.fileSystemRepresentation,dest.fileSystemRepresentation,
                    installed ? RENAME_SWAP : RENAME_EXCL)) {
        ok=registerApp(dest);
        if (!ok && renamex_np(dest.fileSystemRepresentation,stage.fileSystemRepresentation,
                             installed ? RENAME_SWAP : RENAME_EXCL)) return NO;
    }
    [fm removeItemAtURL:dir error:nil];
    return ok;
}
