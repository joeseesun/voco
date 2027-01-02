// [INPUT]: 读取 Blood 配置、Win32 消息和系统设备。
// [OUTPUT]: 退出前恢复终端粘贴快照。报告本机 NeuTTS 可用性。分开预览原文和纠错显示稿。记录访问模式和处理来源。按会话保存首帧与信号状态。同步标注截图范围。接收后台截图结果。保存起录时的应用模型和场景。按会话保存写作风格请求与聊天标点偏好。接入外部识别，按会话撤销进程。本句保存滑块抓取位置。本句持有分段预览与滚动位置。按听写会话隔离字幕和终稿。按键变动时撤销待定手势。退出时安装已验证的更新。实现 Blood 事件队列与状态位。关闭学习时清除改词观察范围。
// [POS]: 主线程拥有界面与听写会话。后台任务只交回带编号的结果。
// [PROTOCOL]: Update this header on change, then check AGENTS.md
#define UNICODE
#define _UNICODE
#define NOMINMAX
#define WIN32_LEAN_AND_MEAN
#define _WIN32_WINNT 0x0A00
#include <windows.h>
#include <windowsx.h>
#include <shellapi.h>
#include <commdlg.h>
#include <commctrl.h>
#include <dwmapi.h>
#include <wincred.h>
#include <winhttp.h>
#include <bcrypt.h>
#include <wincrypt.h>
#include <mmsystem.h>
#include <wincodec.h>
#include <sapi.h>
#include <mmdeviceapi.h>
#include <endpointvolume.h>
#include <shlobj.h>
#include <wrl/client.h>
#include <UIAutomation.h>
#include <filesystem>
#include <fstream>
#include <sstream>
#include <mutex>
#include <map>
#include <cmath>
#include <deque>
#include <future>
#include <atomic>
#include <algorithm>
#include <json.hpp>
#include "../voco_bridge.h"
#include "../c-api.h"

using namespace std;
using Microsoft::WRL::ComPtr;
using Json = nlohmann::json;
namespace fs = std::filesystem;

