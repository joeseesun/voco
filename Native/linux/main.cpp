// [INPUT]: Blood 事件循环、X11 桌面、会话总线、PulseAudio 和系统麦克风。
// [OUTPUT]: 后台启动时唤醒 Blood 处理桌面和本机请求。识别 X11 终端，按单行粘贴。同步语境词典、按应用规则和翻译快捷键。录入并绑定朗读与收纳键。浮窗绘制音量。最多显示八行并保留回看位置。待复制结果优先于提示。按会话把原文与终稿送到共享最近输入和收纳篮。
// [POS]: Blood 拥有主窗口。GTK 仅在同一线程处理浮窗和平台交互。
// [PROTOCOL]: Update this header on change, then check AGENTS.md
#include "runtime.hpp"
#include <X11/Xatom.h>
#include <unistd.h>
#include <cmath>
#include <thread>
#include <atomic>
namespace desktop {
static GApplication *app=nullptr;
static GtkWidget *hud,*caption,*heading,*copyButton,*meter;
static GtkWidget *previewPane;
static bool followTail=true;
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
    // X11 无合成器时也裁去弹窗四角。
    if(display && gtk_widget_get_realized(widget)) {
        auto *region=cairo_region_create();
        for(int y=0;y<size->height;y++) {
            int dy=std::max(0,13-std::min(y,size->height-1-y));
            int pad=13-int(std::sqrt(169-dy*dy));
            cairo_rectangle_int_t line{pad,y,size->width-2*pad,1};
            cairo_region_union_rectangle(region,&line);
        }
        gtk_widget_shape_combine_region(widget,region);
        cairo_region_destroy(region);
    }
    auto *d=gdk_display_get_default();
    auto *m=gdk_display_get_primary_monitor(d);
    GdkRectangle area;
    gdk_monitor_get_workarea(m?m:gdk_display_get_monitor(d,0),&area);
    gtk_window_move(GTK_WINDOW(widget),area.x+(area.width-size->width)/2,area.y+area.height-size->height-72);
}
// 直接画声波，避免用字体中的方块模拟电平。
static gboolean drawMeter(GtkWidget *w,cairo_t *cr,gpointer) {
    double mid=gtk_widget_get_allocated_height(w)/2.0;
    double ink=dark?.95:.10;
    cairo_set_source_rgb(cr,ink,ink,ink);
    cairo_set_line_cap(cr,CAIRO_LINE_CAP_ROUND);
    cairo_set_line_width(cr,2.4);
    const double profile[]={.38,.75,1,.62,.88,.55,.32};
    for(int i=0;i<7;i++) {
        double h=1+(2+level*.055)*profile[i];
        cairo_move_to(cr,2+5*i,mid-h);
        cairo_line_to(cr,2+5*i,mid+h);
    }
    cairo_stroke(cr);
    return TRUE;
}
static void createHud() {
    auto *css=gtk_css_provider_new();
    gtk_css_provider_load_from_data(css,
        "#voco { background:#fff; color:#191919; border:1px solid #222; border-radius:14px; }"
        "#voco.dark {background:#191919; color:#f6f6f6; border-color:#aaa;}"
        "#voco label {font-size:15px; color:inherit;} #voco #caption {font-size:17px;}"
        "#voco button {background:none; border:1px solid #aaa; color:inherit; padding:3px 12px; border-radius:8px; box-shadow:none; text-shadow:none;}"
        "#voco #dismiss {border:none; padding:0; min-width:22px; min-height:22px; font-size:18px;} #voco #title {font-weight:600;font-size:13px;} #voco button:hover {background:rgba(128,128,128,.18);}",-1,nullptr);
    gtk_style_context_add_provider_for_screen(gdk_screen_get_default(),GTK_STYLE_PROVIDER(css),GTK_STYLE_PROVIDER_PRIORITY_APPLICATION);
    g_object_unref(css);
    hud=gtk_window_new(display?GTK_WINDOW_POPUP:GTK_WINDOW_TOPLEVEL);
    if(!display) {
        auto *rgba=gdk_screen_get_rgba_visual(gtk_widget_get_screen(hud));
        if(rgba) gtk_widget_set_visual(hud,rgba);
    }
    gtk_window_set_decorated(GTK_WINDOW(hud),false);
    gtk_window_set_resizable(GTK_WINDOW(hud),false);
    gtk_window_set_keep_above(GTK_WINDOW(hud),true);
    gtk_window_set_accept_focus(GTK_WINDOW(hud),false);
    gtk_window_set_title(GTK_WINDOW(hud),"Voco · 听写");
    gtk_widget_set_name(hud,"voco");
    auto *box=gtk_box_new(GTK_ORIENTATION_VERTICAL,8);
    auto *bar=gtk_box_new(GTK_ORIENTATION_HORIZONTAL,10);
    gtk_widget_set_margin_start(box,16);
    gtk_widget_set_margin_end(box,16);
    gtk_widget_set_margin_top(box,10);
    gtk_widget_set_margin_bottom(box,14);
    gtk_container_add(GTK_CONTAINER(hud),box);
    gtk_box_pack_start(GTK_BOX(box),bar,false,false,0);
    meter=gtk_drawing_area_new();
    gtk_widget_set_size_request(meter,34,20);
    gtk_widget_set_no_show_all(meter,true);
    g_signal_connect(meter,"draw",G_CALLBACK(drawMeter),nullptr);
    gtk_box_pack_start(GTK_BOX(bar),meter,false,false,0);
    heading=gtk_label_new("");
    gtk_widget_set_name(heading,"title");
    gtk_label_set_xalign(GTK_LABEL(heading),0);
    gtk_box_pack_start(GTK_BOX(bar),heading,true,true,0);
    copyButton=gtk_button_new_with_label("复制");
    gtk_widget_set_no_show_all(copyButton,true);
    g_signal_connect(copyButton,"clicked",G_CALLBACK(+[](GtkButton*,gpointer){copy(output);gtk_widget_hide(hud);}),nullptr);
    gtk_box_pack_start(GTK_BOX(bar),copyButton,false,false,0);
    auto *close=gtk_button_new_with_label("×");
    gtk_widget_set_name(close,"dismiss");
    gtk_widget_set_tooltip_text(close,"取消或关闭");
    g_signal_connect(close,"clicked",G_CALLBACK(+[](GtkButton*,gpointer){stop(true);gtk_widget_hide(hud);}),nullptr);
    gtk_box_pack_start(GTK_BOX(bar),close,false,false,0);
    caption=gtk_label_new("");
    gtk_widget_set_name(caption,"caption");
    gtk_label_set_xalign(GTK_LABEL(caption),0);
    gtk_label_set_line_wrap(GTK_LABEL(caption),true);
    gtk_label_set_line_wrap_mode(GTK_LABEL(caption),PANGO_WRAP_WORD_CHAR);
    previewPane=gtk_scrolled_window_new(nullptr,nullptr);
    auto *scroll=GTK_SCROLLED_WINDOW(previewPane);
    gtk_scrolled_window_set_policy(scroll,GTK_POLICY_NEVER,GTK_POLICY_AUTOMATIC);
    gtk_scrolled_window_set_shadow_type(scroll,GTK_SHADOW_NONE);
    gtk_container_add(GTK_CONTAINER(scroll),caption);
    gtk_box_pack_start(GTK_BOX(box),previewPane,false,false,0);
    auto *adjustment=gtk_scrolled_window_get_vadjustment(scroll);
    g_signal_connect(adjustment,"changed",G_CALLBACK(+[](GtkAdjustment *a,gpointer){
        if(followTail) gtk_adjustment_set_value(a,gtk_adjustment_get_upper(a)-gtk_adjustment_get_page_size(a));
    }),nullptr);
    g_signal_connect(adjustment,"value-changed",G_CALLBACK(+[](GtkAdjustment *a,gpointer){
        followTail=gtk_adjustment_get_value(a)+gtk_adjustment_get_page_size(a)>=gtk_adjustment_get_upper(a)-1;
    }),nullptr);
    g_signal_connect(hud,"size-allocate",G_CALLBACK(position),nullptr);
    g_signal_connect(hud,"delete-event",G_CALLBACK(gtk_widget_hide_on_delete),nullptr);
}
static void label(GtkWidget *w,const string &s) {
    gtk_label_set_text(GTK_LABEL(w),s.c_str());
    if(w!=caption) return;
    // 使用当前字体实际行高，短句不占满八行。
    auto *layout=gtk_widget_create_pango_layout(w,s.c_str());
    pango_layout_set_width(layout,374*PANGO_SCALE);
    pango_layout_set_wrap(layout,PANGO_WRAP_WORD_CHAR);
    int height;
    pango_layout_get_pixel_size(layout,nullptr,&height);
    pango_layout_set_text(layout,"语音",-1);
    int line;
    pango_layout_get_pixel_size(layout,nullptr,&line);
    gtk_widget_set_size_request(previewPane,374,std::min(height,8*line));
    g_object_unref(layout);
}
static void showHud(const string &title,const string &text,bool ready=false) {
    ++epoch;
    followTail=true;
    label(heading,title);
    label(caption,text);
    gtk_widget_set_visible(meter,recording);
    gtk_widget_set_visible(copyButton,ready);
    gtk_widget_show_all(hud);
}
void toast(const string &message) {
    if (!hud || recording || finishing || message.empty()) return;
    // 第三次听写会解锁图标。保留等待用户复制的正文和按钮。
    if(gtk_widget_get_visible(hud) && gtk_widget_get_visible(copyButton)) return;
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
    return desktopApp(name);
}
// ==== X11 终端的 Ctrl+V 是字面输入，Herdr 用它粘贴图片。 ====
static bool terminalWindow(Window id) {
    XClassHint hint{};
    gdk_x11_display_error_trap_push(gdk_display_get_default());
    // GTK 等宿主让子窗口接收按键，WM_CLASS 在外层窗口。
    bool found=false;
    for (int level=0; id && level<12; level++) {
        if (XGetClassHint(display,id,&hint)) { found=true; break; }
        Window root=None,parent=None,*children=nullptr;
        unsigned count=0;
        if (!XQueryTree(display,id,&root,&parent,&children,&count)) break;
        if (children) XFree(children);
        if (parent==root || parent==id) break;
        id=parent;
    }
    gdk_x11_display_error_trap_pop_ignored(gdk_display_get_default());
    if (!found) return false;
    bool terminal=false;
    for (auto name : {"herdr","herdr-app","dev.herdr.app","gnome-terminal-server","gnome-terminal",
                      "org.gnome.Console","org.gnome.Ptyxis","kitty","Alacritty","konsole","xfce4-terminal",
                      "com.mitchellh.ghostty","ghostty","org.wezfurlong.wezterm","wezterm","Warp","Tilix"})
        if ((hint.res_class && !g_ascii_strcasecmp(hint.res_class,name)) ||
            (hint.res_name && !g_ascii_strcasecmp(hint.res_name,name))) terminal=true;
    if (hint.res_class) XFree(hint.res_class);
    if (hint.res_name) XFree(hint.res_name);
    return terminal;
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
    bool terminal=terminalWindow(target);
    auto shift=XKeysymToKeycode(display,XK_Shift_L);
    if (!ctrl || !v || (terminal && !shift)) return false;
    if (terminal) {
        for (auto p=text.c_str(); *p; p=g_utf8_next_char(p)) {
            auto c=g_utf8_get_char(p);
            if (g_unichar_iscntrl(c) || c==0x2028 || c==0x2029) return false;
        }
    }
    copy(text);
    if (focus()!=target) return false;
    XTestFakeKeyEvent(display,ctrl,True,0);
    if (terminal) XTestFakeKeyEvent(display,shift,True,0);
    XTestFakeKeyEvent(display,v,True,0);
    XTestFakeKeyEvent(display,v,False,0);
    if (terminal) XTestFakeKeyEvent(display,shift,False,0);
    XTestFakeKeyEvent(display,ctrl,False,0);
    XFlush(display);
    return true;
}

