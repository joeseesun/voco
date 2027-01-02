// [INPUT]: 读取 Blood 组装的服务地址、密钥、请求和会话号。
// [OUTPUT]: 界面请求按票据传入超时秒数。记录文字和录音请求，严格模式拒绝外发。拒绝输出超限的 AI 回复。语境判断仅在独立授权后发送命中句子。用 WinHTTP 异步查询模型、发送文本或 WAV，通过事件交还识别和改写结果。
// [POS]: 仅允许 HTTPS 和本机 HTTP。禁止凭据随重定向传递。
// [PROTOCOL]: Update this header on change, then check AGENTS.md
struct Internet {
    HINTERNET h;
    ~Internet() {
        if (h)
            WinHttpCloseHandle(h);
    }
};
struct Response {
    int status = 0;
    string body;
};
static Response request(string method, string url, string headers, const string& body, int timeout,
                        string proxy) {
    auto u = wide(url);
    URL_COMPONENTS parts{sizeof(parts)};
    parts.dwHostNameLength = parts.dwUrlPathLength = parts.dwExtraInfoLength = DWORD(-1);
    if (!WinHttpCrackUrl(u.c_str(), 0, 0, &parts))
        return {};
    wstring host(parts.lpszHostName, parts.dwHostNameLength);
    bool secure = parts.nScheme == INTERNET_SCHEME_HTTPS;
    bool loopback = host == L"127.0.0.1" || host == L"localhost" || host == L"::1";
    if (!secure && !loopback)
        return {};
    auto p = wide(proxy);
    if (loopback)
        p.clear();
    Internet session{WinHttpOpen(L"Voco/1.1.6",
                                 loopback    ? WINHTTP_ACCESS_TYPE_NO_PROXY
                                 : p.empty() ? WINHTTP_ACCESS_TYPE_AUTOMATIC_PROXY
                                             : WINHTTP_ACCESS_TYPE_NAMED_PROXY,
                                 p.empty() ? nullptr : p.c_str(), nullptr, 0)};
    if (!session.h)
        return {};
    int ms = clamp(timeout, 1, 120) * 1000;
    WinHttpSetTimeouts(session.h, ms, ms, ms, ms);
    Internet connection{WinHttpConnect(session.h, host.c_str(), parts.nPort, 0)};
    if (!connection.h)
        return {};
    wstring path = L"/";
    if (parts.dwUrlPathLength)
        path.assign(parts.lpszUrlPath, parts.dwUrlPathLength);
    if (parts.dwExtraInfoLength)
        path.append(parts.lpszExtraInfo, parts.dwExtraInfoLength);
    Internet req{WinHttpOpenRequest(connection.h, wide(method).c_str(), path.c_str(), nullptr, nullptr,
                                    nullptr, secure ? WINHTTP_FLAG_SECURE : 0)};
    DWORD disable = WINHTTP_DISABLE_REDIRECTS | WINHTTP_DISABLE_COOKIES;
    if (!req.h || !WinHttpSetOption(req.h, WINHTTP_OPTION_DISABLE_FEATURE, &disable, sizeof disable))
        return {};
    istringstream lines(headers);
    string line;
    while (getline(lines, line)) {
        if (line.empty())
            continue;
        if (line.find('\r') != string::npos ||
            !WinHttpAddRequestHeaders(req.h, wide(line).c_str(), DWORD(-1),
                                      WINHTTP_ADDREQ_FLAG_ADD | WINHTTP_ADDREQ_FLAG_REPLACE))
            return {};
    }
    if (!WinHttpSendRequest(req.h, nullptr, 0, body.empty() ? nullptr : (void*)body.data(),
                            DWORD(body.size()), DWORD(body.size()), 0) ||
        !WinHttpReceiveResponse(req.h, nullptr))
        return {GetLastError() == ERROR_WINHTTP_TIMEOUT ? -1 : 0, {}};
    DWORD status = 0, size = sizeof(status);
    if (!WinHttpQueryHeaders(req.h, WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER, nullptr, &status,
                             &size, nullptr))
        return {};
    string result;
    char buf[16384];
    DWORD count = 0;
    while (true) {
        if (!WinHttpReadData(req.h, buf, sizeof buf, &count))
            return {GetLastError() == ERROR_WINHTTP_TIMEOUT ? -1 : 0, {}};
        if (!count)
            break;
        if (result.size() + count > 16 * 1024 * 1024)
            return {};
        result.append(buf, count);
    }
    return {int(status), move(result)};
}
void voco_ui_http_async(int ticket, const char* url, const char* headers, const char* body, int timeout) {
    background([ticket, timeout, u = string(url), h = string(headers), b = string(body), proxy = cfg.proxy] {
        auto r = request(b.empty() ? "GET" : "POST", u, h, b, timeout, proxy);
        if (r.body.size() > 524288)
            r.status = -2;
        else if (r.body.find('\0') != string::npos || (!r.body.empty() && wide(r.body).empty()))
            r.status = -3;
        emit(VOCO_EV_UI_HTTP, r.status > 0 ? move(r.body) : "", to_string(r.status), ticket);
    });
}
static string reply(const Response& r, const string& proto) {
    if (r.status < 200 || r.status >= 300)
        return {};
    auto j = parse(r.body);
    if (j.is_discarded())
        return {};
    try {
        if (proto == "doubao")
            return field(j.at("result"), "text");
        if (proto == "anthropic") {
            if (field(j, "stop_reason") == "max_tokens")
                return {};
            for (const auto& item : j.at("content"))
                if (field(item, "type") == "text")
                    return field(item, "text");
            return {};
        }
        if (j.contains("choices")) {
            const auto& first = j.at("choices").at(0);
            if (field(first, "finish_reason") == "length")
                return {};
            return field(first.at("message"), "content");
        }
        return field(j, "text");
    } catch (const Json::exception&) {
        return {};
    }
}
// 仅 Mac 录音条提交预览请求。Windows 不发送录音中的文字。
void voco_preview_http(int, const char*, const char*, const char*) {}
void voco_ai_http_async(int id, const char* url, const char* headers, const char* body, const char* proto,
                        const char* fallback, int timeout) {
    if (cfg.localOnly) return;
    if (current.id==id) current.route |= 32;
    background([=, u = string(url), h = string(headers), b = string(body), p = string(proto),
                f = string(fallback), proxy = cfg.proxy] {
        auto text = reply(request("POST", u, h, b, timeout, proxy), p);
        emit(ANSWER, text.empty() ? f : text, text.empty() ? "AI 服务无可用结果" : "", id);
    });
}
static string asBase64(const string& data) {
    DWORD n = 0;
    DWORD flags = CRYPT_STRING_BASE64 | CRYPT_STRING_NOCRLF;
    CryptBinaryToStringA((const BYTE*)data.data(), DWORD(data.size()), flags, nullptr, &n);
    string encoded(n, '\0');
    if (!CryptBinaryToStringA((const BYTE*)data.data(), DWORD(data.size()), flags, encoded.data(), &n))
        return {};
    encoded.resize(n);
    return encoded;
}
static string wav();
void voco_cloud_asr_async(int id, const char* url, const char* proto, const char* secret, const char* model) {
    if (current.id != id || current.phase != Session::Decoding)
        return;
    if (cfg.localOnly || !current.cloud || current.offlineModel) {
        fail("识别方式已更改，录音未上传");
        return;
    }
    current.route |= 64;
    background([id, u = string(url), p = string(proto), key = string(secret), m = string(model), data = wav(),
                proxy = cfg.proxy] {
        string h = key.empty() ? "" : "Authorization: Bearer " + key + "\n";
        string b;
        if (p == "doubao") {
            GUID guid{};
            CoCreateGuid(&guid);
            wchar_t uuid[40]{};
            StringFromGUID2(guid, uuid, 40);
            h = "X-Api-Key: " + key +
                "\nX-Api-Resource-Id: volc.bigasr.auc_turbo\nX-Api-Request-Id: " + utf(uuid).substr(1, 36) +
                "\nX-Api-Sequence: -1\nContent-Type: application/json";
            b = Json{{"user", {{"uid", "voco"}}},
                     {"audio", {{"data", asBase64(data)}}},
                     {"request", {{"model_name", m}, {"enable_itn", true}, {"enable_punc", true}}}}
                    .dump();
        } else if (p == "qwen-asr") {
            Json part = {{"type", "input_audio"},
                         {"input_audio", {{"data", "data:audio/wav;base64," + asBase64(data)}}}};
            Json message = {{"role", "user"}, {"content", Json::array({part})}};
            h += "Content-Type: application/json";
            b = Json{{"model", m}, {"messages", Json::array({message})}, {"stream", false}}.dump();
        } else {
            string boundary = "VocoAudioForm9457";
            h += "Content-Type: multipart/form-data; boundary=" + boundary;
            if (p != "deepseek")
                b = "--" + boundary + "\r\nContent-Disposition: form-data; name=\"model\"\r\n\r\n" + m +
                    "\r\n";
            b += "--" + boundary +
                 "\r\nContent-Disposition: form-data; name=\"file\"; filename=\"voice.wav\"\r\nContent-Type: "
                 "audio/wav\r\n\r\n" +
                 data + "\r\n--" + boundary + "--\r\n";
        }
        auto text = reply(request("POST", u, h, b, 60, proxy), p);
        emit(CLOUD, text, text.empty() ? "云端未返回文字，请检查服务设置" : "", id);
    });
}
