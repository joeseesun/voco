// [INPUT]: 读取本机定制包和隔离的引擎目录。
// [OUTPUT]: 验证插件保留、离线复用、篡改拒绝和修复。
// [POS]: 仅操作临时目录。签名和备份调用生产代码。
// [PROTOCOL]: Update this header on change, then check AGENTS.md
#import <Foundation/Foundation.h>
#include <assert.h>
static NSString *root;
static NSString *voco_support_dir(void) { return root; }
#import "../Native/voco_neutts.h"

int main(int argc, const char **argv) {
    @autoreleasepool {
        assert(argc == 3);
        root = @(argv[2]);
        NSString *source = @(argv[1]);
        NSString *dest = voco_neu_saved();
        assert(!voco_has_neutts());
        assert(voco_neu_valid(source));
        assert(voco_preserve_neu(source,dest));
        assert(voco_has_neutts() && [voco_neu_plugin() isEqual:dest]);
        assert(voco_preserve_neu(source,dest));
        NSString *data = [dest stringByAppendingPathComponent:@"Contents/Resources/neutts.json"];
        assert([NSData.data writeToFile:data atomically:YES]);
        assert(!voco_has_neutts());
        assert(!voco_preserve_neu(dest,[root stringByAppendingPathComponent:@"invalid.bundle"]));
        assert(voco_preserve_neu(source,dest) && voco_has_neutts());
        assert(!voco_preserve_neu(source,[data stringByAppendingPathComponent:@"blocked.bundle"]));
        puts("OK: signed engine, migration, integrity, repair and blocked destination");
    }
}
