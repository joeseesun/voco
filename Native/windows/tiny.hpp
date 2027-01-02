// [INPUT]: 固定版本 TinyASR 权重、随包 VAD 和会话音频。
// [OUTPUT]: 校验压缩包及原始模型，逐段返回中文或英文识别结果。
// [POS]: 用项目内 Rust C ABI。每次只保留当前语言的推理引擎。
// [PROTOCOL]: Update this header on change, then check AGENTS.md
#include "../tinyasr/include/tinyasr.h"
#include <zlib.h>
static const char* tinyHash(bool zh) {
    return zh ? "77e634e6b16298862169df056b9f279dc9d4fd13f982eccc4f690c86a35e1bdd"
              : "78ab8bfdf294829dcc804ec9403283bb9ce4e69483ea59812c49ea5934b7ee69";
}
static bool fetchTiny(string id, int ticket) {
    bool zh = id == "tinyasr-zh";
    auto home = modelHome();
    wchar_t sys[MAX_PATH]{};
    if (home.empty() || !GetSystemDirectoryW(sys, MAX_PATH))
        return false;
    error_code ec;
    fs::create_directories(home, ec);
    auto dest = home / wide(id + ".tzf");
    if (matchesHash(dest, tinyHash(zh)))
        return true;
    auto part = home / wide(id + "-" + to_string(ticket) + ".gz");
    auto raw = part;
    raw += L".tzf";
    string path = "TelegramMessenger/TinyASR/resolve/688bb321efd4609a4ff1378647faba0a6ce4e48e/models/" +
                  string(zh ? "zh" : "en-ru-uk") + ".tzf.gz";
    string hash = zh ? "533cd1ccf30fc6f4e0308dfa81f80f0323bacc51a927c1850a24e7a8e176bb59"
                     : "5215d4e6c90b9c119f1267862d83833ba5b6ea9c28c5df4ebefe4265e26f2f53";
    emit(VOCO_EV_DL_PROGRESS, id, "正在下载 TinyASR", -1);
    bool ok = false;
    for (auto host : {"https://huggingface.co/", "https://hf-mirror.com/"}) {
        string out;
        if (ticket != activeDownload || exiting)
            break;
        if (runExe(fs::path(sys) / L"curl.exe",
                   {L"-q", L"--proto", L"=https", L"--proto-redir", L"=https", L"-fsSL", L"--max-filesize",
                    L"45000000", L"-o", part.wstring(), wide(host + path)},
                   out, 150, ticket) &&
            matchesHash(part, hash)) {
            emit(VOCO_EV_DL_PROGRESS, id, "正在校验并解压", -1);
            auto compressed = readBytes(part, 45000000);
            z_stream z{};
            if (inflateInit2(&z, 16 + MAX_WBITS) != Z_OK)
                break;
            z.avail_in = uInt(compressed.size());
            z.next_in = (Bytef*)compressed.data();
            string data(96 * 1024 * 1024, '\0');
            z.avail_out = uInt(data.size());
            z.next_out = (Bytef*)data.data();
            ok = inflate(&z, Z_FINISH) == Z_STREAM_END;
            data.resize(z.total_out);
            inflateEnd(&z);
            ok = ok && saveFile(raw, data) && matchesHash(raw, tinyHash(zh)) && ticket == activeDownload &&
                 MoveFileExW(raw.c_str(), dest.c_str(), MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH);
            break;
        }
    }
    DeleteFileW(part.c_str());
    DeleteFileW(raw.c_str());
    return ok;
}
static string tinyDecode(const vector<short>& input, string lang, string words) {
    if (lang != "zh" && lang != "en")
        return {};
    static mutex guard;
    static unique_ptr<tinyasr_models, decltype(&tinyasr_free)> model(nullptr, tinyasr_free);
    static string loaded;
    lock_guard<mutex> lock(guard);
    char err[512]{};
    if (!model || loaded != lang) {
        auto path = modelHome() / wide("tinyasr-" + lang + ".tzf");
        if (!matchesHash(path, tinyHash(lang == "zh")))
            return {};
        model.reset(
            tinyasr_load_file(utf(path).c_str(), utf(root() / L"silero_vad.onnx").c_str(), err, sizeof err));
        if (!model)
            return {};
        tinyasr_set_threads(model.get(), 4);
        loaded = lang;
    }
    unique_ptr<tinyasr_file, decltype(&tinyasr_file_free)> f(
        tinyasr_file_new(model.get(), lang.c_str(), 0, err, sizeof err), tinyasr_file_free);
    if (!f)
        return {};
    if (!words.empty())
        tinyasr_file_set_context(f.get(), words.c_str(), nullptr, nullptr, 0);
    string text;
    vector<float> chunk(80000);
    auto drain = [&] {
        while (auto json = tinyasr_file_next(f.get())) {
            auto rows = parse(json);
            if (!rows.is_array())
                return false;
            for (auto& row : rows) {
                auto s = field(row, "text");
                if (!text.empty() && lang == "en" && !s.empty() && s.front() != ' ')
                    text += " ";
                text += s;
            }
        }
        return true;
    };
    for (size_t i = 0; i < input.size() && !exiting; i += chunk.size()) {
        auto n = min(input.size() - i, chunk.size());
        for (size_t k = 0; k < n; k++)
            chunk[k] = input[i + k] / 32768.f;
        tinyasr_file_push(f.get(), chunk.data(), n);
        if (!drain())
            return {};
    }
    tinyasr_file_finish(f.get());
    return drain() ? text : "";
}
