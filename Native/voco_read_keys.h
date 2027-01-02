// [INPUT]: 与听写共用敏感内容和整行复制判断。使用全局键盘事件、前台 AX 焦点与临时剪贴板快照。
// [OUTPUT]: 解析朗读和收纳篮的组合键。单次按下切换浮窗。录入和匹配朗读键。翻译与朗读共用选区校验。空选区交给 Blood 取终稿。
// [POS]: 微信只用 AX 选区，不投递复制键。由 VocoNative 引入。翻译不回退到历史。
// [PROTOCOL]: Update this header on change, then check AGENTS.md

- (void)requestRead:(BOOL)selection {
    [self requestRead:selection translate:NO];
}
- (void)requestRead:(BOOL)selection translate:(BOOL)translate {
    VocoReader *r=self.reader;
    if (r.active) { [r finish:nil]; return; }
    if (!r || self.capturing || self.ready || self.finishing || self.voiceAnnotationActive || VocoAnnotationBoard.shared.pending) return;
    r.active=YES;
    int32_t stamp=++r.epoch;
    [self updateMenuIcon];
    if (!selection) { voco_push_event(VOCO_EV_SPEAK_LAST,NULL,NULL,stamp); return; }
    NSRunningApplication *app=NSWorkspace.sharedWorkspace.frontmostApplication;
    pid_t pid=app.processIdentifier;
    void (^deliver)(NSString *)=^(NSString *text){
        if (stamp!=r.epoch) return;
        if (pid!=NSWorkspace.sharedWorkspace.frontmostApplication.processIdentifier) { [r finish:@"焦点已切换，请重试"]; return; }
        if (translate) {
            [r finish:nil];
            [self translateSelection:text pid:pid];
            return;
        }
        r.selection=[text stringByTrimmingCharactersInSet:NSCharacterSet.whitespaceAndNewlineCharacterSet];
        voco_push_event(VOCO_EV_SPEAK_LAST,NULL,NULL,stamp);
    };
    if (pid==getpid() || pid<=0) { deliver(nil); return; }
    if (!AXIsProcessTrusted()) { [r finish:@"请先允许辅助功能权限"]; return; }
    dispatch_async(self.axQueue,^{
        if (stamp!=r.epoch) return;
        voco_prepare_web_ax(pid);
        AXUIElementRef field=voco_focused_ax(pid);
        BOOL protected=(translate && !field) || (field && voco_is_protected_ax(field));
        NSString *selected=protected ? nil : voco_ax_string_attr(field,CFSTR("AXSelectedText"));
        CFRange range;
        CFIndex count;
        BOOL known = !protected && field && voco_read_caret(field,&range,&count);
        BOOL unavailable = known && range.length>0 && !selected.length;
        if (known && !range.length && !selected) selected=@"";
        if (field) CFRelease(field);
        // 仅复制探测需要等待 Control 松开，避免误发 Control + Command + C。
        if (!protected && !voco_is_wechat(app) && (!selected || unavailable)) {
            for (int i=0;i<60 && (CGEventSourceFlagsState(kCGEventSourceStateHIDSystemState)&kCGEventFlagMaskControl);i++) {
                if (stamp!=r.epoch || NSWorkspace.sharedWorkspace.frontmostApplication.processIdentifier!=pid) break;
                [NSThread sleepForTimeInterval:0.02];
            }
        }
        dispatch_async(dispatch_get_main_queue(),^{
            if (stamp!=r.epoch) return;
            if (protected) { [r finish:@"无法读取受保护的输入框"]; return; }
            if (voco_is_wechat(app) || (selected && !unavailable) || NSWorkspace.sharedWorkspace.frontmostApplication.processIdentifier!=pid) { deliver(selected); return; }
            // 应用未提供选区接口时才探测复制。避免编辑器空选区复制整行。
            NSPasteboard *pb=NSPasteboard.generalPasteboard;
            if (voco_sensitive_clipboard(pb) || voco_is_protected_focused(pid)) {
                [r finish:@"无法安全读取选区"]; return;
            }
            NSInteger before=pb.changeCount;
            NSArray *saved=voco_original_clipboard(pb);
            if (pid!=NSWorkspace.sharedWorkspace.frontmostApplication.processIdentifier ||
                !saved || pb.changeCount!=before || !voco_post_clean_cmd_c()) { [r finish:@"无法读取选区"]; return; }
            dispatch_after(dispatch_time(DISPATCH_TIME_NOW,160*NSEC_PER_MSEC),dispatch_get_main_queue(),^{
                if (stamp!=r.epoch) return;
                NSInteger after=pb.changeCount;
                NSString *value=nil;
                if (before!=after) {
                    if (pid!=NSWorkspace.sharedWorkspace.frontmostApplication.processIdentifier) { deliver(nil); return; }
                    BOOL private=voco_sensitive_clipboard(pb);
                    BOOL line=voco_line_copy(pb);
                    if (!private && !line) value=[pb stringForType:NSPasteboardTypeString];
                    if (pb.changeCount!=after) { [r finish:@"剪贴板已改变，请重新选择"]; return; }
                    voco_pb_restore(saved,pb,after);
                    if (private) { if (stamp==r.epoch) [r finish:@"无法读取受保护的内容"]; return; }
                }
                if (stamp!=r.epoch) return;
                if (unavailable && !value.length) { [r finish:@"无法读取所选文字"]; return; }
                deliver(value);
            });
        });
    });
}

