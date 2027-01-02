// [INPUT]: Blood 提供设备 UID、名称和预览开关。Core Audio 提供输入设备。
// [OUTPUT]: 向设置页提供设备标识、名称和系统默认标志。解析默认聚合设备的输入成员。录音条菜单交给本句处理。其他菜单直接保存偏好。菜单回传选项。每次听写只为本次输入节点绑定设备并读回核验。
// [POS]: 设置和菜单栏共用选择器。设备离线时保留偏好，不改系统默认值。
// [PROTOCOL]: Update this header on change, then check AGENTS.md
#pragma once
#import <AudioToolbox/AudioToolbox.h>

static NSString *vocoMicUID = @"", *vocoMicName = @"";
static BOOL vocoLivePreview = YES;

static NSString *voco_device_text(AudioDeviceID device, AudioObjectPropertySelector key) {
    AudioObjectPropertyAddress address = {key,kAudioObjectPropertyScopeGlobal,kAudioObjectPropertyElementMain};
    CFStringRef value = NULL;
    UInt32 size = sizeof(value);
    if (AudioObjectGetPropertyData(device,&address,0,NULL,&size,&value) != noErr) return nil;
    return CFBridgingRelease(value);
}

static AudioDeviceID voco_default_mic(void) {
    AudioObjectPropertyAddress address = {kAudioHardwarePropertyDefaultInputDevice,
        kAudioObjectPropertyScopeGlobal,kAudioObjectPropertyElementMain};
    AudioDeviceID device = 0;
    UInt32 size = sizeof(device);
    return AudioObjectGetPropertyData(kAudioObjectSystemObject,&address,0,NULL,&size,&device) == noErr ? device : 0;
}

static BOOL voco_private_input(NSString *name) {
    return [name hasPrefix:@"CADefault"] || [name hasPrefix:@"VPAUAggregate"];
}

// ==== 只列出有输入声道的在线设备。设备编号在重连后会改变 ====
static NSArray<NSDictionary *> *voco_microphones(void) {
    AudioObjectPropertyAddress all = {kAudioHardwarePropertyDevices,kAudioObjectPropertyScopeGlobal,0};
    AudioObjectPropertyAddress fmt = {kAudioDevicePropertyStreamConfiguration,kAudioObjectPropertyScopeInput,0};
    UInt32 size = 0;
    if (AudioObjectGetPropertyDataSize(kAudioObjectSystemObject,&all,0,NULL,&size) || !size) return @[];
    NSMutableData *data = [NSMutableData dataWithLength:size];
    if (AudioObjectGetPropertyData(kAudioObjectSystemObject,&all,0,NULL,&size,data.mutableBytes)) return @[];
    const AudioDeviceID *devices = data.bytes;
    NSMutableArray *items = [NSMutableArray array];
    for (NSUInteger i = 0; i < size / sizeof(AudioDeviceID); i++) {
        AudioDeviceID device = devices[i];
        UInt32 bytes = 0;
        if (AudioObjectGetPropertyDataSize(device,&fmt,0,NULL,&bytes) || bytes < sizeof(AudioBufferList)) continue;
        NSMutableData *buffers = [NSMutableData dataWithLength:bytes];
        AudioBufferList *list = buffers.mutableBytes;
        if (AudioObjectGetPropertyData(device,&fmt,0,NULL,&bytes,list)) continue;
        BOOL input = NO;
        for (UInt32 j = 0; j < list->mNumberBuffers; j++) input |= list->mBuffers[j].mNumberChannels > 0;
        if (!input) continue;
        NSString *uid = voco_device_text(device,kAudioDevicePropertyDeviceUID);
        NSString *name = voco_device_text(device,kAudioObjectPropertyName);
        if (uid.length && name.length && !voco_private_input(name)) [items addObject:@{@"uid":uid,@"name":name,@"id":@(device)}];
    }
    return items;
}

static NSDictionary *voco_find_mic(NSArray *devices, NSString *uid) {
    for (NSDictionary *item in devices) if ([item[@"uid"] isEqual:uid]) return item;
    return nil;
}

// ==== 引擎可返回进程私有的 CADefaultDeviceAggregate。只读输入成员，保留用户命名的聚合设备 ====
static AudioDeviceID voco_resolve_input(AudioDeviceID reported, NSString *name, NSArray *items,
                                       const AudioDeviceID *members, NSUInteger count, AudioDeviceID system) {
    if (!voco_private_input(name)) return reported;
    AudioDeviceID input = 0;
    for (NSUInteger i=0; i<count; i++) {
        for (NSDictionary *item in items) {
            if ([item[@"id"] unsignedIntValue] != members[i]) continue;
            if (members[i] == system) return system;
            if (!input) input = members[i];
        }
    }
    if (input) return input;
    for (NSDictionary *item in items) if ([item[@"id"] unsignedIntValue]==system) return system;
    return 0;
}

