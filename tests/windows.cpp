// [INPUT]: 使用发行候选的原生源文件、模型测试语音和独立编辑进程。
// [OUTPUT]: 验证终端粘贴键和剪贴板恢复。验证语境判断按出现次序选择并拒绝过期回复。验证应用暂停和严格模式。验证模型返回截断状态时拒收残句。验证本机应用候选的文件存在。检查收纳篮键注册冲突与浮窗切换。验证截图范围、智能裁剪和标注留白。验证录音条按应用切换场景、过期点击和模型快照。验证应用图标读取、风格与聊天标点。对照原始和规范化的 Windows 路径。验证本机模型扫描、词表参数、临时录音清理和非零退出。验证录音条拖动和屏幕边界。验证八行上限、滑块拖动和内容校验。检查回看、命中区域与切麦失败保留。核对录音端点和过期字幕隔离。验证左右修饰键扫描码、词对空格与标点容错。删除最新记录保留失败录音。
// 验证更新签名和安装路径。验证识别、凭据、恢复、朗读协议、拖放、标注和跨进程选区和改词学习。核对剪贴板版本与事件票据。
// [POS]: 只在隔离的 Windows 测试机运行。安装包不包含测试程序。
// [PROTOCOL]: Update this header on change, then check AGENTS.md
#include "../Native/windows/voco.cpp"
#include <iostream>
static void check(bool ok, const char* label) {
    cout << (ok ? "PASS " : "FAIL ") << label << endl;
    if (!ok)
        ExitProcess(1);
}
static void pump(int duration) {
    auto end = GetTickCount64() + duration;
    MSG msg;
    do {
        while (PeekMessageW(&msg, nullptr, 0, 0, PM_REMOVE)) {
            TranslateMessage(&msg);
            DispatchMessageW(&msg);
        }
        Sleep(10);
    } while (GetTickCount64() < end);
}
static string probeVoice(fs::path file, const string& language) {
    auto bytes = readBytes(file, 4000000);
    auto off = bytes.find("data");
    check(off != string::npos && off + 8 < bytes.size() && bytes.substr(0, 4) == "RIFF", "WAV input");
    DWORD n = 0;
    memcpy(&n, bytes.data() + off + 4, 4);
    check(n > 3200 && off + 8 + n <= bytes.size() && n % 2 == 0, "PCM length");
    audio.resize(n / 2);
    memcpy(audio.data(), bytes.data() + off + 8, n);
    auto text = decode(audio, language);
    cout << language << " = " << text << endl;
    check(text.size() > 8 && wide(text).size() > 3, "SenseVoice decoded sample");
    return text;
}
// ==== 用测试进程充当识别器。失败时也输出部分文本，验证父进程拒收。 ====
static int asrFixture(int argc, wchar_t** argv) {
    if (argc != 9 || wstring(argv[3]) != L"-f" || wstring(argv[5]) != L"--context" ||
        wstring(argv[6]) != L"乔木, Voco & \"Game\"" || wstring(argv[7]) != L"--device" ||
        !ggufFile(argv[2]) || readBytes(argv[4], 4000000).substr(0, 4) != "RIFF") return 2;
    cout << utf(argv[4]) << endl;
    return wstring(argv[8]) == L"Vulkan 0" ? 0 : 1;
}
static void checkExternalAsr(const fs::path& dir) {
    // PowerShell 拼接测试目录时混用两种分隔符。扫描按 Windows 规范路径返回。
    auto work = (dir / L"外部 识别").lexically_normal();
    error_code ec;
    check(fs::create_directory(work, ec), "new isolated model folder");
    auto model = work / L"Qwen3-ASR-1.7B-Q8_0.gguf";
    auto invalid = work / L"qwen3-asr-broken.gguf";
    check(saveFile(model, "GGUF") && saveFile(invalid, "BAD!"), "create model fixtures");
    fs::resize_file(model, 21000000, ec);
    fs::resize_file(invalid, 21000000, ec);
    check(ggufFile(model) && !ggufFile(invalid), "GGUF signature");
    check(saveFile(work / L"crispasr.exe", "candidate") &&
          saveFile(work / L"tiny-encoder.int8.onnx", string(2048, 'x')), "isolated scan candidates");
    auto recent = Json::array({utf(model.generic_wstring()), utf(model), utf(invalid)}).dump();
    char rows[65536]{};
    voco_scan_asr_files(recent.c_str(), rows, sizeof rows);
    string list = rows;
    check(list.find(utf(model)) != string::npos, "discover Qwen GGUF with mixed separators");
    check(list.find(utf(model)) == list.rfind(utf(model)), "deduplicate GGUF by Windows path");
    check(list.find(utf(invalid)) == string::npos, "ignore damaged model");
    check(list.find(utf(work / L"crispasr.exe")) != string::npos, "list CLI without launching it");
    check(list.find("tiny\t" + utf(work)) == string::npos, "ignore incomplete ONNX");
    check(saveFile(work / L"tiny-decoder.int8.onnx", string(2048, 'y')) &&
          saveFile(work / L"tiny-tokens.txt", string(2048, 'z')), "complete ONNX fixture");
    voco_scan_asr_files(recent.c_str(), rows, sizeof rows);
    check(string(rows).find("tiny\t" + utf(work)) != string::npos, "external Whisper folder");
    Json profile{{"exe", utf(executable())}, {"extra", "--device \"Vulkan 0\""}};
    auto sample = readBytes(dir / L"zh.wav", 4000000);
    string terms = "乔木, Voco & \"Game\"";
    auto result = externalAsr(model, profile, sample, terms);
    check(!result.first.empty() && result.second.empty() && !fs::exists(wide(result.first), ec) &&
          !fs::exists(fs::path(wide(result.first)).parent_path(), ec), "CLI terms, quotes and WAV cleanup");
    profile["extra"] = "--device error";
    auto failedRun = externalAsr(model, profile, sample, terms);
    check(failedRun.first.empty() && !failedRun.second.empty(), "discard partial CLI output");
    fs::remove_all(work, ec);
    check(!ec, "remove ASR fixtures");
}
int wmain(int argc, wchar_t** argv) {
    if (argc > 1 && wstring(argv[1]) == L"-m" && _wgetenv(L"GITHUB_ACTIONS"))
        return asrFixture(argc, argv);
    if (argc == 3 && wstring(argv[1]) == L"--check-installed" && _wgetenv(L"GITHUB_ACTIONS")) {
        check(updates::installed(argv[2]) && !updates::installed(root() / L"Voco.exe"),
              "managed install and portable exclusion");
        return 0;
    }
    if (argc == 3 && wstring(argv[1]) == L"--echo") {
        cout << utf(argv[2]);
        return 0;
    }
    if (argc > 1 && wstring(argv[1]) == L"--edit") {
        HWND edit = CreateWindowExW(0, L"EDIT", L"", WS_VISIBLE | WS_OVERLAPPEDWINDOW | ES_MULTILINE, 40, 40,
                                    740, 260, nullptr, nullptr, GetModuleHandleW(nullptr), nullptr);
        SetForegroundWindow(edit);
        SetFocus(edit);
        for (int n = 0; n < 160 && IsWindow(edit); n++)
            pump(50);
        return 0;
    }
    check(argc == 2 && _wgetenv(L"GITHUB_ACTIONS"), "isolated runner");
    vector<InputDevice> inputs{{1,"mic-b","USB"}, {3,"mic-a","USB"}};
    check(resolveInput(inputs,"mic-a") == 3 && resolveInput(inputs,"missing") == WAVE_MAPPER,
          "match microphone by endpoint despite duplicate names");
    selectInput(inputs, inputBase+1);
    char uid[32]{}, name[32]{};
    int deviceValue = 0;
    check(voco_poll_event(uid,32,name,32,&deviceValue) == VOCO_EV_INPUT && string(uid) == "mic-b" &&
          string(name) == "USB", "picker emits endpoint and label");
    check(voco_layout_matches("测试设备查看结果","• 测试设备\n• 查看结果") &&
          !voco_layout_matches("不要发版","发版"), "AI layout preserves words");
    followCaption(15);
    check(current.firstLine==7 && !current.reviewing, "automatic eight-line preview");
    recordingWheel(WHEEL_DELTA);
    followCaption(20);
    check(current.reviewing && current.firstLine==5, "reading position survives new audio");
    recordingWheel(-10*WHEEL_DELTA);
    check(!current.reviewing && current.firstLine==12, "resume on bottom");
    RECT client{12,8,448,235};
    check(!canDragBar(client,{400,20}) && canDragBar(client,{30,20}) && canDragBar(client,{40,65}),
          "drag on status and body, keep microphone separate");
    auto corner=fitRecording({-2100,880},{-1920,40,0,900},460,226);
    check(corner.x==-1920 && corner.y==674, "recording fits secondary monitor after growth");
    auto track = captionTrack(client);
    check(!canDragBar(client,{track.left,track.top}), "slider excludes bar drag");
    dragCaption(client,track.top);
    check(current.reviewing && current.firstLine==0, "drag to start");
    dragCaption(client,track.bottom);
    check(!current.reviewing && current.firstLine==12, "drag to bottom resumes");
    followCaption(4);
    check(!current.reviewing && canDragBar(client,{40,65}), "drag short preview");
    current.id = 12;
    current.phase = Session::Recording;
    onResult({CAPTION,"旧的字幕","",11});
    check(current.caption.empty(), "late caption ignored");
    onResult({CAPTION,"仅供预览","",12});
    check(current.caption == "仅供预览" && current.raw.empty() && current.phase == Session::Recording,
          "preview does not finalize");
    onResult({CAPTION,"前段","commit",12});
    onResult({CAPTION,"后段","",12});
    check(current.caption=="前段 后段" && current.captionOffset==96000 && current.raw.empty(),
          "local previews append across six second windows");
    mic = make_unique<MicStream>();
    mic->device = {1,"mic-b","USB"};
    audio = {1,2,3};
    switchRecordingInput(inputs[0],11);
    check(!warming && events.empty(), "stale microphone picker ignored");
    switchRecordingInput(inputs[0],12);
    check(voco_poll_event(uid,32,name,32,&deviceValue)==VOCO_EV_INPUT && string(uid)=="mic-b" &&
          audio.size()==3 && current.id==12,"same device preserves audio");
    switchInputFailed();
    check(mic && audio.size()==3 && current.phase==Session::Recording,"failed switch retains recording");
    endMic();
    audio.clear();
    voco_sync_input("", "", 0);
    onResult({CAPTION,"隐藏","",12});
    check(current.caption.empty(), "hidden preview ignored");
    voco_sync_input("", "", 1);
    current.phase = Session::Decoding;
    onResult({CAPTION,"停录","",12});
    check(current.caption.empty() && current.raw.empty(), "stopped caption ignored");
    current = Session{};
    RAWKEYBOARD stroke{};
    stroke.VKey = VK_CONTROL;
    check(physicalKey(stroke) == 9, "left Ctrl");
    stroke.Flags = RI_KEY_E0 | RI_KEY_BREAK;
    check(physicalKey(stroke) == 4, "right Ctrl release");
    stroke.VKey = VK_MENU;
    check(physicalKey(stroke) == 13, "right Alt");
    stroke.Flags = 0;
    check(physicalKey(stroke) == 12, "left Alt");
    stroke.VKey = VK_SHIFT;
    stroke.MakeCode = 0x36;
    check(physicalKey(stroke) == 11, "right Shift");
    stroke.MakeCode = 0x2a;
    check(physicalKey(stroke) == 10, "left Shift");
    SetConsoleOutputCP(CP_UTF8);
    OleInitialize(nullptr);
    fs::path dir = argv[1];
    checkExternalAsr(dir);
    auto envelope = readBytes(dir / L"updates.json", 12000);
    auto fixture = parse(envelope);
    auto pub = field(fixture, "pub");
    auto plan = updates::verify(envelope, "9.9.9", pub);
    check(plan.valid() && plan.patch.bytes == 30000000 && plan.full.bytes == 160000000,
          "signed Windows update and patch");
    check(!updates::verify(envelope, "9.9.9").valid() && !updates::verify(envelope, "9.9.8", pub).valid(),
          "reject other signer and version");
    fixture["payload"] = field(fixture, "payload").replace(5, 2, "CD");
    check(!updates::verify(fixture.dump(), "9.9.9", pub).valid(), "reject altered payload");
    check(!updates::number("1.1.4/") && !updates::number("1.1.04") &&
              updates::number("1.1.10") > updates::number("1.1.9"),
          "update version format");
    check(updates::compatible(root()) && !updates::compatible(dir), "detect unchanged model base");
    check(!plan.full.valid(root() / L"tokens.txt"), "reject wrong installer");
    check(voco_sensevoice_ready(), "model and tokens");
    auto zh = probeVoice(dir / L"zh.wav", "zh");
    auto en = probeVoice(dir / L"en.wav", "en");
    activeDownload = 1;
    check(fetchModel("tiny", 1), "verified Whisper download");
    check(wide(decode(audio, "en", "tiny")).size() > 3, "Whisper English inference");
    activeDownload = 0;
    check(events.size() == 2 && events.front().kind == VOCO_EV_DL_PROGRESS && events.back().id == 90,
          "model progress isolated");
    events.clear();
    error_code ec;
    fs::remove_all(modelHome() / L"tiny", ec);
    activeDownload = 2;
    check(fetchTiny("tinyasr-en", 2), "TinyASR model integrity");
    check(wide(tinyDecode(audio, "en", "")).size() > 2, "TinyASR English inference");
    activeDownload = 0;
    events.clear();
    fs::remove(modelHome() / L"tinyasr-en.tzf", ec);
    fs::remove(modelHome(), ec);
    fs::remove(modelHome().parent_path(), ec);
    check(zh != en && any_of(zh.begin(), zh.end(), [](unsigned char c) { return c >= 128; }),
          "Chinese and English differ");
    check(wav().size() == 44 + 2 * audio.size(), "WAV round trip");
    check(reply({200, R"({"choices":[{"message":{"content":"你好"}}]})"}, "qwen-asr") == "你好",
          "JSON response");
    check(reply({200, R"({"choices":[{"finish_reason":"length","message":{"content":"半句"}}]})"}, "openai").empty(),
          "reject truncated completion");
    check(reply({200, R"({"stop_reason":"max_tokens","content":[{"type":"text","text":"半句"}]})"}, "anthropic").empty(),
          "reject truncated message");
    check(reply({403, R"({"text":"bad"})"}, "openai").empty(), "HTTP rejection");
    check(request("POST", "http://example.invalid/", "", "", 1, "").status == 0, "plaintext refused");
    char secret[64]{};
    check(voco_keychain_set("test.windows", "local-example") &&
              voco_keychain_get("test.windows", secret, 64) == 13 && string(secret) == "local-example" &&
              voco_keychain_del("test.windows") && !voco_keychain_has("test.windows"),
          "credential lifecycle");
    auto store = utf(dir / L"恢复");
    voco_configure_recovery(store.c_str(), 1);
    saveFailed();
    voco_sync_history_json(R"({"entries":["test"]})");
    check(voco_recovery_count() == 1 && fs::exists(recovery / L"recent.json"), "opt-in recovery");
    voco_configure_recovery(store.c_str(), 0);
    check(voco_recovery_count() == 0 && fs::is_empty(wide(store)), "recovery removal");
    saveFailed();
    check(voco_recovery_count() == 1 && fs::is_empty(wide(store)), "private in-memory retry");
    auto samples = audio;
    voco_discard_latest("previous");
    check(audio.empty() && lastFinal == "previous" && voco_recovery_count() == 1, "delete latest only");
    check(voco_valid_term("Voco") && !voco_valid_term("123"), "learned term validation");
    audio = std::move(samples);
    removeRetried();
    check(voco_recovery_count() == 0, "clear completed retry");
    uint8_t pixels[ruleBytes]{};
    check(ruleCache(L"..\\other.exe").empty() && ruleCache(L"C:\\app.exe").empty(), "icon cache path");
    check(rulePixels(executable(), pixels), "local application icon");
    vector<char> applications(65536);
    check(voco_rule_apps(applications.data(),65536)>0 && parse(applications.data()).is_array(), "local application list");
    for (auto &item : parse(applications.data())) {
        auto app=wide(field(item,"app"));
        check(!ruleCache(app).empty() && !field(item,"name").empty() && fs::is_regular_file(registeredApp(app)), "installed apps only");
    }
    check(voco_application_icon("Editor.exe", pixels, 4) == 0, "icon buffer limit");
    cfg.writing = parse(R"({"rules":[{"kind":1,"value":"Editor.exe","paused":true}]})");
    check(appPaused("editor.EXE") && !appPaused("other.exe"),"per-app pause");
    check(voco_chat_period("马上到。") && !voco_chat_period("可以吗？马上到。"), "chat punctuation");
    cfg.writing = parse(R"({"target":"日语","rules":[{"kind":1,"value":"Editor.exe","style":"简洁",
        "scene":"writing","asr":{"provider":"local","model":"tinyasr-zh"},
        "translation":{"provider":"deepseek","model":"deepseek-flash"}}]})");
    current = Session{};
    current.id = 74;
    current.phase = Session::Recording;
    current.target = (HWND)1;
    current.bundle = "editor.EXE";
    cfg.localOnly = true;
    bindAppRule(current);
    check(!current.cloud && !current.offlineModel && renderInstruction().empty(), "strict local overrides app model and style");
    cfg.localOnly = false;
    bindAppRule(current);
    check(current.offlineModel && !current.cloud && current.scene==2, "app defaults");
    auto area=sceneRect(client);
    check(!IsRectEmpty(&area) && !canDragBar(client,{area.left+1,area.top+1}), "scene excludes drag");
    chooseScene(73,1);
    check(current.scene==2,"ignore stale scene menu");
    chooseScene(74,1);
    char appId[128]{}, appName[128]{}, modelJson[256]{};
    int sceneId=-1;
    check(voco_poll_event(appId,128,appName,128,&sceneId)==VOCO_EV_SCENE && sceneId==1 &&
          string(appId)=="editor.EXE" && string(appName)=="editor", "scene binds original app");
    current.phase = Session::Decoding;
    check(voco_session_model(73,0,modelJson,256)<0 && voco_session_model(74,0,modelJson,256)>0 &&
          field(parse(modelJson),"model")=="tinyasr-zh", "recording retains ASR");
    current.phase = Session::Waiting;
    current.translation = true;
    check(voco_session_model(74,1,modelJson,256)>0 && field(parse(modelJson),"model")=="deepseek-flash",
          "recording retains translation");
    check(renderInstruction() == "output:Translate into 日语. Style: 简洁.", "writing rule and translation");
    cfg.writing["rules"].push_back({{"kind", 0}, {"name", "马上到"}, {"value", "仅在本机展开"}});
    current.translation = false;
    current.bundle = "editor.EXE";
    current.id = 75;
    current.phase = Session::Decoding;
    onResult({RECOGNIZED, "马上到。", "", 75});
    char body[512]{}, param[512]{};
    int sid = 0;
    check(voco_poll_event(body, 512, param, 512, &sid) == VOCO_EV_PREPARE && sid == 75 &&
          string(body) == "马上到。", "style does not send local phrase expansion");
    check(!voco_accept_draft(75, "马上到", VOCO_DRAFT_CHAT) && current.chat, "chat style request");
    check(voco_poll_event(body, 512, param, 512, &sid) == VOCO_EV_RENDER &&
          string(body) == "马上到" && string(param) == "output:Keep the original language. Style: 简洁.", "local before style");
    current.target = nullptr;
    current.collect = true;
    voco_complete_ai_for_session(75, "马上到。", "");
    check(voco_poll_event(body, 512, param, 512, &sid) == VOCO_EV_TRANSCRIPT &&
          string(body) == "马上到" && string(param) == "马上到。", "chat after style");
    check(voco_poll_event(body, 512, param, 512, &sid) == VOCO_EV_SHELF_ADD, "isolated chat delivery");
    current = Session{};
    current.id = 77;
    current.phase = Session::Decoding;
    onResult({RECOGNIZED, "late", "", 76});
    check(current.phase == Session::Decoding && current.raw.empty(), "late callback ignored");
    current.collect = true;
    current.began = GetTickCount64();
    onResult({RECOGNIZED, zh, "", 77});
    char a[5000]{}, b[5000]{};
    int value = 0;
    check(voco_poll_event(a, 2, b, 2, &value) < 0 &&
              voco_poll_event(a, sizeof a, b, sizeof b, &value) == VOCO_EV_PREPARE && value == 77 && a == zh,
          "Blood draft handshake");
    voco_accept_draft(77, "测试终稿", 0);
    check(voco_poll_event(a, sizeof a, b, sizeof b, &value) == VOCO_EV_TRANSCRIPT &&
              string(a) == "测试终稿" && b == zh,
          "final and original");
    check(voco_poll_event(a, sizeof a, b, sizeof b, &value) == VOCO_EV_SHELF_ADD && string(a) == "测试终稿",
          "shelf delivery");
    string result;
    wstring words = L"带 空格 \"引号\" & %PATH% \\";
    check(runExe(executable(), {L"--echo", words}, result, 5) && result == utf(words),
          "direct CLI literal arguments");
    check(!runExe(L"tool.cmd", {}, result, 1), "no shell wrappers");
    check(passages(L"第一段\n第二段").size() == 2, "reader paragraphs");
    string link;
    check(voiceData("doubao", R"({"code":0,"data":"AQI="})", link).size() == 46, "Doubao PCM header");
    check(voiceData("minimax", R"({"base_resp":{"status_code":0},"data":{"audio":"494433"}})", link) == "ID3",
          "MiniMax hex");
    check(voiceData("qwen", R"({"output":{"audio":{"data":"YWJj"}}})", link) == "abc", "Qwen inline audio");
    check(
        voicePost(Json{{"engine", "deepseek"}, {"url", "https://example.invalid"}}, "hello", "").url.empty(),
        "reject missing voice key");
    check(voicePost(Json{{"engine", "mimo"}, {"url", "https://example.invalid"}}, "中文", "test")
                  .body.at("messages")
                  .at(1)
                  .at("content") == "中文",
          "MiMo voice payload");
    basket = {"甲", "乙", "丙"};
    check(shelfText(-1) == "甲\r\n\r\n乙\r\n\r\n丙" && shelfIndex(0) == 2 && shelfText(1) == "乙",
          "shelf display and chronological drag order");
    check(atRight({-1920, 0, 0, 1080}, {-35, 123}, 36) && !atRight({-1920, 0, 0, 1080}, {-37, 99}, 36),
          "negative monitor edge");
    mainWindow = CreateWindowExW(0, L"STATIC", L"Voco 测试", WS_POPUP, 0, 0, 20, 20, nullptr, nullptr,
                                 GetModuleHandleW(nullptr), nullptr);
    voco_tts_hotkey("Alt + R");
    check(voco_shelf_hotkey("F18") && !voco_shelf_hotkey("Alt + R"), "shelf binding and reading conflict");
    check(!bindChord("F18",48), "failed replacement retains previous shortcut");
    handleWindow(mainWindow,WM_HOTKEY,shelfKeyId,0,0,0);
    check(shelf.open, "global shelf open");
    handleWindow(mainWindow,WM_HOTKEY,shelfKeyId,0,0,0);
    check(!shelf.open && voco_shelf_hotkey("off"), "global shelf close and off");
    check(voco_record_read_key(1) && captureKey(VK_F19, 0), "custom reading key");
    check(voco_poll_event(a, sizeof a, b, sizeof b, &value) == VOCO_EV_READ_KEY && value == 1 &&
              string(a) == "F19",
          "reading shortcut event");
    voco_record_read_key(0);
    voco_tts_hotkey("off");
    using Route=terminal::Route;
    for (auto exe : {L"WindowsTerminal.exe",L"herdr-app.exe",L"wezterm-gui.exe",L"Alacritty.exe"})
        check(terminal::route(exe,L"",false)==Route::CtrlShiftV,"terminal paste shortcut");
    check(terminal::route(L"cmd.exe",L"ConsoleWindowClass",false)==Route::CtrlV,"console paste");
    check(terminal::editor(L"Cursor.exe") && terminal::editor(L"Code.exe") &&
          terminal::route(L"Code.exe",L"",true)==Route::CtrlV &&
          terminal::route(L"Code.exe",L"",false)==Route::Other,"integrated terminal");
    auto keys=terminal::keys(Route::CtrlShiftV);
    check(keys.size()==6 && keys[1].ki.wVk==VK_SHIFT && keys[2].ki.wVk=='V' &&
          (keys[5].ki.dwFlags&KEYEVENTF_KEYUP) && !terminal::singleLine("one\ntwo") &&
          !terminal::singleLine("tab\t") && terminal::singleLine("单行"),"single line and chord");
    check(setClip("first"), "clipboard owner");
    int revision = voco_clipboard_revision();
    check(setClip("newer") && !voco_copy_result("old", revision), "preserve newer clipboard");
    check(voco_copy_result("result", voco_clipboard_revision()), "copy matching revision");
    check(!(voco_get_status_code() & 262144), "idle event flag");
    voco_ui_http_async(44, "http://example.invalid", "", "", 60);
    for (auto& task : pending)
        task.wait();
    check((voco_get_status_code() & 262144) &&
              voco_poll_event(a, sizeof a, b, sizeof b, &value) == VOCO_EV_UI_HTTP && value == 44 &&
              string(b) == "0",
          "async request ticket and queue wake");
    DestroyWindow(mainWindow);
    mainWindow = nullptr;
    auto seq = GetClipboardSequenceNumber();
    auto obj = textObject(shelfText(-1));
    FORMATETC fmt{CF_UNICODETEXT, nullptr, DVASPECT_CONTENT, -1, TYMED_HGLOBAL};
    STGMEDIUM med{};
    check(obj && SUCCEEDED(obj->GetData(&fmt, &med)), "OLE text data");
    auto str = (wchar_t*)GlobalLock(med.hGlobal);
    check(str && utf(str) == shelfText(-1) && seq == GetClipboardSequenceNumber(),
          "drag leaves clipboard untouched");
    GlobalUnlock(med.hGlobal);
    ReleaseStgMedium(&med);
    obj.Reset();
    cfg.dictionary = Json::parse(R"({"entries":[{"wrong":"维可","right":"Voco 2","manual":true},{"wrong":"Voco","right":"Other","manual":true}]})");
    check(applyRules("维可") == "Voco 2", "manual rules apply once even when learning is off");
    check(events.size()==1 && events.front().kind==VOCO_EV_TERM_USED, "report only final replacements");
    events.clear();
    cfg.dictionary=Json::parse(R"({"entries":[{"wrong":"cloud","right":"Claude","judge":true}]})");
    voco_context_clear();
    string phrase="用 Cloud 写代码再传到 cloud";
    check(applyDictionary(phrase,VOCO_PREVIEW)==phrase, "unresolved term stays unchanged");
    voco_context_tick(voco_context.changed+2,"test");
    int vote=voco_context.ticket;
    check(events.size()==1 && events.front().kind==VOCO_EV_CONTEXT && voco_context_reply(vote,1),"one vote per occurrence");
    events.clear();
    check(applyDictionary("用cloud写代码再传到 cloud。",VOCO_FINAL)=="用Claude写代码再传到 cloud。","case and spacing");
    check(events.size()==1 && events.front().a=="cloud","only selected term counts");
    events.clear();
    applyDictionary("cloud storage",VOCO_PREVIEW);
    check(!voco_context_reply(vote,1),"stale vote ignored");
    voco_context_clear();
    cfg.dictionary = Json::object();
    cfg.learn = true;
    learnPair(L"今天用维可听写", L"今天用Voco听写");
    check(events.size() == 1 && events.front().kind == VOCO_EV_LEARN && events.front().a == "维可" &&
              events.front().b == "Voco",
          "learn short proper noun");
    events.clear();
    learnPair(L"打开维可设置。", L"打开 voco 设置！");
    check(events.size() == 1 && events.front().a == "维可" && events.front().b == "voco", "learn lowercase");
    events.clear();
    learnPair(L"维可", L"weike");
    learnPair(L"not", L"now");
    learnPair(L"密码", L"Voco");
    learnPair(L"输入", L"输入追加");
    check(events.empty(), "reject sensitive and appended words");
    WNDCLASSW wc{};
    wc.lpfnWndProc = panelProc;
    wc.style = CS_DBLCLKS;
    wc.lpszClassName = L"Voco.Float";
    wc.hInstance = GetModuleHandleW(nullptr);
    check(RegisterClassW(&wc) != 0, "annotation class");
    uiFont = (HFONT)GetStockObject(DEFAULT_GUI_FONT);
    current.point = {80, 80};
    annotate("Voko");
    check(notes.size() == 1 && notes.begin()->second.arrow, "anchored annotation");
    auto note = notes.begin()->first;
    // 不采集真实屏幕，不改变剪贴板。模拟无可识别窗口的桌面落点。
    vector<RECT> displays{{0, 0, 1200, 800}};
    ShotPlan smart, strict, region, screen;
    cfg.shotScope = VOCO_SHOT_SMART;
    check(planShot(smart, displays) && smart.windows.empty() && smart.crops.size() == 1 &&
          smart.crops[0].right == 200 && smart.crops[0].bottom == 160 &&
          smart.labels.size() == 1 && smart.area.right >= smart.labels[0].box.right, "smart detail and label");
    cfg.shotScope = VOCO_SHOT_WINDOW;
    check(!planShot(strict, displays), "no desktop in window mode");
    cfg.shotScope = VOCO_SHOT_REGION;
    check(planShot(region, displays) && region.area.right < 1200 && region.area.bottom < 800, "mark region");
    cfg.shotScope = VOCO_SHOT_SCREEN;
    check(planShot(screen, displays) && EqualRect(&screen.area, &displays.front()), "explicit display");
    cfg.shotScope = VOCO_SHOT_SMART;
    editNote(note, true, {});
    check(editor != nullptr, "annotation editing");
    SetWindowTextW(editor, L"Voco");
    finishNote(false);
    check(windowText(note) == L"Voko" && events.empty(), "annotation cancel");
    editNote(note, true, {});
    SetWindowTextW(editor, L"Voco");
    finishNote(true);
    check(windowText(note) == L"Voco" && events.size() == 1 && events.front().a == "Voko",
          "annotation save and learn");
    events.clear();
    clearNotes();
    check(notes.empty(), "clear annotations");
    DWORD pid = 0;
    STARTUPINFOW si{sizeof(si)};
    PROCESS_INFORMATION pi{};
    wstring cmd = L"\"" + executable().wstring() + L"\" --edit";
    check(CreateProcessW(nullptr, cmd.data(), nullptr, nullptr, FALSE, 0, nullptr, nullptr, &si, &pi),
          "launch separate editor");
    WaitForInputIdle(pi.hProcess, 3000);
    pump(350);
    HWND edit = GetForegroundWindow();
    GetWindowThreadProcessId(edit, &pid);
    check(pi.dwProcessId == pid && edit == focusOf(edit), "foreground test editor");
    current.target = edit;
    current.focus = nullptr;
    check(!paste("wrong"), "changed focus blocks delivery");
    current.focus = edit;
    mainWindow = CreateWindowExW(0,L"STATIC",L"Voco",WS_POPUP,0,0,20,20,nullptr,nullptr,GetModuleHandleW(nullptr),nullptr);
    check(mainWindow && setClip("before") && terminal::deliver("hello",Route::CtrlV),"terminal clipboard paste");
    pump(250);
    wchar_t pasted[64]{};
    SendMessageW(edit,WM_GETTEXT,64,(LPARAM)pasted);
    check(wstring(pasted)==L"hello","terminal paste reached independent editor");
    terminal::restore(terminal::due);
    char restored[64]{};
    voco_clipboard_get(restored,64);
    check(string(restored)=="before","restore prior clipboard");
    check(terminal::deliver("again",Route::CtrlV),"second paste");
    pump(250);
    check(setClip("new"),"new clipboard");
    terminal::restore(terminal::due);
    voco_clipboard_get(restored,64);
    check(string(restored)=="new","preserve newer clipboard");
    DestroyWindow(mainWindow);
    mainWindow=nullptr;
    SendMessageW(edit,WM_SETTEXT,0,(LPARAM)L"");
    cfg.learn = false;
    cfg.writing["edit"] = true;
    check(paste(zh), "send Unicode to independent process");
    pump(500);
    wchar_t actual[5000]{};
    SendMessageW(edit, WM_GETTEXT, 5000, (LPARAM)actual);
    if (utf(actual) != zh)
        cout << "expected=" << zh << " actual=" << utf(actual) << endl;
    check(utf(actual) == zh, "exact text in external control");
    check(!recent.focus, "rewrite shortcut alone never tracks delivered text");
    current.selection = zh;
    check(!paste("Voko"), "caret alone cannot replace a previous sentence");
    current.selection.clear();
    cfg.learn = true;
    SendMessageW(edit, EM_SETSEL, 0, -1);
    check(paste("Voko") && recent.focus == edit, "learn from explicit replacement");
    SendMessageW(edit, EM_SETSEL, 0, -1);
    SendMessageW(edit, EM_REPLACESEL, TRUE, (LPARAM)L"Voco");
    auto now = GetTickCount64();
    observeEdit(now);
    observeEdit(now + 1700);
    check(events.size() == 1 && events.front().a == "Voko" && events.front().b == "Voco",
          "edited range learns after debounce");
    events.clear();
    SendMessageW(edit, EM_SETSEL, 0, -1);
    check(paste("第一行\nSecond"), "replace selection");
    SendMessageW(edit, WM_GETTEXT, 5000, (LPARAM)actual);
    check(utf(actual) == "第一行\r\nSecond", "preserve multiline text");
    current = {};
    current.phase = Session::Decoding;
    current.offlineModel = true;
    current.id = 99;
    auto tasks = pending.size();
    voco_cloud_asr_async(99, "http://localhost", "openai", "", "");
    check(pending.size() == tasks && current.phase == Session::Idle,
          "offline session cannot switch to upload");
    PostMessageW(edit, WM_CLOSE, 0, 0);
    check(WaitForSingleObject(pi.hProcess, 10000) == WAIT_OBJECT_0, "independent editor exited");
    CloseHandle(pi.hThread);
    CloseHandle(pi.hProcess);
    OleUninitialize();
}
