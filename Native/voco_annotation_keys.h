// [INPUT]: 读取标注状态、修饰键事件、听写与标注键位。
// [OUTPUT]: 确认独按后启停录音。已有标注时，连按左 Option 清屏，右 Option 复制截图。
// [POS]: 由 VocoNative 引入。组合键和会话切换撤销待定单按。
// [PROTOCOL]: Update this header on change, then check AGENTS.md
- (void)resetAnnotationTap {
    [self.annotationTapTimer invalidate];
    self.annotationTapTimer = nil;
    self.annotationKeyArmed = NO;
    self.annotationSecondTap = NO;
}

- (void)markHotkeyChorded {
    self.translationArmed=NO;
    [self resetAnnotationTap];
    if (self.hotkeyDown && !self.capturing) {
        self.hotkeyChorded = YES;
        self.hasLastTap = NO;
        [self.hotkeyTimer invalidate];
        self.hotkeyTimer = nil;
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

// ==== 两侧 Option 共用短按计时，但只有同侧能连按 ====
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

- (void)finishOptionTap:(CGKeyCode)code {
    BOOL second = self.annotationSecondTap;
    [self resetAnnotationTap];
    self.hasLastTap = NO;
    if (![self canUseMarkGesture]) return;
    if (second) {
        if (code == voco_hotkey_code(0)) [self copyMarkedScreens];
        else [VocoAnnotationBoard.shared clearAll:nil];
        return;
    }
    __weak VocoNative *weak = self;
    self.annotationTapTimer = [NSTimer timerWithTimeInterval:0.35 repeats:NO block:^(NSTimer *timer) {
        VocoNative *s = weak;
        if (s.annotationTapTimer != timer) return;
        s.annotationTapTimer = nil;
        if (![s canUseMarkGesture]) return;
        if (g_hotkey_mode == 0 && code == voco_hotkey_code(0)) {
            if (g_hotkey_single_tap) [s beginCaptureWithTrigger:2 btn:0 locked:YES allowCopy:YES];
        } else if (code == voco_hotkey_code(g_annotation_hotkey)) {
            [s toggleVoiceAnnotationAt:s.annotationKeyPoint];
        }
    }];
    [[NSRunLoop mainRunLoop] addTimer:self.annotationTapTimer forMode:NSRunLoopCommonModes];
}

- (BOOL)handleAnnotationKey:(CGKeyCode)code flags:(CGEventFlags)flags location:(NSPoint)location {
    BOOL right = code == voco_hotkey_code(0);
    BOOL left = code == voco_hotkey_code(1);
    BOOL dictation = right && g_hotkey_mode == 0;
    // 右 Option 的长按、停录与松键仍走普通听写路径。
    if (dictation && self.hotkeyDown) return NO;
    if (self.hotkeyDown && self.annotationKeyArmed) {
        [self markHotkeyChorded];
        return YES;
    }
    BOOL gesture = [self canUseMarkGesture] && ((left && g_hotkey_mode != 1) ||
        (right && VocoAnnotationBoard.shared.hasVisibleMarks));
    BOOL markKey = code == voco_hotkey_code(g_annotation_hotkey) && voco_hotkey_flag(g_annotation_hotkey) != 0;
    if (!gesture && !markKey) {
        BOOL armed = self.annotationKeyArmed;
        [self resetAnnotationTap];
        return armed;
    }
    if (self.hotkeyDown || (left && self.rightOptionDown) ||
        (self.annotationKeyArmed && self.annotationTapCode != code)) {
        [self markHotkeyChorded];
        return YES;
    }
    CGEventFlags target = gesture ? kCGEventFlagMaskAlternate : voco_hotkey_flag(g_annotation_hotkey);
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
            [self finishOptionTap:code];
        } else if (markKey && !self.annotationSecondTap) {
            [self toggleVoiceAnnotationAt:self.annotationKeyPoint];
        }
    }
    self.annotationKeyArmed = NO;
    self.annotationSecondTap = NO;
    return YES;
}
