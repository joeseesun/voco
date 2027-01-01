// [INPUT]: 读取标注状态、修饰键事件、听写与标注键位。
// [OUTPUT]: 确认独按后启停录音。已有标注时，连按左 Option 清屏。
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

// ==== 清屏固定为左 Option。已有标注时才等待第二次短按。 ====
- (BOOL)canClearByOption {
    VocoAnnotationBoard *board = VocoAnnotationBoard.shared;
    return g_enabled && g_hotkey_mode != 1 && !self.capturing && !self.finishing && !self.ready &&
        !self.readRecordUntil && board.count && !board.pending && !board.editing;
}

- (void)waitForSecondOptionTap {
    __weak VocoNative *weak = self;
    self.annotationTapTimer = [NSTimer timerWithTimeInterval:0.35 repeats:NO block:^(NSTimer *timer) {
        VocoNative *s = weak;
        if (s.annotationTapTimer != timer) return;
        s.annotationTapTimer = nil;
        if (g_annotation_hotkey == 1 && [s canClearByOption]) {
            [s toggleVoiceAnnotationAt:s.annotationKeyPoint];
        }
    }];
    [[NSRunLoop mainRunLoop] addTimer:self.annotationTapTimer forMode:NSRunLoopCommonModes];
}

- (BOOL)handleAnnotationKey:(CGKeyCode)code flags:(CGEventFlags)flags location:(NSPoint)location {
    BOOL clearKey = code == voco_hotkey_code(1) && [self canClearByOption];
    BOOL markKey = code == voco_hotkey_code(g_annotation_hotkey) && voco_hotkey_flag(g_annotation_hotkey) != 0;
    if (!clearKey && !markKey) {
        BOOL armed = self.annotationKeyArmed;
        [self resetAnnotationTap];
        return armed;
    }
    if (self.hotkeyDown || (clearKey && self.rightOptionDown)) {
        [self markHotkeyChorded];
        return YES;
    }
    CGEventFlags target = clearKey ? kCGEventFlagMaskAlternate : voco_hotkey_flag(g_annotation_hotkey);
    CGEventFlags modifiers = flags & (kCGEventFlagMaskCommand | kCGEventFlagMaskControl |
        kCGEventFlagMaskAlternate | kCGEventFlagMaskShift | kCGEventFlagMaskSecondaryFn);
    if (modifiers & target) {
        BOOL second = clearKey && self.annotationTapTimer.valid && self.annotationTapTimer.fireDate.timeIntervalSinceNow > 0;
        [self resetAnnotationTap];
        self.annotationSecondTap = second;
        self.annotationKeyArmed = modifiers == target && !self.finishing && !self.ready &&
            !VocoAnnotationBoard.shared.pending && (!self.capturing || self.voiceAnnotationActive);
        self.annotationKeyDownAt = CACurrentMediaTime();
        self.annotationKeyPoint = location;
    } else {
        BOOL tapped = self.annotationKeyArmed && !modifiers;
        BOOL second = self.annotationSecondTap;
        self.annotationKeyArmed = NO;
        self.annotationSecondTap = NO;
        if (!tapped) return YES;
        if (clearKey && CACurrentMediaTime() - self.annotationKeyDownAt <= 0.28) {
            if (second) [VocoAnnotationBoard.shared clearAll:nil];
            else [self waitForSecondOptionTap];
        } else if (markKey && !second) {
            [self toggleVoiceAnnotationAt:self.annotationKeyPoint];
        }
    }
    return YES;
}
