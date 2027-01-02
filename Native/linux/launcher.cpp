// [INPUT]: 安装入口的参数、会话总线、fonts.conf 和 XDG 用户目录。
// [OUTPUT]: 单实例转发命令。离线 WAV 模式不打开图形窗口。
// [POS]: 只启动随包的 Blood 桌面进程。隶属同一用户的设置与模型复用同一路径。
// [PROTOCOL]: Update this header on change, then check AGENTS.md
#include "audio.hpp"
#include <gio/gio.h>
#include <unistd.h>
#include <fstream>
#include <nlohmann/json.hpp>
using namespace voice;

int main(int argc,char **argv) {
    string opt=argc>1?argv[1]:"";
    if (opt=="--version") { std::cout<<"Voco "<<VOCO_VERSION<<"\n";return 0; }
    if (opt=="--help") {
        std::cout<<"voco [--toggle | --annotate | --cancel | --status | --background | --quit | --transcribe FILE.wav | --version]\n";
        return 0;
    }
    string cfg=g_get_user_config_dir();
    if (opt=="--transcribe" && argc==3) {
        auto result=file(argv[2]);
        if (result.error.empty()) {
            std::ifstream stream(cfg+"/Voco/config.json");
            auto settings=nlohmann::json::parse(stream,nullptr,false);
            if (settings.is_object()) {
                auto terms=settings.value("asr_terms","");
                for (auto &ch:terms) if (ch==',') ch='\n';
                string rules;
                std::istringstream lines(terms);
                for (string line;std::getline(lines,line);)
                    if (line.find("→")!=string::npos || line.find("=>")!=string::npos || line.find("->")!=string::npos)
                        rules+=line+"\n";
                result=finish(result.text,rules,settings.value("filler_scrub",false));
            }
        }
        if (!result.error.empty()) { std::cerr<<result.error<<"\n";return 1; }
        std::cout<<result.text<<"\n";
        return 0;
    }
    auto *app=g_application_new("ai.qiaomu.voco",G_APPLICATION_HANDLES_COMMAND_LINE);
    if (!g_application_register(app,nullptr,nullptr)) return 1;
    if (g_application_get_is_remote(app)) return g_application_run(app,argc,argv);
    g_object_unref(app);
    if (opt=="--status") { std::cout<<"stopped\n";return 0; }
    if (opt=="--quit" || opt=="--cancel") return 0;
    if (opt!="--toggle" && opt!="--annotate" && opt!="--background" && !opt.empty() &&
        opt.rfind("--tab=",0) && opt.rfind("--theme=",0)) return 2;
    g_setenv("LOCALAPPDATA",cfg.c_str(),TRUE);
    g_setenv("VOCO_ACTION",opt.c_str(),TRUE);
    if(auto *file=g_getenv("FONTCONFIG_FILE")) g_setenv("VOCO_FONTCONFIG_PREVIOUS",file,TRUE);
    else g_unsetenv("VOCO_FONTCONFIG_PREVIOUS");
    g_setenv("FONTCONFIG_FILE",(base()+"/fonts.conf").c_str(),TRUE);
    auto path=base()+"/voco-ui";
    execv(path.c_str(),argv);
    perror("Voco");
    return 1;
}
