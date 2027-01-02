// [INPUT]: 从 VocoNative 接收当前听写状态。
// [OUTPUT]: 提供设置快捷键焦点、显隐偏好、右键菜单、收纳窗口和事件回调。
// [POS]: AppKit 窗口不持有录音和识别服务。
// [PROTOCOL]: Update this header on change, then check AGENTS.md
#pragma once
#import <AppKit/AppKit.h>
#import "voco_bridge.h"

@interface VocoShelfPanel : NSObject
@property (nonatomic, copy) void (^onEdit)(int32_t kind, int32_t value);
@property (nonatomic, copy) void (^onPin)(void);
@property (nonatomic, readonly) BOOL expanded;
@property (nonatomic, readonly) BOOL shortcutFocused;
- (void)leaveShelf;
@property (nonatomic, readonly) BOOL pinned;
@property (nonatomic) BOOL autoHide;
- (void)checkScreenEdge;
- (void)appendVisibilityItemToMenu:(NSMenu *)menu;
@property (nonatomic, readonly) NSUInteger count;
+ (instancetype)shared;
- (void)configureCollect:(BOOL)collect dark:(BOOL)dark;
- (void)setReceiving:(BOOL)receiving;
- (void)open;
- (void)collapse;
- (BOOL)containsWindow:(NSInteger)number;
- (BOOL)overTarget;
@end