// ==== 持久化键位名称。按物理键匹配，避免把 ⌥ R 录成 ® ====
static NSDictionary<NSNumber *,NSString *> *voco_read_keys(void) {
    static NSDictionary *keys;
    static dispatch_once_t once;
    dispatch_once(&once,^{
        keys=@{
            @0:@"A", @1:@"S", @2:@"D", @3:@"F", @4:@"H", @5:@"G", @6:@"Z", @7:@"X", @8:@"C", @9:@"V",
            @11:@"B", @12:@"Q", @13:@"W", @14:@"E", @15:@"R", @16:@"Y", @17:@"T", @18:@"1", @19:@"2",
            @20:@"3", @21:@"4", @22:@"6", @23:@"5", @24:@"=", @25:@"9", @26:@"7", @27:@"-", @28:@"8",
            @29:@"0", @30:@"]", @31:@"O", @32:@"U", @33:@"[", @34:@"I", @35:@"P", @37:@"L", @38:@"J",
            @39:@"'", @40:@"K", @41:@";", @42:@"\\", @43:@",", @44:@"/", @45:@"N", @46:@"M", @47:@".",
            @49:@"Space", @50:@"`", @122:@"F1", @120:@"F2", @99:@"F3", @118:@"F4", @96:@"F5", @97:@"F6",
            @98:@"F7", @100:@"F8", @101:@"F9", @109:@"F10", @103:@"F11", @111:@"F12", @105:@"F13",
            @107:@"F14", @113:@"F15", @106:@"F16", @64:@"F17", @79:@"F18", @80:@"F19", @90:@"F20"
        };
    });
    return keys;
}

static CGEventFlags voco_read_modifiers(CGEventFlags flags) {
    return flags & (kCGEventFlagMaskControl|kCGEventFlagMaskAlternate|kCGEventFlagMaskShift|kCGEventFlagMaskCommand);
}

static NSString *voco_read_chord(CGKeyCode code, CGEventFlags flags) {
    NSString *key=voco_read_keys()[@(code)];
    if (!key) return nil;
    CGEventFlags mods=voco_read_modifiers(flags);
    if (code<64) {
        if ((flags&kCGEventFlagMaskSecondaryFn) || !(mods&~kCGEventFlagMaskShift)) return nil;
        if (code==49 && (mods==kCGEventFlagMaskControl || mods==kCGEventFlagMaskAlternate ||
            mods==kCGEventFlagMaskCommand || mods==(kCGEventFlagMaskCommand|kCGEventFlagMaskAlternate))) return nil;
        if (mods==kCGEventFlagMaskCommand && [@[@"A",@"C",@"V",@"X",@"Z",@"W",@"Q",@"H",@"M"] containsObject:key]) return nil;
    }
    NSMutableString *label=[NSMutableString string];
    if (mods&kCGEventFlagMaskControl) [label appendString:@"⌃ "];
    if (mods&kCGEventFlagMaskAlternate) [label appendString:@"⌥ "];
    if (mods&kCGEventFlagMaskShift) [label appendString:@"⇧ "];
    if (mods&kCGEventFlagMaskCommand) [label appendString:@"⌘ "];
    [label appendString:key];
    return label;
}