// ==== 只用当前录音已经返回的判定，终稿不等待网络 ====
struct Pair {string from,to;bool judge;};
static std::vector<Pair> rules,candidates;
static int ticket=0,decisions=0;
static string judgedText;
static Json appRule=Json::object();
static int action=0;
static string selection;
static string formatText(const string &text,bool draft) {
    if(appRule.value("verbatim",false) && action==0) return text;
    if (draft && candidates.empty() && text.size()<=2048 && !marking && backend!=4) {
        string info=currentApp;
        for(auto &r:rules) if(r.judge && text.find(r.from)!=string::npos && candidates.size()<12) {
            candidates.push_back(r);
            info+="\n"+r.from;
        }
        if(!candidates.empty()) {
            judgedText=text;
            send(VOCO_EV_CONTEXT,text,info,++ticket);
        }
    }
    string local=dictionary;
    if(text==judgedText) for(size_t i=0;i<candidates.size();i++)
        if(decisions&(1<<i)) local+=candidates[i].from+"→"+candidates[i].to+"\n";
    auto edited=finish(text,local,false);
    auto value=edited.text.empty()?text:edited.text;
    if(draft) {
        string manual;
        std::istringstream input(settings.value("asr_terms",""));
        for(string item;std::getline(input,item,',');)
            if(item.find("→")!=string::npos || item.find("=>")!=string::npos || item.find("->")!=string::npos)
                manual+=item+"\n";
        auto result=finish(value,manual,false);
        if(!result.text.empty()) value=result.text;
    }
    return value;
}
static void acceptTranscript(const string &text) {
    rawText=text;
    string value=formatText(text,false);
    if(action==1) send(VOCO_EV_RENDER,value,"翻译为"+writing.value("target","英语"),session);
    else if(action==2) send(VOCO_EV_AI_REQUEST,value,selection,session);
    else if(appRule.value("verbatim",false)) deliver(session,text);
    else if(!appRule.value("target","").empty() && !collect && !marking)
        send(VOCO_EV_RENDER,value,"翻译为"+appRule.value("target",""),session);
    else send(VOCO_EV_PREPARE,value,currentApp,session);
}

