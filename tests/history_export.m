// [INPUT]: 使用合成中文长稿和原生导出编码器。
// [OUTPUT]: 验证 Markdown 原样保留换行、PDF 分页和行序。
// [POS]: 供 shelf.m 调用。仅在测试中链接 PDFKit。
// [PROTOCOL]: Update this header on change, then check AGENTS.md
#import <PDFKit/PDFKit.h>

static void testHistoryExport(void) {
    NSArray *shortRows = @[@"第一条\n下一行", @"第二条 & Voco"];
    NSString *md = [[NSString alloc] initWithData:voco_history_markdown(shortRows) encoding:NSUTF8StringEncoding];
    assert([md isEqualToString:@"# 最近输入\n\n## 01\n\n第一条\n下一行\n\n## 02\n\n第二条 & Voco\n"]);
    NSMutableString *longRow = [NSMutableString string];
    for (int i = 0; i < 125; i++) {
        [longRow appendFormat:@"测试行%03d：本行用于核对跨页续排。\n", i];
    }
    NSData *data = voco_history_pdf(@[@"首条终稿", longRow, @"最后一条"]);
    PDFDocument *pdf = [[PDFDocument alloc] initWithData:data];
    assert(pdf.pageCount > 2);
    NSString *text = pdf.string;
    assert([text containsString:@"首条终稿"] && [text containsString:@"最后一条"]);
    NSUInteger cursor = 0;
    for (int i = 0; i < 125; i++) {
        NSString *token = [NSString stringWithFormat:@"测试行%03d", i];
        NSRange found = [text rangeOfString:token options:0 range:NSMakeRange(cursor, text.length - cursor)];
        assert(found.location != NSNotFound);
        cursor = NSMaxRange(found);
    }
    assert([text rangeOfString:@"最后一条"].location > cursor);
}
