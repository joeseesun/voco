// [INPUT]: 接收保存成功的文件 URL、格式和设置窗口。
// [OUTPUT]: 在窗口内显示文件位置。按用户选择打开文件或在访达中选中。
// [POS]: 由 voco_history_export.h 在主线程调用。只保留当前提示的 URL。
// [PROTOCOL]: Update this header on change, then check AGENTS.md
#pragma once
#import <AppKit/AppKit.h>
#include <sys/stat.h>

// ==== 提示随设置窗口移动，不抢键盘焦点或占用听写浮窗 ====
@interface VocoExportNotice : NSBox
@property(nonatomic, strong) NSURL *file;
@property(nonatomic, strong) NSTextField *headline;
@property(nonatomic, strong) NSWorkspace *workspace;
@end

@implementation VocoExportNotice
- (void)dismiss:(id)sender {
    [self removeFromSuperview];
}

- (void)expire {
    if (!self.superview || NSWorkspace.sharedWorkspace.isVoiceOverEnabled) return;
    NSPoint point = [self convertPoint:self.window.mouseLocationOutsideOfEventStream fromView:nil];
    NSResponder *focus = self.window.firstResponder;
    BOOL focused = [focus isKindOfClass:NSView.class] && [(NSView *)focus isDescendantOf:self];
    if (self.window.isVisible && (NSPointInRect(point, self.bounds) || focused || !self.window.isKeyWindow)) {
        [self performSelector:@selector(expire) withObject:nil afterDelay:3];
        return;
    }
    [self dismiss:nil];
}

- (void)announce:(NSString *)message {
    self.headline.stringValue = message;
    NSAccessibilityPostNotificationWithUserInfo(self, NSAccessibilityAnnouncementRequestedNotification,
        @{NSAccessibilityAnnouncementKey:message, NSAccessibilityPriorityKey:@(NSAccessibilityPriorityMedium)});
}

- (BOOL)fileAvailable {
    struct stat st;
    if (!lstat(self.file.fileSystemRepresentation, &st) && S_ISREG(st.st_mode)) return YES;
    [self announce:@"找不到文件，可能已移动或删除"];
    return NO;
}

- (void)openFile:(id)sender {
    if (![self fileAvailable]) return;
    if ([self.workspace openURL:self.file]) [self dismiss:nil];
    else [self announce:@"无法打开文件，请查看所在文件夹"];
}

- (void)revealFile:(id)sender {
    if (![self fileAvailable]) return;
    [self.workspace activateFileViewerSelectingURLs:@[self.file]];
    [self dismiss:nil];
}

- (void)viewWillMoveToSuperview:(NSView *)parent {
    if (!parent) [NSObject cancelPreviousPerformRequestsWithTarget:self];
    [super viewWillMoveToSuperview:parent];
}
@end

static void voco_dismiss_export_notice(NSWindow *window) {
    for (NSView *view in window.contentView.subviews.copy) {
        if ([view isKindOfClass:VocoExportNotice.class]) [view removeFromSuperview];
    }
}

static void voco_show_export_notice(NSWindow *window, NSURL *file, BOOL pdf) {
    voco_dismiss_export_notice(window);
    NSView *host = window.contentView;
    if (!host || !file.isFileURL) return;
    VocoExportNotice *box = [[VocoExportNotice alloc] initWithFrame:NSZeroRect];
    box.file = file;
    box.workspace = NSWorkspace.sharedWorkspace;
    box.boxType = NSBoxCustom;
    box.titlePosition = NSNoTitle;
    box.contentViewMargins = NSZeroSize;
    box.cornerRadius = 14;
    box.fillColor = NSColor.controlBackgroundColor;
    box.borderColor = NSColor.separatorColor;
    box.borderWidth = 1;
    NSShadow *shadow = [NSShadow new];
    shadow.shadowBlurRadius = 12;
    shadow.shadowOffset = NSMakeSize(0, -3);
    shadow.shadowColor = [NSColor colorWithWhite:0 alpha:0.16];
    box.wantsLayer = YES;
    box.shadow = shadow;

    NSImageView *icon = [NSImageView imageViewWithImage:[NSImage imageWithSystemSymbolName:@"checkmark.circle" accessibilityDescription:nil]];
    icon.symbolConfiguration = [NSImageSymbolConfiguration configurationWithPointSize:21 weight:NSFontWeightRegular];
    icon.contentTintColor = NSColor.labelColor;
    box.headline = [NSTextField labelWithString:@""];
    box.headline.font = [NSFont systemFontOfSize:13 weight:NSFontWeightSemibold];
    NSTextField *path = [NSTextField labelWithString:file.path.stringByAbbreviatingWithTildeInPath];
    path.font = [NSFont systemFontOfSize:12];
    path.textColor = NSColor.secondaryLabelColor;
    path.toolTip = file.path;
    for (NSTextField *label in @[box.headline, path]) {
        label.lineBreakMode = NSLineBreakByTruncatingMiddle;
        label.maximumNumberOfLines = 1;
        [label setContentCompressionResistancePriority:NSLayoutPriorityDefaultLow forOrientation:NSLayoutConstraintOrientationHorizontal];
    }
    NSStackView *labels = [NSStackView stackViewWithViews:@[box.headline, path]];
    labels.orientation = NSUserInterfaceLayoutOrientationVertical;
    labels.alignment = NSLayoutAttributeLeading;
    labels.spacing = 3;
    NSButton *reveal = [NSButton buttonWithTitle:@"打开所在文件夹" target:box action:@selector(revealFile:)];
    NSButton *open = [NSButton buttonWithTitle:@"打开文件" target:box action:@selector(openFile:)];
    NSButton *close = [NSButton buttonWithImage:[NSImage imageWithSystemSymbolName:@"xmark" accessibilityDescription:@"关闭提示"]
                                          target:box action:@selector(dismiss:)];
    close.bordered = NO;
    close.contentTintColor = NSColor.secondaryLabelColor;
    close.toolTip = @"关闭提示";
    NSStackView *row = [NSStackView stackViewWithViews:@[icon, labels, reveal, open, close]];
    row.alignment = NSLayoutAttributeCenterY;
    row.spacing = 10;
    [labels setHuggingPriority:NSLayoutPriorityDefaultLow forOrientation:NSLayoutConstraintOrientationHorizontal];
    for (NSView *item in row.views) [row setVisibilityPriority:NSStackViewVisibilityPriorityMustHold forView:item];
    box.translatesAutoresizingMaskIntoConstraints = NO;
    row.translatesAutoresizingMaskIntoConstraints = NO;
    [host addSubview:box positioned:NSWindowAbove relativeTo:nil];
    [box.contentView addSubview:row];
    [NSLayoutConstraint activateConstraints:@[
        [box.trailingAnchor constraintEqualToAnchor:host.trailingAnchor constant:-22],
        [box.bottomAnchor constraintEqualToAnchor:host.bottomAnchor constant:-20],
        [box.widthAnchor constraintEqualToConstant:508],
        [box.heightAnchor constraintEqualToConstant:66],
        [row.leadingAnchor constraintEqualToAnchor:box.contentView.leadingAnchor constant:16],
        [row.trailingAnchor constraintEqualToAnchor:box.contentView.trailingAnchor constant:-14],
        [row.centerYAnchor constraintEqualToAnchor:box.contentView.centerYAnchor],
        [close.widthAnchor constraintEqualToConstant:22],
        [close.heightAnchor constraintEqualToConstant:24]
    ]];
    [box announce:pdf ? @"已导出 PDF" : @"已导出 Markdown"];
    [box performSelector:@selector(expire) withObject:nil afterDelay:15];
}
