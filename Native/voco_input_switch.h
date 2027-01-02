// [INPUT]: 录音条选择设备。AVAudioEngine 交回音频与路由变更。
// [OUTPUT]: 重新检测到人声时通知字幕区分新句与回改。首帧才播放开始音，弱信号与数字静音分开记录。录音条显示解析后的设备名。未知时显示跟随系统。新设备首包通过转换后接续原听写。失败时只撤销候选设备。
// [POS]: 由 VocoNative 引入。录音编号、识别请求、输出去向均属于整句。
// [PROTOCOL]: Update this header on change, then check AGENTS.md

- (void)unwatchInput {
    if (self.inputObserver) [NSNotificationCenter.defaultCenter removeObserver:self.inputObserver];
    self.inputObserver = nil;
}
- (void)watchInput:(AudioDeviceID)actual {
    AVAudioEngine *engine = self.engine;
    __weak VocoNative *ws = self;
    NSUInteger sid = self.sessionId;
    NSString *name = actual ? voco_device_text(actual,kAudioObjectPropertyName) : nil;
    self.hud.bubble.microphone = name.length && !voco_private_input(name) ? name : @"跟随系统";
    // ==== 设备重连或默认路由改变时，不把两支麦克风拼成一句 ====
    self.inputObserver = [NSNotificationCenter.defaultCenter addObserverForName:AVAudioEngineConfigurationChangeNotification
        object:engine queue:nil usingBlock:^(NSNotification *note) {
            dispatch_async(dispatch_get_main_queue(), ^{
                VocoNative *s = ws;
                if (!s || s.sessionId != sid || !s.capturing || s.finishing || s.engine != note.object) return;
                if (!s.engine.running || actual != voco_active_mic(s.engine.inputNode)) {
                    if (s.lastNonzero || s.heardSignal || s.liveText.length) [s finishListening];
                    else [s cancelSessionWithToast:@"麦克风已断开，请重新选择"];
                }
            });
        }];
}

- (void)discardWarmingInput {
    AVAudioEngine *engine = self.warmingEngine;
    self.warmingEngine = nil;
    if (!engine) return;
    [engine stop];
    [engine.inputNode removeTapOnBus:0];
}
- (void)inputUnavailable {
    [self discardWarmingInput];
    VocoBubbleView *view = self.hud.bubble;
    view.inputNotice = @"未切换 · 继续录音";
    view.needsDisplay = YES;
    NSUInteger sid = self.sessionId;
    dispatch_after(dispatch_time(DISPATCH_TIME_NOW,2*NSEC_PER_SEC),dispatch_get_main_queue(), ^{
        if (self.sessionId==sid && !self.warmingEngine) {
            view.inputNotice = nil;
            view.needsDisplay = YES;
        }
    });
}
- (void)commitInput:(NSDictionary *)item {
    self.hud.bubble.inputNotice = nil;
    self.hud.bubble.needsDisplay = YES;
    voco_push_event(VOCO_EV_INPUT,[item[@"uid"] UTF8String],[item[@"name"] UTF8String],0);
}
- (void)acceptInput:(AVAudioEngine *)engine buffer:(VocoCaptureBuffer *)buffer item:(NSDictionary *)item {
    if (!engine || engine!=self.warmingEngine || !self.capturing || self.finishing) return;
    AudioDeviceID device = voco_active_mic(engine.inputNode);
    if (!engine.running || device != [item[@"id"] unsignedIntValue] ||
        ![buffer takeOver:self.captureBuffer]) {
        [self inputUnavailable];
        return;
    }
    AVAudioEngine *old = self.engine;
    [self unwatchInput];
    self.engine = engine;
    self.warmingEngine = nil;
    self.captureBuffer = buffer;
    [self watchInput:device];
    [old stop];
    [old.inputNode removeTapOnBus:0];
    [self commitInput:item];
    [self showRecordingStatus];
}

- (BOOL)startInput:(AVAudioEngine *)engine format:(AVAudioFormat *)format
            buffer:(VocoCaptureBuffer *)capture replacement:(NSDictionary *)item {
    NSUInteger sid = self.sessionId;
    __weak VocoNative *owner = self;
    __weak AVAudioEngine *source = engine;
    return voco_start_engine(engine,engine.inputNode,format,^(AVAudioPCMBuffer *buffer, AVAudioTime *when) {
        double rms = [capture consume:buffer];
        if (rms < 0) return;
        double received = CACurrentMediaTime();
        dispatch_async(dispatch_get_main_queue(), ^{
            VocoNative *s = owner;
            if (!s || s.sessionId != sid || !s.capturing || s.finishing) return;
            if (s.captureBuffer != capture) {
                if (item) [s acceptInput:source buffer:capture item:item];
                return;
            }
            if (!s.lastFrame) voco_play_cue(VocoCueStart);
            s.lastFrame = received;
            if (rms > 0) s.lastNonzero = received;
            if (rms > 0.004) {
                if (s.heardSignal) [s.captionStream resumeAfter:received-s.lastVoiceAt];
                s.heardSignal = YES;
                s.lastVoiceAt = received;
            }
            [s.hud pushLevel:rms];
        });
    });
}

- (void)switchRecordingInput:(NSDictionary *)item session:(NSUInteger)sid {
    if (sid != self.sessionId || !self.engine || !self.capturing || self.finishing || self.warmingEngine) return;
    NSString *uid = item[@"uid"];
    AudioDeviceID target = uid.length ? [voco_find_mic(voco_microphones(),uid)[@"id"] unsignedIntValue]
                                      : voco_default_mic();
    if (!target) { [self inputUnavailable]; return; }
    if (target == voco_active_mic(self.engine.inputNode)) { [self commitInput:item]; return; }
    AVAudioEngine *engine = [AVAudioEngine new];
    AVAudioInputNode *input = engine.inputNode;
    if (!voco_bind_mic(input,target)) { [self inputUnavailable]; return; }
    AVAudioFormat *format = [input outputFormatForBus:0];
    VocoCaptureBuffer *buffer = [[VocoCaptureBuffer alloc] initWithInput:format speech:nil];
    NSMutableDictionary *selection = item.mutableCopy;
    selection[@"id"] = @(target);
    if (!buffer || ![self startInput:engine format:format buffer:buffer replacement:selection]) {
        [self inputUnavailable];
        return;
    }
    self.warmingEngine = engine;
    self.hud.bubble.inputNotice = @"正在切换…";
    self.hud.bubble.needsDisplay = YES;
    __weak AVAudioEngine *candidate = engine;
    dispatch_after(dispatch_time(DISPATCH_TIME_NOW,3*NSEC_PER_SEC),dispatch_get_main_queue(), ^{
        if (self.warmingEngine && self.warmingEngine == candidate && self.sessionId == sid) [self inputUnavailable];
    });
}
- (void)openRecordingMenu {
    if (!self.engine || self.warmingEngine || self.recordingMenu || self.finishing) return;
    NSUInteger sid = self.sessionId;
    VocoMicMenu *menu = voco_input_menu(voco_microphones(),voco_default_mic());
    self.recordingMenu = menu;
    menu.onPick = ^(NSDictionary *item) { [self switchRecordingInput:item session:sid]; };
    NSRect button = self.hud.bubble.microphoneRect;
    [menu popUpMenuPositioningItem:nil atLocation:NSMakePoint(NSMinX(button),NSMinY(button))
        inView:self.hud.bubble];
    self.recordingMenu = nil;
}
