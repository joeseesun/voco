// [INPUT]: 听写定位点、编辑文本和标注菜单动作。
// [OUTPUT]: 标注与截图共用文字绘制。保存落点窗口。在标签原位改字，保存时提取词对。箭头独立穿透点击，拖动后保持锚点。
// [POS]: 仅保留会话窗口。清除标注不改录音、最近输入和收纳篮。
// [PROTOCOL]: Update this header on change, then check AGENTS.md
struct Note {
    POINT anchor;
    HWND target = nullptr;
    HWND arrow = nullptr;
    bool visible = true;
    COLORREF color = RGB(255, 242, 177);
};
static map<HWND, Note> notes;
static HWND editor = nullptr, editing = nullptr;
static void displayPanel(HWND w, const string& text, POINT at);
static wstring windowText(HWND w) {
    wstring text(GetWindowTextLengthW(w) + 1, 0);
    text.resize(GetWindowTextW(w, text.data(), int(text.size())));
    return text;
}
static void drawNote(HDC dc, RECT box, const wstring& text, COLORREF color, HFONT font) {
    auto brush = CreateSolidBrush(color);
    FillRect(dc, &box, brush);
    DeleteObject(brush);
    SetBkMode(dc, TRANSPARENT);
    SetTextColor(dc, RGB(31, 31, 31));
    auto old = SelectObject(dc, font);
    InflateRect(&box, -12, -8);
    DrawTextW(dc, text.c_str(), -1, &box, DT_NOPREFIX | DT_WORDBREAK | DT_EDITCONTROL);
    SelectObject(dc, old);
}
static void updateArrow(HWND w) {
    if (!notes.count(w))
        return;
    auto& note = notes.at(w);
    RECT r;
    GetWindowRect(w, &r);
    auto p = note.anchor;
    POINT q{clamp(p.x, r.left, r.right), clamp(p.y, r.top, r.bottom)};
    double dx = q.x - p.x, dy = q.y - p.y, len = hypot(dx, dy);
    if (!note.visible || len < 18) {
        if (note.arrow)
            ShowWindow(note.arrow, SW_HIDE);
        return;
    }
    if (!note.arrow) {
        note.arrow = CreateWindowExW(WS_EX_NOACTIVATE | WS_EX_TOOLWINDOW | WS_EX_TOPMOST | WS_EX_LAYERED |
                                         WS_EX_TRANSPARENT,
                                     L"STATIC", L"", WS_POPUP | SS_WHITERECT, 0, 0, 1, 1, nullptr, nullptr,
                                     GetModuleHandleW(nullptr), nullptr);
        if (!note.arrow)
            return;
        SetLayeredWindowAttributes(note.arrow, 0, 245, LWA_ALPHA);
    }
    int x = min(p.x, q.x) - 12, y = min(p.y, q.y) - 12;
    auto point = [&](double advance, double offset) -> POINT {
        return {LONG(round(p.x - x + (dx * advance - dy * offset) / len)),
                LONG(round(p.y - y + (dy * advance + dx * offset) / len))};
    };
    POINT poly[] = {point(0, 0),   point(16, -9), point(13, -2), point(len, -2),
                    point(len, 2), point(13, 2),  point(16, 9)};
    SetWindowRgn(note.arrow, CreatePolygonRgn(poly, 7, WINDING), TRUE);
    SetWindowPos(note.arrow, w, x, y, int(abs(dx)) + 24, int(abs(dy)) + 24, SWP_SHOWWINDOW | SWP_NOACTIVATE);
}
static void finishNote(bool save) {
    if (!editor)
        return;
    auto edit = editor, w = editing;
    editor = editing = nullptr;
    auto value = windowText(edit), old = windowText(w);
    DestroyWindow(edit);
    if (save && value.find_first_not_of(L" \t\n\r") != wstring::npos && old != value) {
        RECT r;
        GetWindowRect(w, &r);
        displayPanel(w, utf(value), {r.left, r.top});
        learnPair(old, value);
    }
    updateArrow(w);
}
static LRESULT CALLBACK editProc(HWND w, UINT msg, WPARAM wp, LPARAM lp, UINT_PTR, DWORD_PTR) {
    if (msg == WM_KEYDOWN && (wp == VK_ESCAPE || (wp == VK_RETURN && !down(VK_SHIFT)))) {
        finishNote(wp == VK_RETURN);
        return 0;
    }
    if (msg == WM_KILLFOCUS && editor == w)
        PostMessageW(w, WM_APP + 7, 0, 0);
    if (msg == WM_APP + 7 && editor == w) {
        finishNote(true);
        return 0;
    }
    return DefSubclassProc(w, msg, wp, lp);
}
static void editNote(HWND w, bool selectAll, POINT p) {
    finishNote(true);
    RECT r;
    GetWindowRect(w, &r);
    editor =
        CreateWindowExW(WS_EX_TOOLWINDOW | WS_EX_TOPMOST | WS_EX_CLIENTEDGE, L"EDIT", windowText(w).c_str(),
                        WS_POPUP | WS_VISIBLE | ES_MULTILINE | ES_WANTRETURN | ES_AUTOVSCROLL | WS_VSCROLL,
                        r.left, r.top, max(260L, r.right - r.left), max(82L, r.bottom - r.top), w, nullptr,
                        GetModuleHandleW(nullptr), nullptr);
    if (!editor)
        return;
    editing = w;
    SetWindowSubclass(editor, editProc, 2, 0);
    SendMessageW(editor, WM_SETFONT, (WPARAM)uiFont, TRUE);
    SetForegroundWindow(editor);
    SetFocus(editor);
    ScreenToClient(editor, &p);
    auto pos = LOWORD(SendMessageW(editor, EM_CHARFROMPOS, 0, MAKELPARAM(p.x, p.y)));
    SendMessageW(editor, EM_SETSEL, selectAll ? 0 : pos, selectAll ? -1 : pos);
}
static void removeNote(HWND w) {
    if (editing == w)
        finishNote(false);
    if (notes.count(w) && notes.at(w).arrow)
        DestroyWindow(notes.at(w).arrow);
    notes.erase(w);
    DestroyWindow(w);
}
static void clearNotes() {
    while (!notes.empty())
        removeNote(notes.begin()->first);
}
static void noteMenu(HWND w, POINT p) {
    HMENU menu = CreatePopupMenu();
    AppendMenuW(menu, MF_STRING, 1, L"编辑文字");
    AppendMenuW(menu, MF_STRING, 2, L"复制标注");
    AppendMenuW(menu, MF_STRING | (notes.at(w).visible ? MF_CHECKED : 0), 3, L"显示箭头");
    AppendMenuW(menu, MF_SEPARATOR, 0, nullptr);
    COLORREF colors[] = {RGB(255, 242, 177), RGB(207, 232, 255), RGB(255, 211, 214), RGB(243, 243, 244)};
    const wchar_t* labels[] = {L"浅黄", L"浅蓝", L"浅红", L"白色"};
    for (int i = 0; i < 4; i++)
        AppendMenuW(menu, MF_STRING | (notes.at(w).color == colors[i] ? MF_CHECKED : 0), 4 + i, labels[i]);
    AppendMenuW(menu, MF_SEPARATOR, 0, nullptr);
    AppendMenuW(menu, MF_STRING, 8, L"删除标注");
    AppendMenuW(menu, MF_STRING, 9, L"清空所有标注");
    int a = TrackPopupMenu(menu, TPM_RETURNCMD | TPM_RIGHTBUTTON, p.x, p.y, 0, w, nullptr);
    DestroyMenu(menu);
    if (!notes.count(w))
        return;
    if (a == 1)
        editNote(w, true, p);
    if (a == 2)
        setClip(utf(windowText(w)));
    if (a == 3) {
        notes.at(w).visible = !notes.at(w).visible;
        updateArrow(w);
    }
    if (a >= 4 && a <= 7) {
        notes.at(w).color = colors[a - 4];
        InvalidateRect(w, nullptr, FALSE);
    }
    if (a == 8)
        removeNote(w);
    if (a == 9)
        clearNotes();
}
