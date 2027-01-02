// [INPUT]: 读取 Carbon 的输入源类别、启用状态和当前键盘。
// [OUTPUT]: status 只读。register 只注册。select 只选择已启用面板。enable 注册并启用。disable 只停用它。
// [POS]: 本机安装工具。拒绝修改任何键盘输入源。
// [PROTOCOL]: Update this header on change, then check AGENTS.md
#import <Foundation/Foundation.h>
#import <Carbon/Carbon.h>
static NSString *const identifier = @"ai.qiaomu.voco.palette";
static id prop(TISInputSourceRef source, CFStringRef key) {
    return source ? (__bridge id)TISGetInputSourceProperty(source,key) : nil;
}
static NSString *keyboard(void) {
    TISInputSourceRef k=TISCopyCurrentKeyboardInputSource();
    NSString *s=[prop(k,kTISPropertyInputSourceID) copy];
    if (k) CFRelease(k);
    return s;
}
static NSArray *sources(void) {
    return CFBridgingRelease(TISCreateInputSourceList(NULL,true));
}
static void status(void) {
    printf("keyboard=%s\n",keyboard().UTF8String);
    for (id obj in sources()) {
        TISInputSourceRef source=(__bridge TISInputSourceRef)obj;
        NSString *name=prop(source,kTISPropertyInputSourceID);
        NSString *bid=prop(source,kTISPropertyBundleID);
        if (![identifier isEqual:name] && ![bid.lowercaseString containsString:@"wetype"] &&
            ![bid.lowercaseString containsString:@"tencent"] && ![prop(source,kTISPropertyInputSourceIsEnabled) boolValue]) continue;
        printf("%s %s enabled=%d selected=%d\n",name.UTF8String,
            [prop(source,kTISPropertyInputSourceCategory) UTF8String],
            [prop(source,kTISPropertyInputSourceIsEnabled) boolValue],
            [prop(source,kTISPropertyInputSourceIsSelected) boolValue]);
    }
}
int main(int argc, const char **argv) {
    @autoreleasepool {
        if (argc!=2) return 64;
        NSString *mode=@(argv[1]);
        if ([mode isEqual:@"status"]) { status(); return 0; }
        BOOL enable=[mode isEqual:@"enable"];
        BOOL registerOnly=[mode isEqual:@"register"];
        BOOL selectOnly=[mode isEqual:@"select"];
        if (!enable && !selectOnly && !registerOnly && ![mode isEqual:@"disable"]) return 64;
        NSString *before=keyboard();
        if (!before.length) return 2;
        if (enable || registerOnly) {
            NSURL *url=[NSURL fileURLWithPath:[@"~/Library/Input Methods/Voco Palette.app" stringByExpandingTildeInPath]];
            NSBundle *bundle=[NSBundle bundleWithURL:url];
            if (![bundle.bundleIdentifier isEqual:identifier] || ![bundle.infoDictionary[@"InputMethodType"] isEqual:@"palette"]) return 3;
            OSStatus err=TISRegisterInputSource((__bridge CFURLRef)url);
            printf("register=%d\n",(int)err);
            if (err) return 4;
            if (registerOnly) return [keyboard() isEqual:before] ? 0 : 8;
        }
        for (id obj in sources()) {
            TISInputSourceRef source=(__bridge TISInputSourceRef)obj;
            if (![prop(source,kTISPropertyInputSourceID) isEqual:identifier]) continue;
            if (![prop(source,kTISPropertyBundleID) isEqual:identifier] ||
                ![prop(source,kTISPropertyInputSourceCategory) isEqual:(__bridge id)kTISCategoryPaletteInputSource]) return 5;
            OSStatus err=noErr;
            if (enable || selectOnly) {
                if (selectOnly && ![prop(source,kTISPropertyInputSourceIsEnabled) boolValue]) return 9;
                if (![prop(source,kTISPropertyInputSourceIsEnabled) boolValue]) err=TISEnableInputSource(source);
                printf("enable=%d capable=%d selectable=%d\n",(int)err,
                    [prop(source,kTISPropertyInputSourceIsEnableCapable) boolValue],
                    [prop(source,kTISPropertyInputSourceIsSelectCapable) boolValue]);
                if (err) return 6;
                for (int i=0;i<25;i++) {
                    for (id item in sources()) {
                        TISInputSourceRef fresh=(__bridge TISInputSourceRef)item;
                        if (![prop(fresh,kTISPropertyInputSourceID) isEqual:identifier] ||
                            ![prop(fresh,kTISPropertyBundleID) isEqual:identifier] ||
                            ![prop(fresh,kTISPropertyInputSourceCategory) isEqual:(__bridge id)kTISCategoryPaletteInputSource] ||
                            ![prop(fresh,kTISPropertyInputSourceIsEnabled) boolValue]) continue;
                        if (![keyboard() isEqual:before]) return 8;
                        if (![prop(fresh,kTISPropertyInputSourceIsSelected) boolValue]) err=TISSelectInputSource(fresh);
                        printf("select=%d\n",(int)err);
                        return err || ![keyboard() isEqual:before] ? 6 : 0;
                    }
                    [NSThread sleepForTimeInterval:0.1];
                }
                return 9;
            } else {
                if ([prop(source,kTISPropertyInputSourceIsSelected) boolValue]) err=TISDeselectInputSource(source);
                if (!err && [prop(source,kTISPropertyInputSourceIsEnabled) boolValue]) err=TISDisableInputSource(source);
            }
            printf("change=%d keyboardUnchanged=%d\n",(int)err,[keyboard() isEqual:before]);
            status();
            return (err || ![keyboard() isEqual:before]) ? 6 : 0;
        }
        return 7;
    }
}
