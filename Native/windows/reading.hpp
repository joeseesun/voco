// [INPUT]: 读取 Blood 的已确认方案或试听草稿、选区票据与密钥。
// [OUTPUT]: 独立注册收纳篮键。录入时暂停两项全局绑定。注册朗读键。分段播放 SAPI 或云端音频，支持暂停和跳段。
// [POS]: 复用 WinHTTP。取消票据后不播放迟到的响应。
// [PROTOCOL]: Update this header on change, then check AGENTS.md
static bool capturingKey;
static string readBinding, shelfBinding="off";
static constexpr int shelfKeyId=47;
static atomic<bool> paused = false;
static atomic<int> jump = 0;
static bool bindChord(string key, int id) {
    if (key == "off")
        return true;
    UINT mods = MOD_NOREPEAT;
    for (auto part : {"Ctrl + ", "Alt + ", "Shift + "}) {
        if (key.rfind(part, 0) != 0)
            continue;
        mods |= part[0] == 'C' ? MOD_CONTROL : part[0] == 'A' ? MOD_ALT : MOD_SHIFT;
        key.erase(0, strlen(part));
    }
    int code = 0;
    if (key.size() == 1 && (mods & (MOD_CONTROL | MOD_ALT)) &&
        (isupper((unsigned char)key[0]) || isdigit((unsigned char)key[0])))
        code = key[0];
    for (int i = 1; i <= 20; i++)
        if (key == "F" + to_string(i))
            code = VK_F1 + i - 1;
    return code && RegisterHotKey(mainWindow, id, mods, code);
}
void voco_tts_hotkey(const char* key) {
    readBinding = key;
    if (!mainWindow)
        return;
    UnregisterHotKey(mainWindow, 42);
    if (!capturingKey && !bindChord(key,42))
        toast(readBinding + " 已被占用，请更换朗读快捷键");
}
int voco_shelf_hotkey(const char* key) {
    if (!mainWindow || !key || capturingKey) return 0;
    UnregisterHotKey(mainWindow,shelfKeyId);
    if (!bindChord(key,shelfKeyId)) {
        bindChord(shelfBinding,shelfKeyId);
        return 0;
    }
    shelfBinding=key;
    return 1;
}
int voco_record_read_key(int on) {
    if (!mainWindow) return 0;
    capturingKey = on;
    UnregisterHotKey(mainWindow,42);
    UnregisterHotKey(mainWindow,shelfKeyId);
    if (!on) {
        bindChord(readBinding,42);
        bindChord(shelfBinding,shelfKeyId);
    }
    return 1;
}
static bool captureKey(WPARAM vk, LPARAM flags) {
    if (!capturingKey)
        return false;
    if (flags & (1LL << 30))
        return true;
    if (vk == VK_ESCAPE) {
        emit(VOCO_EV_READ_KEY);
        return true;
    }
    if (vk == VK_CONTROL || vk == VK_MENU || vk == VK_SHIFT)
        return true;
    string key;
    if (GetKeyState(VK_CONTROL) < 0)
        key += "Ctrl + ";
    if (GetKeyState(VK_MENU) < 0)
        key += "Alt + ";
    if (GetKeyState(VK_SHIFT) < 0)
        key += "Shift + ";
    if (vk >= VK_F1 && vk <= VK_F20)
        key += "F" + to_string(vk - VK_F1 + 1);
    else if ((vk >= 'A' && vk <= 'Z') || (vk >= '0' && vk <= '9'))
        key += char(vk);
    bool ok = bindChord(key,42);
    if (ok)
        UnregisterHotKey(mainWindow, 42);
    emit(VOCO_EV_READ_KEY, key, "", ok ? 1 : -1);
    return true;
}
void voco_tts_stop() {
    ++speechID;
    if (speaking.exchange(false)) {
        emit(VOCO_EV_TTS_DONE);
        if (hud)
            ShowWindow(hud, SW_HIDE);
    }
    readingSelection.clear();
}
int voco_tts_is_speaking() {
    return speaking;
}
static void readHotkey() {
    if (current.phase != Session::Idle)
        return;
    if (speaking) {
        voco_tts_stop();
        return;
    }
    readingSelection = selected();
    emit(VOCO_EV_SPEAK_LAST, "", "", 1);
}
struct VoicePost {
    string url, headers;
    Json body;
};
static VoicePost voicePost(const Json& config, const string& text, const string& key) {
    string engine = field(config, "engine"), model = field(config, "model"), voice = field(config, "voice"),
           url = field(config, "url");
    if (url.empty() || (key.empty() && engine != "custom") || key.find_first_of("\r\n") != string::npos)
        return {};
    string h = "Content-Type: application/json";
    if (!key.empty())
        h += string(engine == "doubao"       ? "\nX-Api-Key: "
                    : engine == "mimo"       ? "\napi-key: "
                    : engine == "elevenlabs" ? "\nxi-api-key: "
                                             : "\nAuthorization: Bearer ") +
             key;
    Json b;
    if (engine == "doubao") {
        GUID guid{};
        CoCreateGuid(&guid);
        wchar_t uuid[40]{};
        StringFromGUID2(guid, uuid, 40);
        h += "\nX-Api-Resource-Id: " + model + "\nX-Api-Request-Id: " + utf(uuid).substr(1, 36);
        b = {{"req_params",
              {{"speaker", voice},
               {"text", text},
               {"audio_params", {{"format", "pcm"}, {"sample_rate", 24000}}}}}};
    } else if (engine == "deepseek")
        b = {{"voice_id", voice}, {"text", text}, {"format", "wav"}, {"filter_markdown", true}};
    else if (engine == "qwen")
        b = {{"model", model}, {"input", {{"voice", voice}, {"text", text}, {"language_type", "Auto"}}}};
    else if (engine == "mimo") {
        if (url.find("/chat/completions") == string::npos)
            url += "/chat/completions";
        b = {{"model", model},
             {"messages", Json::array({Json{{"role", "user"}, {"content", "自然清晰地朗读。"}},
                                       Json{{"role", "assistant"}, {"content", text}}})},
             {"audio", {{"format", "wav"}, {"voice", voice}}}};
    } else if (engine == "elevenlabs") {
        url += "/text-to-speech/" + voice;
        b = {{"model_id", model}, {"text", text}};
    } else if (engine == "minimax") {
        b = {{"model", model},
             {"text", text},
             {"stream", false},
             {"output_format", "hex"},
             {"voice_setting", {{"voice_id", voice}}},
             {"audio_setting",
              {{"format", "mp3"}, {"sample_rate", 32000}, {"bitrate", 128000}, {"channel", 1}}}};
    } else {
        bool silicon = engine == "siliconflow";
        if (silicon && voice.find(':') == string::npos)
            voice = model + ":" + voice;
        b = {{"model", model}, {"voice", voice}, {"input", text}, {"response_format", "mp3"}};
        if (silicon)
            b["sample_rate"] = 32000;
    }
    return {url, h, b};
}
static string binary(const string& str, DWORD flags = CRYPT_STRING_BASE64) {
    DWORD n = 0;
    if (str.empty() ||
        !CryptStringToBinaryA(str.data(), DWORD(str.size()), flags, nullptr, &n, nullptr, nullptr))
        return {};
    string data(n, '\0');
    if (!CryptStringToBinaryA(str.data(), DWORD(str.size()), flags, (BYTE*)data.data(), &n, nullptr, nullptr))
        return {};
    data.resize(n);
    return data;
}
static string voiceData(string engine, string bytes, string& link) {
    try {
        if (engine == "doubao") {
            istringstream stream(bytes);
            string pcm, line;
            while (getline(stream, line)) {
                if (line.empty() || line == "\r")
                    continue;
                auto part = parse(line);
                if (!part.contains("code") || (part.at("code") != 0 && part.at("code") != 20000000))
                    return {};
                pcm += binary(field(part, "data"));
            }
            if (pcm.empty() || pcm.size() % 2)
                return {};
            string wav("RIFF....WAVEfmt \x10\0\0\0\1\0\1\0\xc0\x5d\0\0\x80\xbb\0\0\2\0\x10\0data....", 44);
            DWORD n = DWORD(pcm.size()), total = n + 36;
            memcpy(wav.data() + 4, &total, 4);
            memcpy(wav.data() + 40, &n, 4);
            return wav + pcm;
        }
        if (engine == "minimax") {
            auto j = parse(bytes);
            if (j.at("base_resp").at("status_code") != 0)
                return {};
            return binary(field(j.at("data"), "audio"), CRYPT_STRING_HEXRAW);
        }
        if (engine == "qwen" || engine == "mimo") {
            auto j = parse(bytes);
            auto& node = engine == "qwen" ? j.at("output") : j.at("choices").at(0).at("message");
            auto& a = node.at("audio");
            auto data = binary(field(a, "data"));
            auto url = field(a, "url");
            if (engine == "qwen" && data.empty() && url.rfind("https://", 0) == 0)
                link = url;
            return data;
        }
        if (engine == "deepseek" && bytes.size() >= 44 && bytes.compare(0, 4, "RIFF") == 0) {
            for (size_t i = 12; i + 8 <= bytes.size();) {
                uint32_t n;
                memcpy(&n, bytes.data() + i + 4, 4);
                if (bytes.compare(i, 4, "data") == 0) {
                    uint32_t total = uint32_t(bytes.size() - 8), len = total - uint32_t(i);
                    if (!n || n > len) {
                        memcpy(bytes.data() + 4, &total, 4);
                        memcpy(bytes.data() + i + 4, &len, 4);
                    }
                    break;
                }
                i += 8ULL + n + (n & 1);
            }
        }
        return bytes;
    } catch (const Json::exception&) {
        return {};
    }
}
static bool playCloud(int id, const Json& j, const string& key, const string& proxy, const wstring& text,
                      double rate) {
    auto req = voicePost(j, utf(text), key);
    if (req.url.empty())
        return false;
    auto r = request("POST", req.url, req.headers, req.body.dump(), 35, proxy);
    if (r.status / 100 != 2 || id != speechID)
        return false;
    string link, bytes = voiceData(field(j, "engine"), move(r.body), link);
    if (!link.empty()) {
        auto result = request("GET", link, "", "", 25, proxy);
        if (result.status / 100 != 2)
            return false;
        bytes = move(result.body);
    }
    bool wave = bytes.size() > 44 && bytes.compare(0, 4, "RIFF") == 0 && bytes.compare(8, 4, "WAVE") == 0;
    bool mp3 = bytes.size() > 4 &&
               (bytes.compare(0, 3, "ID3") == 0 || (BYTE(bytes[0]) == 255 && (bytes[1] & 0xe0) == 0xe0));
    if ((!mp3 && !wave) || id != speechID || jump)
        return false;
    GUID guid{};
    CoCreateGuid(&guid);
    wchar_t uuid[40]{};
    StringFromGUID2(guid, uuid, 40);
    error_code ec;
    auto dir = fs::temp_directory_path(ec);
    if (ec)
        return false;
    auto path = dir / (wstring(uuid) + (wave ? L".wav" : L".mp3"));
    if (!saveFile(path, bytes))
        return false;
    auto alias = L"voco" + to_wstring(id);
    auto command = [&](const wstring& op) { return mciSendStringW(op.c_str(), nullptr, 0, nullptr) == 0; };
    bool ok = command(L"open \"" + path.wstring() + L"\" type mpegvideo alias " + alias);
    if (ok) {
        command(L"set " + alias + L" speed " + to_wstring(int(rate * 1000)));
        ok = command(L"play " + alias);
        bool held = false;
        while (ok && id == speechID && !jump) {
            if (held != paused) {
                held = paused;
                command((held ? L"pause " : L"resume ") + alias);
            }
            wchar_t status[64]{};
            if (mciSendStringW((L"status " + alias + L" mode").c_str(), status, 64, nullptr)) {
                ok = false;
                break;
            }
            if (wstring(status) == L"stopped")
                break;
            Sleep(40);
        }
        command(L"close " + alias);
    }
    DeleteFileW(path.c_str());
    return ok;
}
static vector<wstring> passages(const wstring& text) {
    vector<wstring> parts;
    wstring s;
    for (auto ch : text) {
        s += ch;
        if (ch == L'\n' || (s.size() >= 30 && wcschr(L"。！？.!?；", ch)) ||
            (s.size() >= 260 && !IS_HIGH_SURROGATE(ch))) {
            if (s.find_first_not_of(L" \n\r\t") != wstring::npos)
                parts.push_back(s);
            s.clear();
        }
    }
    if (s.find_first_not_of(L" \n\r\t") != wstring::npos)
        parts.push_back(s);
    return parts;
}
static const int PLAY_END = 103;
void voco_tts_start(int ticket, const char* fallback, const char* options, const char* secret, int) {
    auto j = parse(options);
    auto text = wide(ticket && !readingSelection.empty() ? readingSelection : string(fallback));
    voco_tts_stop();
    auto error = field(j, "error");
    bool local = field(j, "engine") == "windows";
    if (!error.empty() || text.empty() || current.phase == Session::Recording ||
        (!local && field(j, "url").empty())) {
        emit(VOCO_EV_TTS_DONE, error.empty() ? "请先结束录音并选择朗读文字" : error);
        return;
    }
    double speed = j.contains("rate") && j["rate"].is_number() ? clamp(j["rate"].get<double>(), 0.5, 2.5) : 1;
    int id = ++speechID;
    paused = false;
    jump = 0;
    speaking = true;
    toast("正在朗读 · 单击暂停 · 右键切换段落", 0);
    background([=, key = string(secret), proxy = cfg.proxy, parts = passages(text)] {
        HRESULT co = CoInitializeEx(nullptr, COINIT_MULTITHREADED);
        ComPtr<ISpVoice> voice;
        bool ok =
            !parts.empty() &&
            (!local || SUCCEEDED(CoCreateInstance(CLSID_SpVoice, nullptr, CLSCTX_ALL, IID_PPV_ARGS(&voice))));
        if (voice)
            voice->SetRate(clamp(long((speed - 1) * 6), -6L, 8L));
        for (int i = 0; ok && i < int(parts.size()) && speechID == id;) {
            while (paused && id == speechID && !jump)
                Sleep(40);
            if (id != speechID)
                break;
            if (!local)
                ok = playCloud(id, j, key, proxy, parts[i], speed);
            else {
                ok = SUCCEEDED(voice->Speak(parts[i].c_str(), SPF_ASYNC | SPF_IS_NOT_XML, nullptr));
                bool held = false;
                while (ok && speechID == id && !jump && voice->WaitUntilDone(40) == S_FALSE) {
                    if (held != paused) {
                        held = paused;
                        if (held)
                            voice->Pause();
                        else
                            voice->Resume();
                    }
                }
                if (held)
                    voice->Resume();
                if (id != speechID || jump)
                    voice->Speak(nullptr, SPF_PURGEBEFORESPEAK, nullptr);
            }
            int step = jump.exchange(0);
            if (step)
                ok = true;
            i = max(0, i + (step ? step : 1));
        }
        voice.Reset();
        if (SUCCEEDED(co))
            CoUninitialize();
        emit(PLAY_END,
             ok      ? ""
             : local ? "请检查系统音色和输出设备"
                     : "请检查朗读地址、密钥和音频设备",
             "", id);
    });
}