static wstring wide(const string& s) {
    int n = MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, s.data(), int(s.size()), nullptr, 0);
    wstring r(n, L'\0');
    if (n)
        MultiByteToWideChar(CP_UTF8, 0, s.data(), int(s.size()), r.data(), n);
    return r;
}
static string utf(const wstring& s) {
    int n = WideCharToMultiByte(CP_UTF8, 0, s.data(), int(s.size()), nullptr, 0, nullptr, nullptr);
    string r(n, '\0');
    if (n)
        WideCharToMultiByte(CP_UTF8, 0, s.data(), int(s.size()), r.data(), n, nullptr, nullptr);
    return r;
}
static int put(char* p, int cap, const string& s) {
    if (!p || cap <= 0)
        return 0;
    *p = 0;
    if (s.size() >= size_t(cap))
        return 0;
    memcpy(p, s.c_str(), s.size() + 1);
    return int(s.size());
}
static fs::path executable(HWND target = nullptr) {
    wchar_t path[32768] = {};
    if (!target)
        GetModuleFileNameW(nullptr, path, 32768);
    else {
        DWORD pid = 0, n = 32768;
        GetWindowThreadProcessId(target, &pid);
        HANDLE process = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, pid);
        if (process) {
            QueryFullProcessImageNameW(process, 0, path, &n);
            CloseHandle(process);
        }
    }
    return path;
}
static fs::path root() {
    return executable().parent_path();
}
static Json parse(const string& s) {
    return Json::parse(s, nullptr, false);
}
static string field(const Json& j, const char* key) {
    return j.contains(key) && j[key].is_string() ? j[key].get<string>() : "";
}
static HWND mainWindow, hud;
static bool quit, trayVisible, comActive;
static NOTIFYICONDATAW tray{sizeof(tray)};
struct Options {
    int key = 4, mark = 7, clearKey = 7, shotKey = 7, shotScope = VOCO_SHOT_SMART, hold = 0, mouse = 2, soundStyle = 0, volume = 1;
    bool enabled = false, single = true, automatic = true, collect = false, sound = true, cloud = false;
    bool localOnly = false;
    bool learn = false, mute = false, hide = true, offlineModel = false;
    string lang, proxy;
    Json writing, dictionary;
};
static Options cfg;
struct Event {
    int kind;
    string a, b;
    int id;
};
static deque<Event> events;
static mutex eventLock;
static vector<future<void>> pending;
static void emit(int kind, string a = "", string b = "", int id = 0) {
    lock_guard<mutex> guard(eventLock);
    events.push_back({kind, move(a), move(b), id});
}
template <class F> static void background(F f) {
    pending.erase(
        remove_if(pending.begin(), pending.end(),
                  [](auto& task) { return task.wait_for(chrono::seconds(0)) == future_status::ready; }),
        pending.end());
    pending.push_back(async(launch::async, move(f)));
}
static void toast(const string& msg, int ms = 2600);
static void onResult(Event e);
static void submit(bool markLocated = false);
static void cancel();
static void recognize();
static void showShelf();
static void refreshShelf();
static void finish(string text);
static void fail(const string& reason);
static void annotate(const string& text);
static bool locateMark();
static void previewTranslation(const string& text);
static void audioTick();
static string selected();
static bool paste(const string& text);
static void saveFailed();
static void removeRetried();
static void readHotkey();
static void writingHotkeys();
static string readingSelection;
static atomic<bool> speaking = false;
static atomic<int> speechID = 0;
static int level;
static bool micError;
static vector<short> audio;
struct Session {
    int id = 0;
    enum Phase { Idle, Recording, Decoding, Draft, Waiting, Ready } phase = Idle;
    bool locked = false, mark = false, collect = false, cloud = false, translation = false;
    bool preview = false, offlineModel = false, chat = false;
    string styleInstruction, styleSource;
    Json rule;
    int scene = 0;
    HWND target = nullptr, focus = nullptr;
    POINT point{};
    HWND markWindow = nullptr;
    ULONGLONG began = 0, deadline = 0;
    string raw, draft, selection, bundle;
    size_t nextCheckpoint = 30*16000;
    int route = 0;
    string recordingTitle, caption, captionPrefix, displayCaption;
    string health = "正在连接麦克风…";
    double frameAt = 0, nonzeroAt = 0;
    size_t nextCaption = 16000, lastVoice = 0, captionOffset = 0;
    shared_ptr<atomic<bool>> externalCancel;
    bool draggingScroll = false, reviewing = false;
    LONG thumbOffset = 0;
    int firstLine = 0, wheel = 0;
    ULONGLONG inputErrorUntil = 0;
};
static Session current;
static int generation = 0;
static string lastFinal;
static const int RECOGNIZED = 100, ANSWER = 101, CLOUD = 102;
#include "system.hpp"
#include "process.hpp"
#include "models.hpp"
#include "external_asr.hpp"
#include "services.hpp"
#include "reading.hpp"
#include "microphone.hpp"
#include "speech.hpp"
#include "updater.hpp"
#include "desktop.hpp"