static void reset(bool closeHud=true) {
    audio.clear();
    target=None;
    finishing=recording=discard=pending=marking=false;
    level=0;
    if(closeHud) gtk_widget_hide(hud);
}
void deliver(int id,const string &text) {
    if (!finishing || id!=session || discard) return;
    if(text.empty()) {reset();toast("没有识别到语音，请重试。");return;}
    string used;
    for(auto &r:rules) if(rawText.find(r.from)!=string::npos && text.find(r.to)!=string::npos && rawText!=text)
        used+=(used.empty()?"":"\n")+r.from;
    if(!used.empty()) {
        auto *now=g_date_time_new_now_local();
        auto *date=g_date_time_format_iso8601(now);
        send(VOCO_EV_TERM_USED,used,str(date)+"\n"+currentApp);
        g_free(date);g_date_time_unref(now);
    }
    bool pin=marking;
    bool sent=!pin && !collect && paste(text);
    reset(sent || collect || (pin && display));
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
    gtk_widget_hide(meter);
    if (abort) gtk_widget_hide(hud);
    else label(heading,"正在转写…");
    voco_preview_sound(abort?2:1);
}
static void tick() {
    if (task.valid() && task.wait_for(0ms)==std::future_status::ready) {
        auto result=task.get();
        if (!discard && !result.text.empty()) {
            if(preview && recording && live) label(caption,formatText(result.text,true));
            if(!preview) acceptTranscript(result.text);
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
        title+="   ·   "+std::to_string(audio.size()/rate)+" 秒";
        gtk_widget_queue_draw(meter);
        label(heading,title);
        if(audio.size()>rate*27) label(heading,title+" · 结束后显示全文");
        if(audio.size()>=limit) stop(false);
    }
    g_input_stream_read_all_async(G_INPUT_STREAM(stream),samples,sizeof(samples),G_PRIORITY_DEFAULT,nullptr,receive,nullptr);
}
static void toggle(bool external,bool annotate) {
    if(recording) {stop(false);return;}
    if(finishing || !enabled) return;
    ++session;
    decisions=0;candidates.clear();judgedText.clear();
    if(!external || annotate) action=0;
    marking=annotate;
    target=external?focus():None;
    currentApp=application(target);
    appRule=Json::object();
    if(writing.contains("rules") && writing["rules"].is_array())
        for(auto &rule:writing["rules"]) if(rule.value("kind",0)==1 && rule.value("value","")==currentApp) appRule=rule;
    if(appRule.value("paused",false)) {reset();toast("当前应用已暂停语音输入");return;}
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
// ==== 朗读和收纳复用系统组合键，冲突时保留原绑定 ====
struct Binding {
    KeySym key=0;
    unsigned int mods=0;
    bool matches(KeySym k,unsigned state) const {return key && k==key && mods==state;}
};
static Binding readKey,shelfKey;
static bool setBinding(Binding &dest,string label) {
    Binding next;
    if(label!="off" && !label.empty()) {
        if(!display) return false;
        if(label.find("Alt")!=string::npos || label.find("⌥")!=string::npos) next.mods|=Mod1Mask;
        if(label.find("Ctrl")!=string::npos) next.mods|=ControlMask;
        if(label.find("Shift")!=string::npos) next.mods|=ShiftMask;
        auto key=label.substr(label.find_last_of(' ')+1);
        if(key.size()==1) key[0]=g_ascii_tolower(key[0]);
        next.key=XStringToKeysym(key.c_str());
        if(!next.key || (!next.mods && !(next.key>=XK_F1 && next.key<=XK_F20))) return false;
        if(dest.matches(next.key,next.mods)) return true;
        if(readKey.matches(next.key,next.mods) || shelfKey.matches(next.key,next.mods)) return false;
        if(next.mods==(ControlMask|Mod1Mask) && (next.key==XK_space || next.key==XK_m || next.key==XK_v ||
            next.key==XK_t || next.key==XK_e || next.key==XK_y)) return false;
        if(!grab(next.key,next.mods)) return false;
    }
    if(dest.key) grab(dest.key,dest.mods,false);
    dest=next;
    return true;
}
static bool captureShortcut() {
    if(!display) return false;
    auto *dialog=gtk_dialog_new_with_buttons("Voco · 录入快捷键",nullptr,GTK_DIALOG_MODAL,
        "取消",GTK_RESPONSE_CANCEL,nullptr);
    auto *label=gtk_label_new("请按 Ctrl 或 Alt 加字母、数字，或 F1–F20");
    gtk_container_set_border_width(GTK_CONTAINER(dialog),22);
    gtk_container_add(GTK_CONTAINER(gtk_dialog_get_content_area(GTK_DIALOG(dialog))),label);
    string key;
    g_signal_connect(dialog,"key-press-event",G_CALLBACK(+[](GtkWidget *widget,GdkEventKey *e,gpointer data)->gboolean {
        auto code=gdk_keyval_to_upper(e->keyval);
        if(code==XK_Escape) return FALSE;
        bool fn=code>=XK_F1 && code<=XK_F20;
        if(!fn && !((code>=XK_A && code<=XK_Z)||(code>=XK_0 && code<=XK_9))) return TRUE;
        if(!fn && !(e->state&(Mod1Mask|ControlMask))) return TRUE;
        auto &name=*static_cast<string*>(data);
        if(e->state&ControlMask) name+="Ctrl + ";
        if(e->state&Mod1Mask) name+="Alt + ";
        if(e->state&ShiftMask) name+="Shift + ";
        name+=gdk_keyval_name(code);
        gtk_dialog_response(GTK_DIALOG(widget),GTK_RESPONSE_OK);
        return TRUE;
    }),&key);
    gtk_widget_show_all(dialog);
    int result=gtk_dialog_run(GTK_DIALOG(dialog));
    gtk_widget_destroy(dialog);
    send(VOCO_EV_READ_KEY,key,"",result==GTK_RESPONSE_OK?1:-1);
    return true;
}
static GdkFilterReturn keyEvent(GdkXEvent *event,GdkEvent *,gpointer) {
    auto *x=static_cast<XEvent *>(event);
    if (x->type!=KeyPress) return GDK_FILTER_CONTINUE;
    auto symbol=XLookupKeysym(&x->xkey,0);
    if (symbol==XK_Escape && (recording || finishing)) {stop(true);return GDK_FILTER_REMOVE;}
    auto state=x->xkey.state&~(LockMask|Mod2Mask);
    if (state==(ControlMask|Mod1Mask) && (symbol==XK_space || symbol==XK_m)) {
        static Time last=0;
        if (!last || x->xkey.time-last>350) {
            if(!recording) action=0;
            toggle(true,symbol==XK_m);
        }
        last=x->xkey.time;
        return GDK_FILTER_REMOVE;
    }
    if (state==(ControlMask|Mod1Mask) && !finishing) {
        if(symbol==XK_v && !recording && !lastText.empty()) showHud("上次听写",output=lastText,true);
        else if(symbol==XK_t || symbol==XK_e || symbol==XK_y) {
            if(recording) {stop(false);return GDK_FILTER_REMOVE;}
            action=(symbol==XK_e)?2:1;
            if(symbol!=XK_t) {
                auto *t=gtk_clipboard_wait_for_text(gtk_clipboard_get(GDK_SELECTION_PRIMARY));
                selection=str(t);g_free(t);
                if(selection.empty()) {toast("请先选择要处理的文字");return GDK_FILTER_REMOVE;}
            }
            if(symbol==XK_y) {
                finishing=true;target=None;currentApp.clear();++session;
                appRule=Json::object();acceptTranscript(selection);
            } else toggle(true,false);
        }
    }
    if (readKey.matches(symbol,state)) {
        if(voco_tts_is_speaking()) voco_tts_stop(); else send(VOCO_EV_SPEAK_LAST);
    }
    if (shelfKey.matches(symbol,state)) voco_shelf_open();
    return GDK_FILTER_CONTINUE;
}
void shortcuts() {
    if(!display) return;
    granted=grab(XK_space,ControlMask|Mod1Mask,enabled);
    grab(XK_m,ControlMask|Mod1Mask,enabled);
    for(auto pair: {std::pair<KeySym,const char*>{XK_v,"paste"},{XK_t,"voice"},{XK_e,"edit"},{XK_y,"selection"}})
        grab(pair.first,ControlMask|Mod1Mask,enabled && writing.is_object() && writing.value(pair.second,false));
}
static int remote(GApplication*,GApplicationCommandLine *cmd,gpointer) {
    int n;
    auto args=g_application_command_line_get_arguments(cmd,&n);
    string option=n>=2?args[1]:"";
    g_strfreev(args);
    if (option=="--status") g_application_command_line_print(cmd,"%s\n",recording?"recording":finishing?"processing":"idle");
    else if(option=="--toggle" || option=="--annotate") {if(!recording) action=0;toggle(true,option=="--annotate");}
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
// ==== 隐藏启动时 Blood 暂停绘制，GTK 与本机接口仍依赖主线程的 Tick ====
namespace desktop {
static std::thread wakeThread;
static std::atomic<bool> hidden{false};
static uint64_t host;
static uint64_t (*setVisible)(uint64_t,uint64_t);

static void stopWake() {
    hidden=false;
    if(wakeThread.joinable()) wakeThread.join();
}
void revealSettings() {
    if(hidden && setVisible(host,1)) stopWake();
}
}

extern "C" void voco_linux_init(uint64_t handle,
        uint64_t (*post)(uint64_t,uint64_t,uint64_t,int64_t,int64_t),
        uint64_t (*visible)(uint64_t,uint64_t)) {
    gtk_init(nullptr,nullptr);
    // 主窗口已载入字形。外部程序沿用桌面原来的字体配置。
    if(auto *file=g_getenv("VOCO_FONTCONFIG_PREVIOUS")) g_setenv("FONTCONFIG_FILE",file,TRUE);
    else g_unsetenv("FONTCONFIG_FILE");
    g_unsetenv("VOCO_FONTCONFIG_PREVIOUS");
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
    if(str(g_getenv("VOCO_ACTION"))=="--background") {
        host=handle;
        setVisible=visible;
        hidden=true;
        wakeThread=std::thread([handle,post] {
            while(hidden) {
                post(handle,1,0,0,0);
                std::this_thread::sleep_for(100ms);
            }
        });
    }
}
void voco_shutdown_runtime() {
    stopWake();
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
    if(sid!=session || !finishing || discard) return;
    if(str(text).empty() && (action!=0 || !appRule.value("target","").empty())) {reset();toast(str(error));return;}
    deliver(sid,str(text).empty()?rawText:str(text));
    if(!str(error).empty()) g_warning("Voco: AI request failed");
}
void voco_complete_ai(const char *text,const char *error) {voco_complete_ai_for_session(session,text,error);}
void voco_complete_cloud_asr(int sid,const char *text,const char *error) {
    if(sid!=session || !finishing) return;
    if(str(text).empty()) {reset();toast(str(error));return;}
    acceptTranscript(text);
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
    desktop::rules.clear();
    auto terms=Json::parse(str(rules),nullptr,false);
    if(terms.is_object() && terms.contains("entries")) for(auto &t:terms["entries"])
    {
        desktop::rules.push_back({t.value("wrong",""),t.value("right",""),t.value("judge",false)});
        if(!t.value("judge",false)) dictionary+=t.value("wrong","")+"→"+t.value("right","")+"\n";
    }
    settings=readJson(configDir()+"/config.json");
    shortcuts();
}
void voco_writing_sync(const char *data) {
    auto parsed=Json::parse(str(data),nullptr,false);
    if(parsed.is_object()) {writing=std::move(parsed);shortcuts();}
}

int voco_term_answer(int id,int mask) {
    if(!recording || id!=ticket || candidates.empty()) return 0;
    if(mask>=0) decisions=mask;
    return 1;
}

void voco_tts_hotkey(const char *key) {setBinding(readKey,str(key));}
int voco_shelf_hotkey(const char *key) {return setBinding(shelfKey,str(key));}
int voco_record_read_key(int on) {return on && captureShortcut();}
