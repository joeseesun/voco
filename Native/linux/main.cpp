// [INPUT]: Blood 事件循环、X11 桌面、会话总线、PulseAudio 和系统麦克风。
// [OUTPUT]: 浮窗展示预览。按会话把原文与终稿送到共享最近输入和收纳篮。
// [POS]: Blood 拥有主窗口。GTK 仅在同一线程处理浮窗和平台交互。
// [PROTOCOL]: Update this header on change, then check AGENTS.md
#include "runtime.hpp"
#include <X11/Xatom.h>
#include <unistd.h>
namespace desktop {
static GApplication *app=nullptr;
static GtkWidget *hud,*caption,*heading,*copyButton;
static GSubprocess *capture=nullptr;
static Audio audio;
static int16_t samples[1600];
static std::future<Result> task;
static bool preview=false,recording=false,finishing=false,discard=false,pending=false;
static size_t nextPreview=0;
static Window target=None;
static int level=0,epoch=0;
static std::vector<GtkWidget*> marks;
static string output;
static void toggle(bool,bool);
static void stop(bool);
static void clearMarks() {
    for (auto *w:marks) gtk_widget_destroy(w);
    marks.clear();
}
static void position(GtkWidget *widget,GtkAllocation *size,gpointer) {
    auto *d=gdk_display_get_default();
    auto *m=gdk_display_get_primary_monitor(d);
    GdkRectangle area;
    gdk_monitor_get_workarea(m?m:gdk_display_get_monitor(d,0),&area);
    gtk_window_move(GTK_WINDOW(widget),area.x+(area.width-size->width)/2,area.y+area.height-size->height-72);
}
static void createHud() {
    auto *css=gtk_css_provider_new();
    gtk_css_provider_load_from_data(css,
        "#voco { background:#fff; color:#191919; border:1px solid #222; border-radius:14px; padding:13px 18px; }"
        "#voco.dark {background:#191919; color:#f6f6f6; border-color:#aaa;}"
        "#voco label {font-size:15px; color:inherit;} #voco #caption {font-size:17px;}"
        "#voco button {background:none; border:1px solid #aaa; color:inherit; padding:3px 12px; border-radius:8px; box-shadow:none; text-shadow:none;}"
        "#voco #title {font-weight:600;font-size:13px;} #voco button:hover {background:rgba(128,128,128,.18);}",-1,nullptr);
    gtk_style_context_add_provider_for_screen(gdk_screen_get_default(),GTK_STYLE_PROVIDER(css),GTK_STYLE_PROVIDER_PRIORITY_APPLICATION);
    g_object_unref(css);
    hud=gtk_window_new(display?GTK_WINDOW_POPUP:GTK_WINDOW_TOPLEVEL);
    gtk_window_set_decorated(GTK_WINDOW(hud),false);
    gtk_window_set_keep_above(GTK_WINDOW(hud),true);
    gtk_window_set_accept_focus(GTK_WINDOW(hud),false);
    gtk_window_set_title(GTK_WINDOW(hud),"Voco · 听写");
    gtk_widget_set_name(hud,"voco");
    auto *box=gtk_box_new(GTK_ORIENTATION_VERTICAL,8);
    auto *bar=gtk_box_new(GTK_ORIENTATION_HORIZONTAL,10);
    gtk_container_add(GTK_CONTAINER(hud),box);
    gtk_box_pack_start(GTK_BOX(box),bar,false,false,0);
    heading=gtk_label_new("");
    gtk_widget_set_name(heading,"title");
    gtk_label_set_xalign(GTK_LABEL(heading),0);
    gtk_box_pack_start(GTK_BOX(bar),heading,true,true,0);
    copyButton=gtk_button_new_with_label("复制");
    gtk_widget_set_no_show_all(copyButton,true);
    g_signal_connect(copyButton,"clicked",G_CALLBACK(+[](GtkButton*,gpointer){copy(output);gtk_widget_hide(hud);}),nullptr);
    gtk_box_pack_start(GTK_BOX(bar),copyButton,false,false,0);
    auto *close=gtk_button_new_with_label("×");
    g_signal_connect(close,"clicked",G_CALLBACK(+[](GtkButton*,gpointer){stop(true);gtk_widget_hide(hud);}),nullptr);
    gtk_box_pack_start(GTK_BOX(bar),close,false,false,0);
    caption=gtk_label_new("");
    gtk_widget_set_name(caption,"caption");
    gtk_label_set_xalign(GTK_LABEL(caption),0);
    gtk_label_set_line_wrap(GTK_LABEL(caption),true);
    gtk_label_set_line_wrap_mode(GTK_LABEL(caption),PANGO_WRAP_WORD_CHAR);
    gtk_label_set_max_width_chars(GTK_LABEL(caption),36);
    gtk_label_set_ellipsize(GTK_LABEL(caption),PANGO_ELLIPSIZE_START);
    gtk_label_set_lines(GTK_LABEL(caption),8);
    gtk_widget_set_size_request(caption,374,-1);
    gtk_box_pack_start(GTK_BOX(box),caption,false,false,0);
    g_signal_connect(hud,"size-allocate",G_CALLBACK(position),nullptr);
    g_signal_connect(hud,"delete-event",G_CALLBACK(gtk_widget_hide_on_delete),nullptr);
}
static void label(GtkWidget *w,const string &s) {gtk_label_set_text(GTK_LABEL(w),s.c_str());}
static void showHud(const string &title,const string &text,bool ready=false) {
    ++epoch;
    label(heading,title);
    label(caption,text);
    gtk_widget_set_visible(copyButton,ready);
    gtk_widget_show_all(hud);
}
void toast(const string &message) {
    if (!hud || recording || finishing || message.empty()) return;
    showHud("Voco",message);
    g_timeout_add(2600,+[](gpointer p)->gboolean{
        if(epoch==GPOINTER_TO_INT(p)) gtk_widget_hide(hud);
        return G_SOURCE_REMOVE;
    },GINT_TO_POINTER(epoch));
}
static void mark(const string &text) {
    if (!display) { showHud("语音标注",text,true);return; }
    if (marks.size()>=32) clearMarks();
    auto *w=gtk_window_new(GTK_WINDOW_POPUP);
    gtk_widget_set_name(w,"voco");
    auto *btn=gtk_button_new_with_label(text.c_str());
    auto *l=GTK_LABEL(gtk_bin_get_child(GTK_BIN(btn)));
    gtk_label_set_line_wrap(l,true);
    gtk_label_set_max_width_chars(l,28);
    gtk_container_add(GTK_CONTAINER(w),btn);
    g_signal_connect(btn,"clicked",G_CALLBACK(+[](GtkButton *b,gpointer){copy(gtk_button_get_label(b));}),nullptr);
    auto *d=gdk_display_get_default();
    auto *mouse=gdk_seat_get_pointer(gdk_display_get_default_seat(d));
    int x,y;
    gdk_device_get_position(mouse,nullptr,&x,&y);
    gtk_window_move(GTK_WINDOW(w),x+6,y+6);
    gtk_widget_show_all(w);
    marks.push_back(w);
}
static Window focus() {
    if (!display) return None;
    Window id=None;
    int revert=0;
    XGetInputFocus(display,&id,&revert);
    if (!id || id==PointerRoot || id==DefaultRootWindow(display)) return None;
    return id;
}
static string application(Window id) {
    if (!id || !display) return "";
    XClassHint hint{};
    gdk_x11_display_error_trap_push(gdk_display_get_default());
    string name;
    if(XGetClassHint(display,id,&hint)) {
        name=str(hint.res_class);
        if (hint.res_class) XFree(hint.res_class);
        if (hint.res_name) XFree(hint.res_name);
    }
    gdk_x11_display_error_trap_pop_ignored(gdk_display_get_default());
    return name;
}
bool paste(const string &text) {
    if (!target || !pasteEnabled || focus()!=target) return false;
    Window root,child;
    int rx,ry,x,y;
    unsigned int state;
    if (!XQueryPointer(display,DefaultRootWindow(display),&root,&child,&rx,&ry,&x,&y,&state) ||
        state&(ShiftMask|ControlMask|Mod1Mask|Mod4Mask)) return false;
    int e,b,major,minor;
    if (!XTestQueryExtension(display,&e,&b,&major,&minor)) return false;
    auto ctrl=XKeysymToKeycode(display,XK_Control_L),v=XKeysymToKeycode(display,XK_v);
    if (!ctrl || !v) return false;
    copy(text);
    if (focus()!=target) return false;
    XTestFakeKeyEvent(display,ctrl,True,0);
    XTestFakeKeyEvent(display,v,True,0);
    XTestFakeKeyEvent(display,v,False,0);
    XTestFakeKeyEvent(display,ctrl,False,0);
    XFlush(display);
    return true;
}

static void reset() {
    audio.clear();
    target=None;
    finishing=recording=discard=pending=marking=false;
    level=0;
    gtk_widget_hide(hud);
}
void deliver(int id,const string &text) {
    if (!finishing || id!=session || discard) return;
    if(text.empty()) {reset();toast("没有识别到语音，请重试。");return;}
    bool pin=marking;
    bool sent=!pin && !collect && paste(text);
    reset();
    output=lastText=text;
    send(VOCO_EV_TRANSCRIPT,text,rawText,(backend==4?1:2)<<16);
    if(pin) mark(text);
    else if(collect) {send(VOCO_EV_SHELF_ADD,text);toast("已放入收纳篮");}
    else if(!sent) showHud("听写完成",text,true);
}
static void startDecode(bool draft) {
    preview=draft;
    pending=false;
    if (!draft) previous=audio;
    task=std::async(std::launch::async,decode,draft?Audio(audio):std::move(audio));
}
static void stop(bool abort) {
    if (!recording && !finishing) return;
    discard=abort;
    recording=false;
    finishing=true;
    if (capture && !discard) g_subprocess_send_signal(capture,SIGTERM);
    else if (capture) g_subprocess_force_exit(capture);
    if (abort) gtk_widget_hide(hud);
    else label(heading,"正在转写…");
    voco_preview_sound(abort?2:1);
}
static void tick() {
    if (task.valid() && task.wait_for(0ms)==std::future_status::ready) {
        auto result=task.get();
        if (!discard && !result.text.empty()) {
            auto edited=finish(result.text,dictionary,false);
            string text=edited.text.empty()?result.text:edited.text;
            if(preview && recording && live) label(caption,text);
            if(!preview) {
                rawText=result.text;
                send(VOCO_EV_PREPARE,text,currentApp,session);
            }
        } else if (!discard && !preview) {reset();toast(result.error);}
    }
    if (finishing && !capture && !task.valid()) {
        if (discard) reset();
        else if (pending) {
            if (backend==2) {
                previous=std::move(audio);pending=false;
                send(VOCO_EV_CLOUD_ASR_REQ,"","",session);
            } else startDecode(false);
        }
    }
    if (recording && live && !task.valid() && audio.size()>=nextPreview && audio.size()<=rate*27) {
        nextPreview=audio.size()+rate*2;
        startDecode(true);
    }
}
static void receive(GObject *stream,GAsyncResult *res,gpointer) {
    GError *error=nullptr;
    gsize n=0;
    g_input_stream_read_all_finish(G_INPUT_STREAM(stream),res,&n,&error);
    if (!n || error || discard) {
        bool failed=recording || error;
        g_clear_error(&error);
        g_clear_object(&capture);
        if (failed) {
            stop(true);
            if (!task.valid()) {reset();toast("录音失败，请检查系统麦克风。");}
        } else pending=!discard;
        return;
    }
    double peak=0;
    for (size_t i=0;i<n/2 && audio.size()<limit;++i) {
        float sample=samples[i]/32768.0f;
        audio.push_back(sample);
        peak=std::max(peak,std::abs(double(sample)));
    }
    level=std::min(100,int(peak*400));
    if(recording) {
        string title=marking?"语音标注":"正在听写";
        title+="   ·   "+std::to_string(audio.size()/rate)+" 秒     ";
        for(int i=0;i<6;i++) title+=(i*16<level?"▮":"▯");
        label(heading,title);
        if(audio.size()>rate*27) label(caption,"长录音仍在继续，结束后显示完整内容。");
        if(audio.size()>=limit) stop(false);
    }
    g_input_stream_read_all_async(G_INPUT_STREAM(stream),samples,sizeof(samples),G_PRIORITY_DEFAULT,nullptr,receive,nullptr);
}
static void toggle(bool external,bool annotate) {
    if(recording) {stop(false);return;}
    if(finishing || !enabled) return;
    ++session;
    marking=annotate;
    target=external?focus():None;
    currentApp=application(target);
    if(currentApp=="Voco" || currentApp=="voco-ui" || currentApp=="voco") target=None;
    auto *builder=g_subprocess_launcher_new(GSubprocessFlags(G_SUBPROCESS_FLAGS_STDOUT_PIPE|G_SUBPROCESS_FLAGS_STDERR_SILENCE));
    if(!inputDevice.empty()) g_subprocess_launcher_setenv(builder,"PULSE_SOURCE",inputDevice.c_str(),true);
    capture=g_subprocess_launcher_spawn(builder,nullptr,"/usr/bin/parec","--raw","--format=s16le","--rate=16000","--channels=1","--latency-msec=60","--client-name=Voco",nullptr);
    g_object_unref(builder);
    if (!capture) {reset();toast("请安装 pulseaudio-utils。");return;}
    audio.clear();
    rawText.clear();
    recording=true;
    nextPreview=rate;
    voco_tts_stop();
    voco_preview_sound(0);
    showHud(marking?"语音标注":"正在听写",marking?"再按一次定位":"再按一次结束听写");
    auto *pipe=g_subprocess_get_stdout_pipe(capture);
    g_input_stream_read_all_async(pipe,samples,sizeof(samples),G_PRIORITY_DEFAULT,nullptr,receive,nullptr);
}
static GdkFilterReturn keyEvent(GdkXEvent *event,GdkEvent *,gpointer) {
    auto *x=static_cast<XEvent *>(event);
    if (x->type!=KeyPress) return GDK_FILTER_CONTINUE;
    auto symbol=XLookupKeysym(&x->xkey,0);
    if (symbol==XK_Escape && (recording || finishing)) {stop(true);return GDK_FILTER_REMOVE;}
    auto state=x->xkey.state&~(LockMask|Mod2Mask);
    if (state==(ControlMask|Mod1Mask) && (symbol==XK_space || symbol==XK_m)) {
        static Time last=0;
        if (!last || x->xkey.time-last>350) toggle(true,symbol==XK_m);
        last=x->xkey.time;
        return GDK_FILTER_REMOVE;
    }
    if (state==Mod1Mask && symbol==XK_r) send(VOCO_EV_SPEAK_LAST);
    if (state==Mod1Mask && symbol==XK_b) voco_shelf_open();
    return GDK_FILTER_CONTINUE;
}
static bool grab(KeySym code,int mods,bool on=true) {
    if(!display) return false;
    auto *d=gdk_display_get_default();
    auto root=DefaultRootWindow(display);
    auto key=XKeysymToKeycode(display,code);
    if (!key) return false;
    gdk_x11_display_error_trap_push(d);
    for(int lock:{0,LockMask,Mod2Mask,LockMask|Mod2Mask}) {
        if(on) XGrabKey(display,key,mods|lock,root,False,GrabModeAsync,GrabModeAsync);
        else XUngrabKey(display,key,mods|lock,root);
    }
    if(!gdk_x11_display_error_trap_pop(d)) return true;
    if(on) grab(code,mods,false);
    return false;
}
void shortcuts() {
    if(!display) return;
    granted=grab(XK_space,ControlMask|Mod1Mask,enabled);
    grab(XK_m,ControlMask|Mod1Mask,enabled);
}
static int remote(GApplication*,GApplicationCommandLine *cmd,gpointer) {
    int n;
    auto args=g_application_command_line_get_arguments(cmd,&n);
    string option=n>=2?args[1]:"";
    g_strfreev(args);
    if (option=="--status") g_application_command_line_print(cmd,"%s\n",recording?"recording":finishing?"processing":"idle");
    else if(option=="--toggle" || option=="--annotate") toggle(true,option=="--annotate");
    else if(option=="--cancel") stop(true);
    else if(option=="--quit") {
        if(recording || finishing) return 1;
        stopping=true;
    } else if(option!="--background") voco_show_main_window();
    return 0;
}
}
extern "C" void voco_linux_capture(int action) {
    if(action==3) clearMarks();
    else if(action==2) stop(true);
    else toggle(false,action==1);
}
void voco_init_runtime(uint64_t) {
    gtk_init(nullptr,nullptr);
    app=g_application_new("ai.qiaomu.voco",G_APPLICATION_HANDLES_COMMAND_LINE);
    g_signal_connect(app,"command-line",G_CALLBACK(remote),nullptr);
    if(!g_application_register(app,nullptr,nullptr) || g_application_get_is_remote(app)) {stopping=true;return;}
    auto *d=gdk_display_get_default();
    if(GDK_IS_X11_DISPLAY(d) && !g_getenv("WAYLAND_DISPLAY")) {
        display=GDK_DISPLAY_XDISPLAY(d);
        gdk_window_add_filter(nullptr,keyEvent,nullptr);
    }
    createHud();
    updateCheck(false);
}
void voco_shutdown_runtime() {
    if(capture) g_subprocess_force_exit(capture);
    if(task.valid()) task.wait();
    voco_tts_stop();
    clearMarks();
    if(hud) gtk_widget_destroy(hud);
    g_clear_object(&app);
}
void voco_request_quit() {stopping=true;}
int voco_should_quit() {
    for(int i=0;i<64 && g_main_context_iteration(nullptr,false);i++) {}
    static bool first=true,esc=false;
    if(first) {
        first=false;
        string action=str(g_getenv("VOCO_ACTION"));
        if(action=="--toggle" || action=="--annotate") toggle(true,action=="--annotate");
    }
    if(esc!=recording) {esc=recording;grab(XK_Escape,0,esc);}
    drain();tick();
    return stopping;
}
int voco_get_status_code() {
    return 1|(granted?2:0)|(voco_sensevoice_ready()?4:0)|(recording?8:0)|(finishing?32:0)|
        (level<<8)|(marking?65536:0)|131072|(events.empty()?0:262144);
}
int voco_poll_event(char *a,int na,char *b,int nb,int *id) {
    while(!events.empty() && (events.front().kind==101 || events.front().kind==102)) {
        auto e=std::move(events.front());events.pop_front();
        if(e.kind==101) voco_complete_ai_for_session(e.id,e.a.c_str(),e.b.c_str());
        else voco_complete_cloud_asr(e.id,e.a.c_str(),e.b.c_str());
    }
    if(events.empty()) return 0;
    auto &e=events.front();
    if(int(e.a.size())>=na || int(e.b.size())>=nb) return -int(std::max(e.a.size(),e.b.size())+1);
    writeText(a,na,e.a);writeText(b,nb,e.b);*id=e.id;
    int kind=e.kind;
    events.pop_front();return kind;
}
void voco_hud_toast(const char *text) {toast(str(text));}
void voco_set_window_theme(int value) {
    dark=value;
    if(!hud) return;
    auto *ctx=gtk_widget_get_style_context(hud);
    if(dark) gtk_style_context_add_class(ctx,"dark");
    else gtk_style_context_remove_class(ctx,"dark");
}
int voco_accept_draft(int sid,const char *value,int flags) {
    if(sid!=session || !finishing) return 0;
    if(flags&VOCO_DRAFT_PROOFREAD) return 1;
    deliver(sid,str(value));return 0;
}
void voco_complete_ai_for_session(int sid,const char *text,const char *error) {
    deliver(sid,str(text).empty()?rawText:str(text));
    if(!str(error).empty()) g_warning("Voco: AI request failed");
}
void voco_complete_ai(const char *text,const char *error) {voco_complete_ai_for_session(session,text,error);}
void voco_complete_cloud_asr(int sid,const char *text,const char *error) {
    if(sid!=session || !finishing) return;
    if(str(text).empty()) {reset();toast(str(error));return;}
    rawText=text;send(VOCO_EV_PREPARE,text,currentApp,sid);
}
void voco_retry_last_audio() {
    if(recording || finishing || previous.empty()) return;
    target=None;
    finishing=pending=true;
    ++session;audio=previous;
}
void voco_clear_audio() {previous.clear();rawText.clear();lastText.clear();}
int voco_has_last_wav() {return !previous.empty();}
int voco_frontmost_bundle_id(char *out,int cap) {return writeText(out,cap,application(focus()));}
int voco_has_ax_permission() {return granted;}
int voco_has_mic_permission() {return !access("/usr/bin/parec",X_OK);}
void voco_request_ax_permission() {toast("请在系统设置中绑定 voco --toggle。");}
void voco_request_mic_permission() {launch({"pavucontrol"});}
void voco_sync_input(const char *uid,const char *,int mode) {inputDevice=str(uid);live=mode!=0;}
void voco_sync_config(int on,const char*,int mode,int basket,int,int,int,int,int,int,int,int,int,int,
                      int cues,int tone,int gain,int,int engine,int scrub,int,const char *rules,const char *proxyUrl) {
    enabled=on;pasteEnabled=mode;collect=basket;sound=cues;style=tone;volume=gain;
    if(!recording && !finishing) backend=engine;
    tidy=scrub;proxy=str(proxyUrl);
    dictionary="";
    auto terms=Json::parse(str(rules),nullptr,false);
    if(terms.is_object() && terms.contains("entries")) for(auto &t:terms["entries"])
        if(!t.value("judge",false)) dictionary+=t.value("wrong","")+"→"+t.value("right","")+"\n";
    settings=readJson(configDir()+"/config.json");
    shortcuts();
}
void voco_writing_sync(const char *data) {
    auto parsed=Json::parse(str(data),nullptr,false);
    if(parsed.is_object()) writing=std::move(parsed);
}
