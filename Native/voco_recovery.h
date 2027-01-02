// [INPUT]: 复用私有文件原子写入。依赖 AppKit。接收停录后的 WAV、最近输入快照和用户指定的本地目录。
// [OUTPUT]: 单句复用同一恢复文件，意外退出后按待重试录音读取。在主线程按录音编号重试。仅显式开启后写本地恢复文件并允许打开目录。
// [POS]: 正常识别完成后移除对应录音。新录音不替换待重试项。
// [PROTOCOL]: Update this header on change, then check AGENTS.md
#import <AppKit/AppKit.h>
#import "voco_private.h"

static NSMutableDictionary<NSString *,NSData *> *g_recordings;
static NSMutableDictionary<NSString *,NSString *> *g_waiting_history;
static NSString *g_recovery_dir;
static BOOL g_recovery_error;
static NSString *const kHistoryFile = @"recent.json";

static BOOL voco_recovery_available(void) {
    struct stat st;
    return g_recovery_dir.length && !lstat(g_recovery_dir.fileSystemRepresentation,&st) &&
        S_ISDIR(st.st_mode) && st.st_uid == getuid() && !(st.st_mode & 0077);
}

static BOOL voco_private_write(NSString *name, NSData *data) {
    if (!g_recovery_dir) return YES;
    NSString *path = [g_recovery_dir stringByAppendingPathComponent:name];
    if (!voco_recovery_available() || !voco_save_private(path,data)) {
        g_recovery_error = YES;
        return NO;
    }
    return YES;
}

static void voco_remove_file(NSString *name) {
    if (!g_recovery_dir || !name) return;
    if (!voco_recovery_available()) { g_recovery_error = YES; return; }
    NSString *path = [g_recovery_dir stringByAppendingPathComponent:name];
    if (unlink(path.fileSystemRepresentation) && errno != ENOENT) g_recovery_error = YES;
}

static NSArray<NSString *> *voco_recording_keys(void) {
    return [g_recordings.allKeys sortedArrayUsingSelector:@selector(compare:)];
}

static BOOL vocoProtectLong;
static NSString *vocoCheckpointKey;
static NSString *voco_recording_name(void) {
    return [NSString stringWithFormat:@"%013lld-%@.wav",
        (long long)(NSDate.date.timeIntervalSince1970 * 1000), NSUUID.UUID.UUIDString];
}
static void voco_clear_checkpoint(void) {
    voco_remove_file(vocoCheckpointKey);
    vocoCheckpointKey=nil;
}
static void voco_checkpoint(NSData *wav) {
    if (!vocoProtectLong || !g_recovery_dir || wav.length<3244) return;
    if (!vocoCheckpointKey) vocoCheckpointKey=voco_recording_name();
    voco_private_write(vocoCheckpointKey,wav);
}

static NSString *voco_stage_recording(NSData *wav) {
    if (wav.length < 3244) return nil;
    if (!g_recordings) g_recordings = [NSMutableDictionary dictionary];
    NSString *key=vocoCheckpointKey ?: voco_recording_name();
    vocoCheckpointKey=nil;
    g_recordings[key] = wav;
    voco_private_write(key,wav);
    return key;
}

static void voco_drop_recording(NSString *key) {
    if (!key) return;
    [g_recordings removeObjectForKey:key];
    [g_waiting_history removeObjectForKey:key];
    voco_remove_file(key);
}

void voco_configure_recovery(const char *directory, int32_t enabled) {
    NSString *path = @(directory ?: "");
    if (!path.length) return;
    NSFileManager *fm = NSFileManager.defaultManager;
    vocoProtectLong = enabled==2;
    if (!vocoProtectLong) voco_clear_checkpoint();
    g_recovery_error = NO;
    g_recovery_dir = nil;
    if (!g_recordings) g_recordings = [NSMutableDictionary dictionary];
    if (![fm fileExistsAtPath:path] && !enabled) return;
    if (enabled && ![fm createDirectoryAtPath:path withIntermediateDirectories:YES
        attributes:@{NSFilePosixPermissions:@0700} error:nil]) {
        g_recovery_error = YES;
        return;
    }
    struct stat st;
    if (lstat(path.fileSystemRepresentation,&st) || !S_ISDIR(st.st_mode) || st.st_uid != getuid() ||
        chmod(path.fileSystemRepresentation,0700)) {
        g_recovery_error = YES;
        return;
    }
    g_recovery_dir = path;
    NSArray *files = [fm contentsOfDirectoryAtPath:path error:nil];
    if (!files) g_recovery_error = YES;
    for (NSString *key in files) {
        if ([key isEqual:vocoCheckpointKey]) continue;
        BOOL audio = [key hasSuffix:@".wav"] && key.length == 54;
        if (!audio && ![key isEqual:kHistoryFile]) continue;
        if (!enabled) { voco_remove_file(key); continue; }
        if (!audio) continue;
        NSString *file = [path stringByAppendingPathComponent:key];
        if (lstat(file.fileSystemRepresentation,&st) || !S_ISREG(st.st_mode)) continue;
        NSData *wav = [NSData dataWithContentsOfFile:file options:NSDataReadingMappedIfSafe error:nil];
        if (wav.length >= 3244 && !memcmp(wav.bytes,"RIFF",4)) g_recordings[key] = wav;
        else g_recovery_error = YES;
    }
    if (!enabled) g_recovery_dir = nil;
    else {
        NSSet *existing = [NSSet setWithArray:files ?: @[]];
        for (NSString *key in g_recordings) {
            if (![existing containsObject:key]) voco_private_write(key,g_recordings[key]);
        }
    }
}

// ==== 只打开当前保留目录。目录被移走或换成链接时不跟随。 ====
static NSURL *voco_recovery_folder_url(void) {
    if (!voco_recovery_available()) return nil;
    return [NSURL fileURLWithPath:g_recovery_dir isDirectory:YES];
}

int32_t voco_open_recovery_folder(void) {
    NSURL *folder = voco_recovery_folder_url();
    return folder && [NSWorkspace.sharedWorkspace openURL:folder];
}

int32_t voco_recovery_count(void) { return (int32_t)g_recordings.count; }
int32_t voco_recovery_error(void) { return g_recovery_error; }
