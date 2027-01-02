// [INPUT]: Blood 提供设备 UID、名称和预览开关。Core Audio 提供输入设备。
// [OUTPUT]: 录音条菜单交给本句处理。其他菜单直接保存偏好。菜单回传选项。每次听写只为本次输入节点绑定设备并读回核验。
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
        if (uid.length && name.length) [items addObject:@{@"uid":uid,@"name":name,@"id":@(device)}];
    }
    return items;
}

static NSDictionary *voco_find_mic(NSArray *devices, NSString *uid) {
    for (NSDictionary *item in devices) if ([item[@"uid"] isEqual:uid]) return item;
    return nil;
}

static AudioDeviceID voco_active_mic(AVAudioInputNode *input) {
    AudioDeviceID idNumber = 0;
    UInt32 size = sizeof(idNumber);
    if (!input.audioUnit || AudioUnitGetProperty(input.audioUnit,kAudioOutputUnitProperty_CurrentDevice,
            kAudioUnitScope_Global,0,&idNumber,&size)) return 0;
    return idNumber;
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

void voco_pick_input(void) {
    dispatch_async(dispatch_get_main_queue(), ^{
        [voco_input_menu(voco_microphones(),voco_default_mic())
            popUpMenuPositioningItem:nil atLocation:NSEvent.mouseLocation inView:nil];
    });
}
