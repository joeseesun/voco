// [INPUT]: Linux 系统服务、资源、配置目录、桌面主题和录音偏好。
// [OUTPUT]: 显示设置前恢复 Blood 宿主。将 X11 类名映射到应用规则。应用图标输出 48 像素预乘色。桥接设备、剪贴板、系统钥匙环、文件选择、收纳和历史。
// [POS]: 只实现 Linux 系统交互。设置导航、词库和最近输入继续由 Blood 管理。
// [PROTOCOL]: Update this header on change, then check AGENTS.md
#include "runtime.hpp"
#include <libsecret/secret.h>
#include <gio/gdesktopappinfo.h>
#include <cairo-pdf.h>
#include <unistd.h>
#include <X11/Xatom.h>
namespace {
const SecretSchema schema={"ai.qiaomu.voco",SECRET_SCHEMA_NONE,{{"account",SECRET_SCHEMA_ATTRIBUTE_STRING},{nullptr,SECRET_SCHEMA_ATTRIBUTE_STRING}}};
int revision=0;
bool saveError=false;
Json shelf;
string choose(bool exporting=false,const string &name="",const char *title="选择文件") {
    auto *dialog=gtk_file_chooser_native_new(title,nullptr,
        exporting?GTK_FILE_CHOOSER_ACTION_SAVE:GTK_FILE_CHOOSER_ACTION_OPEN,exporting?"保存":"打开","取消");
    auto *file=GTK_FILE_CHOOSER(dialog);
    if (exporting) {
        gtk_file_chooser_set_do_overwrite_confirmation(file,true);
        gtk_file_chooser_set_current_name(file,name.c_str());
    }
    char *path=nullptr;
    if(gtk_native_dialog_run(GTK_NATIVE_DIALOG(dialog))==GTK_RESPONSE_ACCEPT)
        path=gtk_file_chooser_get_filename(file);
    string result=str(path);
    g_free(path);g_object_unref(dialog);
    return result;
}
int openFile(const string &path) {
    if(path.empty()) return 0;
    auto *uri=g_filename_to_uri(path.c_str(),nullptr,nullptr);
    bool ok=uri && g_app_info_launch_default_for_uri(uri,nullptr,nullptr);
    g_free(uri);return ok;
}
Window appWindow() {
    if (!display) return None;
    Window root=DefaultRootWindow(display),parent,ignored,*children=nullptr;
    unsigned int count=0;
    Window result=None;
    auto prop=XInternAtom(display,"_NET_CLIENT_LIST",false);
    Atom type;
    int fmt;
    unsigned long n,remaining;
    unsigned char *data=nullptr;
    gdk_x11_display_error_trap_push(gdk_display_get_default());
    if(XGetWindowProperty(display,root,prop,0,4096,False,XA_WINDOW,&type,&fmt,&n,&remaining,&data)==Success && data) {
        children=reinterpret_cast<Window*>(data);count=n;
    } else XQueryTree(display,root,&ignored,&parent,&children,&count);
    for(unsigned i=0;i<count;++i) {
        char *title=nullptr;
        if(XFetchName(display,children[i],&title) && str(title)=="Voco") result=children[i];
        XFree(title);
    }
    if(children) XFree(children);
    gdk_x11_display_error_trap_pop_ignored(gdk_display_get_default());
    return result;
}
}
int voco_mac_ping() {return 0;}
int voco_apple_silicon() {return 0;}
int voco_has_neutts() {return 0;}
int voco_resource_dir(char *out,int cap) {return writeText(out,cap,base());}
static int pixelsOf(GdkPixbuf *image,uint8_t *out,int cap,int *width,int *height) {
    if (!image) return 0;
    int w=gdk_pixbuf_get_width(image),h=gdk_pixbuf_get_height(image);
    int channels=gdk_pixbuf_get_n_channels(image);
    if (int64_t(w)*h*4>cap || channels<3) {g_object_unref(image);return 0;}
    for(int y=0;y<h;++y) for(int x=0;x<w;++x) {
        auto *src=gdk_pixbuf_get_pixels(image)+y*gdk_pixbuf_get_rowstride(image)+x*channels;
        auto *dst=out+4*(w*y+x);
        dst[3]=channels==4?src[3]:255;
        for(int i=0;i<3;++i) dst[i]=(src[i]*dst[3]+127)/255;
    }
    *width=w;*height=h;
    g_object_unref(image);return w*h*4;
}
int voco_load_png_rgba(const char *path,uint8_t *out,int cap,int *width,int *height) {
    return pixelsOf(gdk_pixbuf_new_from_file(path,nullptr),out,cap,width,height);
}
int voco_set_app_icon(const char *file) {
    auto id=appWindow();
    if(!id) return 0;
    auto path=str(file).empty()?base()+"/voco.png":str(file);
    auto *icon=gdk_pixbuf_new_from_file_at_scale(path.c_str(),64,64,false,nullptr);
    if(!icon) return 0;
    std::vector<unsigned long> pixels={64,64};
    for(int y=0;y<64;y++) for(int x=0;x<64;x++) {
        auto *rgb=gdk_pixbuf_get_pixels(icon)+y*gdk_pixbuf_get_rowstride(icon)+x*gdk_pixbuf_get_n_channels(icon);
        pixels.push_back((255UL<<24)|(rgb[0]<<16)|(rgb[1]<<8)|rgb[2]);
    }
    XChangeProperty(display,id,XInternAtom(display,"_NET_WM_ICON",False),XA_CARDINAL,32,
        PropModeReplace,reinterpret_cast<unsigned char*>(pixels.data()),pixels.size());
    g_object_unref(icon);return 1;
}
void voco_show_main_window() {
    revealSettings();
    if(auto id=appWindow()) { XMapRaised(display,id);XFlush(display); }
    send(VOCO_EV_SHOW_WINDOW);
}
void voco_hide_main_window() { if(auto id=appWindow()) XIconifyWindow(display,id,DefaultScreen(display)); }
void voco_install_close_to_hide() { /* Blood 的 Linux 宿主关闭即退出。 */ }
void voco_open_url(const char *url) {
    if(g_str_has_prefix(url,"https://") || g_str_has_prefix(url,"http://"))
        g_app_info_launch_default_for_uri(url,nullptr,nullptr);
}
void voco_reveal_app() {openFile(base());}
int voco_open_config_folder(const char *path) {return openFile(str(path));}
int voco_open_recovery_folder() {return openFile(recovery);}
int voco_keychain_set(const char *account,const char *value) {
    return secret_password_store_sync(&schema,SECRET_COLLECTION_DEFAULT,"Voco",value,nullptr,nullptr,"account",account,nullptr);
}
int voco_keychain_get(const char *account,char *out,int cap) {
    auto *secret=secret_password_lookup_sync(&schema,nullptr,nullptr,"account",account,nullptr);
    if(!secret) return 0;
    int n=writeText(out,cap,secret);
    secret_password_free(secret);return n;
}
int voco_keychain_has(const char *account) {
    auto *secret=secret_password_lookup_sync(&schema,nullptr,nullptr,"account",account,nullptr);
    if(!secret) return 0;
    secret_password_free(secret);return 1;
}
int voco_keychain_del(const char *account) {
    return secret_password_clear_sync(&schema,nullptr,nullptr,"account",account,nullptr);
}
int voco_clipboard_revision() {
    static bool watched=false;
    if(!watched) {
        g_signal_connect(gtk_clipboard_get(GDK_SELECTION_CLIPBOARD),"owner-change",
            G_CALLBACK(+[](GtkClipboard*,GdkEventOwnerChange*,gpointer){++revision;}),nullptr);
        watched=true;
    }
    return revision;
}
int voco_copy_result(const char *text,int saved) {
    if(saved>=0 && saved!=revision) return 0;
    copy(str(text));return 1;
}
void voco_clipboard_set(const char *text) {copy(str(text));}
int voco_clipboard_get(char *out,int cap) {
    auto *text=gtk_clipboard_wait_for_text(gtk_clipboard_get(GDK_SELECTION_CLIPBOARD));
    auto n=writeText(out,cap,str(text));g_free(text);return n;
}
int voco_input_list(char *out,int cap) {
    auto data=Json::parse(command({"/usr/bin/pactl","-f","json","list","sources"}),nullptr,false);
    auto source=command({"/usr/bin/pactl","get-default-source"});
    Json items=Json::array();
    if(data.is_array()) for(auto &d:data) {
        string id=d.value("name","");
        if(!id.empty() && id.find(".monitor")==string::npos)
            items.push_back({{"uid",id},{"name",d.value("description",id)},{"system",source==id+"\n"}});
    }
    return writeText(out,cap,items.dump());
}
void voco_pick_input() {voco_show_main_window();}
void voco_preview_style(int index,int cue) {
    static const string tones[]={"bubble","bell","wood","pluck"};
    static const string names[]={"start","stop","cancel"};
    if(index<0 || index>=4 || cue<0 || cue>2) return;
    string file=base()+"/assets/sounds/"+tones[index]+"-"+names[cue]+".wav";
    string gain="--volume="+std::to_string(12000*(1+std::clamp(volume,0,3)));
    launch({"/usr/bin/paplay",gain.c_str(),file.c_str()});
}
void voco_preview_sound(int cue) {if(sound) voco_preview_style(style,cue);}
void voco_set_launch_at_login(int on) {
    string file=string(g_get_user_config_dir())+"/autostart/ai.qiaomu.voco.desktop";
    if(!on) {unlink(file.c_str());return;}
    auto path=base()+"/voco";
    if(path.find_first_of("\n\r%\"$\\\x60")!=string::npos || !save(file,
        "[Desktop Entry]\nType=Application\nName=Voco\nExec=\""+path+"\" --background\n"))
        toast("无法保存登录启动设置");
}
int voco_list_dir_files(const char *folder,char *out,int cap) {
    string data;std::error_code error;
    for(auto &p:fs::directory_iterator(folder,error)) {
        data+=p.path().filename().string()+"\n";
        if(data.size()>=size_t(cap)) return 0;
    }
    return writeText(out,cap,data);
}
int voco_lexicon_file(const char *data,char *out,int cap) {
    auto path=choose(*data,"Voco.txt",*data?"导出词库":"导入词库");
    if(path.empty()) return 0;
    if(*data) return save(path,data)?1:-1;
    std::error_code error;
    if(fs::file_size(path,error)>=size_t(cap)) return -1;
    std::ifstream file(path);
    string text((std::istreambuf_iterator<char>(file)),{});
    if(text.empty() || !g_utf8_validate(text.data(),text.size(),nullptr)) return -1;
    return writeText(out,cap,text);
}
int voco_save_dictionary(const char *path,const char *data) {return save(path,data);}
int voco_valid_term(const char *word) {
    return word && *word && g_utf8_validate(word,-1,nullptr) && g_utf8_strlen(word,-1)<=48 && !strpbrk(word,"\t\r\n");
}
int voco_agent_text(const char *before,const char *after,char *out,int cap) {
    if(!*after) return writeText(out,cap,finish(str(before),dictionary,false).text);
    auto a=str(before),b=str(after);
    size_t i=0;
    while(i<a.size() && i<b.size() && a[i]==b[i]) ++i;
    while(i>0 && i<a.size() && (a[i]&0xc0)==0x80) --i;
    size_t j=0;
    while(j+i<a.size() && j+i<b.size() && a[a.size()-1-j]==b[b.size()-1-j]) ++j;
    while(j>0 && (a[a.size()-j]&0xc0)==0x80) --j;
    a=a.substr(i,a.size()-i-j);b=b.substr(i,b.size()-i-j);
    return voco_valid_term(a.c_str()) && voco_valid_term(b.c_str())?writeText(out,cap,a+"\t"+b):0;
}
int voco_pick_executable(char *out,int cap) {return writeText(out,cap,choose());}
int voco_pick_asr_model(char *out,int cap) {return writeText(out,cap,choose());}
int voco_pick_application(char *out,int cap) {
    fs::path file=choose();
    if(file.empty()) return 0;
    return writeText(out,cap,file.stem().string()+"\n"+file.filename().string());
}
// X11 提供 WM_CLASS，应用规则保存桌面文件 ID。
string desktop::desktopApp(const string &name) {
    if(name.empty() || !writing.contains("rules") || !writing["rules"].is_array()) return name;
    for(const auto &rule:writing["rules"]) {
        auto id=rule.value("value","");
        if(rule.value("kind",0)!=1 || fs::path(id).extension()!=".desktop") continue;
        if(!g_ascii_strcasecmp(fs::path(id).stem().c_str(),name.c_str())) return id;
        auto *app=g_desktop_app_info_new(id.c_str());
        if(!app) continue;
        auto wm=str(g_desktop_app_info_get_startup_wm_class(app));
        g_object_unref(app);
        if(!g_ascii_strcasecmp(wm.c_str(),name.c_str())) return id;
    }
    return name;
}
int voco_rule_apps(char *out,int cap) {
    Json list=Json::array();auto *apps=g_app_info_get_all();
    for(auto *p=apps;p;p=p->next) {
        auto *app=G_APP_INFO(p->data);
        if (!g_app_info_should_show(app)) continue;
        string name=str(g_app_info_get_display_name(app)),id=str(g_app_info_get_id(app));
        if(!id.empty()) list.push_back({{"name",name},{"app",id}});
    }
    g_list_free_full(apps,g_object_unref);
    return writeText(out,cap,list.dump());
}
int voco_application_icon(const char *id,uint8_t *rgba,int cap) {
    auto *app=g_desktop_app_info_new(id);
    if(!app) return 0;
    auto *icon=g_app_info_get_icon(G_APP_INFO(app));
    auto *info=icon?gtk_icon_theme_lookup_by_gicon(gtk_icon_theme_get_default(),icon,48,GTK_ICON_LOOKUP_FORCE_SIZE):nullptr;
    auto *pix=info?gtk_icon_info_load_icon(info,nullptr):nullptr;
    if(pix && (gdk_pixbuf_get_width(pix)!=48 || gdk_pixbuf_get_height(pix)!=48)) {
        auto *scaled=gdk_pixbuf_scale_simple(pix,48,48,GDK_INTERP_BILINEAR);
        g_object_unref(pix);
        pix=scaled;
    }
    int w=0,h=0;
    int n=pixelsOf(pix,rgba,cap,&w,&h);
    if(info) g_object_unref(info);
    g_object_unref(app);return n;
}
void voco_configure_recovery(const char *path,int mode) {
    recovery=mode?str(path):"";
    if(!mode) unlink((str(path)+"/recent.json").c_str());
}
void voco_sync_history_json(const char *data) {
    if(!recovery.empty()) saveError=!save(recovery+"/recent.json",str(data));
}
int voco_recovery_error() {return saveError;}
int voco_recovery_count() {return 0;}
void voco_retry_failed(int) {voco_retry_last_audio();}
void voco_discard_latest(const char *next) {lastText=str(next);}
void voco_export_history(const char *data,int pdf) {
    auto path=choose(true,pdf?"Voco.pdf":"Voco.md","导出最近输入");
    if(path.empty()) return;
    auto list=Json::parse(data,nullptr,false);
    string body;
    if(list.is_array()) for(auto &row:list) if(row.is_string()) body+=row.get<string>()+"\n\n";
    if(body.empty()) body=str(data);
    if(!pdf) {if(!save(path,body)) {toast("导出失败");return;}}
    else {
        auto *surface=cairo_pdf_surface_create(path.c_str(),595,842);
        auto *cr=cairo_create(surface);
        auto *layout=pango_cairo_create_layout(cr);
        pango_layout_set_width(layout,499*PANGO_SCALE);
        pango_layout_set_wrap(layout,PANGO_WRAP_WORD_CHAR);
        pango_layout_set_text(layout,body.c_str(),-1);
        int y=50;
        for(auto *p=pango_layout_get_lines_readonly(layout);p;p=p->next) {
            if(y>800) {cairo_show_page(cr);y=50;}
            cairo_move_to(cr,48,y);
            pango_cairo_show_layout_line(cr,static_cast<PangoLayoutLine*>(p->data));y+=22;
        }
        g_object_unref(layout);cairo_destroy(cr);cairo_surface_finish(surface);
        auto ok=cairo_surface_status(surface)==CAIRO_STATUS_SUCCESS;
        cairo_surface_destroy(surface);
        if(!ok) {toast("导出 PDF 失败");return;}
    }
    openFile(fs::path(path).parent_path().string());
}
void voco_shelf_sync(const char *path,const char *data,int change) {
    auto next=Json::parse(data,nullptr,false);
    if(next.is_object()) shelf=next;
    if(change>0 && *path) save(path,data);
}
void voco_shelf_open() {
    voco_show_main_window();
    send(100);
}
