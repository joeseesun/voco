// [INPUT]: 接收 Blood 传来的终稿数组。使用 AppKit、Core Text 和本机私有写入。
// [OUTPUT]: 异步选择保存位置，生成 UTF-8 Markdown 或分页 PDF。写入后显示文件入口。
// [POS]: 由 voco_mac.m 引入。只读取点击导出时的快照，不访问恢复目录。
// [PROTOCOL]: Update this header on change, then check AGENTS.md
#pragma once
#import <AppKit/AppKit.h>
#import <CoreText/CoreText.h>
#import <UniformTypeIdentifiers/UniformTypeIdentifiers.h>
#import "voco_private.h"
#import "voco_export_notice.h"

static NSData *voco_history_markdown(NSArray<NSString *> *rows) {
    NSMutableString *text = [NSMutableString stringWithString:@"# 最近输入\n"];
    NSUInteger number = 0;
    for (NSString *row in rows) {
        [text appendFormat:@"\n## %02lu\n\n%@\n", (unsigned long)++number, row];
    }
    return [text dataUsingEncoding:NSUTF8StringEncoding];
}

static void voco_pdf_label(CGContextRef ctx, NSString *label, CGFloat x, CGFloat y, CGFloat size) {
    NSDictionary *attrs = @{
        NSFontAttributeName: [NSFont systemFontOfSize:size weight:NSFontWeightMedium],
        NSForegroundColorAttributeName: [NSColor colorWithWhite:0.35 alpha:1]
    };
    NSAttributedString *string = [[NSAttributedString alloc] initWithString:label attributes:attrs];
    CTLineRef line = CTLineCreateWithAttributedString((__bridge CFAttributedStringRef)string);
    CGContextSetTextPosition(ctx, x, y);
    CTLineDraw(line, ctx);
    CFRelease(line);
}

static void voco_pdf_page(CGContextRef ctx, NSUInteger page, NSUInteger count) {
    if (page > 1) CGPDFContextEndPage(ctx);
    CGPDFContextBeginPage(ctx, NULL);
    CGContextSetTextMatrix(ctx, CGAffineTransformIdentity);
    voco_pdf_label(ctx, @"Voco   /   最近输入", 48, 784, 15);
    voco_pdf_label(ctx, [NSString stringWithFormat:@"共 %lu 条", (unsigned long)count], 496, 784, 11);
    voco_pdf_label(ctx, [NSString stringWithFormat:@"%lu", (unsigned long)page], 290, 32, 10);
    CGContextSetGrayFillColor(ctx, 0.82, 1);
    CGContextFillRect(ctx, CGRectMake(48, 765, 499, 0.6));
}

