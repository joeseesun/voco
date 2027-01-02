// [INPUT]: 接收主包内的正式签名面板和可选的更高版本。
// [OUTPUT]: 验证首次安装、重复注册、回滚和拒绝损坏的面板。
// [POS]: 注册回调只检查临时目录，不访问真实输入源。
// [PROTOCOL]: Update this header on change, then check AGENTS.md
#import "../Native/Palette/install.h"
#include <assert.h>

int main(int argc, const char **argv) {
    @autoreleasepool {
        assert(argc==2 || argc==3);
        NSURL *app=[NSURL fileURLWithPath:@(argv[1])];
        NSURL *folder=[NSURL fileURLWithPath:[NSTemporaryDirectory()
            stringByAppendingPathComponent:NSUUID.UUID.UUIDString] isDirectory:YES];
        NSURL *dest=[folder URLByAppendingPathComponent:@"Voco Palette.app"];
        NSFileManager *fm=NSFileManager.defaultManager;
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
