// [INPUT]: 从 VocoNative 接收本句文字和定位时的鼠标坐标。
// [OUTPUT]: 接收截图范围。回传已保存的文字修改。提供标注定位、编辑状态、窗口命中、截图复制与清屏菜单项。
// [POS]: 标注仅驻留内存。确认放置后才通知调用方写入最近输入。
// [PROTOCOL]: Update this header on change, then check AGENTS.md
#pragma once
#import <AppKit/AppKit.h>

@interface VocoAnnotationBoard : NSObject
@property(nonatomic) BOOL dark;
@property(nonatomic) int32_t shotScope;
@property(nonatomic,copy) void (^onCorrection)(NSString *before, NSString *after);
@property(nonatomic,readonly) BOOL editing;
@property(nonatomic,readonly) BOOL pending;
@property(nonatomic,readonly) BOOL located;
@property(nonatomic,readonly) NSUInteger count;
@property(nonatomic,readonly) BOOL hasVisibleMarks;
+ (instancetype)shared;
- (void)appendClearAllToMenu:(NSMenu *)menu;
- (void)copyScreenshotWithCompletion:(void (^)(NSString *message))completion;
- (void)clearAll:(id)sender;
- (void)lockAt:(NSPoint)point;
- (void)acceptText:(NSString *)text onPlacement:(void (^)(void))onPlacement;
- (void)cancel;
- (BOOL)containsWindow:(NSInteger)number;
@end
