// [INPUT]: 读取本机模型目录、用户选择的程序、参数、词表和单句 WAV。
// [OUTPUT]: 列出离线候选。测试与听写共用限时进程，各自返回结果。
// [POS]: 只读扫描不启动程序。单次目录与模型库隔离，退出时删除。
// [PROTOCOL]: Update this header on change, then check AGENTS.md

int voco_scan_asr_files(const char* recent, char* out, int cap) {
    vector<fs::path> dirs;
    string rows;
    auto add = [&](const fs::path& path) {
        if (!localAsrPath(path)) return;
        auto dir = path.lexically_normal();
        for (auto& seen : dirs)
            if (!_wcsicmp(dir.c_str(), seen.c_str())) return;
        dirs.push_back(dir);
    };
    auto files = parse(recent);
    if (files.is_array()) {
        for (const auto& path : files)
            if (path.is_string() && dirs.size() < 8) add(fs::path(wide(path.get<string>())).parent_path());
    }
    auto home = modelHome();
    add(home);
    add(home.parent_path() / L"bin");
    if (auto user = _wgetenv(L"USERPROFILE")) {
        add(fs::path(user) / L".cache/crispasr");
        add(fs::path(user) / L"Models");
    }
    auto append = [&](string kind, const fs::path& path, uintmax_t mb) {
        string line = kind + "\t" + utf(path) + "\t" + to_string(mb) + "\n";
        if (rows.size() + line.size() < size_t(cap)) rows += line;
    };
    for (const auto& dir : dirs) {
        error_code ec;
        int budget = 512;
        for (fs::directory_iterator i(dir, ec), end; !ec && i != end && budget-- > 0; i.increment(ec)) {
            const auto& path = i->path();
            auto name = path.filename().wstring();
            transform(name.begin(), name.end(), name.begin(), [](wchar_t c) { return wchar_t(towlower(c)); });
            if (name == L"crispasr.exe" || name == L"qwen3-asr.exe" || name == L"qwen-asr.exe" ||
                name == L"qwen3-asr-cli.exe" || name == L"qwen-asr-cli.exe") {
                if (localFile(path, L".exe")) append("exe", path, 0);
            } else if ((name.rfind(L"qwen3-asr", 0) == 0 || name.rfind(L"qwen3_asr", 0) == 0) &&
                       name.find(L"aligner") == wstring::npos && name.find(L"mmproj") == wstring::npos &&
                       ggufFile(path)) {
                error_code stat;
                auto bytes = i->file_size(stat);
                if (!stat) append("qwen3", path, bytes / 1048576);
            } else if (name == L"tiny-encoder.int8.onnx" || name == L"small-encoder.int8.onnx") {
                auto size = name.substr(0, name.find(L'-'));
                if (_wcsicmp(dir.c_str(), (home / size).c_str()) && modelReady(dir, utf(size)))
                    append(utf(size), dir, size == L"tiny" ? 111 : 610);
            }
        }
    }
    return put(out, cap, rows);
}
int voco_pick_asr_model(char* out, int cap) {
    return put(out, cap, utf(choose(false, false, L"Qwen3-ASR 模型\0*.gguf\0")));
}

struct AsrScratch {
    fs::path dir;
    bool create() {
        auto parent = modelHome().parent_path();
        GUID id{};
        wchar_t uuid[40]{};
        if (!localAsrPath(parent) || FAILED(CoCreateGuid(&id)) || !StringFromGUID2(id, uuid, 40)) return false;
        error_code ec;
        auto path = parent / (wstring(L"asr-") + uuid);
        fs::create_directories(parent, ec);
        if (ec || !fs::create_directory(path, ec)) return false;
        dir = path;
        return true;
    }
    ~AsrScratch() {
        error_code ec;
        if (dir.empty()) return;
        // 超时关闭作业后，系统仍需短暂时间释放子进程打开的 WAV。
        for (int i = 0; i < 10; ++i) {
            fs::remove_all(dir, ec);
            if (!ec) return;
            Sleep(25);
        }
    }
};

static pair<string,string> externalAsr(const fs::path& model, const Json& profile, const string& data,
                                       const string& terms, const atomic<bool>* stop = nullptr) {
    fs::path exe = wide(field(profile, "exe"));
    if (!localFile(exe, L".exe") || !ggufFile(model))
        return {"", "请重新选择本机识别程序和 GGUF 模型"};
    if (data.size() < 44 || data.compare(0, 4, "RIFF") || data.compare(8, 4, "WAVE"))
        return {"", "请选择有效的 WAV 语音文件"};
    AsrScratch scratch;
    if (!scratch.create() || !saveFile(scratch.dir / L"input.wav", data))
        return {"", "无法写入临时录音，请检查磁盘空间"};
    vector<wstring> args{L"-m", model.wstring(), L"-f", (scratch.dir / L"input.wav").wstring()};
    bool crisp = !_wcsicmp(exe.filename().c_str(), L"crispasr.exe");
    if (crisp)
        args.insert(args.end(), {L"--backend", L"qwen3", L"-np", L"-nt"});
    if (!terms.empty()) args.insert(args.end(), {L"--context", wide(terms)});
    auto extra = wide(field(profile, "extra"));
    if (!extra.empty()) {
        int count = 0;
        auto argv = CommandLineToArgvW((L"asr " + extra).c_str(), &count);
        if (!argv) return {"", "无法读取附加参数"};
        for (int i = 1; i < count; ++i) args.emplace_back(argv[i]);
        LocalFree(argv);
    }
    string output;
    if ((stop && stop->load()) || !runExe(exe, args, output, 110, 0, stop))
        return {"", "本机识别失败或超时，请检查程序、模型和参数"};
    output.erase(0, output.find_first_not_of(" \t\r\n"));
    output.erase(output.find_last_not_of(" \t\r\n") + 1);
    if (output.empty()) return {"", "未识别到语音，请换一段录音"};
    if (wide(output).empty() || output.find('\0') != string::npos)
        return {"", "请让程序以 UTF-8 输出转写文字"};
    return {std::move(output), ""};
}

int voco_test_asr(int ticket, const char* profile, const char* terms) {
    auto sample = choose(false, false, L"WAV 语音\0*.wav\0");
    if (sample.empty()) return 0;
    background([ticket, sample, options = parse(profile), words = string(terms)] {
        if (!localFile(sample, L".wav")) {
            emit(VOCO_EV_ASR_TEST, "", "请选择本机 WAV 文件", ticket);
            return;
        }
        auto data = readBytes(sample, 32*1024*1024);
        if (data.empty()) {
            emit(VOCO_EV_ASR_TEST, "", "请选择不超过 32 MB 的 WAV 文件", ticket);
            return;
        }
        auto result = externalAsr(wide(field(options, "model")), options, data, words);
        // 设置页仅展示预览。正式听写从 externalAsr 读取完整转写。
        if (result.first.size() > 320) {
            size_t end = 320;
            while (end && (result.first[end] & 0xc0) == 0x80) --end;
            result.first = result.first.substr(0, end) + "…";
        }
        emit(VOCO_EV_ASR_TEST, result.first, result.second, ticket);
    });
    return 1;
}
