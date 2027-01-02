// [INPUT]: 读取目标程序、窗口类、UI Automation 焦点与剪贴板序号。
// [OUTPUT]: 按终端快捷键提交单行终稿。仅在剪贴板未变化时恢复快照。
// [POS]: desktop.hpp 已核对前台和焦点。普通编辑框沿用原路径。
// [PROTOCOL]: Update this header on change, then check AGENTS.md

namespace terminal {
enum class Route { Other, Blocked, CtrlV, CtrlShiftV };
static Route route(const wstring& exe, const wstring& cls, bool integrated) {
    if (!_wcsicmp(cls.c_str(),L"ConsoleWindowClass")) return Route::CtrlV;
    for (auto name : {L"WindowsTerminal.exe",L"WindowsTerminalPreview.exe",L"herdr-app.exe",
                      L"herdr.exe",L"wezterm-gui.exe",L"alacritty.exe",L"mintty.exe",L"Warp.exe"})
        if (!_wcsicmp(exe.c_str(),name)) return Route::CtrlShiftV;
    if (integrated) return Route::CtrlV;
    return Route::Other;
}
static bool editor(const wstring& exe) {
    for (auto name : {L"Code.exe",L"Code - Insiders.exe",L"Cursor.exe"})
        if (!_wcsicmp(exe.c_str(),name)) return true;
    return false;
}
static Route destination(HWND target) {
    auto exe=executable(target).filename().wstring();
    wchar_t cls[128]{};
    GetClassNameW(target,cls,128);
    auto result=route(exe,cls,false);
    if (result==Route::Other && !editor(exe)) return result;
    ComPtr<IUIAutomation> automation;
    ComPtr<IUIAutomationElement> field;
    if (SUCCEEDED(CoCreateInstance(CLSID_CUIAutomation,nullptr,CLSCTX_INPROC_SERVER,IID_PPV_ARGS(&automation))) &&
        SUCCEEDED(automation->GetFocusedElement(&field)) && field) {
        BOOL password=FALSE;
        if (SUCCEEDED(field->get_CurrentIsPassword(&password)) && password) return Route::Blocked;
        if (editor(exe)) {
            BSTR name=nullptr;
            if (SUCCEEDED(field->get_CurrentName(&name)) && name) {
                bool integrated=wcsstr(name,L"Terminal") || wcsstr(name,L"terminal") || wcsstr(name,L"终端");
                SysFreeString(name);
                return route(exe,cls,integrated);
            }
        }
    }
    return result;
}
static bool singleLine(const string& text) {
    if (text.empty() || text.size()>50000 || text.find(u8"\u2028")!=string::npos ||
        text.find(u8"\u2029")!=string::npos || text.find("\xC2\x85")!=string::npos) return false;
    for (unsigned char c : text) if (c<32 || c==127) return false;
    return true;
}
// 滤掉系统能从 Unicode 文本与 DIB 重建的格式。不改写不能完整复制的剪贴板。
static vector<pair<UINT,HANDLE>> saved;
static DWORD mark;
static ULONGLONG due;
static void discard() {
    for (auto& item : saved) GlobalFree(item.second);
    saved.clear();
    due=0;
}
static void restore(ULONGLONG now) {
    if (!due || now<due || !OpenClipboard(mainWindow)) return;
    if (GetClipboardOwner()==mainWindow && GetClipboardSequenceNumber()==mark && EmptyClipboard()) {
        for (auto& item : saved)
            if (SetClipboardData(item.first,item.second)) item.second=nullptr;
    }
    CloseClipboard();
    discard();
}
static bool snapshot(int revision) {
    if (due || !OpenClipboard(mainWindow)) return false;
    bool ok=revision==int(GetClipboardSequenceNumber());
    size_t room=32u*1024*1024;
    for (UINT f=0; ok && (f=EnumClipboardFormats(f));) {
        if ((f==CF_TEXT || f==CF_OEMTEXT || f==CF_LOCALE) && IsClipboardFormatAvailable(CF_UNICODETEXT)) continue;
        if (f==CF_BITMAP && IsClipboardFormatAvailable(CF_DIB)) continue;
        if (f==CF_BITMAP || f==CF_PALETTE || f==CF_METAFILEPICT || f==CF_ENHMETAFILE ||
            (f>=CF_PRIVATEFIRST && f<0xC000)) { ok=false; break; }
        auto value=GetClipboardData(f);
        size_t bytes=value ? GlobalSize(value) : 0;
        if (!bytes || bytes>room) { ok=false; break; }
        auto copy=OleDuplicateData(value,CLIPFORMAT(f),GMEM_MOVEABLE);
        if (!copy) { ok=false; break; }
        saved.emplace_back(f,copy);
        room-=bytes;
    }
    CloseClipboard();
    if (!ok) discard();
    return ok;
}
static vector<INPUT> keys(Route how) {
    vector<INPUT> events;
    auto key=[&](WORD vk,bool up) {
        INPUT event{};
        event.type=INPUT_KEYBOARD;
        event.ki.wVk=vk;
        event.ki.dwFlags=up ? KEYEVENTF_KEYUP : 0;
        events.push_back(event);
    };
    key(VK_CONTROL,false);
    if (how==Route::CtrlShiftV) key(VK_SHIFT,false);
    key('V',false);
    key('V',true);
    if (how==Route::CtrlShiftV) key(VK_SHIFT,true);
    key(VK_CONTROL,true);
    return events;
}
static bool deliver(const string& text,Route how) {
    if (!singleLine(text) || down(VK_SHIFT) || !validTarget(current.target,current.focus)) return false;
    int revision=voco_clipboard_revision();
    if (!snapshot(revision)) return false;
    if (!setClip(text,&revision)) { discard(); return false; }
    mark=GetClipboardSequenceNumber();
    due=GetTickCount64()+500;
    auto actions=keys(how);
    if (GetClipboardOwner()!=mainWindow || !validTarget(current.target,current.focus) ||
        GetClipboardSequenceNumber()!=mark || SendInput(UINT(actions.size()),actions.data(),sizeof(INPUT))!=actions.size()) {
        restore(due);
        return false;
    }
    return true;
}
}
