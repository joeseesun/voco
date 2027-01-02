// [INPUT]: 读取标注按下位置、16 kHz 单声道 PCM、模型、应用规则和 Blood 策略。
// [OUTPUT]: 提交命中位置以提取句子。录音预览和终稿共用词对判断，候选按录音编号隔离。按需写入长听写快照，核对风格稿。首帧触发提示音，断流和全零分开提示。标注定位时记录落点窗口。转写和翻译沿用起录会话的模型和服务类别。同语言风格改写先应用本地规则。交付前复核聊天标点。外部 Qwen3-ASR 和 Whisper 使用所选路径。分开处理空闲试听和录音事件提示音。单独暴露词对预览，不展开快捷短语。终稿排版改变正文时回退到本地稿。新端点交回有效音频后接续原录音。按段累积预览。用已选端点录音。SenseVoice 在后台预览最近六秒，拒绝过期字幕。仅在原文匹配词对，避免连续替换。录音时按偏好静音。支持 SenseVoice、TinyASR、Whisper、重试与终稿交付。
// [POS]: 会话号隔离过期结果。只有显式开启云端才提交 WAV。
// [PROTOCOL]: Update this header on change, then check AGENTS.md
#include "../voco_layout.h"
#include "../voco_signal.h"
#define VOCO_TERM_EVENT emit
#include "../voco_context.h"
static bool validTarget(HWND w, HWND focus);

struct Block {
    WAVEHDR h{};
    short samples[800];
};
// ==== WinMM 持有缓冲地址。交换句柄所有者，不移动已提交的音频块 ====
struct MicStream {
    HWAVEIN handle{};
    Block blocks[16]{};
    size_t nextBlock = 0;
    InputDevice device{};
    bool start(const string& uid) {
        WAVEFORMATEX fmt{WAVE_FORMAT_PCM, 1, 16000, 32000, 2, 16, 0};
        if (!openInput(handle,fmt,uid,device)) {
            handle = nullptr;
            return false;
        }
        for (auto& b : blocks) {
            b.h.lpData = (char*)b.samples;
            b.h.dwBufferLength = sizeof b.samples;
            if (waveInPrepareHeader(handle,&b.h,sizeof b.h) || waveInAddBuffer(handle,&b.h,sizeof b.h))
                return false;
        }
        return waveInStart(handle) == MMSYSERR_NOERROR;
    }
    void close(bool keep) {
        if (!handle) return;
        waveInReset(handle);
        for (size_t i=0; i<16; i++) {
            auto& b = blocks[(nextBlock+i)%16];
            if (keep && (b.h.dwFlags & WHDR_DONE))
                audio.insert(audio.end(), b.samples, b.samples+b.h.dwBytesRecorded/2);
            if (b.h.dwFlags & WHDR_PREPARED)
                waveInUnprepareHeader(handle,&b.h,sizeof b.h);
        }
        waveInClose(handle);
        handle = nullptr;
    }
    ~MicStream() { close(false); }
};
static unique_ptr<MicStream> mic, warming;
static InputDevice requestedInput;
static ULONGLONG warmingUntil;
static void showActiveInput() {
    activeMic = mic->device.name.empty() ? "系统麦克风" : mic->device.name;
}

static ComPtr<IAudioEndpointVolume> mutedOutput;
static void muteOutput() {
    ComPtr<IMMDeviceEnumerator> devices;
    ComPtr<IMMDevice> device;
    ComPtr<IAudioEndpointVolume> output;
    BOOL wasMuted = TRUE;
    if (cfg.mute &&
        SUCCEEDED(
            CoCreateInstance(__uuidof(MMDeviceEnumerator), nullptr, CLSCTX_ALL, IID_PPV_ARGS(&devices))) &&
        SUCCEEDED(devices->GetDefaultAudioEndpoint(eRender, eMultimedia, &device)) &&
        SUCCEEDED(device->Activate(__uuidof(IAudioEndpointVolume), CLSCTX_ALL, nullptr,
                                   (void**)output.GetAddressOf())) &&
        SUCCEEDED(output->GetMute(&wasMuted)) && !wasMuted && SUCCEEDED(output->SetMute(TRUE, nullptr)))
        mutedOutput = output;
}
static void endMic() {
    if (mutedOutput) {
        mutedOutput->SetMute(FALSE, nullptr);
        mutedOutput.Reset();
    }
    warming.reset();
    if (mic) mic->close(true);
    mic.reset();
    level = 0;
}
static bool startMic() {
    auto stream = make_unique<MicStream>();
    if (!stream->start(micUID)) return false;
    mic = std::move(stream);
    audio.clear();
    showActiveInput();
    muteOutput();
    return true;
}

