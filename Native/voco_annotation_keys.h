// [INPUT]: 读取标注状态、修饰键事件、听写与标注键位。
// [OUTPUT]: 组合键取消时清除翻译首键。确认独按后启停录音。有标注时按配置分配双击，组合键撤销待定动作。
// [POS]: 由 VocoNative 引入。组合键和会话切换撤销待定单按。
// [PROTOCOL]: Update this header on change, then check AGENTS.md
- (void)resetAnnotationTap {
    [self.annotationTapTimer invalidate];
    self.annotationTapTimer = nil;
    self.annotationKeyArmed = NO;
    self.annotationSecondTap = NO;
}

- (void)markHotkeyChorded {
    self.translationPrefix=0;
    self.translationArmed=NO;
    [self resetAnnotationTap];
    self.hasLastTap = NO;
    if (self.hotkeyDown) {
        self.hotkeyChorded = YES;
        [self.hotkeyTimer invalidate];
        self.hotkeyTimer = nil;
        // 按住修饰键稍后再输入字母，仍是组合键，不交付误录内容。
        if (self.capturing && !self.finishing && self.activeTrigger == 2 && !self.locked)
            [self cancelSessionWithToast:nil];
    }
}

// ==== 独按修饰键。按下时取点，松开时确认没有组成快捷键 ====
- (BOOL)voiceAnnotationActive {
    return self.capturing && self.activeTrigger == VocoTriggerAnnotation;
}

- (void)toggleVoiceAnnotationAt:(NSPoint)location {
    if (self.finishing || self.ready || VocoAnnotationBoard.shared.pending) return;
    if (self.capturing) {
        if (!self.voiceAnnotationActive) return;
        [VocoAnnotationBoard.shared lockAt:voco_flip_screen_point(location)];
        [self finishListening];
        return;
    }
    [self disarmHold];
    self.hasLastTap = NO;
    [self beginCaptureWithTrigger:VocoTriggerAnnotation btn:0 locked:YES allowCopy:NO];
}

// ==== 各修饰键共用短按计时。仅同一物理键能连按 ====
- (BOOL)canUseMarkGesture {
    VocoAnnotationBoard *board = VocoAnnotationBoard.shared;
    return g_enabled && !self.capturing && !self.finishing && !self.ready &&
        !self.readRecordUntil && board.count && !board.pending && !board.editing;
}

- (void)copyMarkedScreens {
    // 离开事件回调后再检查权限和截屏。
    dispatch_async(dispatch_get_main_queue(), ^{
        if (![self canUseMarkGesture]) return;
        [VocoAnnotationBoard.shared copyScreenshotWithCompletion:^(NSString *message) {
            if (!self.capturing && !self.finishing && !self.ready && !self.reader.active)
                [self.hud toast:message];
        }];
    });
}

- (void)finishMarkTap:(CGKeyCode)code {
    BOOL second = self.annotationSecondTap;
    [self resetAnnotationTap];
    self.hasLastTap = NO;
    if (![self canUseMarkGesture]) return;
    if (second) {
        if (code == voco_hotkey_code(g_shot_hotkey)) [self copyMarkedScreens];
        else if (code == voco_hotkey_code(g_clear_hotkey)) [VocoAnnotationBoard.shared clearAll:nil];
        return;
    }
    __weak VocoNative *weak = self;
    self.annotationTapTimer = [NSTimer timerWithTimeInterval:0.35 repeats:NO block:^(NSTimer *timer) {
        VocoNative *s = weak;
        if (s.annotationTapTimer != timer) return;
        s.annotationTapTimer = nil;
        if (![s canUseMarkGesture]) return;
        if (code == voco_hotkey_code(g_hotkey_mode)) {
            if (g_hotkey_single_tap) [s beginCaptureWithTrigger:2 btn:0 locked:YES allowCopy:YES];
        } else if (code == voco_hotkey_code(g_annotation_hotkey)) {
            [s toggleVoiceAnnotationAt:s.annotationKeyPoint];
        }
    }];
    [[NSRunLoop mainRunLoop] addTimer:self.annotationTapTimer forMode:NSRunLoopCommonModes];
}

- (BOOL)handleAnnotationKey:(CGKeyCode)code flags:(CGEventFlags)flags location:(NSPoint)location {
    BOOL dictation = code == voco_hotkey_code(g_hotkey_mode);
    BOOL mark = code == voco_hotkey_code(g_annotation_hotkey) && !dictation;
    BOOL clear = code == voco_hotkey_code(g_clear_hotkey);
    BOOL shot = code == voco_hotkey_code(g_shot_hotkey);
    // 听写按下时启动长按计时，松开时才决定是否等待双击。
    if (dictation && self.hotkeyDown) return NO;
    if (self.hotkeyDown || (self.annotationKeyArmed && self.annotationTapCode != code)) {
        [self markHotkeyChorded];
        return NO;
    }
    if (self.annotationTapTimer && self.annotationTapCode != code) [self resetAnnotationTap];
    if (!dictation) self.hasLastTap = NO;
    BOOL gesture = (clear || shot) && (!dictation || g_hotkey_single_tap) &&
        [self canUseMarkGesture] && (!shot || VocoAnnotationBoard.shared.hasVisibleMarks);
    if (!mark && !gesture) {
        [self resetAnnotationTap];
        return NO;
    }
    CGEventFlags target = voco_hotkey_flag(mark ? g_annotation_hotkey : clear ? g_clear_hotkey : g_shot_hotkey);
    CGEventFlags modifiers = flags & (kCGEventFlagMaskCommand | kCGEventFlagMaskControl |
        kCGEventFlagMaskAlternate | kCGEventFlagMaskShift | kCGEventFlagMaskSecondaryFn);
    if (modifiers & target) {
        BOOL second = gesture && self.annotationTapCode == code && self.annotationTapTimer.valid &&
            self.annotationTapTimer.fireDate.timeIntervalSinceNow > 0;
        [self resetAnnotationTap];
        self.annotationTapCode = code;
        self.annotationSecondTap = second;
        self.annotationKeyArmed = modifiers == target && !self.finishing && !self.ready &&
            !VocoAnnotationBoard.shared.pending && (!self.capturing || self.voiceAnnotationActive);
        self.annotationKeyDownAt = CACurrentMediaTime();
        self.annotationKeyPoint = location;
        return !dictation;
    }
    if (self.annotationKeyArmed && !modifiers) {
        if (gesture && CACurrentMediaTime() - self.annotationKeyDownAt <= 0.28) {
            [self finishMarkTap:code];
        } else if (mark && !self.annotationSecondTap) {
            [self toggleVoiceAnnotationAt:self.annotationKeyPoint];
        }
    }
    self.annotationKeyArmed = NO;
    self.annotationSecondTap = NO;
    return !dictation;
}
