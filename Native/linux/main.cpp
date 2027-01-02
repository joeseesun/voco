// [INPUT]: GTK 窗口、X11 快捷键、会话总线命令、系统默认麦克风。
// [OUTPUT]: 识别 X11 终端，按单行粘贴。启动和每六小时在独立进程检查新版。展示听写预览和最近输入。仅在原窗口仍聚焦时用 X11 粘贴。
// [POS]: 音频交给 audio.hpp。Blood 整理文本。更新目录独立于设置和词对。
// [PROTOCOL]: Update this header on change, then check AGENTS.md
#include "audio.hpp"
#include <gtk/gtk.h>
#include <gdk/gdkx.h>
#include <X11/extensions/XTest.h>
#include <csignal>
#include <deque>
#include <utility>

namespace {
using namespace voice;
GtkApplication *app;
GtkWidget *notebook,*win,*status,*record,*cancel,*editor,*meter,*history,*terms,*clean,*automatic,*notice,*hud,*caption;
Display *display;
KeyCode shortcut;
bool grabbed=false,recording=false,finishing=false,discard=false,pending=false;
Window target=None;
GSubprocess *capture=nullptr;
Audio audio;
int16_t samples[1600];
std::future<Result> task;
bool preview=false;
size_t nextPreview=0;
std::deque<string> recent;
string dictionary;
bool tidy=false,pasteEnabled=true,autoUpdate=true;
GtkWidget *updates,*updateStatus,*checkButton;
string config() { return string(g_get_user_config_dir())+"/voco/linux.ini"; }
void label(GtkWidget *widget,const string &value) { gtk_label_set_text(GTK_LABEL(widget),value.c_str()); }
void put(GtkWidget *view,const string &value) {
    auto *buf=gtk_text_view_get_buffer(GTK_TEXT_VIEW(view));
    gtk_text_buffer_set_text(buf,value.c_str(),-1);
    GtkTextIter end;
    gtk_text_buffer_get_end_iter(buf,&end);
    gtk_text_view_scroll_to_iter(GTK_TEXT_VIEW(view),&end,0,false,0,0);
}
string readText(GtkWidget *view) {
    auto *buf=gtk_text_view_get_buffer(GTK_TEXT_VIEW(view));
    GtkTextIter first,last;
    gtk_text_buffer_get_bounds(buf,&first,&last);
    gchar *text=gtk_text_buffer_get_text(buf,&first,&last,false);
    string value=text;
    g_free(text);
    return value;
}
void settings(bool save) {
    auto *key=g_key_file_new();
    if (save) {
        string raw=readText(terms);
        auto result=finish("",raw,false);
        if (!result.error.empty()) { label(notice,result.error); g_key_file_unref(key); return; }
        bool polish=gtk_toggle_button_get_active(GTK_TOGGLE_BUTTON(clean));
        bool paste=gtk_toggle_button_get_active(GTK_TOGGLE_BUTTON(automatic));
        g_key_file_set_string(key,"voco","terms",raw.c_str());
        g_key_file_set_boolean(key,"voco","clean",polish);
        g_key_file_set_boolean(key,"voco","paste",paste);
        bool enabled=gtk_toggle_button_get_active(GTK_TOGGLE_BUTTON(updates));
        g_key_file_set_boolean(key,"voco","updates",enabled);
        auto dir=std::filesystem::path(config()).parent_path();
        gsize n=0;
        char *data=g_key_file_to_data(key,&n,nullptr);
        if (!g_mkdir_with_parents(dir.c_str(),0700) &&
            g_file_set_contents_full(config().c_str(),data,n,G_FILE_SET_CONTENTS_CONSISTENT,0600,nullptr)) {
            dictionary=raw; tidy=polish; pasteEnabled=paste; autoUpdate=enabled; label(notice,"已保存，下次听写生效。");
        } else label(notice,"保存失败，请检查配置目录。");
        g_free(data);
    } else if (g_key_file_load_from_file(key,config().c_str(),G_KEY_FILE_NONE,nullptr)) {
        gchar *value=g_key_file_get_string(key,"voco","terms",nullptr);
        if (value) { dictionary=value; g_free(value); }
        tidy=g_key_file_get_boolean(key,"voco","clean",nullptr);
        if (g_key_file_has_key(key,"voco","updates",nullptr)) autoUpdate=g_key_file_get_boolean(key,"voco","updates",nullptr);
        pasteEnabled=g_key_file_get_boolean(key,"voco","paste",nullptr);
    }
    g_key_file_unref(key);
}
Window focus() {
    if (!display) return None;
    Window id=None;
    int revert=0;
    XGetInputFocus(display,&id,&revert);
    if (!id || id==PointerRoot || id==DefaultRootWindow(display)) return None;
    auto *own=gtk_widget_get_window(win);
    if (own && (id==GDK_WINDOW_XID(own) || gtk_window_is_active(GTK_WINDOW(win)))) return None;
    return id;
}
void show() {
    gtk_widget_show_all(win);
    gtk_widget_set_visible(cancel,recording||finishing);
    gtk_window_present(GTK_WINDOW(win));
}
void copy(const string &text) {
    if (text.empty()) return;
    auto *board=gtk_clipboard_get(GDK_SELECTION_CLIPBOARD);
    gtk_clipboard_set_text(board,text.c_str(),-1);
    gtk_clipboard_set_can_store(board,nullptr,0);
    label(status,"已复制，可在目标输入框粘贴。");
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
    label(status,"已发送粘贴，文字也保留在剪贴板。");
    return true;
}
GtkWidget *button(const char *text,GCallback fn) {
    auto *item=gtk_button_new_with_label(text);
    g_signal_connect(item,"clicked",fn,nullptr);
    return item;
}
GtkWidget *line(const string &text) {
    auto *l=gtk_label_new(text.c_str());
    gtk_label_set_xalign(GTK_LABEL(l),0);
    gtk_label_set_line_wrap(GTK_LABEL(l),true);
    gtk_label_set_line_wrap_mode(GTK_LABEL(l),PANGO_WRAP_WORD_CHAR);
    gtk_label_set_max_width_chars(GTK_LABEL(l),66);
    return l;
}
void add(GtkWidget *box,GtkWidget *child,bool expand=false) {
    gtk_box_pack_start(GTK_BOX(box),child,expand,expand,0);
}
GtkWidget *box(bool row=false) {
    return gtk_box_new(row?GTK_ORIENTATION_HORIZONTAL:GTK_ORIENTATION_VERTICAL,12);
}
void drawHistory() {
    GList *children=gtk_container_get_children(GTK_CONTAINER(history));
    for (GList *p=children;p;p=p->next) gtk_widget_destroy(GTK_WIDGET(p->data));
    g_list_free(children);
    if (recent.empty()) add(history,line("本次还没有听写记录。退出后自动清空。"));
    for (auto &text:recent) {
        auto *row=box(true),*value=line(text);
        gtk_label_set_selectable(GTK_LABEL(value),true);
        add(row,value,true);
        auto *btn=gtk_button_new_with_label("复制");
        g_signal_connect(btn,"clicked",G_CALLBACK(+[](GtkButton *btn,gpointer arg){
            copy(gtk_label_get_text(GTK_LABEL(arg)));
            gtk_button_set_label(btn,"已复制");
        }),value);
        gtk_widget_set_valign(btn,GTK_ALIGN_START);
        add(row,btn);
        add(history,row);
        add(history,gtk_separator_new(GTK_ORIENTATION_HORIZONTAL));
    }
    gtk_widget_show_all(history);
}
void updateState() {
    gtk_button_set_label(GTK_BUTTON(record),recording?"结束听写":finishing?"正在转写…":"开始听写");
    gtk_widget_set_sensitive(record,!finishing);
    gtk_widget_set_visible(cancel,recording||finishing);
    gtk_text_view_set_editable(GTK_TEXT_VIEW(editor),!recording && !finishing);
    if (!recording) gtk_progress_bar_set_fraction(GTK_PROGRESS_BAR(meter),0);
}
void reset(const string &message) {
    audio.clear();
    target=None;
    finishing=recording=discard=pending=false;
    gtk_widget_hide(hud);
    label(status,message);
    updateState();
}
void startDecode(bool draft) {
    preview=draft;
    pending=false;
    task=std::async(std::launch::async,decode,draft?Audio(audio):std::move(audio));
}
void stop(bool abort) {
    if (!recording && !finishing) return;
    discard=abort;
    recording=false;
    finishing=true;
    if (capture && !discard) g_subprocess_send_signal(capture,SIGTERM);
    else if (capture) g_subprocess_force_exit(capture);
    if (abort) gtk_widget_hide(hud);
    else label(caption,"正在转写…");
    label(status,abort?"正在取消…":"正在转写…");
    updateState();
}
gboolean tick(gpointer) {
    if (task.valid() && task.wait_for(std::chrono::milliseconds(0))==std::future_status::ready) {
        auto result=task.get();
        if (!discard && !result.text.empty()) {
            auto edited=finish(result.text,dictionary,tidy);
            if (!edited.text.empty()) result.text=edited.text;
            else result.error=edited.error;
        }
        if (!discard && preview && recording && audio.size()<=rate*27 && !result.text.empty()) {
            put(editor,result.text);
            label(caption,result.text);
        }
        if (!preview && !discard) {
            if (result.text.empty()) {
                reset(result.error); show();
            } else {
                put(editor,result.text);
                if (recent.empty() || recent.front()!=result.text) recent.push_front(result.text);
                if (recent.size()>50) recent.pop_back();
                drawHistory();
                bool sent=paste(result.text);

                reset(sent?"已发送粘贴，文字也保留在剪贴板。":"听写完成，可编辑或复制。");
                if (!sent) show();
                if (!result.error.empty()) label(status,result.error);
            }
        }
    }
    if (finishing && !capture && !task.valid()) {
        if (discard) { put(editor,""); reset("已取消，录音未保存。"); }
        else if (pending) startDecode(false);
    }
    if (recording && !task.valid() && audio.size()>=nextPreview && audio.size()<=rate*27) {
        nextPreview=audio.size()+rate*2;
        startDecode(true);
    }
    return G_SOURCE_CONTINUE;
}
void receive(GObject *stream,GAsyncResult *res,gpointer) {
    GError *error=nullptr;
    gsize n=0;
    g_input_stream_read_all_finish(G_INPUT_STREAM(stream),res,&n,&error);
    if (!n || error || discard) {
        bool failed=recording || error;
        g_clear_error(&error);
        g_clear_object(&capture);
        if (failed) {
            discard=true;
            if (task.valid()) { stop(true); }
            else reset("录音失败，请检查系统麦克风及 PulseAudio 服务。");
            show();
        } else pending=!discard;
        return;
    }
    double peak=0;
    for (size_t i=0;i<n/2 && audio.size()<limit;++i) {
        float sample=samples[i]/32768.0f;
        audio.push_back(sample);
        peak=std::max(peak,std::abs(double(sample)));
    }
    gtk_progress_bar_set_fraction(GTK_PROGRESS_BAR(meter),std::min(1.0,peak*4));
    if (recording && audio.size()>rate*27 && audio.size()<=rate*27+1600) {
        label(caption,"仍在听写，结束后显示完整内容。");
        label(status,"长录音仍在继续，结束后显示完整内容。");
    }
    if (recording && audio.size()>=limit) stop(false);
    g_input_stream_read_all_async(G_INPUT_STREAM(stream),samples,sizeof(samples),G_PRIORITY_DEFAULT,nullptr,receive,nullptr);
}
void toggle(bool external) {
    if (recording) { stop(false);return; }
    if (finishing) return;
    gtk_notebook_set_current_page(GTK_NOTEBOOK(notebook),0);
    target=external?focus():None;
    GError *error=nullptr;
    capture=g_subprocess_new(GSubprocessFlags(G_SUBPROCESS_FLAGS_STDOUT_PIPE|G_SUBPROCESS_FLAGS_STDERR_SILENCE),
        &error,"/usr/bin/parec","--raw","--format=s16le","--rate=16000","--channels=1","--latency-msec=60","--client-name=Voco",nullptr);
    if (!capture) {
        g_clear_error(&error); reset("请先安装 pulseaudio-utils。");show();return;
    }
    audio.clear();
    recording=true;
    nextPreview=rate;
    put(editor,"");updateState();
    label(status,"正在听写，再按一次结束。最长 5 分钟。");
    label(caption,"正在听写  ·  再按一次结束");
    if (external && display) gtk_widget_show_all(hud);
    else if (!display) show();
    auto *pipe=g_subprocess_get_stdout_pipe(capture);
    g_input_stream_read_all_async(pipe,samples,sizeof(samples),G_PRIORITY_DEFAULT,nullptr,receive,nullptr);
}

GdkFilterReturn shortcutEvent(GdkXEvent *event,GdkEvent *,gpointer) {
    auto *x=static_cast<XEvent *>(event);
    if (x->type!=KeyPress || x->xkey.keycode!=shortcut ||
        (x->xkey.state&~(LockMask|Mod2Mask))!=(ControlMask|Mod1Mask)) return GDK_FILTER_CONTINUE;
    static Time last=0;
    if (!last || x->xkey.time-last>350) toggle(true);
    last=x->xkey.time;
    return GDK_FILTER_REMOVE;
}
void registerShortcut() {
    auto *d=gdk_display_get_default();
    if (!GDK_IS_X11_DISPLAY(d) || g_getenv("WAYLAND_DISPLAY")) return;
    display=GDK_DISPLAY_XDISPLAY(d);
    shortcut=XKeysymToKeycode(display,XK_space);
    if (!shortcut) return;
    auto root=DefaultRootWindow(display);
    gdk_x11_display_error_trap_push(d);
    for (int mask:{0,LockMask,Mod2Mask,LockMask|Mod2Mask})
        XGrabKey(display,shortcut,ControlMask|Mod1Mask|mask,root,False,GrabModeAsync,GrabModeAsync);
    if (gdk_x11_display_error_trap_pop(d)) {
        for (int mask:{0,LockMask,Mod2Mask,LockMask|Mod2Mask})
            XUngrabKey(display,shortcut,ControlMask|Mod1Mask|mask,root);
        return;
    }
    grabbed=true;
    gdk_window_add_filter(nullptr,shortcutEvent,nullptr);
}
GtkWidget *page(GtkWidget *tabs,const char *name) {
    auto *content=box();
    gtk_container_set_border_width(GTK_CONTAINER(content),20);
    gtk_notebook_append_page(GTK_NOTEBOOK(tabs),content,gtk_label_new(name));
    return content;
}
void scroll(GtkWidget *parent,GtkWidget *child) {
    auto *pane=gtk_scrolled_window_new(nullptr,nullptr);
    gtk_scrolled_window_set_policy(GTK_SCROLLED_WINDOW(pane),GTK_POLICY_NEVER,GTK_POLICY_AUTOMATIC);
    gtk_container_add(GTK_CONTAINER(pane),child);
    add(parent,pane,true);
}
GtkWidget *area(GtkWidget *parent,const string &text) {
    auto *view=gtk_text_view_new();
    auto *v=GTK_TEXT_VIEW(view);
    gtk_text_view_set_wrap_mode(v,GTK_WRAP_WORD_CHAR);
    gtk_text_view_set_top_margin(v,14);
    gtk_text_view_set_left_margin(v,14);
    gtk_text_view_set_right_margin(v,14);
    gtk_text_view_set_bottom_margin(v,14);
    gtk_text_view_set_pixels_below_lines(v,4);
    scroll(parent,view);
    put(view,text);
    return view;
}
void style(GtkWidget *item,const char *name) {
    gtk_style_context_add_class(gtk_widget_get_style_context(item),name);
}
// ==== 更新进程只接收检查指令，不传入听写内容 ====
void checkUpdate() {
    if (!gtk_widget_get_sensitive(checkButton)) return;
    auto cmd=base()+"/voco";
    auto *proc=g_subprocess_new(G_SUBPROCESS_FLAGS_STDOUT_PIPE,nullptr,cmd.c_str(),"--check-update",nullptr);
    if (!proc) { label(updateStatus,"无法启动更新器");return; }
    gtk_widget_set_sensitive(checkButton,false);
    label(updateStatus,"正在检查更新…");
    g_subprocess_communicate_utf8_async(proc,nullptr,nullptr,[](GObject *source,GAsyncResult *result,gpointer) {
        auto *p=G_SUBPROCESS(source);
        char *text=nullptr;
        bool ok=g_subprocess_communicate_utf8_finish(p,result,&text,nullptr,nullptr) && g_subprocess_get_successful(p);
        label(updateStatus,ok && text ? g_strstrip(text) : "更新失败，继续使用当前版本");
        g_free(text);
        gtk_widget_set_sensitive(checkButton,true);
    },nullptr);
    g_object_unref(proc);
}
void startup(GApplication *,gpointer) {
    settings(false);
    registerShortcut();
    auto *css=gtk_css_provider_new();
    gtk_css_provider_load_from_data(css,
        ".brand {font-size: 25px; font-weight: 800; font-style: italic;}"
        ".primary {background: #191919; color: white; border: 1px solid #555; padding: 8px 24px; text-shadow:none;}"
        ".primary:hover {background:#393939;} .hud {background:#191919; color:#fff; padding:16px;}"
        "textview {font-size:16px;} progressbar progress {background:#888; border-color:#888;}",-1,nullptr);
    gtk_style_context_add_provider_for_screen(gdk_screen_get_default(),GTK_STYLE_PROVIDER(css),
        GTK_STYLE_PROVIDER_PRIORITY_APPLICATION);
    g_object_unref(css);
    win=gtk_application_window_new(app);
    gtk_window_set_title(GTK_WINDOW(win),"Voco");
    gtk_window_set_default_size(GTK_WINDOW(win),660,510);
    gtk_window_set_icon_from_file(GTK_WINDOW(win),(base()+"/voco.png").c_str(),nullptr);
    g_signal_connect(win,"delete-event",G_CALLBACK(+[](GtkWidget *,GdkEvent *,gpointer)->gboolean{
        if (recording || finishing) { stop(true);return TRUE; }
        return FALSE;
    }),nullptr);
    auto *body=box(),*header=box(true);
    gtk_container_set_border_width(GTK_CONTAINER(body),20);
    gtk_container_add(GTK_CONTAINER(win),body);
    add(body,header);
    auto *brand=line("Voco");
    style(brand,"brand");
    add(header,brand);
    add(header,line("本机听写  ·  SenseVoice"),true);
    add(header,button("关于",G_CALLBACK(+[](GtkButton *,gpointer){
        gtk_show_about_dialog(GTK_WINDOW(win),"program-name","Voco","version",VOCO_VERSION,
            "website","https://voco.qiaomu.ai/","comments","Linux 离线听写 · AGPL-3.0",nullptr);
    })));
    auto *tabs=gtk_notebook_new();
    notebook=tabs;
    add(body,tabs,true);
    auto *dictate=page(tabs,"语音输入");
    add(dictate,line(grabbed?"在输入框按 Ctrl + Alt + 空格开始听写，再按一次结束。":
        "在系统快捷键中绑定 voco --toggle，或用下方按钮听写。"));
    editor=area(dictate,"");
    meter=gtk_progress_bar_new();
    add(dictate,meter);
    status=line(display?"录音仅在内存中处理。":"Wayland 下请手动复制听写结果。");
    add(dictate,status);
    auto *actions=box(true);
    add(dictate,actions);
    record=button("开始听写",G_CALLBACK(+[](GtkButton *,gpointer){toggle(false);}));
    style(record,"primary");
    add(actions,record);
    cancel=button("取消",G_CALLBACK(+[](GtkButton *,gpointer){stop(true);}));
    add(actions,cancel);
    gtk_widget_set_no_show_all(cancel,true);
    add(actions,line(""),true);
    add(actions,button("复制",G_CALLBACK(+[](GtkButton *,gpointer){copy(readText(editor));})));
    auto *past=page(tabs,"最近输入");
    history=box();
    scroll(past,history);
    drawHistory();
    add(past,button("清空记录",G_CALLBACK(+[](GtkButton *,gpointer){recent.clear(); drawHistory();})));
    auto *prefs=page(tabs,"词典与设置");
    add(prefs,line("每行一组纠错词，最多 256 组。例如「维可 → Voco」。"));
    terms=area(prefs,dictionary);
    clean=gtk_check_button_new_with_label("整理语气词");
    gtk_toggle_button_set_active(GTK_TOGGLE_BUTTON(clean),tidy);
    add(prefs,clean);
    automatic=gtk_check_button_new_with_label("X11 快捷键听写后，用剪贴板向原窗口发送 Ctrl + V");
    gtk_toggle_button_set_active(GTK_TOGGLE_BUTTON(automatic),pasteEnabled);
    add(prefs,automatic);
    if (!display) gtk_widget_set_no_show_all(automatic,true);
    updates=gtk_check_button_new_with_label("自动检查并下载更新，重启后生效");
    gtk_toggle_button_set_active(GTK_TOGGLE_BUTTON(updates),autoUpdate);
    add(prefs,updates);
    auto *check=box(true);
    add(prefs,check);
    updateStatus=line("Voco " VOCO_VERSION);
    add(check,updateStatus,true);
    checkButton=button("检查更新",G_CALLBACK(+[](GtkButton *,gpointer){checkUpdate();}));
    add(check,checkButton);
    g_timeout_add_seconds(5,[](gpointer)->gboolean {
        if (autoUpdate) checkUpdate();
        return G_SOURCE_REMOVE;
    },nullptr);
    g_timeout_add_seconds(6*3600,[](gpointer)->gboolean {
        if (autoUpdate) checkUpdate();
        return G_SOURCE_CONTINUE;
    },nullptr);
    auto *row=box(true);
    add(prefs,row);
    notice=line("仅保存在这台电脑上。");
    add(row,notice,true);
    add(row,button("保存",G_CALLBACK(+[](GtkButton *,gpointer){settings(true);})));
    hud=gtk_window_new(GTK_WINDOW_POPUP);
    gtk_window_set_accept_focus(GTK_WINDOW(hud),false);
    caption=line("");
    style(caption,"hud");
    gtk_label_set_ellipsize(GTK_LABEL(caption),PANGO_ELLIPSIZE_START);
    gtk_label_set_lines(GTK_LABEL(caption),8);
    gtk_container_add(GTK_CONTAINER(hud),caption);
    gtk_widget_set_size_request(caption,460,-1);
    g_signal_connect(hud,"size-allocate",G_CALLBACK(+[](GtkWidget *w,GtkAllocation *a,gpointer){
        auto *d=gdk_display_get_default();
        auto *monitor=gdk_display_get_primary_monitor(d);
        GdkRectangle rect;
        gdk_monitor_get_workarea(monitor?monitor:gdk_display_get_monitor(d,0),&rect);
        gtk_window_move(GTK_WINDOW(w),rect.x+(rect.width-a->width)/2,rect.y+rect.height-a->height-72);
    }),nullptr);
    g_timeout_add(100,tick,nullptr);
}

int command(GApplication *application,GApplicationCommandLine *cmd,gpointer) {
    int count=0;
    auto **argv=g_application_command_line_get_arguments(cmd,&count);
    string arg=count==2?argv[1]:"";
    g_strfreev(argv);
    if (!g_application_command_line_get_is_remote(cmd) &&
        (arg=="--status" || arg=="--cancel" || arg=="--quit")) {
        if (arg=="--status") g_application_command_line_print(cmd,"stopped\n");
        g_application_quit(application);
        return 0;
    }
    if (arg=="--status") g_application_command_line_print(cmd,"%s\n",recording?"recording":finishing?"processing":"idle");
    else if (arg=="--toggle") toggle(true);
    else if (arg=="--cancel") stop(true);
    else if (arg=="--quit") {
        if (recording || finishing) return 1;
        g_application_quit(application);
    } else if (arg!="--background") show();
    return 0;
}
}
int main(int argc,char **argv) {
    string opt=argc>=2?argv[1]:"";
    if (opt=="--version") { std::cout<<"Voco "<<VOCO_VERSION<<"\n"; return 0; }
    if (opt=="--transcribe" && argc==3) {
        settings(false);
        auto result=voice::file(argv[2]);
        if (result.error.empty()) result=voice::finish(result.text,dictionary,tidy);
        if (!result.error.empty()) { std::cerr<<result.error<<"\n";return 1; }
        std::cout<<result.text<<"\n";
        return 0;
    }
    if (argc>2 || (argc==2 && opt!="--toggle" && opt!="--cancel" && opt!="--background" && opt!="--quit" && opt!="--status")) {
        std::cout<<"voco [--toggle | --cancel | --status | --background | --quit | --transcribe FILE.wav | --version]\n";
        return opt=="--help"?0:2;
    }
    app=gtk_application_new("ai.qiaomu.voco",G_APPLICATION_HANDLES_COMMAND_LINE);
    g_signal_connect(app,"startup",G_CALLBACK(startup),nullptr);
    g_signal_connect(app,"command-line",G_CALLBACK(command),nullptr);
    int result=g_application_run(G_APPLICATION(app),argc,argv);
    if (capture) g_subprocess_force_exit(capture);
    if (task.valid()) task.wait();
    g_object_unref(app);
    return result;
}