int voco_poll_event(char* a, int ca, char* b, int cb, int* value) {
    for (;;) {
        Event e;
        {
            lock_guard<mutex> guard(eventLock);
            if (events.empty())
                return 0;
            auto& item = events.front();
            if (item.kind < 100 && (item.a.size() >= size_t(ca) || item.b.size() >= size_t(cb)))
                return -int(max(item.a.size(), item.b.size()) + 1);
            e = move(item);
            events.pop_front();
        }
        if (e.kind >= 100) {
            if (e.kind == SHOT_END) {
                takingShot = false;
                if (current.phase == Session::Idle) toast(e.a);
            } else if (e.kind == PLAY_END) {
                if (e.id == speechID) {
                    speaking = false;
                    if (hud)
                        ShowWindow(hud, SW_HIDE);
                    if (!e.a.empty())
                        toast(e.a);
                    emit(VOCO_EV_TTS_DONE, e.a);
                }
            } else
                onResult(move(e));
            continue;
        }
        put(a, ca, e.a);
        put(b, cb, e.b);
        *value = e.id;
        return e.kind;
    }
}
int voco_mac_ping() {
    return 0;
}
int voco_has_neutts() { return 0; }
int voco_apple_silicon() {
    return 0;
}
void voco_sync_config(int enabled, const char* lang, int output, int collect, int hide, int key, int single,
                      int mark, int clearKey, int shotKey, int shotScope, int hold, int mouse, int, int sound, int style, int volume, int mute,
                      int backend, int, int learn, const char* learned, const char* proxy) {
    bool changed = cfg.hide != bool(hide) || cfg.collect != bool(collect);
    cfg.hide = hide;
    cfg.learn = learn;
    cfg.mute = mute;
    cfg.enabled = enabled;
    cfg.lang = lang;
    cfg.automatic = output;
    cfg.collect = collect;
    if (changed)
        layoutShelf();
    if (!enabled || cfg.key != key || cfg.mark != mark || cfg.single != bool(single) ||
        cfg.clearKey != clearKey || cfg.shotKey != shotKey) {
        modifiers.interrupt();
        if (current.phase == Session::Recording && current.locked &&
            (current.mark ? cfg.mark != mark : cfg.key != key))
            cancel();
    }
    cfg.clearKey = clearKey;
    cfg.shotKey = shotKey;
    cfg.shotScope = shotScope;
    cfg.key = key;
    cfg.single = single;
    cfg.mark = mark;
    cfg.hold = hold;
    cfg.mouse = mouse;
    cfg.sound = sound;
    cfg.soundStyle = clamp(style, 0, 4);
    cfg.volume = clamp(volume, 0, 2);
    cfg.localOnly = backend == 4;
    cfg.cloud = backend == 2;
    cfg.offlineModel = backend == 3;
    if (!enabled || !learn)
        recent = {};
    voco_context_clear();
    cfg.dictionary = parse(learned);
    cfg.proxy = proxy;
    if (!enabled && current.phase != Session::Idle)
        cancel();
}
void voco_writing_sync(const char* data) {
    cfg.writing = parse(data);
    writingHotkeys();
}
int voco_get_status_code() {
    lock_guard<mutex> guard(eventLock);
    return (events.empty() ? 0 : 262144) | voco_has_mic_permission() | 2 | (voco_sensevoice_ready() ? 4 : 0) |
           (current.phase == Session::Recording ? 8 : 0) | (speaking ? 16 : 0) |
           (current.phase >= Session::Decoding && current.phase < Session::Ready ? 32 : 0) |
           (current.phase == Session::Ready ? 64 : 0) | (current.locked ? 128 : 0) | (level << 8) |
           (current.mark ? 65536 : 0) | (IsWindowVisible(mainWindow) ? 131072 : 0);
}
int voco_should_quit() {
    return quit;
}
void voco_request_quit() {
    updates::explicitQuit = true;
    quit = true;
}
void voco_hud_toast(const char* msg) {
    toast(msg);
}
void voco_set_window_theme(int dark) {
    DwmSetWindowAttribute(mainWindow, 20, &dark, sizeof dark);
}
void voco_show_main_window() {
    ShowWindow(mainWindow, SW_RESTORE);
    SetForegroundWindow(mainWindow);
}
void voco_hide_main_window() {
    ShowWindow(mainWindow, trayVisible ? SW_HIDE : SW_MINIMIZE);
}
void voco_install_close_to_hide() {
    installTray();
}
void voco_init_runtime(uint64_t) {
    comActive = SUCCEEDED(OleInitialize(nullptr));
    EnumThreadWindows(
        GetCurrentThreadId(),
        [](HWND w, LPARAM) -> BOOL {
            wchar_t title[64]{};
            GetWindowTextW(w, title, 64);
            if (wstring(title) != L"Voco")
                return TRUE;
            mainWindow = w;
            return FALSE;
        },
        0);
    if (!mainWindow) {
        quit = true;
        return;
    }
    initDesktop();
}
void voco_shutdown_runtime() {
    terminal::restore(terminal::due);
    exiting = true;
    shutdownDesktop();
    voco_tts_stop();
    for (auto& task : pending)
        task.wait();
    updates::shutdown();
    if (comActive)
        OleUninitialize();
}
