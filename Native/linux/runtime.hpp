// [INPUT]: Blood 桌面桥、系统会话总线和 SenseVoice 运行时。
// [OUTPUT]: 连接设置窗口显示请求与宿主。单个主循环依次提交录音、状态和服务结果。
// [POS]: GTK 仅绘制浮窗与系统文件面板，主窗口完全交给 Blood。
// [PROTOCOL]: Update this header on change, then check AGENTS.md
#pragma once
#include "audio.hpp"
#include "../voco_bridge.h"
#include <nlohmann/json.hpp>
#include <fstream>
#include <sstream>
#include <deque>
#include <csignal>
#include <functional>
#include <gtk/gtk.h>
#include <gdk/gdkx.h>
#include <X11/extensions/XTest.h>
namespace desktop {
void revealSettings();
std::string desktopApp(const std::string &name);
using namespace voice;
using Json=nlohmann::json;
using namespace std::chrono_literals;
namespace fs=std::filesystem;
struct Event {
    int kind;
    string a="",b="";
    int id=0;
};
inline std::deque<Event> events;
inline std::vector<std::future<Event>> jobs;
inline void send(int kind,string a="",string b="",int id=0) {
    events.push_back({kind,std::move(a),std::move(b),id});
}
inline void schedule(std::function<Event()> job) {
    jobs.push_back(std::async(std::launch::async,std::move(job)));
}
inline void drain() {
    for(auto j=jobs.begin();j!=jobs.end();) {
        if(j->wait_for(0s)!=std::future_status::ready) {++j;continue;}
        auto e=j->get();
        if(e.kind) events.push_back(std::move(e));
        j=jobs.erase(j);
    }
}
inline string str(const char *s) {return s?s:"";}
inline int writeText(char *dst,int cap,const string &value) {
    if (!dst || cap<1) return 0;
    dst[0]=0;
    if (value.size()>=size_t(cap)) return 0;
    memcpy(dst,value.c_str(),value.size()+1);
    return int(value.size());
}
inline string configDir() {return string(g_get_user_config_dir())+"/Voco";}
inline Json readJson(const string &file) {
    std::ifstream f(file);
    auto j=Json::parse(f,nullptr,false);
    return j.is_object()?j:Json::object();
}
inline bool save(const string &path,const string &bytes) {
    return !g_mkdir_with_parents(fs::path(path).parent_path().c_str(),0700) &&
        g_file_set_contents_full(path.c_str(),bytes.data(),bytes.size(),G_FILE_SET_CONTENTS_CONSISTENT,0600,nullptr);
}
inline string command(std::vector<const char*> args) {
    args.push_back(nullptr);
    auto *p=g_subprocess_newv(args.data(),GSubprocessFlags(G_SUBPROCESS_FLAGS_STDOUT_PIPE|G_SUBPROCESS_FLAGS_STDERR_SILENCE),nullptr);
    if (!p) return "";
    char *out=nullptr;
    bool ok=g_subprocess_communicate_utf8(p,nullptr,nullptr,&out,nullptr,nullptr) && g_subprocess_get_successful(p);
    string result=ok?str(out):"";
    g_free(out);g_object_unref(p);
    return result;
}
inline void launch(std::vector<const char*> args) {
    args.push_back(nullptr);
    auto *p=g_subprocess_newv(args.data(),G_SUBPROCESS_FLAGS_NONE,nullptr);
    if (p) g_object_unref(p);
}
inline Display *display=nullptr;
inline bool enabled=true,pasteEnabled=true,collect=false,live=true,tidy=false,stopping=false;
inline bool sound=true,marking=false,granted=false,dark=false;
inline int style=0,volume=1,backend=0,session=0;
inline string dictionary,inputDevice,rawText,currentApp,recovery,lastText,proxy;
inline Json settings,writing;
inline Audio previous;
inline void copy(const string &text) {
    auto *board=gtk_clipboard_get(GDK_SELECTION_CLIPBOARD);
    gtk_clipboard_set_text(board,text.c_str(),-1);
    gtk_clipboard_set_can_store(board,nullptr,0);
}
void toast(const string&);
void deliver(int,const string&);
void readAloud(int,const string&,const string&);
void updateCheck(bool);
void shortcuts();
}
using namespace desktop;
