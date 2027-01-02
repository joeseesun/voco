// [INPUT]: 读取定制包的 NeuTTS 插件和当前用户的引擎目录。
// [OUTPUT]: 验证插件身份、代码和资源。替换应用前保留独立副本。
// [POS]: 设置和朗读共用同一版本。备份失败时暂停更新。
// [PROTOCOL]: Update this header on change, then check AGENTS.md
#pragma once
#import <Security/Security.h>

static NSString *voco_neu_embedded(void) {
    return [NSBundle.mainBundle.builtInPlugInsPath stringByAppendingPathComponent:@"NeuTTS.bundle"];
}

static NSString *voco_neu_saved(void) {
    return [voco_support_dir() stringByAppendingPathComponent:@"engines/NeuTTS-2.0.1.bundle"];
}

static BOOL voco_neu_valid(NSString *path) {
#if defined(__arm64__)
    if (!path || ![NSFileManager.defaultManager fileExistsAtPath:path]) return NO;
    NSURL *url = [NSURL fileURLWithPath:path isDirectory:YES];
    SecStaticCodeRef code = NULL;
    SecRequirementRef rule = NULL;
    CFStringRef spec = CFSTR("identifier \"ai.qiaomu.voco.neutts\" and anchor apple generic "
        "and certificate leaf[subject.OU] = \"BRCU3DPFH4\" "
        "and certificate leaf[field.1.2.840.113635.100.6.1.13] exists "
        "and info[CFBundleVersion] = \"2.0.1\"");
    BOOL valid = SecStaticCodeCreateWithPath((__bridge CFURLRef)url, kSecCSDefaultFlags, &code) == errSecSuccess &&
        SecRequirementCreateWithString(spec,kSecCSDefaultFlags,&rule) == errSecSuccess &&
        SecStaticCodeCheckValidity(code,kSecCSStrictValidate | kSecCSCheckAllArchitectures,rule) == errSecSuccess;
    if (code) CFRelease(code);
    if (rule) CFRelease(rule);
    return valid;
#else
    return NO;
#endif
}

static NSString *voco_neu_plugin(void) {
    NSString *embedded = voco_neu_embedded();
    if (voco_neu_valid(embedded)) return embedded;
    NSString *saved = voco_neu_saved();
    return voco_neu_valid(saved) ? saved : nil;
}

int32_t voco_has_neutts(void) {
    @autoreleasepool { return voco_neu_plugin() != nil; }
}

// ==== 同版本优先保留含离线词典的副本。先验签临时目录，再原子替换 ====
static BOOL voco_preserve_neu(NSString *source, NSString *dest) {
    NSFileManager *fm = NSFileManager.defaultManager;
    if (![fm fileExistsAtPath:source]) return YES;
    if (!voco_neu_valid(source)) return NO;
    NSString *data = @"Contents/Resources/neutts/neutts-data/zh_g2p.bin";
    if (voco_neu_valid(dest) && (![fm fileExistsAtPath:[source stringByAppendingPathComponent:data]] ||
        [fm fileExistsAtPath:[dest stringByAppendingPathComponent:data]])) return YES;
    NSString *dir = dest.stringByDeletingLastPathComponent;
    if (![fm createDirectoryAtPath:dir withIntermediateDirectories:YES
        attributes:@{NSFilePosixPermissions:@0700} error:nil]) return NO;
    NSString *tmp = [dir stringByAppendingPathComponent:[NSUUID.UUID.UUIDString stringByAppendingPathExtension:@"bundle"]];
    @try {
        if (![fm copyItemAtPath:source toPath:tmp error:nil] || !voco_neu_valid(tmp)) return NO;
        unsigned flags = [fm fileExistsAtPath:dest] ? RENAME_SWAP : RENAME_EXCL;
        if (renamex_np(tmp.fileSystemRepresentation,dest.fileSystemRepresentation,flags)) return NO;
        return voco_neu_valid(dest);
    } @finally {
        [fm removeItemAtPath:tmp error:nil];
    }
}