static AudioDeviceID voco_active_mic(AVAudioInputNode *input) {
    AudioDeviceID reported = 0;
    UInt32 size = sizeof(reported);
    if (!input.audioUnit || AudioUnitGetProperty(input.audioUnit,kAudioOutputUnitProperty_CurrentDevice,
            kAudioUnitScope_Global,0,&reported,&size) || !reported) return 0;
    NSString *name = voco_device_text(reported,kAudioObjectPropertyName);
    if (!voco_private_input(name)) return reported;
    AudioObjectPropertyAddress sub = {kAudioAggregateDevicePropertyActiveSubDeviceList,
        kAudioObjectPropertyScopeGlobal,kAudioObjectPropertyElementMain};
    UInt32 bytes = 0;
    NSMutableData *ids = nil;
    if (!AudioObjectGetPropertyDataSize(reported,&sub,0,NULL,&bytes) && bytes) {
        ids = [NSMutableData dataWithLength:bytes];
        if (AudioObjectGetPropertyData(reported,&sub,0,NULL,&bytes,ids.mutableBytes)) ids = nil;
    }
    return voco_resolve_input(reported,name,voco_microphones(),ids.bytes,
        ids ? bytes/sizeof(AudioDeviceID) : 0,voco_default_mic());
}

static BOOL voco_bind_mic(AVAudioInputNode *input, AudioDeviceID device) {
    if (!device || !input.audioUnit) return NO;
    if (voco_active_mic(input) == device) return YES;
    return AudioUnitSetProperty(input.audioUnit,kAudioOutputUnitProperty_CurrentDevice,kAudioUnitScope_Global,
        0,&device,sizeof(device)) == noErr && voco_active_mic(input) == device;
}

@interface VocoMicMenu : NSMenu
@property(nonatomic,copy) void (^onPick)(NSDictionary *item);
@end
@implementation VocoMicMenu
- (void)chooseInput:(NSMenuItem *)item {
    NSDictionary *selected = item.representedObject;
    if (self.onPick) { self.onPick(selected); return; }
    voco_push_event(VOCO_EV_INPUT,[selected[@"uid"] UTF8String],[selected[@"name"] UTF8String],0);
}
- (void)addDevice:(NSDictionary *)item label:(NSString *)label {
    NSMenuItem *row = [self addItemWithTitle:label action:@selector(chooseInput:) keyEquivalent:@""];
    row.target = self;
    row.representedObject = item;
    row.state = [vocoMicUID isEqual:item[@"uid"]] ? NSControlStateValueOn : NSControlStateValueOff;
}
@end

static VocoMicMenu *voco_input_menu(NSArray *devices, AudioDeviceID system) {
    VocoMicMenu *menu = [[VocoMicMenu alloc] initWithTitle:@"麦克风"];
    NSString *label = @"跟随系统";
    NSCountedSet *names = [NSCountedSet setWithArray:[devices valueForKey:@"name"]];
    for (NSDictionary *item in devices) {
        if ([item[@"id"] unsignedIntValue] == system) label = [@"跟随系统 · " stringByAppendingString:item[@"name"]];
    }
    [menu addDevice:@{@"uid":@"",@"name":@""} label:label];
    [menu addItem:NSMenuItem.separatorItem];
    if (vocoMicUID.length && !voco_find_mic(devices,vocoMicUID)) {
        NSMenuItem *missing = [menu addItemWithTitle:[vocoMicName stringByAppendingString:@" · 未连接"]
            action:nil keyEquivalent:@""];
        missing.state = NSControlStateValueOn;
    }
    for (NSDictionary *item in devices) {
        NSString *name = item[@"name"];
        if ([names countForObject:name] > 1) name = [NSString stringWithFormat:@"%@ · #%@",name,item[@"id"]];
        [menu addDevice:item label:name];
    }
    return menu;
}

// ==== 设置页只读取快照，不启动输入节点 ====
int32_t voco_input_list(char *out, int32_t cap) {
    if (!out || cap <= 0) return 0;
    NSArray *devices = voco_microphones();
    AudioDeviceID system = voco_default_mic();
    NSMutableArray *rows = [NSMutableArray array];
    for (NSDictionary *item in devices) {
        [rows addObject:@{@"uid":item[@"uid"], @"name":item[@"name"],
                          @"system":([item[@"id"] unsignedIntValue] == system ? @YES : @NO)}];
    }
    NSData *data = [NSJSONSerialization dataWithJSONObject:rows options:0 error:nil];
    if (!data || data.length >= (NSUInteger)cap) return 0;
    memcpy(out,data.bytes,data.length);
    return (int32_t)data.length;
}

void voco_pick_input(void) {
    dispatch_async(dispatch_get_main_queue(), ^{
        [voco_input_menu(voco_microphones(),voco_default_mic())
            popUpMenuPositioningItem:nil atLocation:NSEvent.mouseLocation inView:nil];
    });
}
