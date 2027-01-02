// [INPUT]: 使用 Windows 真实手势逻辑、虚拟时钟和模拟录音会话。
// [OUTPUT]: 验证六个修饰键、同键分流、组合取消与跨会话保护。
// [POS]: 在 Mac 上运行。不注册系统事件，不打开麦克风或剪贴板。
// [PROTOCOL]: Update this header on change, then check AGENTS.md
#include <cassert>
#include <cstdio>
#include <vector>
static struct {
    int key = 4, mark = 9, clearKey = 9, shotKey = 4;
    bool single = true;
} cfg;
struct Session {
    enum { Idle, Recording } phase = Idle;
    int id = 0;
    bool mark = false, locked = false;
};
static Session current;
static int generation, shots, submitted;
static std::vector<int> notes{1};
static bool hasVisibleMark() { return !notes.empty(); }
static void copyMarkedScreens() { ++shots; }
static void clearNotes() { notes.clear(); }
static void beginRecording(bool mark, bool locked) {
    assert(current.phase == Session::Idle);
    current = {Session::Recording, ++generation, mark, locked};
}
static void cancel() { current = {}; }
static bool locateMark() { return true; }
static void submit(bool markLocated = false) {
    assert(markLocated == current.mark);
    ++submitted;
    cancel();
}
#include "../Native/windows/modifier_keys.hpp"

static unsigned long long now;
static void edge(int key, bool up, bool blocked = false) {
    now += 30;
    modifierEdge(key, up, blocked, now);
}
static void tap(int key) {
    edge(key, false);
    edge(key, true);
}
static void waitFor(unsigned ms) {
    now += ms;
    modifiers.tick(now);
}

int main() {
    for (int key : {4, 9, 10, 11, 12, 13}) {
        cfg = {key, 7, 7, key, true};
        notes = {1};
        int before = shots;
        tap(key);
        waitFor(340);
        assert(modifiers.pending && current.phase == Session::Idle);
        waitFor(11);
        assert(current.locked && !current.mark);
        tap(key);
        assert(current.phase == Session::Idle);
        tap(key);
        tap(key);
        assert(shots == before + 1 && current.phase == Session::Idle);
        edge(key, false);
        waitFor(230);
        assert(current.phase == Session::Recording && !current.locked);
        edge(key, true);
        assert(current.phase == Session::Idle);
        cfg.single = false;
        tap(key);
        tap(key);
        assert(current.locked && shots == before + 1);
        tap(key);
        cfg = {7, key, key, 7, true};
        tap(key);
        tap(key);
        assert(notes.empty() && current.phase == Session::Idle);
        tap(key);
        assert(current.mark && current.locked);
        tap(key);
        assert(current.phase == Session::Idle);
    }
    assert(submitted == 24);
    cfg = {};
    notes = {1};
    // 两侧 Ctrl、AltGr 的 Ctrl + 右 Alt 和带系统键的独按。
    for (int other : {4, 13}) {
        edge(9, false);
        edge(other, false);
        edge(9, true);
        edge(other, false);
        edge(other, true);
        assert(!modifiers.pending && !modifiers.held && current.phase == Session::Idle);
    }
    cfg.mark = 13;
    edge(13, false, true);
    edge(13, true);
    assert(current.phase == Session::Idle);
    tap(4);
    modifiers.interrupt();
    waitFor(400);
    assert(current.phase == Session::Idle);
    tap(4);
    ++generation;
    waitFor(400);
    assert(current.phase == Session::Idle);
    edge(4, false);
    waitFor(250);
    modifiers.interrupt();
    edge(4, true);
    assert(current.phase == Session::Idle && submitted == 24);
    puts("OK: Windows modifier gestures, chords, double dictation and stale sessions");
}
