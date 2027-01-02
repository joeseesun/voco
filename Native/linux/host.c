// [INPUT]: Blood 可执行文件提供事件投递和窗口显隐。
// [OUTPUT]: 初始化 Linux 桌面桥并传入宿主回调。
// [POS]: 动态库不依赖可执行文件导出内部符号。
// [PROTOCOL]: Update this header on change, then check AGENTS.md
#include <stdint.h>

extern uint64_t blood_ui_post_event(uint64_t, uint64_t, uint64_t, int64_t, int64_t);
extern uint64_t blood_ui_set_visible(uint64_t, uint64_t);
extern void voco_linux_init(uint64_t host,
    uint64_t (*post)(uint64_t, uint64_t, uint64_t, int64_t, int64_t),
    uint64_t (*visible)(uint64_t, uint64_t));

void voco_init_runtime(uint64_t host) {
    voco_linux_init(host, blood_ui_post_event, blood_ui_set_visible);
}
