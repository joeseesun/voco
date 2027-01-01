// [INPUT]: 使用真实的导出写入、临时目录、隔离窗口和模拟的工作区。
// [OUTPUT]: 检查最新文件、打开、访达定位、失效、关闭和布局。可导出明暗截图。
// [POS]: 供 shelf.m 调用。不启动其他应用。
// [PROTOCOL]: Update this header on change, then check AGENTS.md
#import "../Native/voco_export_notice.h"
#include <assert.h>

@interface VocoTestWorkspace : NSObject
@property(nonatomic, strong) NSURL *opened;
@property(nonatomic, strong) NSArray<NSURL *> *revealed;
@property(nonatomic) BOOL canOpen;
@end
@implementation VocoTestWorkspace
- (BOOL)openURL:(NSURL *)file { self.opened = file; return self.canOpen; }
- (void)activateFileViewerSelectingURLs:(NSArray<NSURL *> *)urls { self.revealed = urls; }
@end

static NSButton *noticeButton(NSView *view, SEL action) {
    if ([view isKindOfClass:NSButton.class] && [(NSButton *)view action] == action) return (NSButton *)view;
    for (NSView *child in view.subviews) {
        NSButton *found = noticeButton(child, action);
        if (found) return found;
    }
    return nil;
}

static void noticeSnapshot(NSView *view, NSString *name) {
    NSString *dir = NSProcessInfo.processInfo.environment[@"VOCO_NOTICE_SHOTS"];
    if (!dir.length) return;
    NSBitmapImageRep *image = [view bitmapImageRepForCachingDisplayInRect:view.bounds];
    [view cacheDisplayInRect:view.bounds toBitmapImageRep:image];
    NSData *data = [image representationUsingType:NSBitmapImageFileTypePNG properties:@{}];
    assert([data writeToFile:[dir stringByAppendingPathComponent:name] atomically:YES]);
}

static void testExportNotice(void) {
    @autoreleasepool {
        NSWindow *window = [[NSWindow alloc] initWithContentRect:NSMakeRect(0,0,560,120)
            styleMask:NSWindowStyleMaskTitled backing:NSBackingStoreBuffered defer:NO];
        NSView *host = window.contentView;
        VocoTestWorkspace *mock = [VocoTestWorkspace new];
        NSURL *folder = [NSURL fileURLWithPath:[NSTemporaryDirectory() stringByAppendingPathComponent:NSUUID.UUID.UUIDString] isDirectory:YES];
        NSFileManager *fm = NSFileManager.defaultManager;
        assert([fm createDirectoryAtURL:folder withIntermediateDirectories:YES attributes:nil error:nil]);
        NSURL *pdf = [folder URLByAppendingPathComponent:@"会议纪要 01.pdf"];
        NSURL *md = [folder URLByAppendingPathComponent:@"产品团队周会记录和跨部门反馈 · 2027-01-01.md"];
        for (NSURL *url in @[pdf, md]) {
            BOOL isPDF = url == pdf;
            window.appearance = [NSAppearance appearanceNamed:isPDF ? NSAppearanceNameAqua : NSAppearanceNameDarkAqua];
            voco_write_history(window, url, @[@"测试终稿"], isPDF);
            for (int i = 0; i < 150; i++) {
                VocoExportNotice *current = (id)host.subviews.lastObject;
                if ([current.file isEqual:url]) break;
                pump(0.02);
            }
            NSData *data = [NSData dataWithContentsOfURL:url];
            assert(data.length > 4);
            if (isPDF) assert(!memcmp(data.bytes, "%PDF", 4));
            else assert([[[NSString alloc] initWithData:data encoding:NSUTF8StringEncoding] containsString:@"测试终稿"]);
            [host layoutSubtreeIfNeeded];
            assert(host.subviews.count == 1);
            VocoExportNotice *notice = (id)host.subviews.lastObject;
            assert([notice.file isEqual:url] && [notice.headline.stringValue containsString:isPDF ? @"PDF" : @"Markdown"]);
            assert(NSContainsRect(host.bounds, notice.frame));
            for (NSButton *item in @[noticeButton(notice,@selector(openFile:)), noticeButton(notice,@selector(revealFile:)), noticeButton(notice,@selector(dismiss:))]) {
                assert(!item.hidden && NSWidth(item.frame) > 12 && NSContainsRect(notice.bounds,[item convertRect:item.bounds toView:notice]));
            }
            assert([noticeButton(notice, @selector(revealFile:)).title isEqualToString:@"打开所在文件夹"]);
            assert([noticeButton(notice, @selector(openFile:)).title isEqualToString:@"打开文件"]);
            noticeSnapshot(host, isPDF ? @"light.png" : @"dark.png");
        }
        VocoExportNotice *notice = (id)host.subviews.lastObject;
        notice.workspace = (id)mock;
        [noticeButton(notice, @selector(openFile:)) performClick:nil];
        assert([mock.opened isEqual:md] && [notice.headline.stringValue containsString:@"无法打开"]);
        [noticeButton(notice, @selector(revealFile:)) performClick:nil];
        assert(mock.revealed.count == 1 && [mock.revealed.firstObject isEqual:md] && !notice.superview);
        mock.canOpen = YES;
        voco_show_export_notice(window, pdf, YES);
        notice = (id)host.subviews.lastObject;
        notice.workspace = (id)mock;
        [noticeButton(notice, @selector(openFile:)) performClick:nil];
        assert(!notice.superview && [mock.opened isEqual:pdf]);
        assert([fm removeItemAtURL:folder error:nil]);
        voco_show_export_notice(window, md, NO);
        notice = (id)host.subviews.lastObject;
        notice.workspace = (id)mock;
        [noticeButton(notice, @selector(openFile:)) performClick:nil];
        assert([mock.opened isEqual:pdf] && [notice.headline.stringValue containsString:@"找不到"]);
        [noticeButton(notice, @selector(dismiss:)) performClick:nil];
        assert(!notice.superview);
        window.releasedWhenClosed = NO;
        [window close];
        puts("OK: export notice, file actions, missing file, failure, replacement and dismissal");
    }
}
