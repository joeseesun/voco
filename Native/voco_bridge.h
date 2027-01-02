// [INPUT]: 引用系统整数和尺寸类型。
// [OUTPUT]: 报告本机 NeuTTS 可用性。界面请求按票据传入超时秒数。事件 39 请求语境判定，事件 40 记录实际替换。共享词库导入导出接口。声明配置目录入口。声明应用候选查询。声明收纳篮开合键。同步标注截图范围。事件 38 绑定录音应用和场景。按会话读取模型。传递应用图标、精校和聊天标记。事件 37 单独返回 Windows 离线测试。声明设备列表和指定音色试听接口。声明本机纠错预览和候选提取入口。事件 36 用独立编号传递分段预览请求。事件 35 回传麦克风标识和显示名。同步预览开关。同步清屏和截图双击键。校验短词。删除最新记录时保留重试队列。事件 34 回传 桌面更新状态。声明目标架构查询。用编号回传界面请求。状态位 18 表示事件待取。声明终稿导出入口。状态位包含设置窗口可见性。同步音色与音量，提供试听。声明带编号的工具测试与模型查询、输入规则、应用选择、个人词典、朗读、整理、录音恢复、恢复目录访问、朗读组合键录入、收纳篮显隐和 Blood 调用的原生接口。
// [POS]: 识别请求与回调携带同一会话编号，避免串句。
// [PROTOCOL]: Update this header on change, then check AGENTS.md
#ifndef VOCO_BRIDGE_H
#define VOCO_BRIDGE_H

#include <stdint.h>
#include <stddef.h>

