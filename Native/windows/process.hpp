// [INPUT]: 接收绝对 EXE 路径和 Blood 的参数数组。
// [OUTPUT]: 仅本机时拒绝转交听写正文。允许更新器取消下载。限时返回 UTF-8 标准输出。失败时销毁作业及子进程。
// [POS]: 本机 AI 和模型解包共用。参数不经过命令解释器。
// [PROTOCOL]: Update this header on change, then check AGENTS.md
struct Handle {
    HANDLE value = nullptr;
    ~Handle() { reset(); }
    void reset() {
        if (value && value != INVALID_HANDLE_VALUE)
            CloseHandle(value);
        value = nullptr;
    }
};
static wstring quotedArg(const wstring& a) {
    wstring s = L"\"";
    int slashes = 0;
    for (wchar_t c : a) {
        if (c == L'\\') {
            ++slashes;
            continue;
        }
        s.append(c == L'"' ? slashes * 2 + 1 : slashes, L'\\');
        s += c;
        slashes = 0;
    }
    return s + wstring(2 * slashes, L'\\') + L"\"";
}
static atomic<bool> exiting = false;
static atomic<int> activeDownload = 0;
static bool runExe(fs::path file, const vector<wstring>& args, string& out, int seconds, int download = 0,
                   const atomic<bool>* cancelled = nullptr) {
    if (!file.is_absolute() || _wcsicmp(file.extension().c_str(), L".exe") != 0)
        return false;
    wstring line = quotedArg(file);
    for (auto& a : args) {
        if (a.find(L'\0') != wstring::npos)
            return false;
        line += L" " + quotedArg(a);
    }
    if (line.size() >= 32767)
        return false;
    SECURITY_ATTRIBUTES sa{sizeof(sa), nullptr, TRUE};
    Handle reader, writer, nullIO, job, process, thread;
    if (!CreatePipe(&reader.value, &writer.value, &sa, 0) ||
        !SetHandleInformation(reader.value, HANDLE_FLAG_INHERIT, 0))
        return false;
    nullIO.value = CreateFileW(L"NUL", GENERIC_READ | GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_WRITE, &sa,
                               OPEN_EXISTING, 0, nullptr);
    if (nullIO.value == INVALID_HANDLE_VALUE)
        return false;
    job.value = CreateJobObjectW(nullptr, nullptr);
    JOBOBJECT_EXTENDED_LIMIT_INFORMATION limit{};
    limit.BasicLimitInformation.LimitFlags = JOB_OBJECT_LIMIT_KILL_ON_JOB_CLOSE;
    if (!job.value ||
        !SetInformationJobObject(job.value, JobObjectExtendedLimitInformation, &limit, sizeof(limit)))
        return false;
    STARTUPINFOEXW si{};
    si.StartupInfo.cb = sizeof(si);
    si.StartupInfo.dwFlags = STARTF_USESTDHANDLES;
    si.StartupInfo.hStdOutput = writer.value;
    si.StartupInfo.hStdInput = si.StartupInfo.hStdError = nullIO.value;
    SIZE_T n = 0;
    InitializeProcThreadAttributeList(nullptr, 1, 0, &n);
    vector<BYTE> storage(n);
    si.lpAttributeList = (LPPROC_THREAD_ATTRIBUTE_LIST)storage.data();
    if (!InitializeProcThreadAttributeList(si.lpAttributeList, 1, 0, &n))
        return false;
    HANDLE allowed[] = {writer.value, nullIO.value};
    PROCESS_INFORMATION pi{};
    bool started = UpdateProcThreadAttribute(si.lpAttributeList, 0, PROC_THREAD_ATTRIBUTE_HANDLE_LIST,
                                             allowed, sizeof(allowed), nullptr, nullptr) &&
                   CreateProcessW(file.c_str(), line.data(), nullptr, nullptr, TRUE,
                                  CREATE_NO_WINDOW | CREATE_SUSPENDED | EXTENDED_STARTUPINFO_PRESENT, nullptr,
                                  root().c_str(), &si.StartupInfo, &pi);
    DeleteProcThreadAttributeList(si.lpAttributeList);
    if (!started)
        return false;
    process.value = pi.hProcess;
    thread.value = pi.hThread;
    writer.reset();
    if (!AssignProcessToJobObject(job.value, process.value) || ResumeThread(thread.value) == DWORD(-1)) {
        TerminateProcess(process.value, 1);
        return false;
    }
    auto deadline = GetTickCount64() + clamp(seconds, 1, 900) * 1000;
    bool done = false;
    while (!exiting && (!cancelled || !cancelled->load()) && GetTickCount64() < deadline &&
           (!download || activeDownload == download)) {
        DWORD count = 0;
        char buf[8192];
        if (PeekNamedPipe(reader.value, nullptr, 0, nullptr, &count, nullptr) && count) {
            if (!ReadFile(reader.value, buf, min(count, DWORD(sizeof buf)), &count, nullptr) ||
                out.size() + count > 512 * 1024)
                return false;
            out.append(buf, count);
            continue;
        }
        if (done) {
            DWORD code = 1;
            return GetExitCodeProcess(process.value, &code) && code == 0;
        }
        done = WaitForSingleObject(process.value, 25) == WAIT_OBJECT_0;
    }
    return false;
}
void voco_ai_cli_async(int id, const char* file, const char* json, const char* fallback, int timeout,
                       int probe) {
    if (!probe && cfg.localOnly) return;
    if (!probe && current.id==id) current.route |= 128;
    background([=, exe = wide(file), args = parse(json), fb = string(fallback)] {
        vector<wstring> argv;
        bool ok = args.is_array() && !args.empty();
        for (auto& a : args) {
            if (!a.is_string()) {
                ok = false;
                break;
            }
            argv.push_back(wide(a.get<string>()));
        }
        string text;
        if (ok)
            ok = runExe(exe, argv, text, timeout);
        if (ok) {
            text.erase(0, text.find_first_not_of(" \t\r\n"));
            text.erase(text.find_last_not_of(" \t\r\n") + 1);
            ok = !wide(text).empty() && text.find('\0') == string::npos;
        }
        string err = ok ? "" : "工具调用失败，请检查 EXE、登录状态和超时时间";
        if (probe)
            emit(VOCO_EV_CLI_PROBE, ok ? text : "", err, id);
        else
            emit(ok ? VOCO_EV_CLI_REVIEW : VOCO_EV_CLI_FAILED, ok ? text : err, fb, id);
    });
}