static BOOL voco_parse_chord(NSString *label, CGKeyCode *outCode, CGEventFlags *outMods) {
    NSString *name=[label componentsSeparatedByString:@" "].lastObject;
    NSNumber *code=[voco_read_keys() allKeysForObject:name].firstObject;
    if (!code) return NO;
    CGEventFlags flags=0;
    if ([label containsString:@"⌃"]) flags|=kCGEventFlagMaskControl;
    if ([label containsString:@"⌥"]) flags|=kCGEventFlagMaskAlternate;
    if ([label containsString:@"⇧"]) flags|=kCGEventFlagMaskShift;
    if ([label containsString:@"⌘"]) flags|=kCGEventFlagMaskCommand;
    if (![voco_read_chord(code.unsignedShortValue,flags) isEqual:label]) return NO;
    *outMods=flags;
    *outCode=code.unsignedShortValue;
    return YES;
}
void voco_tts_hotkey(const char *key) {
    NSString *label=@(key ?: "");
    g_read_key=voco_parse_chord(label,&g_read_code,&g_read_mods) ? label : nil;
}
int32_t voco_shelf_hotkey(const char *key) {
    NSString *label=@(key ?: "");
    if ([label isEqual:@"off"]) { g_shelf_key=nil; return 1; }
    if ([label isEqual:g_read_key] || [label isEqual:@"⌘ ,"] ||
        !voco_parse_chord(label,&g_shelf_code,&g_shelf_mods)) return 0;
    g_shelf_key=label;
    return 1;
}

- (void)endReadRecording:(NSString *)label {
    self.readRecordUntil=0;
    voco_push_event(VOCO_EV_READ_KEY,label.UTF8String,NULL,label ? 1 : 0);
}

- (BOOL)recordingReadKey {
    if (!self.readRecordUntil) return NO;
    if (NSApp.isActive && g_settings_window_number>0 && NSApp.keyWindow.windowNumber==g_settings_window_number &&
        CACurrentMediaTime()<self.readRecordUntil) return YES;
    [self endReadRecording:nil];
    return NO;
}

- (void)consumeReadDown:(CGKeyCode)code {
    if (!self.readDown) self.readDown=[NSMutableIndexSet indexSet];
    [self.readDown addIndex:code];
}

- (void)captureReadKey:(CGEventRef)event {
    CGKeyCode code=(CGKeyCode)CGEventGetIntegerValueField(event,kCGKeyboardEventKeycode);
    [self consumeReadDown:code];
    if (CGEventGetIntegerValueField(event,kCGKeyboardEventAutorepeat)) return;
    if (code==53) { [self endReadRecording:nil]; return; }
    NSString *label=voco_read_chord(code,CGEventGetFlags(event));
    if (label) [self endReadRecording:label];
    else voco_push_event(VOCO_EV_READ_KEY,NULL,NULL,-1);
}

- (BOOL)consumeReadKey:(CGKeyCode)code flags:(CGEventFlags)flags repeat:(BOOL)repeat {
    CGEventFlags mods=voco_read_modifiers(flags);
    if (code<64 && (flags&kCGEventFlagMaskSecondaryFn)) return NO;
    BOOL stop=code==53 && !mods && self.reader.active;
    BOOL read=g_read_key && code==g_read_code && mods==g_read_mods;
    BOOL shelf=g_shelf_key && code==g_shelf_code && mods==g_shelf_mods;
    if (!stop && !read && !shelf) return NO;
    [self consumeReadDown:code];
    if (repeat) return YES;
    if (stop) [self.reader finish:nil];
    else if (read) [self requestRead:YES];
    else if (VocoShelfPanel.shared.expanded) [VocoShelfPanel.shared collapse];
    else [self openShelf];
    return YES;
}
