// [INPUT]: 仅接收 Voco 向原生编辑框交付的范围或用户主动编辑的标注。
// [OUTPUT]: 忽略中英文间空格和句末标点，过滤拼音。删除最新记录时保留重试队列。提取短词修正。续改前核对焦点、原文、长度、光标与有效期。
// [POS]: 临时记录不写盘。交给 Blood 处理去重、撤销和手动词条优先级。
// [PROTOCOL]: Update this header on change, then check AGENTS.md
static bool latin(wchar_t ch) {
    return (ch >= L'A' && ch <= L'Z') || (ch >= L'a' && ch <= L'z');
}
static bool han(wchar_t ch) {
    return ch >= 0x4e00 && ch <= 0x9fff;
}
static bool term(const wstring& s) {
    if (s.size() < 2 || s.size() > 20)
        return false;
    if (all_of(s.begin(), s.end(), latin)) {
        auto lower = s;
        CharLowerBuffW(lower.data(), DWORD(lower.size()));
        return wstring(L" no not yes true false never can cannot will and the you are for from to on off do "
                       L"go is in of ")
                   .find(L" " + lower + L" ") == wstring::npos;
    }
    return s.size() <= 6 && all_of(s.begin(), s.end(), han) &&
           s.find_first_of(L"不别没无否要能有应该的是了把在给和或但我你他她它们这那请让去来很先再就才也都该和"
                           L"吗啊嗯吧年月日周点号元零一二三四五六七八九十百千万亿") == wstring::npos;
}
// 系统 ICU 不可用时跳过需要拼音核验的词。
static wstring pinyin(const wstring& text) {
    static auto module = LoadLibraryExW(L"icu.dll", nullptr, LOAD_LIBRARY_SEARCH_SYSTEM32);
    if (!module)
        return {};
    using Open = void* (*)(const wchar_t*, int, int, const wchar_t*, int, void*, int*);
    using Convert = void (*)(const void*, wchar_t*, int*, int, int, int*, int*);
    using Close = void (*)(void*);
    static auto open = (Open)GetProcAddress(module, "utrans_openU");
    static auto convert = (Convert)GetProcAddress(module, "utrans_transUChars");
    static auto close = (Close)GetProcAddress(module, "utrans_close");
    if (!open || !convert || !close)
        return {};
    int error = 0;
    auto trans = open(L"Han-Latin; Latin-ASCII", -1, 0, nullptr, 0, nullptr, &error);
    if (!trans)
        return {};
    wchar_t buf[128]{};
    wcscpy_s(buf, text.c_str());
    int n = int(text.size()), end = n;
    convert(trans, buf, &n, 128, 0, &end, &error);
    close(trans);
    return error > 0 || n < 1 || n >= 128 ? wstring{} : wstring(buf, n);
}
static bool similarWord(wstring a, wstring b) {
    if (han(a[0]) != han(b[0])) {
        auto& en = han(a[0]) ? b : a;
        auto& zh = han(a[0]) ? a : b;
        for (auto word : {L"密码", L"密钥", L"账号", L"删除", L"取消", L"打开", L"关闭", L"发送", L"保存",
                          L"确认", L"今天", L"明天", L"现在", L"修改", L"测试", L"发布"})
            if (zh.find(word) != wstring::npos)
                return false;
        if (en.size() > 16 || zh.size() > 5) return false;
        auto upper = [](wchar_t c) { return c >= 'A' && c <= 'Z'; };
        if (en.size() == 2) return all_of(en.begin(), en.end(), upper);
        if (any_of(en.begin(), en.end(), upper)) return true;
        auto spelling = pinyin(zh);
        spelling.erase(std::remove(spelling.begin(), spelling.end(), L' '), spelling.end());
        return !spelling.empty() && en != spelling;
    }
    if (han(a[0])) {
        if (a.size() != b.size()) return false;
        auto x = pinyin(a), y = pinyin(b);
        return !x.empty() && x == y;
    }
    CharLowerBuffW(a.data(), DWORD(a.size()));
    CharLowerBuffW(b.data(), DWORD(b.size()));
    if (a == b)
        return true;
    if (min(a.size(), b.size()) < 3)
        return false;
    int d[21][21]{};
    for (int i = 0; i < 21; i++)
        d[i][0] = d[0][i] = i;
    for (size_t i = 1; i <= a.size(); i++)
        for (size_t j = 1; j <= b.size(); j++)
            d[i][j] = min({d[i - 1][j] + 1, d[i][j - 1] + 1, d[i - 1][j - 1] + (a[i - 1] != b[j - 1])});
    return d[a.size()][b.size()] <= (min(a.size(), b.size()) >= 6 ? 2 : 1);
}
static bool joined(const wstring& s, size_t p) {
    return p < s.size() && (latin(s[p]) || iswdigit(s[p]) || wcschr(L"_/@-#", s[p]));
}
static wstring termContext(const wstring& raw) {
    wstring out;
    auto end = raw.find_last_not_of(L" 　。！？!?.,，；;");
    if (end == wstring::npos) return out;
    for (size_t i = 0; i <= end; ) {
        if (raw[i] != L' ' && raw[i] != L'　') { out += raw[i++]; continue; }
        auto start = i;
        while (i <= end && (raw[i] == L' ' || raw[i] == L'　')) ++i;
        if (!out.empty() && !(han(out.back()) && latin(raw[i])) && !(latin(out.back()) && han(raw[i])))
            out.append(raw, start, i - start);
    }
    return out;
}
static void learnPair(const wstring& before, const wstring& after) {
    if (!cfg.learn || max(before.size(), after.size()) > 2048) return;
    auto a = termContext(before), b = termContext(after);
    if (a == b)
        return;
    size_t start = 0, x = a.size(), y = b.size();
    while (start < min(x, y) && a[start] == b[start])
        start++;
    if (start == min(x, y))
        return;
    while (x > start && y > start && a[x - 1] == b[y - 1]) {
        x--;
        y--;
    }
    if (latin(a[start]) || latin(b[start])) {
        while (start && latin(a[start - 1]))
            start--;
        while (x < a.size() && latin(a[x])) {
            x++;
            y++;
        }
    } else if (x == start + 1 && y == start + 1) {
        if (start && term(a.substr(start - 1, 2)))
            start--;
        else if (x < a.size()) {
            x++;
            y++;
        }
    }
    auto old = a.substr(start, x - start), word = b.substr(start, y - start);
    if (!joined(a, start - 1) && !joined(a, x) && term(old) && term(word) && similarWord(old, word))
        emit(VOCO_EV_LEARN, utf(old), utf(word));
}
struct RecentEdit {
    HWND target = nullptr, focus = nullptr;
    DWORD start = 0, total = 0;
    ULONGLONG until = 0, changed = 0;
    wstring text, candidate;
};
static RecentEdit recent;

