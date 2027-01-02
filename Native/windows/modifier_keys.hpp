// [INPUT]: 接收左右修饰键的按下、松开、组合取消和单调时钟。
// [OUTPUT]: 区分长按听写、单按标注和同侧双击。仅空闲且有标注时等待第二击。
// [POS]: 桌面桥持有单个状态。按键变化、切换会话或录入朗读键时撤销等待。
// [PROTOCOL]: Update this header on change, then check AGENTS.md
struct ModifierGesture {
    // 7 是关闭，0 表示其他按键。Windows 的六个物理键使用桥接编号。
    int held = 0, pending = 0, owner = 0;
    unsigned long long pressed = 0, until = 0;
    bool second = false, holding = false, markLocated = false;

    void interrupt() {
        if (holding && current.phase == Session::Recording && !current.locked && current.id == owner)
            cancel();
        *this = {};
    }

    bool canDouble(int key) const {
        if (current.phase != Session::Idle || (key == cfg.key && !cfg.single))
            return false;
        return (key == cfg.clearKey && !notes.empty()) || (key == cfg.shotKey && hasVisibleMark());
    }

    void single(int key) {
        if (key == cfg.key && cfg.single)
            beginRecording(false, true);
        else if (key == cfg.mark)
            beginRecording(true, true);
    }

    void tick(unsigned long long now) {
        if (pending && (current.phase != Session::Idle || owner != generation)) {
            pending = 0;
        } else if (pending && now >= until) {
            int key = pending;
            pending = 0;
            if (canDouble(key))
                single(key);
        }
        if (held && held == cfg.key && !holding && current.phase == Session::Idle &&
            owner == generation && now - pressed >= 220) {
            beginRecording(false, false);
            holding = current.phase == Session::Recording;
            owner = current.id;
            if (!holding)
                held = 0;
        }
    }

    void press(int key, unsigned long long now) {
        if (!key || (key != cfg.key && key != cfg.mark && key != cfg.clearKey && key != cfg.shotKey)) {
            interrupt();
            return;
        }
        if (held == key)
            return;
        if (held) {
            interrupt();
            return;
        }
        second = pending == key && owner == generation && now < until;
        pending = 0;
        held = key;
        pressed = now;
        markLocated = current.phase == Session::Recording && current.mark && key == cfg.mark && locateMark();
        owner = current.phase == Session::Idle ? generation : current.id;
    }

    void release(int key, unsigned long long now) {
        if (!held || key != held)
            return;
        held = 0;
        if (holding) {
            holding = false;
            if (current.phase == Session::Recording && current.id == owner && !current.locked)
                submit();
            return;
        }
        if (current.phase == Session::Recording) {
            if (current.id == owner && current.locked && key == (current.mark ? cfg.mark : cfg.key))
                submit(markLocated);
            return;
        }
        if (current.phase != Session::Idle || owner != generation || now - pressed > 300)
            return;
        bool dictateTwice = key == cfg.key && !cfg.single;
        if (dictateTwice || canDouble(key)) {
            if (!second) {
                pending = key;
                until = now + (dictateTwice ? 420 : 350);
            } else if (dictateTwice) {
                beginRecording(false, true);
            } else if (key == cfg.shotKey) {
                copyMarkedScreens();
            } else if (key == cfg.clearKey) {
                clearNotes();
            }
        } else if (!second) {
            single(key);
        }
    }
};
static ModifierGesture modifiers;

// 独按必须从所有修饰键均已松开时开始。忽略长按重复和中途取消后的重复。
static unsigned pressedModifiers;
static void modifierEdge(int key, bool up, bool blocked, unsigned long long now) {
    const unsigned bit = 1u << key;
    const bool repeat = (pressedModifiers & bit) != 0;
    if (up)
        pressedModifiers &= ~bit;
    else
        pressedModifiers |= bit;
    if (blocked || (pressedModifiers & ~bit))
        modifiers.interrupt();
    else if (up)
        modifiers.release(key, now);
    else if (!repeat)
        modifiers.press(key, now);
}
