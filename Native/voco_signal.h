// [INPUT]: 两端提供起录、最后一帧和最后非零样本的单调时钟。
// [OUTPUT]: 区分等待首帧、断流、全零输入和正常录音。
// [POS]: 两端录音条共用。自然停顿不触发停止。
// [PROTOCOL]: Update this header on change, then check AGENTS.md
#pragma once
#include <stdint.h>
#include <stddef.h>
static inline const char *voco_input_status(double now, double start, double frame, double signal) {
    if (!frame) return now-start < 2 ? "正在连接麦克风…" : "未收到音频 · 请检查麦克风";
    if (now-frame >= 2) return "收音中断 · 请切换麦克风";
    if (now-(signal ? signal : start) >= 4) return "输入全静音 · 请检查麦克风";
    return "";
}
static inline int voco_has_samples(const int16_t *samples, size_t count) {
    for (size_t i=0; i<count; ++i) if (samples[i]) return 1;
    return 0;
}