int32_t voco_valid_term(const char* word) {
    return word && term(wide(word));
}

void voco_discard_latest(const char* next) {
    recent = {};
    lastFinal = next ? next : "";
    audio.clear();
}
static bool editInfo(HWND w, DWORD& start, DWORD& end, DWORD& length) {
    DWORD_PTR n = 0;
    if (!SendMessageTimeoutW(w, EM_GETSEL, (WPARAM)&start, (LPARAM)&end, SMTO_ABORTIFHUNG | SMTO_BLOCK, 100,
                             &n) ||
        !SendMessageTimeoutW(w, WM_GETTEXTLENGTH, 0, 0, SMTO_ABORTIFHUNG | SMTO_BLOCK, 100, &n))
        return false;
    length = DWORD(n);
    return end <= length && start <= end;
}
static wstring editSlice(HWND w, DWORD start, DWORD length, DWORD total) {
    if (length > 2070 || !length || start + length > total)
        return {};
    // 整个字段都是本句时可直接核对。长文仅用 UIA 请求本句范围。
    if (!start && length == total) {
        DWORD_PTR n = 0;
        wstring s(length + 1, 0);
        if (SendMessageTimeoutW(w, WM_GETTEXT, length + 1, (LPARAM)s.data(), SMTO_ABORTIFHUNG | SMTO_BLOCK,
                                150, &n) &&
            n == length)
            return s.substr(0, length);
        return {};
    }
    ComPtr<IUIAutomation> u;
    ComPtr<IUIAutomationElement> el;
    ComPtr<IUIAutomationTextPattern> pattern;
    ComPtr<IUIAutomationTextRange> r;
    BOOL password = TRUE;
    int moved = 0;
    BSTR value = nullptr;
    if (FAILED(CoCreateInstance(CLSID_CUIAutomation, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&u))) ||
        FAILED(u->ElementFromHandle(w, &el)) || !el || FAILED(el->get_CurrentIsPassword(&password)) ||
        password || FAILED(el->GetCurrentPatternAs(UIA_TextPatternId, IID_PPV_ARGS(&pattern))) || !pattern ||
        FAILED(pattern->get_DocumentRange(&r)) || !r ||
        FAILED(
            r->MoveEndpointByUnit(TextPatternRangeEndpoint_Start, TextUnit_Character, int(start), &moved)) ||
        moved != int(start) || FAILED(r->GetText(int(length), &value)) || !value)
        return {};
    wstring text(value, SysStringLen(value));
    SysFreeString(value);
    return text;
}
static bool previousSentence(HWND w, HWND focus) {
    DWORD a = 0, b = 0, len = 0;
    return recent.focus == focus && recent.target == w && GetTickCount64() < recent.until &&
           validTarget(w, focus) && editInfo(focus, a, b, len) && len == recent.total && a == b &&
           a == recent.start + recent.text.size() &&
           editSlice(focus, recent.start, DWORD(recent.text.size()), len) == recent.text &&
           validTarget(w, focus);
}
static void observeEdit(ULONGLONG now) {
    static ULONGLONG next = 0;
    if (!recent.focus || now < next)
        return;
    next = now + 450;
    if (now >= recent.until || !validTarget(recent.target, recent.focus)) {
        recent = {};
        return;
    }
    if (!cfg.learn || current.phase != Session::Idle)
        return;
    DWORD a = 0, b = 0, len = 0;
    if (!editInfo(recent.focus, a, b, len) || a != b)
        return;
    int n = int(recent.text.size()) + int(len) - int(recent.total);
    if (n < 2 || abs(n - int(recent.text.size())) > 18 || a < recent.start || a > recent.start + n) {
        recent = {};
        return;
    }
    auto text = editSlice(recent.focus, recent.start, n, len);
    if (text.empty() || text == recent.text) {
        recent.candidate.clear();
        return;
    }
    if (text != recent.candidate) {
        recent.candidate = text;
        recent.changed = now;
        return;
    }
    if (now - recent.changed >= 1500) {
        learnPair(recent.text, text);
        recent = {};
    }
}
static bool replaceEdit(const wstring& input) {
    HWND w = current.focus;
    DWORD a = 0, b = 0, total = 0;
    if (current.continuation) {
        if (!previousSentence(current.target, w) || utf(recent.text) != current.selection)
            return false;
        DWORD_PTR result = 0;
        if (!SendMessageTimeoutW(w, EM_SETSEL, recent.start, recent.start + recent.text.size(),
                                 SMTO_ABORTIFHUNG | SMTO_BLOCK, 100, &result))
            return false;
    }
    bool known = editInfo(w, a, b, total);
    if (current.continuation && (!known || a != recent.start || b - a != recent.text.size() ||
                                 editSlice(w, a, b - a, total) != recent.text))
        return false;
    recent = {};
    if (!validTarget(current.target, w))
        return false;
    DWORD_PTR result = 0;
    if (!SendMessageTimeoutW(w, EM_REPLACESEL, TRUE, (LPARAM)input.c_str(), SMTO_ABORTIFHUNG | SMTO_BLOCK,
                             1000, &result))
        return false;
    if (known && input.size() <= 2048 && input.find_first_of(L"\r\n") == wstring::npos &&
        (cfg.learn || (cfg.writing.contains("edit") && cfg.writing["edit"] == true))) {
        DWORD left = 0, right = 0, len = 0;
        if (editInfo(w, left, right, len) && left == right && left == a + input.size() &&
            len == total - (b - a) + input.size())
            recent = {current.target, w, a, len, GetTickCount64() + 30000, 0, input, {}};
    }
    return true;
}