static void switchInputFailed() {
    warming.reset();
    current.inputErrorUntil = GetTickCount64()+2000;
    toast(current.recordingTitle,0);
}
static void switchRecordingInput(const InputDevice& item, int id) {
    if (current.phase != Session::Recording || current.id != id || !mic || warming) return;
    if (!item.uid.empty() && item.uid == mic->device.uid) {
        emit(VOCO_EV_INPUT,item.uid,item.name);
        return;
    }
    requestedInput = item;
    warming = make_unique<MicStream>();
    if (!warming->start(item.uid)) {
        switchInputFailed();
        return;
    }
    warmingUntil = GetTickCount64()+3000;
    current.inputErrorUntil = 0;
    toast(current.recordingTitle,0);
}
static void checkNewInput() {
    if (!warming || !mic) return;
    if (GetTickCount64() >= warmingUntil) { switchInputFailed(); return; }
    if (!(warming->blocks[0].h.dwFlags & WHDR_DONE)) return;
    // 新设备预热期间，旧设备仍在录音。丢弃重叠部分。
    bool valid = false;
    for (int i=0; i<16; i++) {
        auto& header = warming->blocks[warming->nextBlock].h;
        if (!(header.dwFlags & WHDR_DONE)) break;
        valid |= header.dwBytesRecorded > 0;
        header.dwBytesRecorded = 0;
        if (waveInAddBuffer(warming->handle,&header,sizeof header)) { switchInputFailed(); return; }
        warming->nextBlock = (warming->nextBlock+1)%16;
    }
    if (!valid) { switchInputFailed(); return; }
    mic->close(true);
    mic = std::move(warming);
    showActiveInput();
    emit(VOCO_EV_INPUT,requestedInput.uid,requestedInput.name);
    toast(current.recordingTitle,0);
}
static void saveCheckpoint();
static void audioTick() {
    checkNewInput();
    if (current.inputErrorUntil && GetTickCount64() >= current.inputErrorUntil) {
        current.inputErrorUntil = 0;
        if (hud) InvalidateRect(hud,nullptr,FALSE);
    }
    while (mic) {
        auto& b = mic->blocks[mic->nextBlock];
        if (!(b.h.dwFlags & WHDR_DONE))
            break;
        auto n = b.h.dwBytesRecorded / 2;
        int peak = 0;
        for (size_t i = 0; i < n; i++)
            peak = max(peak, abs(int(b.samples[i])));
        if (n && !current.frameAt) voco_preview_sound(0);
        if (n) current.frameAt = GetTickCount64()/1000.0;
        if (peak) current.nonzeroAt = current.frameAt;
        level = min(100, peak / 150);
        audio.insert(audio.end(), b.samples, b.samples + n);
        if (peak >= 250)
            current.lastVoice = audio.size();
        b.h.dwBytesRecorded = 0;
        if (waveInAddBuffer(mic->handle, &b.h, sizeof b.h)) {
            endMic();
            fail("麦克风已断开");
            return;
        }
        mic->nextBlock = (mic->nextBlock + 1) % 16;
        if (audio.size() >= 16000 * 300) {
            submit();
            break;
        }
    }
    if (mic) {
        string status = voco_input_status(GetTickCount64()/1000.0,current.began/1000.0,current.frameAt,current.nonzeroAt);
        if (status.empty() && audio.size()>=270*16000)
            status=to_string(300-audio.size()/16000)+" 秒后自动结束";
        if (protectLong && audio.size()>=current.nextCheckpoint) {
            current.nextCheckpoint=audio.size()+30*16000;
            saveCheckpoint();
        }
        if (status != current.health) {
            current.health = status;
            if (hud) InvalidateRect(hud,nullptr,FALSE);
        }
    }
}
int voco_has_mic_permission() {
    return !micError && waveInGetNumDevs() > 0;
}
int voco_has_ax_permission() {
    return 1;
}
void voco_request_mic_permission() {
    micError = false;
    ShellExecuteW(nullptr, L"open", L"ms-settings:privacy-microphone", nullptr, nullptr, SW_SHOW);
}
void voco_request_ax_permission() {
    voco_show_main_window();
}
static void playCueStyle(int style, int cue) {
    if (!cfg.sound || style < 0 || style > 4 || cue < 0 || cue > 2)
        return;
    const char* styles[] = {"bubble", "wood", "bell", "pluck", "bell"};
    const char* cues[] = {"start", "stop", "cancel"};
    static string sound;
    PlaySoundW(nullptr, nullptr, 0);
    sound = readBytes(root() / L"assets/sounds" / (string(styles[style]) + "-" + cues[cue] + ".wav"),
                      1024 * 1024);
    auto off = sound.find("data");
    if (off == string::npos || sound.size() < off + 10)
        return;
    for (size_t i = off + 8; i + 1 < sound.size(); i += 2) {
        short sample;
        memcpy(&sample, &sound[i], 2);
        sample = short(sample * (cfg.volume == 0 ? .09 : cfg.volume == 1 ? .18 : .32));
        memcpy(&sound[i], &sample, 2);
    }
    PlaySoundW((LPCWSTR)sound.data(), nullptr, SND_MEMORY | SND_ASYNC | SND_NODEFAULT);
}
void voco_preview_style(int style, int cue) {
    if (current.phase == Session::Idle && !speaking)
        playCueStyle(style, cue);
}
void voco_preview_sound(int cue) { playCueStyle(cfg.soundStyle, cue); }
static string wav() {
    string bytes("RIFF....WAVEfmt \x10\0\0\0\1\0\1\0\x80\x3e\0\0\0\x7d\0\0\2\0\x10\0data....", 44);
    uint32_t len = uint32_t(audio.size() * 2), total = len + 36;
    memcpy(bytes.data() + 4, &total, 4);
    memcpy(bytes.data() + 40, &len, 4);
    if (len)
        bytes.append((char*)audio.data(), len);
    return bytes;
}
static void saveCheckpoint() {
    if (!protectLong || recovery.empty() || current.mark || current.translation ||
        !current.selection.empty() || current.collect || !current.nonzeroAt) return;
    if (checkpointFile.empty()) {
        FILETIME t;
        GetSystemTimeAsFileTime(&t);
        auto stamp=(uint64_t(t.dwHighDateTime)<<32)|t.dwLowDateTime;
        checkpointFile=recovery/(L"failed-"+to_wstring(stamp)+L".wav");
    }
    if (!saveFile(checkpointFile,wav())) diskError=true;
}
int voco_has_last_wav() {
    return !audio.empty() && !mic;
}
void voco_clear_audio() {
    if (mic)
        return;
    discardCheckpoint();
    audio.clear();
    lastFinal.clear();
    transientFailure.clear();
    retryPath.clear();
    for (auto& p : failed)
        if (!DeleteFileW(p.c_str()))
            diskError = true;
    failed.clear();
}
static void saveFailed() {
    if (audio.empty() || !retryPath.empty())
        return;
    if (recovery.empty()) {
        transientFailure = audio;
        return;
    }
    FILETIME t;
    GetSystemTimeAsFileTime(&t);
    auto p =
        recovery / (L"failed-" + to_wstring((uint64_t(t.dwHighDateTime) << 32) | t.dwLowDateTime) + L".wav");
    if (!saveFile(p, wav())) {
        diskError = true;
        return;
    }
    failed.push_back(p);
    retryPath = p;
    while (failed.size() > 50) {
        if (!DeleteFileW(failed.front().c_str()))
            diskError = true;
        failed.erase(failed.begin());
    }
}
static void removeRetried() {
    if (transientFailure == audio)
        transientFailure.clear();
    auto found = find(failed.begin(), failed.end(), retryPath);
    if (found != failed.end()) {
        if (DeleteFileW(found->c_str()))
            failed.erase(found);
        else
            diskError = true;
    }
    retryPath.clear();
}
int voco_sensevoice_ready() {
    error_code ec;
    return fs::is_regular_file(root() / L"model.int8.onnx", ec) &&
           fs::is_regular_file(root() / L"tokens.txt", ec);
}
static string decode(const vector<short>& input, string lang, string size = "", fs::path dir = {}) {
    if (input.size() < 1600)
        return {};
    if (lang != "zh" && lang != "yue" && lang != "en" && lang != "ja" && lang != "ko")
        lang = "auto";
    auto model = utf(root() / L"model.int8.onnx"), tokens = utf(root() / L"tokens.txt");
    SherpaOnnxOfflineRecognizerConfig c{};
    c.feat_config.sample_rate = 16000;
    c.feat_config.feature_dim = 80;
    string decoderPath;
    if (size.empty()) {
        c.model_config.sense_voice.model = model.c_str();
        c.model_config.sense_voice.language = lang.c_str();
        c.model_config.sense_voice.use_itn = 1;
    } else {
        if (dir.empty()) dir = modelHome() / wide(size);
        if (!modelReady(dir, size))
            return {};
        model = utf(dir / wide(size + "-encoder.int8.onnx"));
        decoderPath = utf(dir / wide(size + "-decoder.int8.onnx"));
        tokens = utf(dir / wide(size + "-tokens.txt"));
        c.model_config.whisper.encoder = model.c_str();
        c.model_config.whisper.decoder = decoderPath.c_str();
        c.model_config.whisper.language = lang == "auto" ? "" : lang == "yue" ? "zh" : lang.c_str();
        c.model_config.whisper.task = "transcribe";
    }
    c.model_config.tokens = tokens.c_str();
    c.model_config.provider = "cpu";
    c.model_config.num_threads = 4;
    c.decoding_method = "greedy_search";
    static mutex decoder;
    const auto cacheKey = lang + ":" + size + ":" + model;
    static string loaded;
    static const SherpaOnnxOfflineRecognizer* engine = nullptr;
    lock_guard<mutex> lock(decoder);
    if (!engine || loaded != cacheKey) {
        if (engine)
            SherpaOnnxDestroyOfflineRecognizer(engine);
        engine = SherpaOnnxCreateOfflineRecognizer(&c);
        loaded = cacheKey;
    }
    if (!engine)
        return {};
    string output;
    for (size_t start = 0; start < input.size();) {
        size_t end = min(input.size(), start + 16000 * 28);
        if (end < input.size()) {
            int lowest = INT_MAX;
            for (size_t i = end - 16000 * 3; i + 800 <= start + 16000 * 28; i += 800) {
                int energy = 0;
                for (size_t k = i; k < i + 800; k++)
                    energy += abs(int(input[k]));
                if (energy < lowest) {
                    lowest = energy;
                    end = i + 400;
                }
            }
        }
        vector<float> samples(end - start + 2400);
        for (size_t i = start; i < end; i++)
            samples[i - start] = input[i] / 32768.f;
        auto stream = SherpaOnnxCreateOfflineStream(engine);
        if (!stream)
            return {};
        SherpaOnnxAcceptWaveformOffline(stream, 16000, samples.data(), int(samples.size()));
        SherpaOnnxDecodeOfflineStream(engine, stream);
        auto r = SherpaOnnxGetOfflineStreamResult(stream);
        if (r) {
            if (r->text)
                output += r->text;
            SherpaOnnxDestroyOfflineRecognizerResult(r);
        }
        SherpaOnnxDestroyOfflineStream(stream);
        start = end;
    }
    return output;
}
// ==== 同时只排一个本地预览。音频和识别结果都不进入终稿队列 ====
static constexpr int CAPTION = 104;
static bool captionPending = false;
static void previewAudio() {
    if (livePreview && current.phase==Session::Recording && voco_context_due(GetTickCount64()/1000.0) &&
        !cfg.localOnly && validTarget(current.target,current.focus))
        voco_context_tick(GetTickCount64()/1000.0,current.bundle.c_str());
    if (!livePreview || captionPending || current.phase != Session::Recording ||
        audio.size() < current.nextCaption || !current.lastVoice || audio.size()-current.lastVoice > 19200)
        return;
    current.nextCaption = audio.size() + 14400;
    if (current.captionOffset+16000 > audio.size()) return;
    if (current.captionOffset+192000 < audio.size()) {
        current.captionOffset = audio.size()-96000;
        if (!current.caption.empty()) current.captionPrefix = current.caption+" ";
    }
    if (!voco_sensevoice_ready() || (cfg.lang != "zh" && cfg.lang != "en" && cfg.lang != "ja" &&
        cfg.lang != "ko" && cfg.lang != "yue" && cfg.lang != "auto"))
        return;
    size_t end = min(audio.size(), current.captionOffset+96000);
    vector<short> part(audio.begin()+current.captionOffset, audio.begin()+end);
    captionPending = true;
    background([part = std::move(part), id = current.id, lang = cfg.lang] {
        emit(CAPTION, decode(part, lang), part.size()==96000 ? "commit" : "", id);
    });
}
static void recognize() {
    current.phase = Session::Decoding;
    current.locked = false;
    current.deadline = GetTickCount64() + 120000;
    toast("正在识别…", 0);
    if (audio.size() < 1600) {
        fail("录音时间太短");
        return;
    }
    if (current.cloud || current.offlineModel) {
        emit(VOCO_EV_CLOUD_ASR_REQ, "", "", current.id);
        return;
    }
    if (!voco_sensevoice_ready()) {
        fail("缺少 SenseVoice，请重新安装");
        return;
    }
    background(
        [data = audio, lang = cfg.lang, id = current.id] { emit(RECOGNIZED, decode(data, lang), "", id); });
}
void voco_local_asr_transcribe_async(int id, const char* engine, const char* path, const char* runtime,
                                     const char* language, const char* words, const char*) {
    if (current.id != id || current.phase != Session::Decoding)
        return;
    if (!current.offlineModel) {
        fail("识别方式已更改，请重新听写");
        return;
    }
    auto file = fs::path(wide(path));
    if (string(engine) == "qwen3") {
        auto stop = current.externalCancel = make_shared<atomic<bool>>(false);
        background([id, file, profile = parse(runtime), data = wav(), terms = string(words), stop] {
            auto result = externalAsr(file, profile, data, terms, stop.get());
            emit(RECOGNIZED, result.first, result.second, id);
        });
        return;
    }
    if (string(engine) == "tinyasr") {
        auto lang = file.stem() == L"tinyasr-zh" ? "zh" : "en";
        background([id, data = audio, lang, terms = string(words)] {
            emit(RECOGNIZED, tinyDecode(data, lang, terms), "", id);
        });
        return;
    }
    auto size = string(engine) == "whisper-local" ? string(runtime) : utf(file.filename());
    if ((string(engine) != "whisper-onnx" && string(engine) != "whisper-local") ||
        (size != "tiny" && size != "small")) {
        fail("模型不可用，请重新选择离线模型");
        return;
    }
    background([id, size, file, data = audio, lang = string(language)] {
        emit(RECOGNIZED, decode(data, lang, size, file), "", id);
    });
}
void voco_retry_last_audio() {
    if (current.phase != Session::Idle || audio.empty())
        return;
    current = Session{};
    current.id = ++generation;
    current.cloud = cfg.cloud;
    current.offlineModel = cfg.offlineModel;
    current.began = GetTickCount64();
    recognize();
}
void voco_retry_failed(int index) {
    if (index < 0 || index >= voco_recovery_count() || current.phase != Session::Idle)
        return;
    if (size_t(index) == failed.size()) {
        audio = transientFailure;
        voco_retry_last_audio();
        return;
    }
    auto bytes = readBytes(failed[index], 11000000);
    if (bytes.size() <= 44 || bytes.size() % 2 || bytes.substr(0, 4) != "RIFF" ||
        bytes.substr(36, 4) != "data") {
        toast("录音无法读取");
        return;
    }
    retryPath = failed[index];
    audio.resize((bytes.size() - 44) / 2);
    memcpy(audio.data(), bytes.data() + 44, audio.size() * 2);
    voco_retry_last_audio();
}
static void cancel() {
    discardCheckpoint();
    if (current.externalCancel) *current.externalCancel = true;
    endMic();
    if (current.phase != Session::Ready && !current.preview)
        audio.clear();
    current = Session{};
    voco_preview_sound(2);
    toast("已取消", 950);
}
static void fail(const string& msg) {
    if (current.externalCancel) *current.externalCancel = true;
    if (!current.preview) {
        saveFailed();
        if (!retryPath.empty() || recovery.empty()) discardCheckpoint();
        else if (!checkpointFile.empty()) {
            failed.push_back(checkpointFile);
            checkpointFile.clear();
        }
    }
    current = Session{};
    toast(msg);
}
static void submit(bool markLocated) {
    if (current.phase != Session::Recording)
        return;
    if (!markLocated) {
        if (current.mark) locateMark();
        else GetCursorPos(&current.point);
    }
    endMic();
    voco_preview_sound(1);
    if (!voco_has_samples(audio.data(),audio.size())) {
        discardCheckpoint();
        current = Session{};
        toast("未检测到语音");
        return;
    }
    if (!checkpointFile.empty()) {
        if (current.collect) discardCheckpoint(); else saveCheckpoint();
    }
    recognize();
}
static string applyDictionary(const string& text, int phase=VOCO_LOOKUP);
static string applyRules(string text) {
    auto& rules = cfg.writing;
    if (rules.contains("rules") && rules["rules"].is_array()) {
        for (auto& item : rules["rules"]) {
            if (!item.contains("kind") || item["kind"] != 0)
                continue;
            auto name = field(item, "name");
            if (!name.empty() && (text == name || text == name + "。" || text == name + "."))
                return field(item, "value");
        }
    }
    return applyDictionary(text,VOCO_FINAL);
}
static string applyDictionary(const string& text, int phase) {
    if (!cfg.dictionary.contains("entries")) return text;
    VocoTermScan scan;
    voco_scan_start(&scan,phase,text.c_str());
    // 与 Mac 一致。按最早位置、最长错词选择，只扫描原文。
    string out;
    size_t cursor = 0;
    while (cursor < text.size()) {
        size_t best = string::npos, len = 0;
        string replacement, original;
        bool judge=false;
        for (auto& entry : cfg.dictionary["entries"]) {
            auto wrong = field(entry, "wrong"), right = field(entry, "right");
            if (wrong.empty() || right.empty()) continue;
            bool contextual=entry.contains("judge") && entry["judge"]==true;
            auto locate=[&](size_t start) -> size_t {
                if (!contextual) return text.find(wrong,start);
                for (size_t i=start;i+wrong.size()<=text.size();++i) {
                    size_t j=0;
                    while (j<wrong.size() && voco_fold_ascii(text[i+j])==voco_fold_ascii(wrong[j])) ++j;
                    if (j==wrong.size()) return i;
                }
                return string::npos;
            };
            auto pos = locate(cursor);
            auto joined=[](unsigned char c) { return (c<128 && (isalnum(c) || strchr("_/@-#",c))); };
            if (static_cast<unsigned char>(wrong[0])<128 && isalpha(static_cast<unsigned char>(wrong[0]))) {
                while (pos!=string::npos) {
                    size_t end=pos+wrong.size();
                    if (!(pos && (joined(text[pos-1]) || text[pos-1]=='.')) &&
                        !(end<text.size() && joined(text[end])) &&
                        !(end+1<text.size() && text[end]=='.' && joined(text[end+1]))) break;
                    pos=locate(end);
                }
            }
            if (pos != string::npos && (pos < best || (pos == best && wrong.size() > len))) {
                best = pos;
                len = wrong.size();
                replacement = right;
                original = wrong;
                judge = contextual;
            }
        }
        if (best == string::npos) break;
        out.append(text, cursor, best - cursor);
        out += voco_use_term(&scan,original.c_str(),judge,best) ? replacement : text.substr(best,len);
        cursor = best + len;
    }
    out.append(text, cursor, string::npos);
    voco_scan_end(&scan,current.bundle.c_str(),GetTickCount64()/1000.0);
    return out;
}
static void finish(string text) {
    if (current.chat) {
        auto end = text.find_last_not_of(" \t\r\n");
        if (end != string::npos) text.resize(end + 1);
    }
    if (current.chat && voco_chat_period(text.c_str())) {
        text.resize(text.size() - 3);
        while (!text.empty() && (text.back() == ' ' || text.back() == '\t')) text.pop_back();
    }
    if (text.empty()) {
        fail("没有可用文字");
        return;
    }
    lastFinal = text;
    removeRetried();
    discardCheckpoint();
    int route=current.route | (cfg.localOnly ? 1 : (current.cloud || current.offlineModel) ? 3 : 2);
    emit(VOCO_EV_TRANSCRIPT, text, current.raw, int(min<ULONGLONG>(60000,GetTickCount64()-current.began)) | (route<<16));
    if (current.mark) {
        annotate(text);
        ShowWindow(hud, SW_HIDE);
    } else if (current.collect) {
        emit(VOCO_EV_SHELF_ADD, text);
        ShowWindow(hud, SW_HIDE);
    } else if (!cfg.automatic && current.target && current.selection.empty()) {
        current.phase = Session::Ready;
        current.deadline = GetTickCount64() + 15000;
        toast("点击输入框粘贴 · Tab 收纳 · Esc 取消", 0);
        return;
    } else if (!current.target || !paste(text))
        toast("已存入最近输入，未自动粘贴");
    else
        ShowWindow(hud, SW_HIDE);
    current = Session{};
}
int voco_accept_draft(int id, const char* text, int flags) {
    if (id != current.id || current.phase != Session::Draft)
        return 0;
    current.chat = (flags & VOCO_DRAFT_CHAT) && !current.collect && !current.mark;
    if (!current.styleInstruction.empty()) {
        current.phase = Session::Waiting;
        current.styleSource = text;
        emit(VOCO_EV_RENDER, text, current.styleInstruction, id);
        return 0;
    }
    current.draft = text;
    if ((flags & VOCO_DRAFT_PROOFREAD) && !current.collect && !current.mark && wide(current.draft).size()<=3000) {
        current.phase = Session::Waiting;
        return 1;
    }
    finish(current.draft);
    return 0;
}
void voco_complete_ai_for_session(int id, const char* text, const char* error) {
    if (id != current.id || current.phase != Session::Waiting)
        return;
    if (!current.draft.empty()) {
        bool safe = (!error || !*error) && voco_layout_matches(current.draft.c_str(), text);
        finish(safe ? string(text) : current.draft);
        return;
    }
    if (!current.styleSource.empty() && !voco_style_matches(current.styleSource.c_str(), text)) {
        finish(current.styleSource);
        return;
    }
    if (current.preview) {
        if (!*text) {
            current = {};
            toast(*error ? error : "翻译失败");
        } else
            previewTranslation(text);
        return;
    }
    if (!*text) {
        fail(*error ? error : "未能完成改写");
        return;
    }
    finish(text);
}
void voco_complete_ai(const char* text, const char* err) {
    voco_complete_ai_for_session(current.id, text, err);
}
void voco_complete_cloud_asr(int id, const char* text, const char* err) {
    emit(CLOUD, text, err, id);
}
static void bindAppRule(Session& s) {
    s.cloud=!cfg.localOnly && cfg.cloud;
    s.offlineModel=!cfg.localOnly && cfg.offlineModel;
    if (s.mark || s.bundle.empty() || !cfg.writing.contains("rules")) return;
    for (const auto& row : cfg.writing["rules"]) {
        if (!row.contains("kind") || row["kind"]!=1 ||
            _wcsicmp(wide(field(row,"value")).c_str(),wide(s.bundle).c_str())) continue;
        s.rule=row;
        auto scene=field(row,"scene");
        s.scene=scene=="chat" ? 1 : scene=="writing" ? 2 : scene=="code" ? 3 : 0;
        if (!cfg.localOnly && row.contains("asr")) {
            const auto& asr=row["asr"];
            auto provider=field(asr,"provider");
            if (!provider.empty()) {
                s.cloud=provider!="local";
                s.offlineModel=!s.cloud && field(asr,"model")!="sensevoice-builtin";
            }
        }
        break;
    }
}
int voco_session_model(int id, int translation, char* out, int cap) {
    if (current.id!=id || current.phase!=(translation ? Session::Waiting : Session::Decoding)) return -1;
    if (cfg.localOnly) return 0;
    const char* key=translation ? "translation" : "asr";
    if (!current.rule.contains(key) || (translation && !current.styleInstruction.empty())) return 0;
    auto n=put(out,cap,current.rule[key].dump());
    return n ? n : -1;
}
static string renderInstruction(bool* styleOnly = nullptr) {
    if (cfg.localOnly || current.mark || current.collect || !current.target)
        return {};
    string target = current.translation ? field(cfg.writing, "target") : "", style;
    if (!current.translation) target=field(current.rule,"target");
    style=field(current.rule,"style");
    if (target.empty() && style.empty())
        return {};
    if (styleOnly) *styleOnly = target.empty();
    return "output:" + (target.empty() ? "Keep the original language" : "Translate into " + target) +
           ". Style: " + (style.empty() ? "natural" : style) + ".";
}
static void refreshTerms() {
    bool plain = current.mark || current.collect || current.translation || !current.selection.empty() ||
        (current.rule.contains("verbatim") && current.rule["verbatim"]==true);
    current.displayCaption=plain ? current.caption : applyDictionary(current.caption,VOCO_PREVIEW);
}
int32_t voco_term_answer(int32_t ticket,int32_t mask) {
    if (cfg.localOnly || !livePreview || current.phase!=Session::Recording || !voco_context_reply(ticket,mask)) return 0;
    if (mask>0) { refreshTerms(); toast(current.recordingTitle,0); }
    return 1;
}
static void onResult(Event e) {
    if (e.kind == CAPTION) {
        captionPending = false;
        if (current.id == e.id && current.phase == Session::Recording && livePreview) {
            if (!e.a.empty()) current.caption = current.captionPrefix + e.a;
            refreshTerms();
            if (e.b=="commit") {
                if (!current.caption.empty()) current.captionPrefix = current.caption + " ";
                current.captionOffset += 96000;
            }
            toast(current.recordingTitle, 0);
        }
        return;
    }
    if (current.id != e.id)
        return;
    if (e.kind == ANSWER) {
        voco_complete_ai_for_session(e.id, e.a.c_str(), e.b.c_str());
        return;
    }
    if (current.phase != Session::Decoding)
        return;
    if (e.a.empty()) {
        fail(e.b.empty() ? "未识别到语音" : e.b);
        return;
    }
    current.raw = e.a;
    if (!current.mark && !current.collect && !current.translation && current.selection.empty() &&
        current.rule.contains("verbatim") && current.rule["verbatim"] == true) {
        finish(e.a);
        return;
    }
    current.deadline = GetTickCount64() + 45000;
    bool styleOnly = false;
    auto instruction = renderInstruction(&styleOnly);
    if (!current.selection.empty()) {
        current.phase = Session::Waiting;
        emit(VOCO_EV_AI_REQUEST, e.a, current.selection, e.id);
    } else if (!instruction.empty() && !styleOnly) {
        current.phase = Session::Waiting;
        emit(VOCO_EV_RENDER, e.a, instruction, e.id);
    } else {
        current.styleInstruction = instruction;
        current.phase = Session::Draft;
        // 风格改写不展开本机快捷短语，避免把短语内容带到外部服务。
        emit(VOCO_EV_PREPARE, styleOnly ? applyDictionary(e.a,VOCO_FINAL) : applyRules(e.a), current.bundle, e.id);
    }
}
