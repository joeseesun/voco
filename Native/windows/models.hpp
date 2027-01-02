// [INPUT]: Blood 选定的 Whisper 档位和用户目录。
// [OUTPUT]: 校验本机 EXE、GGUF 文件头和外部 Whisper 目录。下载固定归档，校验完整 SHA-256 后仅解包推理所需的三个文件。
// [POS]: 临时目录与模型同卷。取消和失败不触碰在用文件。
// [PROTOCOL]: Update this header on change, then check AGENTS.md
static bool matchesHash(const fs::path& file, const string& expected) {
    HCRYPTPROV provider = 0;
    HCRYPTHASH hash = 0;
    if (!CryptAcquireContextW(&provider, nullptr, nullptr, PROV_RSA_AES, CRYPT_VERIFYCONTEXT))
        return false;
    bool ok = CryptCreateHash(provider, CALG_SHA_256, 0, 0, &hash) != 0;
    ifstream in(file, ios::binary);
    vector<char> chunk(131072);
    while (in && ok) {
        in.read(chunk.data(), chunk.size());
        if (in.gcount())
            ok = CryptHashData(hash, (BYTE*)chunk.data(), DWORD(in.gcount()), 0) != 0;
    }
    BYTE bytes[32]{};
    DWORD len = sizeof(bytes);
    ok = ok && in.eof() && CryptGetHashParam(hash, HP_HASHVAL, bytes, &len, 0) && len == 32;
    if (hash)
        CryptDestroyHash(hash);
    CryptReleaseContext(provider, 0);
    string value;
    for (auto b : bytes) {
        value += "0123456789abcdef"[b >> 4];
        value += "0123456789abcdef"[b & 15];
    }
    return ok && value == expected;
}
static fs::path modelHome() {
    wchar_t local[32768]{};
    auto count = GetEnvironmentVariableW(L"LOCALAPPDATA", local, 32768);
    if (!count || count >= 32768)
        return {};
    return fs::path(local) / L"Voco" / L"Models";
}
#include "tiny.hpp"
static bool modelReady(fs::path dir, string size) {
    error_code ec;
    for (auto suffix : {"-encoder.int8.onnx", "-decoder.int8.onnx", "-tokens.txt"}) {
        auto n = fs::file_size(dir / wide(size + suffix), ec);
        if (ec || n < 1024)
            return false;
    }
    return true;
}
static bool localAsrPath(const fs::path& path) {
    return path.is_absolute() && path.root_name().wstring().size() == 2 &&
           GetDriveTypeW(path.root_path().c_str()) != DRIVE_REMOTE;
}
static bool localFile(const fs::path& file, const wchar_t* ext) {
    error_code ec;
    return localAsrPath(file) &&
           !_wcsicmp(file.extension().c_str(), ext) && fs::is_regular_file(file, ec);
}
static bool ggufFile(const fs::path& file) {
    error_code ec;
    char magic[4]{};
    return localFile(file, L".gguf") && fs::file_size(file, ec) >= 20000000 && !ec &&
           ifstream(file, ios::binary).read(magic, 4) && !memcmp(magic, "GGUF", 4);
}
int voco_file_magic_ok(const char* path, const char* engine) {
    string size = engine;
    if (size == "qwen3") return ggufFile(wide(path));
    if (size == "asr-exe") return localFile(wide(path), L".exe");
    if (size == "tinyasr") {
        error_code ec;
        auto n = fs::file_size(wide(path), ec);
        return !ec && n > 20000000;
    }
    return (size == "tiny" || size == "small") && modelReady(wide(path), size);
}
static bool fetchModel(string size, int ticket) {
    auto home = modelHome();
    wchar_t sys[MAX_PATH]{};
    if (home.empty() || !GetSystemDirectoryW(sys, MAX_PATH))
        return false;
    auto dest = home / wide(size);
    if (modelReady(dest, size))
        return true;
    error_code ec;
    fs::create_directories(home, ec);
    GUID guid{};
    CoCreateGuid(&guid);
    wchar_t uuid[40]{};
    StringFromGUID2(guid, uuid, 40);
    auto tmp = home / uuid;
    if (!fs::create_directory(tmp, ec))
        return false;
    auto archive = tmp / L"asset.tbz";
    wstring folder = L"sherpa-onnx-whisper-" + wide(size), stem = folder + L"/" + wide(size);
    const string hash = size == "tiny" ? "c46116994e539aa165266d96b325252728429c12535eb9d8b6a2b10f129e66b1"
                                       : "486a46afbb7ba798507190ffe02fea2dd726049af212e774537efac6afb210a6";
    string out;
    emit(VOCO_EV_DL_PROGRESS, "whisper-" + size, "正在下载 Whisper", -1);
    bool ok = runExe(
        fs::path(sys) / L"curl.exe",
        {L"-q", L"--proto", L"=https", L"--proto-redir", L"=https", L"-fsSL", L"--retry", L"2", L"-o",
         archive.wstring(),
         L"https://github.com/k2-fsa/sherpa-onnx/releases/download/asr-models/" + folder + L".tar.bz2"},
        out, 850, ticket);
    if (ok && activeDownload == ticket) {
        emit(VOCO_EV_DL_PROGRESS, "whisper-" + size, "正在校验和解包", 90);
        ok = matchesHash(archive, hash) &&
             runExe(fs::path(sys) / L"tar.exe",
                    {L"-xf", archive.wstring(), L"-C", tmp.wstring(), stem + L"-encoder.int8.onnx",
                     stem + L"-decoder.int8.onnx", stem + L"-tokens.txt"},
                    out, 120, ticket);
    }
    ok = ok && activeDownload == ticket && modelReady(tmp / folder, size) &&
         MoveFileW((tmp / folder).c_str(), dest.c_str());
    fs::remove_all(tmp, ec);
    return ok;
}
int voco_asr_download_start(const char* model) {
    string name = model;
    if (name != "whisper-tiny" && name != "whisper-small" && name != "tinyasr-zh" && name != "tinyasr-en") {
        emit(VOCO_EV_DL_DONE, name, "SenseVoice 随安装包提供，请重新安装", voco_sensevoice_ready());
        return 1;
    }
    static int serial;
    int ticket = ++serial;
    int none = 0;
    if (!activeDownload.compare_exchange_strong(none, ticket))
        return 0;
    background([ticket, name] {
        bool ok =
            name.rfind("tinyasr-", 0) == 0 ? fetchTiny(name, ticket) : fetchModel(name.substr(8), ticket);
        int expected = ticket;
        if (activeDownload.compare_exchange_strong(expected, 0))
            emit(VOCO_EV_DL_DONE, name, ok ? "" : "下载或校验失败，请检查网络、磁盘和系统 curl、tar",
                 ok ? 1 : 0);
        else
            emit(VOCO_EV_DL_DONE, name, "", 2);
    });
    return 1;
}
void voco_asr_download_cancel(const char*) {
    activeDownload = 0;
}