static NSData *voco_history_pdf(NSArray<NSString *> *rows) {
    NSMutableData *data = [NSMutableData data];
    CGDataConsumerRef sink = CGDataConsumerCreateWithCFData((__bridge CFMutableDataRef)data);
    CGRect paper = CGRectMake(0, 0, 595, 842);
    CGContextRef ctx = CGPDFContextCreate(sink, &paper, NULL);
    CGDataConsumerRelease(sink);
    if (!ctx) return nil;

    NSMutableParagraphStyle *paragraph = [[NSMutableParagraphStyle alloc] init];
    paragraph.lineSpacing = 5;
    NSDictionary *attrs = @{
        NSFontAttributeName: [NSFont systemFontOfSize:13],
        NSForegroundColorAttributeName: [NSColor colorWithWhite:0.10 alpha:1],
        NSParagraphStyleAttributeName: paragraph
    };
    NSUInteger page = 0, number = 0;
    CGFloat top = 0;
    BOOL complete = YES;
    for (NSString *row in rows) {
        number++;
        NSAttributedString *text = [[NSAttributedString alloc] initWithString:row attributes:attrs];
        CTFramesetterRef setter = CTFramesetterCreateWithAttributedString((__bridge CFAttributedStringRef)text);
        CFIndex start = 0;
        while (start < (CFIndex)text.length) {
            if (top < 110) {
                voco_pdf_page(ctx, ++page, rows.count);
                top = 740;
            }
            CGPathRef path = CGPathCreateWithRect(CGRectMake(84, 64, 463, top - 64), NULL);
            CTFrameRef frame = CTFramesetterCreateFrame(setter, CFRangeMake(start, 0), path, NULL);
            CGPathRelease(path);
            CFRange visible = CTFrameGetVisibleStringRange(frame);
            CFIndex lines = CFArrayGetCount(CTFrameGetLines(frame));
            if (visible.length == 0 || lines == 0) {
                CFRelease(frame);
                complete = NO;
                break;
            }
            CGPoint first, last;
            CTFrameGetLineOrigins(frame, CFRangeMake(0, 1), &first);
            CTFrameGetLineOrigins(frame, CFRangeMake(lines - 1, 1), &last);
            NSString *label = start ? @"续" : [NSString stringWithFormat:@"%02lu", (unsigned long)number];
            voco_pdf_label(ctx, label, 48, first.y + 64, 11);
            CGContextSaveGState(ctx);
            CTFrameDraw(frame, ctx);
            CGContextRestoreGState(ctx);
            CFRelease(frame);
            start += visible.length;
            top = start < (CFIndex)text.length ? 0 : last.y + 64 - 24;
        }
        CFRelease(setter);
        if (!complete) break;
    }
    if (page) CGPDFContextEndPage(ctx);
    CGPDFContextClose(ctx);
    CGContextRelease(ctx);
    return complete && page ? data : nil;
}

// ==== 文件落盘前不显示入口。保存取消时不保留上次的提示 ====
static void voco_write_history(NSWindow *window, NSURL *file, NSArray<NSString *> *rows, BOOL pdf) {
    dispatch_async(dispatch_get_global_queue(QOS_CLASS_USER_INITIATED, 0), ^{
        NSData *data = pdf ? voco_history_pdf(rows) : voco_history_markdown(rows);
        BOOL ok = data.length && file.isFileURL && voco_save_private(file.path, data);
        dispatch_async(dispatch_get_main_queue(), ^{
            if (ok) {
                voco_show_export_notice(window, file, pdf);
                return;
            }
            NSAlert *alert = [[NSAlert alloc] init];
            alert.messageText = @"无法导出最近输入";
            alert.informativeText = @"请检查可用空间和文件夹权限，或换个位置再试。";
            [alert beginSheetModalForWindow:window completionHandler:nil];
        });
    });
}

void voco_export_history(const char *json, int32_t pdf) {
    if (!json) return;
    NSData *snapshot = [NSData dataWithBytes:json length:strlen(json)];
    dispatch_async(dispatch_get_main_queue(), ^{
        NSWindow *window = voco_find_main_window();
        if (!window || window.attachedSheet) return;
        NSArray *rows = [NSJSONSerialization JSONObjectWithData:snapshot options:0 error:nil];
        if (![rows isKindOfClass:NSArray.class] || !rows.count) return;
        for (id row in rows) {
            if (![row isKindOfClass:NSString.class] || ![row length]) return;
        }
        voco_dismiss_export_notice(window);
        NSSavePanel *panel = NSSavePanel.savePanel;
        panel.title = @"导出最近输入";
        panel.prompt = @"导出";
        panel.canCreateDirectories = YES;
        NSString *ext = pdf ? @"pdf" : @"md";
        panel.allowedContentTypes = @[pdf ? UTTypePDF : [UTType typeWithFilenameExtension:ext]];
        panel.nameFieldStringValue = [@"Voco 最近输入" stringByAppendingPathExtension:ext];
        [panel beginSheetModalForWindow:window completionHandler:^(NSModalResponse response) {
            if (response != NSModalResponseOK) return;
            voco_write_history(window, panel.URL, rows, pdf);
        }];
    });
}
