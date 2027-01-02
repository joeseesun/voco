// [INPUT]: 接收主窗口的 WM_INPUT。扫描码只用于区分修饰键左右侧。
// [OUTPUT]: 向 ModifierGesture 发送物理键事件。其他按键、点击和滚轮只取消候选。
// [POS]: 保留系统原始输入路径。不拦截按键，不记录文字。
// [PROTOCOL]: Update this header on change, then check AGENTS.md
static unsigned pressedModifiers;

static int physicalKey(const RAWKEYBOARD& key) {
    bool right = (key.Flags & RI_KEY_E0) != 0;
    switch (key.VKey) {
    case VK_CONTROL: return right ? 4 : 9;
    case VK_RCONTROL: return 4;
    case VK_LCONTROL: return 9;
    case VK_SHIFT: return key.MakeCode == 0x36 ? 11 : 10;
    case VK_LSHIFT: return 10;
    case VK_RSHIFT: return 11;
    case VK_MENU: return right ? 13 : 12;
    case VK_LMENU: return 12;
    case VK_RMENU: return 13;
    default: return 0;
    }
}

static void modifierInput(LPARAM param) {
    RAWINPUT raw{};
    UINT bytes = sizeof(raw);
    if (GetRawInputData(reinterpret_cast<HRAWINPUT>(param), RID_INPUT, &raw, &bytes,
                        sizeof(RAWINPUTHEADER)) == UINT(-1))
        return;
    if (raw.header.dwType == RIM_TYPEMOUSE) {
        if (raw.data.mouse.usButtonFlags && modifiers.held)
            modifiers.interrupt();
        else if (raw.data.mouse.usButtonFlags)
            modifiers.pending = 0;
        return;
    }
    if (raw.header.dwType != RIM_TYPEKEYBOARD)
        return;
    const auto& k = raw.data.keyboard;
    bool up = (k.Flags & RI_KEY_BREAK) != 0;
    int key = physicalKey(k);
    if (!key) {
        if (!up) {
            // 录音期间 Tab 收纳和 Esc 取消由 tick 分发。
            if (modifiers.holding && (k.VKey == VK_TAB || k.VKey == VK_ESCAPE))
                return;
            modifiers.interrupt();
        }
        return;
    }
    unsigned bit = 1u << key;
    if (up)
        pressedModifiers &= ~bit;
    else
        pressedModifiers |= bit;
    if (!cfg.enabled || capturingKey || editor) {
        modifiers.interrupt();
        return;
    }
    // AltGr 在部分布局产生附加 Ctrl。组合期间不触发任何独按。
    if ((pressedModifiers & ~bit) || down(VK_LWIN) || down(VK_RWIN) ||
        (key == 13 && down(VK_CONTROL)) || down(VK_LBUTTON) || down(VK_RBUTTON)) {
        modifiers.interrupt();
        return;
    }
    if (up)
        modifiers.release(key, GetTickCount64());
    else
        modifiers.press(key, GetTickCount64());
}

static bool registerModifiers(HWND window) {
    DWORD flags = window ? RIDEV_INPUTSINK : RIDEV_REMOVE;
    RAWINPUTDEVICE devices[] = {{1, 6, flags, window}, {1, 2, flags, window}};
    return RegisterRawInputDevices(devices, 2, sizeof(RAWINPUTDEVICE)) != FALSE;
}
