// [INPUT]: 读取 Blood 的音色、音量和开关。加载应用内的单声道 WAV。
// [OUTPUT]: 临时加载其他音色供单次试听。试听与听写共用播放路径。切换时停止上一声。
// [POS]: 由 voco_mac.m 引入。在主线程保留当前的三个提示音。
// [PROTOCOL]: Update this header on change, then check AGENTS.md
typedef NS_ENUM(int32_t, VocoCue) { VocoCueStart, VocoCueStop, VocoCueCancel };

static BOOL g_sound_enabled = YES;
static int32_t g_sound_style = -1;
static float g_sound_volume;
static NSSound *g_sounds[3];
static NSSound *g_playing_cue;

static NSSound *voco_load_cue(NSString *directory, int32_t style, VocoCue cue) {
    NSArray *styles = @[@"bubble", @"wood", @"bell", @"pluck"];
    NSArray *events = @[@"start", @"stop", @"cancel"];
    // 经典保留原来的开始和结束音，取消时也用轻柔的水泡。
    if (style == 4 && cue != VocoCueCancel) {
        return [[NSSound soundNamed:cue == VocoCueStart ? @"Tink" : @"Pop"] copy];
    }
    NSString *name = [NSString stringWithFormat:@"%@-%@.wav", styles[style == 4 ? 0 : style], events[cue]];
    return [[NSSound alloc] initWithContentsOfFile:[directory stringByAppendingPathComponent:name] byReference:NO];
}

static void voco_set_sounds(BOOL enabled, int32_t style, int32_t level) {
    g_sound_enabled = enabled;
    g_sound_volume = level == 0 ? 0.09f : level == 2 ? 0.32f : 0.18f;
    if (!enabled || style != g_sound_style) {
        [g_playing_cue stop];
        g_playing_cue = nil;
    }
    if (!enabled || style == g_sound_style) return;
    g_sound_style = style >= 0 && style <= 4 ? style : 0;
    NSString *directory = [NSBundle.mainBundle.resourcePath stringByAppendingPathComponent:@"assets/sounds"];
    for (VocoCue i = VocoCueStart; i <= VocoCueCancel; i++) {
        g_sounds[i] = voco_load_cue(directory, g_sound_style, i);
    }
}

static void voco_play_cue(VocoCue cue) {
    if (!NSThread.isMainThread) {
        dispatch_async(dispatch_get_main_queue(), ^{ voco_play_cue(cue); });
        return;
    }
    if (!g_sound_enabled || cue < VocoCueStart || cue > VocoCueCancel) return;
    [g_playing_cue stop];
    g_playing_cue = g_sounds[cue];
    g_playing_cue.volume = g_sound_volume;
    [g_playing_cue play];
}

void voco_preview_sound(int32_t cue) {
    if (g_native.capturing || g_native.finishing || g_native.reader.active) return;
    voco_play_cue(cue);
}

void voco_preview_style(int32_t style, int32_t cue) {
    if (!g_sound_enabled || style < 0 || style > 4 || cue < 0 || cue > 2 ||
        g_native.capturing || g_native.finishing || g_native.reader.active) return;
    if (style == g_sound_style) { voco_play_cue((VocoCue)cue); return; }
    NSString *directory = [NSBundle.mainBundle.resourcePath stringByAppendingPathComponent:@"assets/sounds"];
    [g_playing_cue stop];
    g_playing_cue = voco_load_cue(directory, style, (VocoCue)cue);
    g_playing_cue.volume = g_sound_volume;
    [g_playing_cue play];
}
