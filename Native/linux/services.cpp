// [INPUT]: Blood 授权的文本服务、朗读、模型选择及更新设置。
// [OUTPUT]: 按任务号异步返回结果。密钥只用于对应请求，不写入配置或日志。
// [POS]: 本机听写不经过 HTTP。更新只委托随包签名验证器。
// [PROTOCOL]: Update this header on change, then check AGENTS.md
#include "runtime.hpp"
#include <curl/curl.h>
namespace {
GSubprocess *speaker=nullptr;
bool autoUpdate=true;
string updatePath() {return configDir()+"/updates.json";}
struct Reply {long code=0;string body;};
size_t append(char *ptr,size_t size,size_t n,void *opaque) {
    auto &s=*static_cast<string*>(opaque);
    if(s.size()+size*n>1048576) return 0;
    s.append(ptr,size*n);return size*n;
}
Reply request(const string &url,const string &headers,const string &body,int timeout,const string &px,const string &wave="") {
    Reply r;
    if(url.rfind("https://",0) && url.rfind("http://127.0.0.1:",0) && url.rfind("http://localhost:",0)) return r;
    auto *c=curl_easy_init();
    if(!c) return r;
    curl_slist *list=nullptr;
    std::istringstream input(headers);
    for(string line;std::getline(input,line);) if(!line.empty()) list=curl_slist_append(list,line.c_str());
    curl_easy_setopt(c,CURLOPT_URL,url.c_str());
    curl_easy_setopt(c,CURLOPT_HTTPHEADER,list);
    curl_easy_setopt(c,CURLOPT_NOSIGNAL,1L);
    curl_easy_setopt(c,CURLOPT_TIMEOUT,long(std::clamp(timeout,2,180)));
    curl_easy_setopt(c,CURLOPT_CONNECTTIMEOUT,10L);
    curl_easy_setopt(c,CURLOPT_WRITEFUNCTION,append);
    curl_easy_setopt(c,CURLOPT_WRITEDATA,&r.body);
    if(!px.empty()) curl_easy_setopt(c,CURLOPT_PROXY,px.c_str());
    curl_mime *form=nullptr;
    if(!wave.empty()) {
        form=curl_mime_init(c);
        auto *file=curl_mime_addpart(form);
        curl_mime_name(file,"file");curl_mime_filename(file,"audio.wav");curl_mime_type(file,"audio/wav");
        curl_mime_data(file,wave.data(),wave.size());
        auto *model=curl_mime_addpart(form);
        curl_mime_name(model,"model");curl_mime_data(model,body.data(),body.size());
        curl_easy_setopt(c,CURLOPT_MIMEPOST,form);
    } else if(!body.empty()) curl_easy_setopt(c,CURLOPT_POSTFIELDS,body.c_str());
    auto status=curl_easy_perform(c);
    if(status==CURLE_OK) curl_easy_getinfo(c,CURLINFO_RESPONSE_CODE,&r.code);
    else r.code=status==CURLE_OPERATION_TIMEDOUT?-1:0;
    if(r.body.size()>524288 || !g_utf8_validate(r.body.c_str(),r.body.size(),nullptr)) r.code=-2;
    if(r.code<=0) r.body.clear();
    curl_mime_free(form);curl_slist_free_all(list);curl_easy_cleanup(c);
    return r;
}
string waveBytes(const Audio &pcm) {
    string data="RIFF";
    auto put=[&](uint32_t v,int n){for(int i=0;i<n;i++) data+=char(v>>(i*8));};
    put(pcm.size()*2+36,4);data+="WAVEfmt ";put(16,4);put(1,2);put(1,2);
    put(rate,4);put(2*rate,4);put(2,2);put(16,2);data+="data";put(pcm.size()*2,4);
    for(float v:pcm) put(static_cast<int16_t>(v*32768),2);
    return data;
}
string textOf(const Reply &r) {
    if(r.code<200 || r.code>=300) return "";
    try {
        auto j=Json::parse(r.body);
        if(j.contains("text")) return j.at("text").get<string>();
        if(j.contains("content")) return j.at("content").at(0).at("text").get<string>();
        if(j.contains("candidates")) return j.at("candidates").at(0).at("content").at("parts").at(0).at("text").get<string>();
        return j.at("choices").at(0).at("message").at("content").get<string>();
    } catch(const Json::exception&) {return "";}
}
}
void desktop::updateCheck(bool manual) {
    if(!manual) {
        autoUpdate=readJson(updatePath()).value("auto",true);
        g_timeout_add_seconds(21600,+[](gpointer)->gboolean{
            if(autoUpdate) updateCheck(true);
            return G_SOURCE_CONTINUE;
        },nullptr);
        if(!autoUpdate) {send(VOCO_EV_UPDATER,"已关闭自动检查");return;}
    }
    int state=autoUpdate?16:0;
    send(VOCO_EV_UPDATER,"正在检查更新…","",state|1);
    schedule([state] {
        auto path=base()+"/voco";
        auto message=command({path.c_str(),"--check-update"});
        if(!message.empty() && message.back()=='\n') message.pop_back();
        return Event{VOCO_EV_UPDATER,message.empty()?"检查失败，继续使用当前版本":message,"",state};
    });
}
void voco_update_action(int action) {
    if(action==1) {
        autoUpdate=!autoUpdate;
        if(!save(updatePath(),Json{{"auto",autoUpdate}}.dump())) autoUpdate=!autoUpdate;
        send(VOCO_EV_UPDATER,autoUpdate?"已开启自动更新":"已关闭自动更新","",autoUpdate?16:0);
    } else updateCheck(true);
}
void voco_ui_http_async(int ticket,const char *url,const char *headers,const char *body,int timeout) {
    schedule([ticket,u=str(url),h=str(headers),b=str(body),timeout,px=proxy] {
        auto r=request(u,h,b,timeout,px);
        return Event{VOCO_EV_UI_HTTP,r.body,std::to_string(r.code),ticket};
    });
}
void voco_ai_http_async(int sid,const char *url,const char *headers,const char *body,const char*,const char *fallback,int timeout) {
    schedule([sid,u=str(url),h=str(headers),b=str(body),timeout,px=proxy,f=str(fallback)] {
        auto text=textOf(request(u,h,b,timeout,px));
        return Event{101,text.empty()?f:text,text.empty()?"文本服务没有返回结果":"",sid};
    });
}
void voco_ai_cli_async(int sid,const char *exe,const char *args,const char *fallback,int timeout,int probe) {
    schedule([sid,path=str(exe),data=str(args),f=str(fallback),timeout,probe]{
        auto values=Json::parse(data,nullptr,false);
        string duration=std::to_string(std::clamp(timeout,2,120));
        std::vector<const char*> argv={"/usr/bin/timeout",duration.c_str(),path.c_str()};
        string result;
        if(values.is_array() && fs::path(path).is_absolute()) {
            for(auto &value:values) if(value.is_string()) argv.push_back(value.get_ref<const string&>().c_str());
            result=command(argv);
        }
        if(result.size()>524288) result.clear();
        return Event{probe?VOCO_EV_CLI_PROBE:101,result.empty()?f:result,result.empty()?"请检查工具路径和授权":"",sid};
    });
}
void voco_cloud_asr_async(int sid,const char *url,const char *protocol,const char *key,const char *model) {
    if(str(protocol)!="openai") {voco_complete_cloud_asr(sid,"","Linux 暂只支持 OpenAI 兼容转写");return;}
    schedule([sid,u=str(url),k=str(key),m=str(model),px=proxy,a=previous]{
        auto text=textOf(request(u,"Authorization: Bearer "+k,m,90,px,waveBytes(a)));
        return Event{102,text,text.empty()?"云端识别失败":"",sid};
    });
}
void voco_preview_http(int,const char*,const char*,const char*) { /* Linux 录音预览只在本机执行。 */ }
int voco_session_model(int id,int translate,char *out,int cap) {
    if(id!=session) return 0;
    if(writing.contains("rules") && writing["rules"].is_array())
        for(auto &rule:writing["rules"]) if(rule.value("app","")==currentApp && rule.contains(translate?"translation":"asr"))
            return writeText(out,cap,rule[translate?"translation":"asr"].dump());
    return writeText(out,cap,"{}");
}
int voco_sensevoice_ready() {return fs::exists(base()+"/model.int8.onnx");}
int voco_file_magic_ok(const char *path,const char*) {return fs::is_regular_file(str(path)) && str(path)==base()+"/model.int8.onnx";}
void voco_local_asr_transcribe_async(int sid,const char*,const char*,const char*,const char*,const char*,const char*) {
    if(sid!=session) return;
    schedule([sid,pcm=previous] {
        auto result=decode(pcm);
        return Event{102,result.text,result.error,sid};
    });
}
int voco_scan_asr_files(const char*,char *out,int cap) {return writeText(out,cap,"[]");}
int voco_asr_download_start(const char*) {toast("Linux 随包提供 SenseVoice Small");return 0;}
void voco_asr_download_cancel(const char*) { /* 随包提供本机模型。 */ }
int voco_test_asr(int ticket,const char*,const char*) {
    send(VOCO_EV_ASR_TEST,"","Linux 本机模型可用 voco --transcribe 测试。",ticket);return 1;
}
int voco_term_answer(int,int) {return 0;}
void voco_tts_stop() {
    if(speaker) {g_subprocess_force_exit(speaker);g_clear_object(&speaker);}
}
int voco_tts_is_speaking() {return speaker!=nullptr;}
void voco_tts_start(int,const char *fallback,const char *options,const char *,int preview) {
    voco_tts_stop();
    auto args=Json::parse(str(options),nullptr,false);
    if(!args.is_object() || args.value("engine","")!="windows") {
        send(VOCO_EV_TTS_DONE,"Linux 请使用本机朗读。");return;
    }
    string text=str(fallback);
    if(display && !preview) {
        auto *selected=gtk_clipboard_wait_for_text(gtk_clipboard_get(GDK_SELECTION_PRIMARY));
        if(selected && *selected) text=selected;
        g_free(selected);
    }
    if(text.empty()) {send(VOCO_EV_TTS_DONE,"请先选择文字。");return;}
    string speed=std::to_string(int(165*args.value("rate",1.0)));
    speaker=g_subprocess_new(G_SUBPROCESS_FLAGS_STDIN_PIPE,nullptr,"/usr/bin/espeak-ng",
        "-v",g_str_is_ascii(text.c_str())?"en":"cmn","-s",speed.c_str(),"--stdin",nullptr);
    if(!speaker) {send(VOCO_EV_TTS_DONE,"请安装 espeak-ng");return;}
    g_subprocess_communicate_utf8_async(speaker,text.c_str(),nullptr,+[](GObject *obj,GAsyncResult *res,gpointer){
        auto *p=G_SUBPROCESS(obj);
        bool ok=g_subprocess_communicate_utf8_finish(p,res,nullptr,nullptr,nullptr);
        if(p==speaker) {
            send(VOCO_EV_TTS_DONE,ok && g_subprocess_get_successful(p)?"":"本机朗读失败");
            g_clear_object(&speaker);
        }
    },nullptr);
}
void voco_tts_hotkey(const char *key) {
    if(display && str(key)=="Alt + R") XGrabKey(display,XKeysymToKeycode(display,XK_r),Mod1Mask,DefaultRootWindow(display),False,GrabModeAsync,GrabModeAsync);
}
int voco_record_read_key(int) {return 0;}
