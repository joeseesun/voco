// [INPUT]: 官网仅提供候选版本号。发布者签名绑定产品、平台、版本、大小和 SHA-256。
// [OUTPUT]: 按安装目录和模型选择增量包或完整包，下载后和退出前核验。
// [POS]: 工作线程不操作窗口。主线程控制检查、取消、跳过、退出和重启。
// [PROTOCOL]: Update this header on change, then check AGENTS.md
#include <update-key.h>
namespace updates {
static constexpr char version[] = "1.1.2";
static constexpr wchar_t regKey[] = L"Software\\Qiaomu\\Voco";
static constexpr wchar_t uninstallKey[] =
    L"Software\\Microsoft\\Windows\\CurrentVersion\\Uninstall\\ai.qiaomu.voco_is1";
static constexpr ULONGLONG interval = 6ULL * 3600000;
static uint64_t number(const string& s) {
    uint64_t n = 0;
    size_t at = 0;
    for (int i = 0; i < 3; i++) {
        auto end = s.find('.', at);
        if ((i == 2) != (end == string::npos))
            return 0;
        auto part = s.substr(at, end - at);
        if (part.empty() || part.size() > 4 || (part.size() > 1 && part[0] == '0') ||
            part.find_first_not_of("0123456789") != string::npos)
            return 0;
        n = n * 10000 + stoul(part);
        at = end + 1;
    }
    return n;
}
static bool authentic(const string& raw, const string& signature, const string& pub) {
    if (raw.empty() || raw.size() > 4096 || signature.size() != 384)
        return false;
    auto der = binary(pub);
    CERT_PUBLIC_KEY_INFO* info = nullptr;
    DWORD size = 0;
    if (!CryptDecodeObjectEx(X509_ASN_ENCODING, X509_PUBLIC_KEY_INFO, (BYTE*)der.data(), DWORD(der.size()),
                             CRYPT_DECODE_ALLOC_FLAG, nullptr, &info, &size))
        return false;
    BCRYPT_KEY_HANDLE key = nullptr;
    BOOL imported = CryptImportPublicKeyInfoEx2(X509_ASN_ENCODING, info, 0, nullptr, &key);
    LocalFree(info);
    if (!imported)
        return false;
    BYTE hash[32]{};
    DWORD count = sizeof(hash);
    BCRYPT_PKCS1_PADDING_INFO padding{BCRYPT_SHA256_ALGORITHM};
    bool ok = CryptHashCertificate2(BCRYPT_SHA256_ALGORITHM, 0, nullptr, (BYTE*)raw.data(), DWORD(raw.size()),
                                    hash, &count) &&
              count == 32 &&
              BCryptVerifySignature(key, &padding, hash, count, (BYTE*)signature.data(),
                                    DWORD(signature.size()), BCRYPT_PAD_PKCS1) == 0;
    BCryptDestroyKey(key);
    return ok;
}
struct Package {
    string hash;
    uint64_t bytes = 0;
    bool patch = false;
    bool valid(const fs::path& p) const {
        error_code ec;
        return bytes && fs::file_size(p, ec) == bytes && !ec && matchesHash(p, hash);
    }
};
struct Plan {
    string release;
    Package full, patch;
    bool valid() const { return !release.empty() && full.bytes; }
    string name(bool delta) const {
        return "Voco-" + release + "-windows-x64" + (delta ? "-patch.exe" : ".exe");
    }
};
static Package asset(const Json& j, bool patch) {
    if (!j.contains("bytes") || !j["bytes"].is_number_unsigned())
        return {};
    auto n = j["bytes"].get<uint64_t>();
    auto hash = field(j, "sha256");
    if (n < 1024 * 1024 || n > 512ULL * 1024 * 1024 || hash.size() != 64 ||
        hash.find_first_not_of("0123456789abcdef") != string::npos)
        return {};
    if (patch && field(j, "base") != "sensevoice-20240717")
        return {};
    return {hash, n, patch};
}
static Plan verify(const string& envelope, const string& candidate, const string& pub = updatePublicKey) {
    if (number(candidate) <= number(version) || envelope.size() > 12000)
        return {};
    auto j = parse(envelope);
    auto raw = binary(field(j, "payload"));
    if (!authentic(raw, binary(field(j, "signature")), pub))
        return {};
    auto body = parse(raw);
    if (field(body, "product") != "voco" || field(body, "platform") != "windows-x64" ||
        field(body, "version") != candidate || !body.contains("full"))
        return {};
    Plan plan{candidate, asset(body["full"], false), {}};
    if (body.contains("patch"))
        plan.patch = asset(body["patch"], true);
    if (plan.patch.bytes * 10 > plan.full.bytes * 9)
        plan.patch = {};
    return plan;
}
static bool compatible(const fs::path& dir) {
    return matchesHash(dir / L"tokens.txt",
                       "f449eb28dc567533d7fa59be34e2abca8784f771850c78a47fb731a31429a1dc") &&
           matchesHash(dir / L"model.int8.onnx",
                       "c71f0ce00bec95b07744e116345e33d8cbbe08cef896382cf907bf4b51a2cd51");
}
static wstring readValue(const wchar_t* path, const wchar_t* name) {
    wchar_t value[4096]{};
    DWORD n = sizeof(value);
    if (RegGetValueW(HKEY_CURRENT_USER, path, name, RRF_RT_REG_SZ, nullptr, value, &n) != ERROR_SUCCESS)
        return {};
    return value;
}
static bool installed(fs::path app = executable()) {
    auto folder = app.parent_path();
    error_code ec;
    auto location = readValue(uninstallKey, L"InstallLocation");
    if (location.empty() || !fs::equivalent(location, folder, ec) || ec ||
        utf(readValue(uninstallKey, L"DisplayVersion")) != version || app.filename() != L"Voco.exe")
        return false;
    auto profile = modelHome().parent_path();
    if (profile.empty() || !profile.is_absolute())
        return false;
    auto base = fs::weakly_canonical(folder, ec);
    if (ec || base.empty() || base == base.root_path())
        return false;
    auto user = fs::weakly_canonical(profile, ec);
    if (ec)
        return false;
    auto inside = [](fs::path p, fs::path folder) {
        auto path = p.wstring() + L"\\", prefix = folder.wstring() + L"\\";
        return !_wcsnicmp(path.c_str(), prefix.c_str(), prefix.size());
    };
    if (inside(user, base) || inside(base, user))
        return false;
    Handle dir;
    dir.value =
        CreateFileW(base.c_str(), FILE_ADD_FILE, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
                    nullptr, OPEN_EXISTING, FILE_FLAG_BACKUP_SEMANTICS, nullptr);
    return dir.value != INVALID_HANDLE_VALUE;
}
static string releaseRoot(const string& v) {
    return "https://github.com/joeseesun/voco/releases/download/v" + v + "/";
}
static fs::path cache() {
    return modelHome().parent_path() / L"Updates";
}
enum Phase { Idle, Checking, Available, Downloading, Ready, Manual };
struct Result {
    Phase phase = Idle;
    string message;
    Plan plan;
    Package asset;
    fs::path path;
};
static Result state;
static future<Result> worker;
static atomic<bool> cancelled = false;
static atomic<uint64_t> expected = 0;
static bool automatic = true, restart = false, explicitQuit = false;
static ULONGLONG nextCheck = 0, nextProgress = 0;
static fs::path partial() {
    return cache() / L"transfer.part";
}
static bool fetch(const string& url, uint64_t limit, int timeout) {
    wchar_t sys[MAX_PATH]{};
    if (!GetSystemDirectoryW(sys, MAX_PATH) || cancelled || exiting)
        return false;
    auto temp = partial();
    DeleteFileW(temp.c_str());
    string out;
    bool ok =
        runExe(fs::path(sys) / L"curl.exe",
               {L"-q", L"--proto", L"=https", L"--proto-redir", L"=https", L"--max-filesize",
                to_wstring(limit), L"--connect-timeout", L"12", L"-fsSL", L"-o", temp.wstring(), wide(url)},
               out, timeout, 0, &cancelled);
    if (!ok || cancelled || exiting) {
        DeleteFileW(temp.c_str());
        return false;
    }
    return true;
}
static Result check(bool manual) {
    auto r = request("GET", "https://voco.qiaomu.ai/release.json", "", "", 12, "");
    auto site = parse(r.body);
    if (r.status != 200 || !site.contains("platforms") || !site["platforms"].is_array())
        return {Idle, "检查失败，请稍后重试"};
    string v;
    for (auto& row : site["platforms"])
        if (field(row, "id") == "windows")
            v = field(row, "version");
    if (!number(v))
        return {Idle, "暂未找到 Windows 版本"};
    if (number(v) <= number(version))
        return {Idle, "已是最新版本"};
    if (!manual && readValue(regKey, L"Skipped") == wide(v))
        return {Idle, "已跳过 " + v};
    if (!installed())
        return {Manual, "请从官网下载 " + v + " 并手动安装"};
    error_code ec;
    fs::create_directories(cache(), ec);
    if (ec || !fetch(releaseRoot(v) + "Voco-windows-x64.json", 12000, 30))
        return {Idle, "无法获取更新清单，请重试"};
    auto envelope = readBytes(partial(), 12000);
    DeleteFileW(partial().c_str());
    auto plan = verify(envelope, v);
    if (!plan.valid())
        return {Idle, "更新清单未通过验证，已停止"};
    return {Available, "发现新版本 " + v, plan};
}
static Result download(Plan plan) {
    for (auto item : {plan.patch, plan.full}) {
        if (exiting || cancelled)
            break;
        if (!item.bytes || (item.patch && !compatible(root())))
            continue;
        expected = item.bytes;
        auto name = plan.name(item.patch);
        auto dest = cache() / wide(name);
        bool ready = item.valid(dest);
        if (!ready && fetch(releaseRoot(plan.release) + name, item.bytes, 480)) {
            ready = item.valid(partial()) && MoveFileExW(partial().c_str(), dest.c_str(),
                                                         MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH);
            DeleteFileW(partial().c_str());
        }
        if (ready && !cancelled)
            return {Ready, plan.release + " 已就绪，退出时安装", plan, item, dest};
    }
    return {Available, cancelled ? "已取消下载" : "下载或校验失败，可重试", plan};
}
static void notify() {
    emit(VOCO_EV_UPDATER, state.message, state.plan.release, int(state.phase) + (automatic ? 16 : 0));
}
static void startDownload() {
    if (state.phase != Available || !state.plan.valid() || worker.valid())
        return;
    cancelled = false;
    expected = 0;
    nextProgress = 0;
    state.phase = Downloading;
    state.message = "准备下载 " + state.plan.release;
    worker = async(launch::async, download, state.plan);
    notify();
}
static void beginCheck(bool manual) {
    if (worker.valid() || state.phase == Ready)
        return;
    nextCheck = GetTickCount64() + interval;
    cancelled = false;
    state = {Checking, "正在检查更新…"};
    worker = async(launch::async, check, manual);
    notify();
}
static void init() {
    if (cache().is_absolute()) {
        for (bool patch : {false, true})
            DeleteFileW((cache() / wide(Plan{version}.name(patch))).c_str());
        DeleteFileW(partial().c_str());
    }
    automatic = readValue(regKey, L"Automatic") != L"0";
    state.message = automatic ? "启动时及每 6 小时检查" : "仅手动检查";
    nextCheck = GetTickCount64() + 8000;
    notify();
}
static void tick(ULONGLONG now) {
    if (!nextCheck || quit)
        return;
    if (worker.valid()) {
        if (worker.wait_for(chrono::milliseconds(0)) == future_status::ready) {
            auto before = state.phase;
            state = worker.get();
            if (cancelled)
                state = {Idle, "已取消更新"};
            if (before == Checking && state.phase == Available && automatic)
                startDownload();
            else {
                if (state.phase == Ready)
                    toast(state.message);
                notify();
            }
        } else if (state.phase == Downloading && expected && now >= nextProgress) {
            nextProgress = now + 600;
            error_code ec;
            auto n = fs::file_size(partial(), ec);
            auto total = expected.load();
            auto kind = total == state.plan.patch.bytes ? "增量包" : "完整包";
            state.message =
                string(kind) + " · " + to_string(ec ? 0 : min<uint64_t>(100, n * 100 / total)) + "%";
            notify();
        }
        return;
    }
    if (automatic && now >= nextCheck && state.phase != Ready && current.phase == Session::Idle && !speaking)
        beginCheck(false);
}
static void command(int action) {
    if (action == 0) {
        beginCheck(true);
        return;
    }
    if (action == 1) {
        auto val = automatic ? L"0" : L"1";
        if (RegSetKeyValueW(HKEY_CURRENT_USER, regKey, L"Automatic", REG_SZ, val, 2 * sizeof(wchar_t)) !=
            ERROR_SUCCESS) {
            toast("未能保存更新偏好");
            return;
        }
        automatic = !automatic;
        if (!automatic) {
            cancelled = true;
            if (!worker.valid())
                state = {Idle, "仅手动检查"};
        } else if (!worker.valid() && state.phase != Ready) {
            beginCheck(true);
            return;
        }
        notify();
        return;
    }
    if (action == 2) {
        startDownload();
        return;
    }
    if (action == 3 && worker.valid()) {
        cancelled = true;
        return;
    }
    if (action == 4 && !worker.valid() && state.plan.valid()) {
        auto v = wide(state.plan.release);
        if (RegSetKeyValueW(HKEY_CURRENT_USER, regKey, L"Skipped", REG_SZ, v.c_str(),
                            DWORD((v.size() + 1) * 2)) != ERROR_SUCCESS) {
            toast("未能保存跳过记录");
            return;
        }
        if (!state.path.empty())
            DeleteFileW(state.path.c_str());
        state = {Idle, "已跳过 " + utf(v)};
        notify();
        return;
    }
    if (action == 5 && state.phase == Ready) {
        if (current.phase != Session::Idle || speaking) {
            toast("请先完成当前听写或朗读");
            return;
        }
        restart = true;
        explicitQuit = true;
        quit = true;
    }
}
static void shutdown() {
    cancelled = true;
    if (worker.valid())
        worker.wait();
    if (!explicitQuit || state.phase != Ready || !installed())
        return;
    Handle locked;
    locked.value =
        CreateFileW(state.path.c_str(), GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING, 0, nullptr);
    if (locked.value == INVALID_HANDLE_VALUE || !state.asset.valid(state.path) ||
        (state.asset.patch && !compatible(root()))) {
        MessageBoxW(nullptr, L"文件或安装目录已变化，本次未更新。请重新检查更新。", L"Voco", MB_ICONWARNING);
        return;
    }
    wstring command = quotedArg(state.path.wstring()) +
                      L" /VERYSILENT /SUPPRESSMSGBOXES /NORESTART /NOCLOSEAPPLICATIONS /VOCOUPDATE=1 /DIR=" +
                      quotedArg(root().wstring());
    if (restart)
        command += L" /VOCOSTART=1";
    STARTUPINFOW si{sizeof(si)};
    PROCESS_INFORMATION pi{};
    if (CreateProcessW(state.path.c_str(), command.data(), nullptr, nullptr, FALSE, 0, nullptr,
                       root().c_str(), &si, &pi)) {
        CloseHandle(pi.hProcess);
        CloseHandle(pi.hThread);
    } else
        MessageBoxW(nullptr, L"无法启动更新程序。请从官网下载并安装。", L"Voco", MB_ICONWARNING);
}
} // namespace updates
void voco_update_action(int action) {
    updates::command(action);
}