#ifdef __cplusplus
extern "C" {
#endif

// ---- Event IDs returned by voco_poll_event ----
#define VOCO_EV_NONE            0
#define VOCO_EV_SHOW_WINDOW     1
#define VOCO_EV_OPEN_SETTINGS   2
#define VOCO_EV_QUIT            3
#define VOCO_EV_TRANSCRIPT      4
#define VOCO_EV_AI_REQUEST      5  // 选区改写，携带会话编号
#define VOCO_EV_CLOUD_ASR_REQ   6
#define VOCO_EV_SPEAK_LAST      7
#define VOCO_EV_TOGGLE_ENABLED  8
#define VOCO_EV_TOGGLE_PASTE    9
#define VOCO_EV_SET_LANG        11
#define VOCO_EV_TTS_DONE        12
#define VOCO_EV_PERMS_CHANGED   13
#define VOCO_EV_CLEAR_HISTORY   14
#define VOCO_EV_SET_HOTKEY      15
#define VOCO_EV_RETRY_LAST      16
#define VOCO_EV_DL_PROGRESS     17
#define VOCO_EV_DL_DONE         18
#define VOCO_EV_SHELF_ADD       19
#define VOCO_EV_SHELF_REMOVE    20
#define VOCO_EV_SHELF_CLEAR     21
#define VOCO_EV_SHELF_TOGGLE    22
#define VOCO_EV_SHELF_AUTO_HIDE 24
#define VOCO_EV_PREPARE         25
#define VOCO_EV_LEARN           26
#define VOCO_EV_RENDER          28
#define VOCO_EV_READ_KEY        27
#define VOCO_EV_CLI_PROBE       29
#define VOCO_EV_CLI_FAILED      30
#define VOCO_EV_CLI_REVIEW      31
#define VOCO_EV_UI_HTTP         32
#define VOCO_EV_CRISP_JSON      33
#define VOCO_EV_UPDATER         34
#define VOCO_EV_INPUT           35
#define VOCO_EV_LIVE_POLISH     36
#define VOCO_EV_ASR_TEST        37
#define VOCO_EV_SCENE           38
#define VOCO_EV_CONTEXT         39
#define VOCO_EV_TERM_USED       40

// 连续收纳单独传入，开启时优先于普通输出。
enum { VOCO_OUTPUT_CLICK = 0, VOCO_OUTPUT_AUTO = 1 };

void voco_shelf_open(void);
int32_t voco_shelf_hotkey(const char *key);
void voco_shelf_sync(const char *path, const char *json, int32_t change);

// Local ASR wrappers (native/voco_asr.c)
const void *voco_asr_open(const char *model_path, const char *tokens_path, const char *language);
int32_t voco_asr_decode_pcm16(const void *handle, const int16_t *audio, int32_t count, char *out_buf, int32_t out_cap);
void voco_asr_close(const void *handle);

int32_t voco_tinyasr_decode_pcm16(const char *model_path, const char *vad_path, const char *lang, const char *hotwords, const int16_t *audio, int32_t count, char *out_buf, int32_t out_cap);
void voco_tinyasr_shutdown(void);

int32_t voco_cohere_decode_pcm16(const char *model_path, const char *runtime_dir, const char *lang, const char *hotwords, const int16_t *audio, int32_t count, char *out_buf, int32_t out_cap);
void voco_cohere_shutdown(void);

int32_t voco_file_magic_ok(const char *path, const char *engine);

// Async local ASR & model downloads (native/voco_mac.m)
void voco_local_asr_transcribe_async(int32_t session_id, const char *engine, const char *model_path, const char *runtime_dir, const char *lang, const char *hotwords, const char *fallback_text);
int32_t voco_asr_download_start(const char *model_id);
void voco_asr_download_cancel(const char *model_id);

// Runtime lifecycle
int32_t voco_mac_ping(void);
int32_t voco_has_neutts(void);
int32_t voco_apple_silicon(void);
void voco_init_runtime(uint64_t ui_host);
void voco_shutdown_runtime(void);
void voco_request_quit(void);
void voco_update_action(int32_t action);
int32_t voco_should_quit(void);
void voco_show_main_window(void);
void voco_hide_main_window(void);
void voco_set_window_theme(int32_t is_dark);
void voco_install_close_to_hide(void);
void voco_preview_sound(int32_t cue);
void voco_preview_style(int32_t style, int32_t cue);
int32_t voco_input_list(char *out, int32_t cap);
enum { VOCO_SHOT_SMART, VOCO_SHOT_WINDOW, VOCO_SHOT_REGION, VOCO_SHOT_SCREEN };

void voco_sync_config(
    int32_t enabled,
    const char *lang_code,
    int32_t output_mode,
    int32_t collect,
    int32_t shelf_auto_hide,
    int32_t hotkey_mode,      // 0=right_option, 1=left_option, 2=right_command, 3=fn, 4=right_control, 5=opt_space, 6=ctrl_space, 7=off, 8=left_command, 9=left_control, 10/11=左/右 Shift, 12/13=左/右 Alt
    int32_t hotkey_single_tap,
    int32_t annotation_hotkey, // 与 hotkey_mode 共用键码
    int32_t clear_hotkey,
    int32_t shot_hotkey,
    int32_t shot_scope,
    int32_t hold_ms,          // 0=off, 250, 350, 500, 800
    int32_t quick_button,     // 0=side, 1=middle, 2=off
    int32_t haptics_enabled,
    int32_t sound_enabled,
    int32_t sound_style,
    int32_t sound_level,
    int32_t mute_during_record,
    int32_t asr_backend_mode, // 0=sensevoice_builtin, 1=apple_only, 2=delegate_to_blood, 3=windows_local_only, 4=strict_sensevoice
    int32_t organize,
    int32_t learn,
    const char *learned_json,
    const char *proxy_url
);
void voco_writing_sync(const char *json);
int32_t voco_session_model(int32_t sid, int32_t translation, char *out, int32_t cap);
int32_t voco_rule_apps(char *out, int32_t cap);
int32_t voco_application_icon(const char *app, uint8_t *rgba, int32_t cap);
int32_t voco_pick_application(char *out, int32_t cap);
int32_t voco_lexicon_file(const char *data, char *out, int32_t cap);
int32_t voco_save_dictionary(const char *path, const char *json);
void voco_configure_recovery(const char *directory, int32_t enabled);
int32_t voco_open_config_folder(const char *path);
int32_t voco_open_recovery_folder(void);
int32_t voco_recovery_count(void);
int32_t voco_recovery_error(void);
void voco_retry_failed(int32_t index);
void voco_discard_latest(const char *next);
int32_t voco_term_answer(int32_t ticket, int32_t mask);
int32_t voco_agent_text(const char *before, const char *after, char *out, int32_t cap);
int32_t voco_valid_term(const char *word);
void voco_clear_audio(void);
enum { VOCO_DRAFT_PROOFREAD = 1, VOCO_DRAFT_CHAT = 2 };
int32_t voco_accept_draft(int32_t session_id, const char *text, int32_t flags);
void voco_export_history(const char *rows, int32_t pdf);
void voco_sync_history_json(const char *json_lines);

// Event queue (Blood polls on tick)
int32_t voco_poll_event(char *out_a, int32_t cap_a, char *out_b, int32_t cap_b, int32_t *out_int);
void voco_complete_ai(const char *text, const char *fallback_err);
void voco_complete_ai_for_session(int32_t session_id, const char *text, const char *fallback_err);
void voco_ai_http_async(
    int32_t session_id,
    const char *url,
    const char *headers_nl,
    const char *body,
    const char *proto,
    const char *fallback_text,
    int32_t timeout_sec
);
void voco_ai_cli_async(
    int32_t session_id,
    const char *exe_path,
    const char *args_json,
    const char *fallback_text,
    int32_t timeout_sec,
    int32_t probe
);
void voco_complete_cloud_asr(int32_t session_id, const char *text, const char *fallback_err);

int32_t voco_has_last_wav(void);
void voco_retry_last_audio(void);
int32_t voco_frontmost_bundle_id(char *out_buf, int32_t out_cap);
void voco_hud_toast(const char *msg);

// Permissions
int32_t voco_has_mic_permission(void);
int32_t voco_has_ax_permission(void);
int32_t voco_sensevoice_ready(void);
// 预览模式 0 关闭，1 原文，2 Mac 流式润色。空地址撤销本句后续请求。
void voco_preview_http(int32_t ticket, const char *url, const char *headers, const char *body);
void voco_sync_input(const char *uid, const char *name, int32_t preview);
void voco_pick_input(void);
void voco_request_mic_permission(void);
void voco_request_ax_permission(void);

// Keychain ("ai.qiaomu.voco")
int32_t voco_keychain_set(const char *account, const char *secret);
int32_t voco_keychain_get(const char *account, char *out_buf, int32_t out_cap);
int32_t voco_keychain_del(const char *account);
int32_t voco_keychain_has(const char *account);

// 空正文请求模型列表。回执携带正文、状态码和请求编号。
void voco_ui_http_async(int32_t ticket, const char *url, const char *headers, const char *body, int32_t timeout);
int32_t voco_clipboard_revision(void);
int32_t voco_copy_result(const char *text, int32_t revision);
void voco_cloud_asr_async(int32_t session_id, const char *url, const char *protocol,
                          const char *api_key, const char *model);

// Audio & TTS
void voco_tts_hotkey(const char *key);
int32_t voco_record_read_key(int32_t enabled);
void voco_tts_start(int32_t ticket, const char *fallback, const char *options, const char *secret, int32_t preview);
void voco_tts_stop(void);
int32_t voco_tts_is_speaking(void);

// System utilities
void voco_clipboard_set(const char *text);
int32_t voco_clipboard_get(char *out_buf, int32_t out_cap);
int32_t voco_list_dir_files(const char *dir_path, char *out_buf, int32_t out_cap);
void voco_open_url(const char *url);
void voco_reveal_app(void);
int32_t voco_scan_asr_files(const char *recent, char *out, int32_t cap);
int32_t voco_pick_asr_model(char *out, int32_t cap);
int32_t voco_test_asr(int32_t ticket, const char *profile, const char *terms);
int32_t voco_pick_executable(char *out_path, int32_t out_cap);
void voco_set_launch_at_login(int32_t enabled);
int32_t voco_set_app_icon(const char *png_path);
int32_t voco_resource_dir(char *out_path, int32_t out_cap);
int32_t voco_load_png_rgba(const char *png_path, uint8_t *out_rgba, int32_t max_bytes, int32_t *out_w, int32_t *out_h);
int32_t voco_get_status_code(void); // bit0=mic, bit1=ax, bit2=sensevoice, bit3=listening, bit4=speaking, bit5=finishing, bit6=ready, bit7=locked, bits8..15=level (0..100), bit16=语音标注, bit17=设置窗口可见, bit18=队列非空

#ifdef __cplusplus
}
#endif

#endif
