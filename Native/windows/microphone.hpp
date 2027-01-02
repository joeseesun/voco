// [INPUT]: Blood 提供录音偏好。WinMM 提供端点标识和本次设备编号。
// [OUTPUT]: 向设置页输出端点标识、名称和默认标志。切换预览时重置滚轮和回看状态。可为当前流和候选流分别打开端点。设置与托盘共用设备菜单。打开前按端点重查，打开后核对实际编号。
// [POS]: 不改系统路由。固定设备不在线时不自动更换。
// [PROTOCOL]: Update this header on change, then check AGENTS.md
#include <mmddk.h>

struct InputDevice {
    UINT index;
    string uid, name;
};
static string micUID, micName, activeMic;
static bool livePreview = true;
static constexpr UINT pickInputMessage = WM_APP + 301;
static constexpr UINT inputBase = 1000;

void voco_sync_input(const char* uid, const char* name, int preview) {
    micUID = uid ? uid : "";
    micName = name ? name : "";
    bool changed = livePreview != (preview != 0);
    livePreview = preview != 0;
    if (changed && current.phase == Session::Recording) {
        current.caption.clear();
        current.captionPrefix.clear();
        current.captionOffset = audio.size();
        current.nextCaption = audio.size()+16000;
        current.reviewing = false;
        current.wheel = 0;
        toast(current.recordingTitle, 0);
    }
}
void voco_pick_input() {
    PostMessageW(mainWindow, pickInputMessage, 0, 0);
}
static InputDevice inputAt(UINT index) {
    WAVEINCAPSW caps{};
    if (waveInGetDevCapsW(index, &caps, sizeof caps))
        return {index, "", ""};
    auto handle = reinterpret_cast<HWAVEIN>(UINT_PTR(index));
    DWORD bytes = 0;
    string uid;
    if (!waveInMessage(handle, DRV_QUERYFUNCTIONINSTANCEIDSIZE, DWORD_PTR(&bytes), 0) &&
        bytes && bytes <= 65536) {
        vector<wchar_t> id(bytes / sizeof(wchar_t) + 1);
        if (!waveInMessage(handle, DRV_QUERYFUNCTIONINSTANCEID, DWORD_PTR(id.data()), bytes))
            uid = utf(id.data());
    }
    return {index, uid, utf(caps.szPname)};
}
static vector<InputDevice> inputDevices() {
    vector<InputDevice> devices;
    for (UINT i = 0, n = waveInGetNumDevs(); i < n; ++i) {
        auto item = inputAt(i);
        if (!item.name.empty())
            devices.push_back(std::move(item));
    }
    return devices;
}
static UINT resolveInput(const vector<InputDevice>& devices, const string& uid) {
    if (!uid.empty())
        for (auto& item : devices)
            if (item.uid == uid)
                return item.index;
    return WAVE_MAPPER;
}
static bool openInput(HWAVEIN& handle, const WAVEFORMATEX& format, const string& uid, InputDevice& item) {
    UINT index = uid.empty() ? WAVE_MAPPER : resolveInput(inputDevices(), uid);
    if (!uid.empty() && index == WAVE_MAPPER)
        return false;
    if (waveInOpen(&handle, index, &format, 0, 0, CALLBACK_NULL))
        return false;
    UINT actual;
    item = waveInGetID(handle, &actual) ? InputDevice{WAVE_MAPPER, "", ""} : inputAt(actual);
    if (!uid.empty() && item.uid != uid) {
        waveInClose(handle);
        handle = nullptr;
        return false;
    }
    return true;
}
static wstring inputLabel(const string& name) {
    wstring s;
    for (auto c : wide(name)) {
        if (c == L'&')
            s += L'&';
        s += c;
    }
    return s;
}
static DWORD preferredInput() {
    DWORD preferred = WAVE_MAPPER, flags = 0;
    waveInMessage(reinterpret_cast<HWAVEIN>(UINT_PTR(WAVE_MAPPER)), DRVM_MAPPER_PREFERRED_GET,
                  DWORD_PTR(&preferred), DWORD_PTR(&flags));
    return preferred;
}
int32_t voco_input_list(char* out, int32_t cap) {
    const auto preferred = preferredInput();
    Json rows = Json::array();
    for (const auto& item : inputDevices()) {
        if (!item.uid.empty())
            rows.push_back({{"uid", item.uid}, {"name", item.name}, {"system", item.index == preferred}});
    }
    return put(out, cap, rows.dump(-1, ' ', false, Json::error_handler_t::replace));
}
static HMENU inputMenu(const vector<InputDevice>& devices) {
    auto menu = CreatePopupMenu();
    const auto preferred = preferredInput();
    wstring label = L"跟随系统";
    map<string, int> count;
    for (auto& item : devices) {
        ++count[item.name];
        if (preferred == item.index)
            label += L" · " + inputLabel(item.name);
    }
    AppendMenuW(menu, micUID.empty() ? MF_CHECKED : MF_STRING, inputBase, label.c_str());
    AppendMenuW(menu, MF_SEPARATOR, 0, nullptr);
    if (!micUID.empty() && resolveInput(devices, micUID) == WAVE_MAPPER)
        AppendMenuW(menu, MF_CHECKED | MF_GRAYED, 0, (inputLabel(micName) + L" · 未连接").c_str());
    UINT command = inputBase;
    for (auto& item : devices) {
        auto title = inputLabel(item.name);
        if (count[item.name] > 1)
            title += L" · #" + to_wstring(item.index + 1);
        AppendMenuW(menu, item.uid.empty() ? MF_GRAYED : item.uid == micUID ? MF_CHECKED : MF_STRING,
                    ++command, title.c_str());
    }
    return menu;
}
static void selectInput(const vector<InputDevice>& devices, UINT command) {
    if (command == inputBase)
        emit(VOCO_EV_INPUT);
    else if (command > inputBase && command - inputBase <= devices.size()) {
        auto& item = devices[command - inputBase - 1];
        if (!item.uid.empty())
            emit(VOCO_EV_INPUT, item.uid, item.name);
    }
}
