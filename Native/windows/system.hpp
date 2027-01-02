// [INPUT]: 读取 UTF-8 配置、PNG、凭据和用户选择的文件。
// [OUTPUT]: 复用文件面板导入导出词库。验证并打开配置目录。依据可见窗口和 App Paths 核对本机程序。从本机 EXE 提取图标。应用选择器和录音条按文件名缓存像素。为离线识别选择 GGUF 或测试 WAV。提供系统资源、剪贴板、收纳、Markdown、系统 PDF 打印、打开导出结果与恢复目录接口。
// [POS]: voco.cpp 的持久化边界。最近记录需显式开启。
// [PROTOCOL]: Update this header on change, then check AGENTS.md
static bool diskError = false;
static fs::path recovery, checkpointFile;
static bool protectLong;
static void discardCheckpoint() {
    if (checkpointFile.empty()) return;
    if (!DeleteFileW(checkpointFile.c_str()) && GetLastError()!=ERROR_FILE_NOT_FOUND) diskError=true;
    checkpointFile.clear();
}
static vector<string> basket;
static vector<fs::path> failed;
static fs::path retryPath;
static vector<short> transientFailure;
static string readBytes(const fs::path& p, size_t limit) {
    error_code ec;
    auto size = fs::file_size(p, ec);
    if (ec || size > limit)
        return {};
    string bytes(size, '\0');
    if (!ifstream(p, ios::binary).read(bytes.data(), size))
        return {};
    return bytes;
}
static bool saveFile(fs::path p, const string& data) {
    if (p.empty())
        return false;
    fs::path temp = p;
    temp += L".part";
    ofstream stream(temp, ios::binary | ios::trunc);
    stream.write(data.data(), data.size());
    stream.close();
    if (stream && MoveFileExW(temp.c_str(), p.c_str(), MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH))
        return true;
    DeleteFileW(temp.c_str());
    return false;
}
int voco_save_dictionary(const char* path, const char* data) {
    return saveFile(wide(path), data);
}
int voco_resource_dir(char* out, int cap) {
    return put(out, cap, utf(root()));
}
int voco_frontmost_bundle_id(char* out, int cap) {
    return put(out, cap, utf(executable(GetForegroundWindow()).filename()));
}
int voco_list_dir_files(const char* path, char* out, int cap) {
    string files;
    error_code ec;
    for (fs::directory_iterator i(wide(path), ec), end; i != end && !ec; i.increment(ec))
        files += utf(i->path().filename()) + "\n";
    return put(out, cap, files);
}
void voco_open_url(const char* url) {
    if (string(url).rfind("https://", 0) == 0)
        ShellExecuteW(nullptr, L"open", wide(url).c_str(), nullptr, nullptr, SW_SHOW);
}
void voco_reveal_app() {
    ShellExecuteW(nullptr, L"open", root().c_str(), nullptr, nullptr, SW_SHOW);
}
void voco_set_launch_at_login(int enabled) {
    HKEY key;
    if (RegCreateKeyExW(HKEY_CURRENT_USER, L"Software\\Microsoft\\Windows\\CurrentVersion\\Run", 0, nullptr,
                        0, KEY_SET_VALUE, nullptr, &key, nullptr) != ERROR_SUCCESS) {
        toast("无法更改登录启动");
        return;
    }
    wstring command = L"\"" + executable().wstring() + L"\" --background";
    auto status = enabled ? RegSetValueExW(key, L"Voco", 0, REG_SZ, (BYTE*)command.c_str(),
                                           DWORD((command.size() + 1) * 2))
                          : RegDeleteValueW(key, L"Voco");
    RegCloseKey(key);
    if (status != ERROR_SUCCESS && status != ERROR_FILE_NOT_FOUND)
        toast("无法更改登录启动");
}
static wstring choose(bool save = false, bool pdf = false, const wchar_t* filter = nullptr) {
    wchar_t file[32768] = {};
    if (save)
        wcscpy_s(file, filter ? L"Voco词库.json" : pdf ? L"Voco.pdf" : L"Voco.md");
    OPENFILENAMEW dialog{sizeof(dialog)};
    dialog.hwndOwner = mainWindow;
    dialog.lpstrFile = file;
    dialog.nMaxFile = 32768;
    dialog.lpstrFilter = filter ? filter : pdf ? L"PDF\0*.pdf\0" : save ? L"Markdown\0*.md\0" : L"应用程序\0*.exe\0";
    dialog.lpstrDefExt = filter ? (save ? L"json" : nullptr) : pdf ? L"pdf" : save ? L"md" : L"exe";
    dialog.Flags = OFN_NOCHANGEDIR | OFN_PATHMUSTEXIST | (save ? OFN_OVERWRITEPROMPT : OFN_FILEMUSTEXIST);
    if (save ? GetSaveFileNameW(&dialog) : GetOpenFileNameW(&dialog))
        return file;
    return {};
}
int voco_lexicon_file(const char* data, char* out, int cap) {
    bool save = data && *data;
    auto path=choose(save,false,save ? L"Voco JSON\0*.json\0" : L"词库\0*.json;*.tsv;*.csv;*.txt\0");
    if (path.empty()) return 0;
    if (save) {
        if (!saveFile(path,data)) return -1;
        ShellExecuteW(nullptr,L"open",fs::path(path).parent_path().c_str(),nullptr,nullptr,SW_SHOWNORMAL);
        return 1;
    }
    auto bytes=readBytes(path,cap-1);
    if (bytes.empty() || bytes.find('\0')!=string::npos) return -1;
    return put(out,cap,bytes);
}
int voco_pick_executable(char* out, int cap) {
    return put(out, cap, utf(choose()));
}
// ==== 规则只保存进程名。缓存图标像素，不保存安装路径 ====
static constexpr int ruleSide = 48, ruleBytes = ruleSide * ruleSide * 4;
static fs::path ruleCache(const wstring& name) {
    wchar_t base[MAX_PATH]{};
    if (name.empty() || name.find_first_of(L"\\/:*?\"<>|") != wstring::npos ||
        _wcsicmp(fs::path(name).extension().c_str(), L".exe") ||
        FAILED(SHGetFolderPathW(nullptr, CSIDL_LOCAL_APPDATA, nullptr, SHGFP_TYPE_CURRENT, base)))
        return {};
    return fs::path(base) / L"Voco" / L"AppIcons" / (name + L".rgba");
}
static bool rulePixels(const fs::path& file, uint8_t* out) {
    if (!file.is_absolute() || file.root_name().wstring().size() != 2 ||
        GetDriveTypeW(file.root_path().c_str()) != DRIVE_FIXED ||
        _wcsicmp(file.extension().c_str(), L".exe"))
        return false;
    SHFILEINFOW info{};
    if (!SHGetFileInfoW(file.c_str(), 0, &info, sizeof info, SHGFI_ICON | SHGFI_LARGEICON))
        return false;
    HRESULT co = CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
    bool ok = false;
    {
        ComPtr<IWICImagingFactory> factory;
        ComPtr<IWICBitmap> bitmap;
        ComPtr<IWICBitmapScaler> scaler;
        ComPtr<IWICFormatConverter> pixels;
        ok = SUCCEEDED(CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER,
                                         IID_PPV_ARGS(&factory))) &&
             SUCCEEDED(factory->CreateBitmapFromHICON(info.hIcon, &bitmap)) &&
             SUCCEEDED(factory->CreateBitmapScaler(&scaler)) &&
             SUCCEEDED(scaler->Initialize(bitmap.Get(), ruleSide, ruleSide, WICBitmapInterpolationModeFant)) &&
             SUCCEEDED(factory->CreateFormatConverter(&pixels)) &&
             SUCCEEDED(pixels->Initialize(scaler.Get(), GUID_WICPixelFormat32bppPRGBA,
                                          WICBitmapDitherTypeNone, nullptr, 0, WICBitmapPaletteTypeCustom)) &&
             SUCCEEDED(pixels->CopyPixels(nullptr, ruleSide * 4, ruleBytes, out));
    }
    if (SUCCEEDED(co)) CoUninitialize();
    DestroyIcon(info.hIcon);
    return ok;
}
// ==== 只在打开规则页时查看可见应用。路径仅留在本进程 ====
static vector<fs::path> visibleRuleApps;
static BOOL CALLBACK collectRuleWindow(HWND window, LPARAM) {
    if (!IsWindowVisible(window) || GetWindow(window,GW_OWNER) ||
        (GetWindowLongPtrW(window,GWL_EXSTYLE)&WS_EX_TOOLWINDOW)) return TRUE;
    DWORD pid=0;
    GetWindowThreadProcessId(window,&pid);
    if (!pid || pid==GetCurrentProcessId()) return TRUE;
    auto path=executable(window);
    auto name=path.filename().wstring();
    if (ruleCache(name).empty() || !_wcsicmp(name.c_str(),L"explorer.exe") ||
        !_wcsicmp(name.c_str(),L"ApplicationFrameHost.exe") || !_wcsicmp(name.c_str(),L"SystemSettings.exe")) return TRUE;
    for (const auto& seen : visibleRuleApps)
        if (!_wcsicmp(name.c_str(),seen.filename().c_str())) return TRUE;
    visibleRuleApps.push_back(path);
    return visibleRuleApps.size()<48;
}
static fs::path registeredApp(const wstring& name) {
    for (const auto& file : visibleRuleApps)
        if (!_wcsicmp(file.filename().c_str(),name.c_str())) return file;
    wstring key = L"Software\\Microsoft\\Windows\\CurrentVersion\\App Paths\\" + name;
    for (HKEY hive : {HKEY_CURRENT_USER, HKEY_LOCAL_MACHINE}) {
        wchar_t path[32768]{};
        DWORD bytes = sizeof path;
        if (RegGetValueW(hive,key.c_str(),nullptr,RRF_RT_REG_SZ,nullptr,path,&bytes)==ERROR_SUCCESS &&
            !_wcsicmp(fs::path(path).filename().c_str(),name.c_str())) return path;
    }
    return {};
}
int voco_rule_apps(char* out, int cap) {
    visibleRuleApps.clear();
    EnumWindows(collectRuleWindow,0);
    const vector<pair<wstring,string>> common={
        {L"Weixin.exe","微信"},{L"WeChat.exe","微信"},{L"Codex.exe","Codex"},{L"Feishu.exe","飞书"},
        {L"Lark.exe","Lark"},{L"chrome.exe","Chrome"},{L"Antigravity.exe","Antigravity"},
        {L"Code.exe","VS Code"},{L"msedge.exe","Edge"},{L"WeCom.exe","企业微信"},{L"WXWork.exe","企业微信"},
        {L"Slack.exe","Slack"},{L"ms-teams.exe","Teams"},{L"Cursor.exe","Cursor"},{L"Notion.exe","Notion"},
        {L"Obsidian.exe","Obsidian"},{L"WINWORD.EXE","Word"},{L"OUTLOOK.EXE","Outlook"},
        {L"firefox.exe","Firefox"},{L"ChatGPT.exe","ChatGPT"},{L"Claude.exe","Claude"}};
    Json apps=Json::array();
    auto add=[&](const fs::path& path,const string& label) {
        if (!path.is_absolute() || path.root_name().wstring().size()!=2 ||
            GetDriveTypeW(path.root_path().c_str())!=DRIVE_FIXED) return;
        error_code ec;
        if (!fs::is_regular_file(path,ec)) return;
        for (const auto& app : apps)
            if (!_wcsicmp(wide(field(app,"app")).c_str(),path.filename().c_str())) return;
        apps.push_back({{"app",utf(path.filename().wstring())},{"name",label}});
    };
    for (auto& pair : common)
        for (const auto& file : visibleRuleApps)
            if (!_wcsicmp(file.filename().c_str(),pair.first.c_str())) add(file,pair.second);
    for (const auto& file : visibleRuleApps) add(file,utf(file.stem().wstring()));
    for (auto& pair : common) add(registeredApp(pair.first),pair.second);
    return put(out,cap,apps.dump());
}
int voco_application_icon(const char* app, uint8_t* rgba, int cap) {
    if (!app || !rgba || cap < ruleBytes) return 0;
    auto name = wide(app);
    auto cache = ruleCache(name);
    if (cache.empty()) return 0;
    auto data = readBytes(cache, ruleBytes);
    if (data.size() == ruleBytes) {
        memcpy(rgba, data.data(), ruleBytes);
        return ruleBytes;
    }
    return rulePixels(registeredApp(name),rgba) ? ruleBytes : 0;
}
static void cacheRuleIcon(const fs::path& path) {
    auto cache = ruleCache(path.filename().wstring());
    uint8_t rgba[ruleBytes]{};
    if (!cache.empty() && rulePixels(path, rgba)) {
        error_code ec;
        fs::create_directories(cache.parent_path(), ec);
        if (!ec) saveFile(cache, string(reinterpret_cast<char*>(rgba), ruleBytes));
    }
}
int voco_pick_application(char* out, int cap) {
    fs::path path = choose();
    if (path.empty())
        return 0;
    cacheRuleIcon(path);
    return put(out, cap, utf(path.stem()) + "\n" + utf(path.filename()));
}
int voco_keychain_set(const char* account, const char* secret) {
    wstring target = L"ai.qiaomu.voco/" + wide(account);
    CREDENTIALW cred{};
    cred.Type = CRED_TYPE_GENERIC;
    cred.TargetName = target.data();
    cred.Persist = CRED_PERSIST_LOCAL_MACHINE;
    cred.CredentialBlobSize = DWORD(strlen(secret));
    cred.CredentialBlob = (BYTE*)secret;
    return CredWriteW(&cred, 0) != 0;
}
int voco_keychain_get(const char* account, char* out, int cap) {
    PCREDENTIALW cred = nullptr;
    if (!CredReadW((L"ai.qiaomu.voco/" + wide(account)).c_str(), CRED_TYPE_GENERIC, 0, &cred))
        return 0;
    int len = put(out, cap, string((char*)cred->CredentialBlob, cred->CredentialBlobSize));
    CredFree(cred);
    return len;
}
int voco_keychain_has(const char* account) {
    char buf[4096]{};
    int len = voco_keychain_get(account, buf, sizeof buf);
    SecureZeroMemory(buf, sizeof buf);
    return len > 0;
}
int voco_keychain_del(const char* account) {
    return CredDeleteW((L"ai.qiaomu.voco/" + wide(account)).c_str(), CRED_TYPE_GENERIC, 0) ||
           GetLastError() == ERROR_NOT_FOUND;
}
int voco_load_png_rgba(const char* path, uint8_t* out, int cap, int* w, int* h) {
    ComPtr<IWICImagingFactory> factory;
    ComPtr<IWICBitmapDecoder> decoder;
    ComPtr<IWICBitmapFrameDecode> frame;
    ComPtr<IWICFormatConverter> pixels;
    UINT x = 0, y = 0;
    HRESULT co = CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
    int bytes = 0;
    if (SUCCEEDED(CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER,
                                   IID_PPV_ARGS(&factory))) &&
        SUCCEEDED(factory->CreateDecoderFromFilename(wide(path).c_str(), nullptr, GENERIC_READ,
                                                     WICDecodeMetadataCacheOnLoad, &decoder)) &&
        SUCCEEDED(decoder->GetFrame(0, &frame)) && SUCCEEDED(frame->GetSize(&x, &y)) && x && y && x <= 256 &&
        y <= 256 && 4 * x * y <= UINT(cap) && SUCCEEDED(factory->CreateFormatConverter(&pixels)) &&
        SUCCEEDED(pixels->Initialize(frame.Get(), GUID_WICPixelFormat32bppPRGBA, WICBitmapDitherTypeNone,
                                     nullptr, 0, WICBitmapPaletteTypeCustom)) &&
        SUCCEEDED(pixels->CopyPixels(nullptr, 4 * x, cap, out))) {
        *w = x;
        *h = y;
        bytes = 4 * x * y;
    }
    pixels.Reset();
    frame.Reset();
    decoder.Reset();
    factory.Reset();
    if (SUCCEEDED(co))
        CoUninitialize();
    return bytes;
}
static HICON appIcon;
int voco_set_app_icon(const char* png) {
    auto file = root() / (strstr(png, "comic") ? L"comic.ico" : L"Voco.ico");
    HICON icon = (HICON)LoadImageW(nullptr, file.c_str(), IMAGE_ICON, 32, 32, LR_LOADFROMFILE);
    if (!icon)
        return 0;
    SendMessageW(mainWindow, WM_SETICON, ICON_SMALL, (LPARAM)icon);
    SendMessageW(mainWindow, WM_SETICON, ICON_BIG, (LPARAM)icon);
    tray.hIcon = icon;
    if (trayVisible)
        Shell_NotifyIconW(NIM_MODIFY, &tray);
    if (appIcon)
        DestroyIcon(appIcon);
    appIcon = icon;
    return 1;
}
static bool setClip(const string& text, const int* expected = nullptr) {
    auto s = wide(text);
    size_t bytes = (s.size() + 1) * sizeof(wchar_t);
    HGLOBAL buf = GlobalAlloc(GMEM_MOVEABLE, bytes);
    void* dest = buf ? GlobalLock(buf) : nullptr;
    if (!dest) {
        if (buf)
            GlobalFree(buf);
        return false;
    }
    memcpy(dest, s.c_str(), bytes);
    GlobalUnlock(buf);
    if (!OpenClipboard(mainWindow)) {
        GlobalFree(buf);
        return false;
    }
    bool ok = (!expected || int(GetClipboardSequenceNumber()) == *expected) && EmptyClipboard() &&
              SetClipboardData(CF_UNICODETEXT, buf);
    if (!ok)
        GlobalFree(buf);
    CloseClipboard();
    return ok;
}
int voco_clipboard_revision() {
    return int(GetClipboardSequenceNumber());
}
int voco_copy_result(const char* text, int expected) {
    return text && *text && setClip(text, &expected);
}
void voco_clipboard_set(const char* text) {
    if (!setClip(text))
        toast("剪贴板忙，请重试");
}
int voco_clipboard_get(char* out, int cap) {
    if (!OpenClipboard(mainWindow))
        return 0;
    HANDLE buf = GetClipboardData(CF_UNICODETEXT);
    auto data = buf ? (const wchar_t*)GlobalLock(buf) : nullptr;
    int n = 0;
    if (data) {
        size_t size = GlobalSize(buf) / 2, len = wcsnlen_s(data, size);
        if (len < size && len < size_t(cap))
            n = put(out, cap, utf(wstring(data, len)));
        GlobalUnlock(buf);
    }
    CloseClipboard();
    return n;
}
void voco_configure_recovery(const char* path, int enabled) {
    diskError = false;
    protectLong=enabled==2;
    if (!protectLong) discardCheckpoint();
    recovery.clear();
    retryPath.clear();
    transientFailure.clear();
    failed.clear();
    fs::path dir = wide(path);
    if (dir.empty())
        return;
    error_code ec;
    if (enabled) {
        fs::create_directories(dir, ec);
        if (ec) {
            diskError = true;
            return;
        }
        recovery = dir;
    } else if (!fs::exists(dir, ec))
        return;
    for (fs::directory_iterator i(dir, ec), end; i != end && !ec; i.increment(ec)) {
        auto p = i->path();
        if (p==checkpointFile) continue;
        if (p.filename().wstring().rfind(L"failed-", 0) == 0 && p.extension() == L".wav") {
            if (enabled)
                failed.push_back(p);
            else if (!DeleteFileW(p.c_str()))
                diskError = true;
        } else if (!enabled && p.filename() == L"recent.json" && !DeleteFileW(p.c_str()))
            diskError = true;
    }
    if (ec)
        diskError = true;
    sort(failed.begin(), failed.end());
}
int voco_open_config_folder(const char* path) {
    error_code ec;
    auto dir = wide(path);
    return fs::is_directory(dir, ec) &&
           (INT_PTR)ShellExecuteW(nullptr, L"open", dir.c_str(), nullptr, nullptr, SW_SHOW) > 32;
}
int voco_open_recovery_folder() {
    return !recovery.empty() &&
           (INT_PTR)ShellExecuteW(nullptr, L"open", recovery.c_str(), nullptr, nullptr, SW_SHOW) > 32;
}
int voco_recovery_error() {
    return diskError;
}
int voco_recovery_count() {
    return int(failed.size()) + !transientFailure.empty();
}
void voco_sync_history_json(const char* data) {
    if (recovery.empty())
        return;
    auto p = recovery / L"recent.json";
    auto j = parse(data);
    if (j.contains("entries") && j["entries"].empty()) {
        if (!DeleteFileW(p.c_str()) && GetLastError() != ERROR_FILE_NOT_FOUND)
            diskError = true;
    } else if (!saveFile(p, data))
        diskError = true;
}
void voco_shelf_sync(const char* path, const char* data, int change) {
    auto j = parse(data);
    if (!j.contains("entries") || !j["entries"].is_array())
        return;
    basket.clear();
    for (auto& row : j["entries"])
        if (row.is_string())
            basket.push_back(row.get<string>());
    refreshShelf();
    if (change && !saveFile(wide(path), data))
        toast("收纳篮仅本次有效，未能保存");
    else if (change == 1)
        toast("已存入收纳篮");
}
void voco_shelf_open() {
    showShelf();
}
static bool printPDF(const wstring& path, const wstring& text) {
    HDC dc = CreateDCW(L"WINSPOOL", L"Microsoft Print to PDF", nullptr, nullptr);
    if (!dc)
        return false;
    DOCINFOW doc{sizeof(doc), L"Voco", path.c_str()};
    const int margin = GetDeviceCaps(dc, LOGPIXELSX) * 3 / 4;
    const int width = GetDeviceCaps(dc, HORZRES) - 2 * margin;
    const int bottom = GetDeviceCaps(dc, VERTRES) - margin;
    const int height = GetDeviceCaps(dc, LOGPIXELSY) / 6;
    auto font =
        CreateFontW(-height, 0, 0, 0, FW_NORMAL, 0, 0, 0, DEFAULT_CHARSET, 0, 0, 0, 0, L"Microsoft YaHei");
    auto old = SelectObject(dc, font);
    bool ok = StartDocW(dc, &doc) > 0 && StartPage(dc) > 0;
    int y = margin;
    size_t pos = 0;
    while (ok && pos < text.size()) {
        if (y + height >= bottom) {
            ok = EndPage(dc) > 0 && StartPage(dc) > 0;
            y = margin;
        }
        auto line = text.find(L'\n', pos);
        size_t count = min<size_t>(4096, (line == wstring::npos ? text.size() : line) - pos);
        if (count) {
            SIZE size{};
            int fit = 0;
            if (!GetTextExtentExPointW(dc, text.data() + pos, int(count), width, &fit, nullptr, &size) ||
                !fit) {
                ok = false;
                break;
            }
            if (IS_HIGH_SURROGATE(text[pos + fit - 1]))
                fit--;
            if (!fit || !TextOutW(dc, margin, y, text.data() + pos, fit)) {
                ok = false;
                break;
            }
            pos += fit;
        }
        if (pos < text.size() && text[pos] == L'\n')
            pos++;
        y += height * 3 / 2;
    }
    if (ok)
        ok = EndPage(dc) > 0 && EndDoc(dc) > 0;
    if (!ok)
        AbortDoc(dc);
    SelectObject(dc, old);
    DeleteObject(font);
    DeleteDC(dc);
    return ok;
}
void voco_export_history(const char* rows, int pdf) {
    auto j = parse(rows);
    if (!j.is_array())
        return;
    string data;
    for (const auto& row : j)
        if (row.is_string())
            data += row.get<string>() + "\r\n\r\n";
    auto p = choose(true, pdf);
    if (p.empty())
        return;
    if (_wcsicmp(fs::path(p).extension().c_str(), pdf ? L".pdf" : L".md")) {
        toast(pdf ? "请使用 .pdf 扩展名" : "请使用 .md 扩展名");
        return;
    }
    if (!(pdf ? printPDF(p, wide(data)) : saveFile(p, data))) {
        toast(pdf ? "请检查 Microsoft Print to PDF 是否可用" : "保存失败");
        return;
    }
    auto menu = CreatePopupMenu();
    AppendMenuW(menu, MF_GRAYED, 0, L"导出成功");
    AppendMenuW(menu, MF_STRING, 1, L"打开文件");
    AppendMenuW(menu, MF_STRING, 2, L"打开所在文件夹");
    POINT at;
    GetCursorPos(&at);
    int action = TrackPopupMenu(menu, TPM_RETURNCMD | TPM_RIGHTBUTTON, at.x, at.y, 0, mainWindow, nullptr);
    DestroyMenu(menu);
    if (action == 1)
        ShellExecuteW(mainWindow, L"open", p.c_str(), nullptr, nullptr, SW_SHOW);
    if (action == 2)
        ShellExecuteW(mainWindow, L"open", fs::path(p).parent_path().c_str(), nullptr, nullptr, SW_SHOW);
}
