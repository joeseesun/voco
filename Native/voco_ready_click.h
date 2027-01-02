// [INPUT]: 使用 voco_mac.m 的辅助功能查询、点击坐标和系统指针。
// [OUTPUT]: 微信未暴露输入框时，返回需复核的前台窗口。
// [POS]: 只补充用户单击后的命中判断。不移动指针或提交文字。
// [PROTOCOL]: Update this header on change, then check AGENTS.md

#import <Carbon/Carbon.h>

static BOOL voco_is_wechat(NSRunningApplication *app) {
    return [app.bundleIdentifier isEqual:@"com.tencent.xinWeChat"];
}

// ==== 系统指针是副本。按图像判断，不能按对象地址判断。 ====
static BOOL voco_text_cursor(NSCursor *cursor) {
    if (!cursor) return NO;
    NSCursor *beam = NSCursor.IBeamCursor;
    if (cursor == beam) return YES;
    // 系统副本与内置图像的分辨率和 TIFF 元数据不同。只比较同尺寸的透明度轮廓。
    uint8_t masks[2][32*32] = {0};
    for (int i=0; i<2; i++) {
        NSImage *image = (i ? beam : cursor).image;
        CGImageRef cg = [image CGImageForProposedRect:NULL context:nil hints:nil];
        if (!cg) return NO;
        CGContextRef ctx = CGBitmapContextCreate(masks[i],32,32,8,32,NULL,(CGBitmapInfo)kCGImageAlphaOnly);
        if (!ctx) return NO;
        CGContextDrawImage(ctx,CGRectMake(0,0,32,32),cg);
        CGContextRelease(ctx);
    }
    int overlap = 0, total = 0;
    for (int i=0; i<32*32; i++) {
        overlap += MIN(masks[0][i], masks[1][i]);
        total += MAX(masks[0][i], masks[1][i]);
    }
    return total > 0 && overlap >= total * 0.80;
}

// ==== 微信 4.1 的自绘聊天区有时只返回窗口。位置只用于排除，不能单独授权粘贴。 ====
static BOOL voco_in_composer(CGRect window, CGPoint click) {
    CGFloat width = CGRectGetWidth(window), height = CGRectGetHeight(window);
    if (width < 620 || height < 400 || !CGRectContainsPoint(window, click)) return NO;
    CGFloat x = click.x - CGRectGetMinX(window);
    CGFloat bottom = CGRectGetMaxY(window) - click.y;
    // 排除会话栏、消息区、窗口边缘和右下角的发送按钮。
    return x >= MAX(300, width * 0.30) && x < width - 10 &&
        bottom >= 10 && bottom <= MIN(160, height * 0.25) &&
        !(x > width - 120 && bottom < 55);
}

static id voco_focused_window(pid_t pid) {
    AXUIElementRef app = AXUIElementCreateApplication(pid);
    AXUIElementSetMessagingTimeout(app, 0.15);
    id window = CFBridgingRelease(voco_ax_element_attr(app, CFSTR("AXFocusedWindow")));
    CFRelease(app);
    return window;
}

static BOOL voco_opaque_surface(AXUIElementRef node) {
    NSString *role = voco_ax_string_attr(node, CFSTR("AXRole"));
    BOOL enabled = YES, editable = YES;
    return ([role isEqual:@"AXWindow"] || [role isEqual:@"AXGroup"] || [role isEqual:@"AXUnknown"]) &&
        !voco_is_protected_ax(node) &&
        (!voco_ax_bool_attr(node, CFSTR("AXEditable"), &editable) || editable) &&
        (!voco_ax_bool_attr(node, CFSTR("AXEnabled"), &enabled) || enabled);
}

static BOOL voco_in_window(AXUIElementRef node, id window) {
    if (!node || !window) return NO;
    return CFEqual(node, (__bridge CFTypeRef)window) ||
        [CFBridgingRelease(voco_ax_element_attr(node, CFSTR("AXWindow"))) isEqual:window];
}

static id voco_chat_click_window(NSRunningApplication *front, id hit, CGPoint click, BOOL textCursor) {
    pid_t pid = front.processIdentifier;
    AXUIElementRef node = (__bridge AXUIElementRef)hit;
    if (!voco_is_wechat(front) || pid <= 0 || IsSecureEventInputEnabled() ||
        voco_ax_pid(node) != pid || !voco_opaque_surface(node)) return nil;
    id window = voco_focused_window(pid);
    AXUIElementRef win = (__bridge AXUIElementRef)window;
    if (voco_ax_pid(win) != pid || !voco_in_window(node, window) || !voco_opaque_surface(win)) return nil;
    BOOL modal = NO;
    if (![voco_ax_string_attr(win, CFSTR("AXRole")) isEqual:@"AXWindow"] ||
        (voco_ax_bool_attr(win, CFSTR("AXModal"), &modal) && modal)) return nil;
    NSString *subrole = voco_ax_string_attr(win, CFSTR("AXSubrole"));
    if (subrole.length && ![subrole isEqual:@"AXStandardWindow"]) return nil;

    id focus = CFBridgingRelease(voco_focused_ax(pid));
    AXUIElementRef field = (__bridge AXUIElementRef)focus;
    CGRect rect;
    if (field) {
        if (voco_ax_pid(field) != pid || voco_is_protected_ax(field)) return nil;
        NSString *role = voco_ax_string_attr(field, CFSTR("AXRole"));
        if (![role isEqual:@"AXApplication"]) {
            if (!voco_in_window(field, window)) return nil;
            if (voco_ax_is_input_role(role)) {
                BOOL editable = YES;
                voco_ax_bool_attr(field, CFSTR("AXEditable"), &editable);
                return editable && !voco_ax_is_blocked(field) && voco_ax_rect(field, &rect) &&
                    CGRectContainsPoint(rect, click) ? window : nil;
            }
            if (!voco_opaque_surface(field)) return nil;
        }
    }
    return textCursor && voco_ax_rect(win, &rect) && voco_in_composer(rect, click) ? window : nil;
}
