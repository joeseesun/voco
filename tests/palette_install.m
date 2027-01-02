// [INPUT]: 接收主包内的正式签名面板和可选的更高版本。
// [OUTPUT]: 模拟启动、系统确认、停用和重新启用。验证首次安装、重复注册、回滚和拒绝损坏的面板。
// [POS]: 注册回调只检查临时目录，不访问真实输入源。
// [PROTOCOL]: Update this header on change, then check AGENTS.md
#import <AppKit/AppKit.h>
#import <Carbon/Carbon.h>
static NSMutableDictionary *panel;
static int enables, selections;
static BOOL mockRegistered, denied;
static CFArrayRef mockSources(void) {
    return (CFArrayRef)CFBridgingRetain(mockRegistered ? @[panel] : @[]);
}
static OSStatus mockEnable(void) {
    enables++;
    if (denied) return paramErr;
    panel[(__bridge id)kTISPropertyInputSourceIsEnabled]=@YES;
    return noErr;
}
static OSStatus mockSelect(void) {
    selections++;
    panel[(__bridge id)kTISPropertyInputSourceIsSelected]=@YES;
    return noErr;
}
#define TISCreateInputSourceList(...) mockSources()
#define TISGetInputSourceProperty(ref,key) ((__bridge void *)panel[(__bridge id)(key)])
#define TISRegisterInputSource(url) (mockRegistered=YES,noErr)
#define TISEnableInputSource(ref) mockEnable()
#define TISSelectInputSource(ref) mockSelect()
#define voco_diag(...) ((void)0)
#define voco_flip_screen_point(pt) (pt)
#import "../Native/voco_palette.h"
#include <assert.h>

int main(int argc, const char **argv) {
    @autoreleasepool {
        assert(argc==2 || argc==3);
        NSURL *app=[NSURL fileURLWithPath:@(argv[1])];
        NSURL *folder=[NSURL fileURLWithPath:[NSTemporaryDirectory()
            stringByAppendingPathComponent:NSUUID.UUID.UUIDString] isDirectory:YES];
        NSURL *dest=[folder URLByAppendingPathComponent:@"Voco Palette.app"];
        NSFileManager *fm=NSFileManager.defaultManager;
        panel=[@{(__bridge id)kTISPropertyBundleID:paletteID,
                 (__bridge id)kTISPropertyInputSourceID:paletteID,
                 (__bridge id)kTISPropertyInputSourceCategory:(__bridge id)kTISCategoryPaletteInputSource} mutableCopy];
        NSUserDefaults *prefs=NSUserDefaults.standardUserDefaults;
        [prefs setBool:YES forKey:paletteOff];
        assert(vocoPalettePrepare(app,folder,NO) && !mockRegistered && !enables && !selections);
        [prefs removeObjectForKey:paletteOff];
        denied=YES;
        assert(vocoPalettePrepare(app,folder,NO) && mockRegistered && enables==1 && !selections);
        assert(vocoPalettePrepare(app,folder,NO) && enables==1 && !selections);
        denied=NO;
        assert(vocoPalettePrepare(app,folder,YES) && paletteSelected && enables==2 && selections==1);
        [prefs setBool:YES forKey:paletteOff];
        panel[(__bridge id)kTISPropertyInputSourceIsSelected]=@NO;
        paletteSelected=NO;
        vocoPaletteConnect();
        assert(!paletteSelected && selections==1);
        [prefs removeObjectForKey:paletteOff];
        assert(vocoPalettePrepare(app,folder,NO) && paletteSelected && selections==2);
        [prefs removeObjectForKey:paletteRequested];
        mockRegistered=NO;
        assert([fm removeItemAtURL:dest error:nil]);
        assert(vocoPalettePrepare(app,folder,NO) && paletteSelected && mockRegistered);
        assert([fm removeItemAtURL:dest error:nil]);
        __block NSInteger calls=0;
        BOOL (^reject)(NSURL *)=^BOOL(NSURL *url){ calls++; return NO; };
        BOOL (^accept)(NSURL *)=^BOOL(NSURL *url){
            calls++;
            return [url.path isEqual:dest.path] && paletteSigned(url);
        };
        assert(!paletteInstall(app,folder,reject) && calls==1);
        assert(![fm fileExistsAtPath:dest.path]);
        assert(paletteInstall(app,folder,accept) && calls==2);
        assert(paletteInstall(app,folder,accept) && calls==3);
        if (argc==3) {
            NSURL *update=[NSURL fileURLWithPath:@(argv[2])];
            assert(paletteVersion(update)>paletteVersion(app));
            assert(!paletteInstall(update,folder,reject) && calls==4);
            assert(paletteVersion(dest)==paletteVersion(app));
            assert(paletteInstall(update,folder,accept));
            assert(paletteInstall(app,folder,accept));
            assert(paletteVersion(dest)==paletteVersion(update));
        }
        NSInteger before=calls;
        NSURL *icon=[dest URLByAppendingPathComponent:@"Contents/Resources/Voco.png"];
        assert([fm removeItemAtURL:icon error:nil]);
        assert(!paletteInstall(app,folder,accept) && calls==before);
        assert(!paletteInstall(dest,folder,accept) && calls==before);
        assert([fm removeItemAtURL:folder error:nil]);
        puts("OK: isolated signed Palette installation, registration rollback and tamper rejection");
    }
}
