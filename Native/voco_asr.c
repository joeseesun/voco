// [INPUT]: 读取 16 kHz PCM、模型和语言，调用 SherpaONNX 与 TinyASR。
// [OUTPUT]: 返回转写字节数和 UTF-8 文本。失败时返回错误码。
// [POS]: 隔离识别引擎。录音和输入框操作留在原生窗口层。
// [PROTOCOL]: Update this header on change, then check AGENTS.md
#include "voco_bridge.h"
#include "c-api.h"
#include "tinyasr.h"
#include <ctype.h>
#include <dlfcn.h>
#include <math.h>
#include <pthread.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/stat.h>

// ---------------------------------------------------------------------------
// SenseVoice (SherpaONNX)
// ---------------------------------------------------------------------------
const void *voco_asr_open(const char *model_path, const char *tokens_path, const char *language) {
    if (!model_path || !tokens_path) return NULL;
    SherpaOnnxOfflineRecognizerConfig c = {0};
    c.feat_config.sample_rate = 16000;
    c.feat_config.feature_dim = 80;
    c.model_config.sense_voice.model = model_path;
    c.model_config.sense_voice.language = language ? language : "auto";
    c.model_config.sense_voice.use_itn = 1;
    c.model_config.tokens = tokens_path;
    c.model_config.provider = "cpu";
    c.model_config.num_threads = 4;
    c.decoding_method = "greedy_search";
    return SherpaOnnxCreateOfflineRecognizer(&c);
}

int32_t voco_asr_decode_pcm16(const void *handle, const int16_t *audio, int32_t count, char *out_buf, int32_t out_cap) {
    if (!handle || !audio || !out_buf || out_cap <= 1 || count < 1600 || count > 480000) return -1;
    const SherpaOnnxOfflineStream *stream = SherpaOnnxCreateOfflineStream(handle);
    if (!stream) return -1;
    float *samples = (float *)calloc((size_t)count + 2400, sizeof(float));
    int32_t written = -1;
    if (samples) {
        for (int32_t i = 0; i < count; i++) samples[i] = audio[i] / 32768.0f;
        SherpaOnnxAcceptWaveformOffline(stream, 16000, samples, count + 2400);
        SherpaOnnxDecodeOfflineStream(handle, stream);
        const SherpaOnnxOfflineRecognizerResult *r = SherpaOnnxGetOfflineStreamResult(stream);
        if (r && r->text) {
            size_t len = strlen(r->text);
            if ((int32_t)len >= out_cap) len = (size_t)(out_cap - 1);
            memcpy(out_buf, r->text, len);
            out_buf[len] = '\0';
            written = (int32_t)len;
        }
        if (r) SherpaOnnxDestroyOfflineRecognizerResult(r);
        free(samples);
    }
    SherpaOnnxDestroyOfflineStream(stream);
    return written;
}

void voco_asr_close(const void *handle) {
    if (handle) SherpaOnnxDestroyOfflineRecognizer(handle);
}

// ---------------------------------------------------------------------------
// Shared String / Buffer Helpers
// ---------------------------------------------------------------------------
static void voco_write_str(char *out_buf, int32_t out_cap, const char *msg) {
    if (!out_buf || out_cap <= 0) return;
    if (!msg) {
        out_buf[0] = '\0';
        return;
    }
    size_t len = strlen(msg);
    if ((int32_t)len >= out_cap) len = (size_t)(out_cap - 1);
    while (len > 0 && (((unsigned char)msg[len]) & 0xC0) == 0x80) len--;
    memcpy(out_buf, msg, len);
    out_buf[len] = '\0';
}

static bool voco_buf_append(char *dst, int32_t cap, int32_t *pos, const char *src, size_t len) {
    if (!dst || !pos || cap <= 1) return false;
    if (*pos >= cap - 1) return false;
    size_t avail = (size_t)(cap - 1 - *pos);
    if (len > avail) len = avail;
    if (len > 0) {
        memcpy(dst + *pos, src, len);
        *pos += (int32_t)len;
    }
    dst[*pos] = '\0';
    return true;
}

static void voco_buf_append_utf8(char *dst, int32_t cap, int32_t *pos, uint32_t cp) {
    char tmp[4];
    size_t n = 0;
    if (cp < 0x80u) {
        tmp[0] = (char)cp;
        n = 1;
    } else if (cp < 0x800u) {
        tmp[0] = (char)(0xC0u | (cp >> 6));
        tmp[1] = (char)(0x80u | (cp & 0x3Fu));
        n = 2;
    } else if (cp < 0x10000u) {
        tmp[0] = (char)(0xE0u | (cp >> 12));
        tmp[1] = (char)(0x80u | ((cp >> 6) & 0x3Fu));
        tmp[2] = (char)(0x80u | (cp & 0x3Fu));
        n = 3;
    } else if (cp <= 0x10FFFFu) {
        tmp[0] = (char)(0xF0u | (cp >> 18));
        tmp[1] = (char)(0x80u | ((cp >> 12) & 0x3Fu));
        tmp[2] = (char)(0x80u | ((cp >> 6) & 0x3Fu));
        tmp[3] = (char)(0x80u | (cp & 0x3Fu));
        n = 4;
    }
    if (n > 0) voco_buf_append(dst, cap, pos, tmp, n);
}

static void voco_trim_inplace(char *s) {
    if (!s) return;
    size_t len = strlen(s);
    size_t start = 0;
    while (start < len && isspace((unsigned char)s[start])) start++;
    size_t end = len;
    while (end > start && isspace((unsigned char)s[end - 1])) end--;
    if (start > 0 && end > start) memmove(s, s + start, end - start);
    s[end - start] = '\0';
}

static bool voco_eq_ci(const char *a, const char *b) {
    return a && b && strcasecmp(a, b) == 0;
}

static bool voco_starts_with_ci(const char *s, const char *prefix) {
    if (!s || !prefix) return false;
    size_t pl = strlen(prefix);
    return strncasecmp(s, prefix, pl) == 0;
}

// ---------------------------------------------------------------------------
// File Magic Validation
// ---------------------------------------------------------------------------
int32_t voco_file_magic_ok(const char *path, const char *engine) {
    if (!path || !path[0] || !engine || !engine[0]) return 0;
    struct stat st;
    if (stat(path, &st) != 0 || !S_ISREG(st.st_mode)) return 0;
    uint64_t sz = (uint64_t)st.st_size;

    if (strcmp(engine, "cohere") == 0) {
        return sz == 527797280ULL ? 1 : 0;
    }

    FILE *fp = fopen(path, "rb");
    if (!fp) return 0;
    unsigned char magic[4] = {0};
    size_t n = fread(magic, 1, 4, fp);
    fclose(fp);
    if (n != 4) return 0;

    if (strcmp(engine, "tinyasr") == 0) {
        if (sz < 20ULL * 1048576ULL) return 0;
        if (magic[0] == 'T' && magic[1] == 'Z' && magic[2] == 'F' &&
            magic[3] >= '1' && magic[3] <= '7') {
            return 1;
        }
        return 0;
    }
    if (strcmp(engine, "qwen3") == 0) {
        return (sz >= 300ULL * 1048576ULL && memcmp(magic, "GGUF", 4) == 0) ? 1 : 0;
    }
    if (strcmp(engine, "paraformer") == 0 || strcmp(engine, "sensevoice-gguf") == 0) {
        return (sz >= 60ULL * 1048576ULL && memcmp(magic, "GGUF", 4) == 0) ? 1 : 0;
    }
    if (strcmp(engine, "whisper") == 0) {
        if (sz < 20ULL * 1048576ULL) return 0;
        if (memcmp(magic, "lmgg", 4) == 0 || memcmp(magic, "ggjt", 4) == 0 || memcmp(magic, "GGUF", 4) == 0) {
            return 1;
        }
        return 0;
    }
    return 0;
}

// ---------------------------------------------------------------------------
// TinyASR Engine (pure Rust staticlib via include/tinyasr.h)
// ---------------------------------------------------------------------------
static pthread_mutex_t g_tiny_mu = PTHREAD_MUTEX_INITIALIZER;
static char g_tiny_model_path[1024] = {0};
static char g_tiny_vad_path[1024] = {0};
static tinyasr_models *g_tiny_models = NULL;

static const char *voco_tinyasr_norm_lang(const char *req) {
    if (!req || !req[0]) return "";
    if (voco_eq_ci(req, "zh") || voco_eq_ci(req, "zh-cn") || voco_eq_ci(req, "zh_cn") ||
        voco_eq_ci(req, "zh-sg") || voco_eq_ci(req, "zh-hans")) {
        return "zh-Hans";
    }
    if (voco_eq_ci(req, "zh-tw") || voco_eq_ci(req, "zh_tw") || voco_eq_ci(req, "zh-hk") ||
        voco_eq_ci(req, "zh-mo") || voco_eq_ci(req, "zh-hant")) {
        return "zh-Hant";
    }
    if (voco_eq_ci(req, "en") || voco_eq_ci(req, "en-us") || voco_eq_ci(req, "en_us") ||
        voco_eq_ci(req, "en-gb") || voco_eq_ci(req, "en-au")) {
        return "en";
    }
    return req;
}

static const char *voco_tinyasr_resolve_lang(const tinyasr_models *m, const char *req_lang) {
    uint32_t cnt = tinyasr_lang_count(m);
    if (cnt == 0) return "en";

    const char *norm = voco_tinyasr_norm_lang(req_lang);
    if (norm[0] && !voco_eq_ci(norm, "auto")) {
        for (uint32_t i = 0; i < cnt; i++) {
            const char *c = tinyasr_lang(m, i);
            if (voco_eq_ci(c, norm)) return c;
        }
        // Base tag match (e.g. "zh" -> "zh-Hans", "en" -> "en")
        const char *dash = strchr(norm, '-');
        if (!dash) dash = strchr(norm, '_');
        size_t base_len = dash ? (size_t)(dash - norm) : strlen(norm);
        for (uint32_t i = 0; i < cnt; i++) {
            const char *c = tinyasr_lang(m, i);
            if (!c) continue;
            const char *cd = strchr(c, '-');
            if (!cd) cd = strchr(c, '_');
            size_t cb = cd ? (size_t)(cd - c) : strlen(c);
            if (cb == base_len && strncasecmp(c, norm, base_len) == 0) return c;
        }
    }

    // If model is Chinese-only, default to zh-Hans
    bool all_zh = true;
    const char *zh_hans = NULL;
    for (uint32_t i = 0; i < cnt; i++) {
        const char *c = tinyasr_lang(m, i);
        if (!voco_starts_with_ci(c, "zh")) all_zh = false;
        if (voco_eq_ci(c, "zh-Hans")) zh_hans = c;
    }
    if (all_zh && zh_hans) return zh_hans;
    const char *first = tinyasr_lang(m, 0);
    return first ? first : "en";
}

static int hex_val(char c) {
    if (c >= '0' && c <= '9') return c - '0';
    if (c >= 'a' && c <= 'f') return c - 'a' + 10;
    if (c >= 'A' && c <= 'F') return c - 'A' + 10;
    return -1;
}

static const char *parse_hex4(const char *p, uint32_t *out) {
    uint32_t v = 0;
    for (int i = 0; i < 4; i++) {
        int h = hex_val(p[i]);
        if (h < 0) return NULL;
        v = (v << 4) | (uint32_t)h;
    }
    *out = v;
    return p + 4;
}

// Appends words from a tinyasr_file_next JSON array: [{"text":"...","start":...,"end":...,"join":true},...]
static void voco_tinyasr_append_words_json(const char *json, char *out_buf, int32_t out_cap, int32_t *pos) {
    if (!json || !out_buf || !pos) return;
    const char *p = json;
    while (*p) {
        while (*p && *p != '{') p++;
        if (!*p) break;
        p++; // skip '{'

        char word_buf[2048];
        int32_t wpos = 0;
        word_buf[0] = '\0';
        bool has_text = false;
        bool join = false;

        while (*p && *p != '}') {
            while (*p && (isspace((unsigned char)*p) || *p == ',')) p++;
            if (*p == '}' || !*p) break;
            if (*p != '"') {
                p++;
                continue;
            }
            p++; // key start
            char key[64];
            size_t kl = 0;
            while (*p && *p != '"') {
                if (*p == '\\' && p[1]) p++;
                if (kl < sizeof(key) - 1) key[kl++] = *p;
                p++;
            }
            key[kl] = '\0';
            if (*p == '"') p++;
            while (*p && (isspace((unsigned char)*p) || *p == ':')) p++;

            if (strcmp(key, "text") == 0 && *p == '"') {
                has_text = true;
                p++; // skip opening quote
                while (*p && *p != '"') {
                    if (*p == '\\' && p[1]) {
                        p++;
                        char esc = *p++;
                        if (esc == '"' || esc == '\\' || esc == '/') {
                            voco_buf_append(word_buf, (int32_t)sizeof(word_buf), &wpos, &esc, 1);
                        } else if (esc == 'n') {
                            char nl = '\n';
                            voco_buf_append(word_buf, (int32_t)sizeof(word_buf), &wpos, &nl, 1);
                        } else if (esc == 'r') {
                            // skip CR
                        } else if (esc == 't') {
                            char tab = '\t';
                            voco_buf_append(word_buf, (int32_t)sizeof(word_buf), &wpos, &tab, 1);
                        } else if (esc == 'u') {
                            uint32_t cp = 0;
                            const char *after = parse_hex4(p, &cp);
                            if (after) {
                                p = after;
                                if (cp >= 0xD800u && cp <= 0xDBFFu && p[0] == '\\' && p[1] == 'u') {
                                    uint32_t low = 0;
                                    const char *after2 = parse_hex4(p + 2, &low);
                                    if (after2 && low >= 0xDC00u && low <= 0xDFFFu) {
                                        cp = 0x10000u + (((cp - 0xD800u) << 10) | (low - 0xDC00u));
                                        p = after2;
                                    }
                                }
                                voco_buf_append_utf8(word_buf, (int32_t)sizeof(word_buf), &wpos, cp);
                            }
                        }
                    } else {
                        voco_buf_append(word_buf, (int32_t)sizeof(word_buf), &wpos, p, 1);
                        p++;
                    }
                }
                if (*p == '"') p++;
            } else if (strcmp(key, "join") == 0) {
                if (strncmp(p, "true", 4) == 0) {
                    join = true;
                    p += 4;
                } else if (strncmp(p, "false", 5) == 0) {
                    join = false;
                    p += 5;
                }
            } else if (*p == '"') {
                p++;
                while (*p && *p != '"') {
                    if (*p == '\\' && p[1]) p++;
                    p++;
                }
                if (*p == '"') p++;
            } else {
                while (*p && *p != ',' && *p != '}') p++;
            }
        }
        if (*p == '}') p++;

        if (has_text && wpos > 0) {
            if (*pos > 0 && !join) {
                char prev = out_buf[*pos - 1];
                if (prev != ' ' && prev != '\n' && prev != '\t') {
                    char sp = ' ';
                    voco_buf_append(out_buf, out_cap, pos, &sp, 1);
                }
            }
            voco_buf_append(out_buf, out_cap, pos, word_buf, (size_t)wpos);
        }
    }
}

static size_t voco_trim_lead_silence_offset(const float *samples, size_t count) {
    const size_t win = 160;       // 10ms @ 16kHz
    const size_t lead_keep = 1920; // 120ms pre-roll (prevents TinyASR >=300ms silence drop bug)
    if (count < win) return 0;
    size_t onset = count;
    for (size_t off = 0; off + win <= count; off += win) {
        double sum_sq = 0.0;
        float peak = 0.0f;
        for (size_t i = 0; i < win; i++) {
            float v = samples[off + i];
            float a = fabsf(v);
            if (a > peak) peak = a;
            sum_sq += (double)v * (double)v;
        }
        float rms = (float)sqrt(sum_sq / (double)win);
        if (rms >= 0.008f || peak >= 0.02f) {
            onset = off;
            break;
        }
    }
    if (onset >= count) return 0;
    return (onset > lead_keep) ? (onset - lead_keep) : 0;
}

int32_t voco_tinyasr_decode_pcm16(
    const char *model_path,
    const char *vad_path,
    const char *lang,
    const char *hotwords,
    const int16_t *audio,
    int32_t count,
    char *out_buf,
    int32_t out_cap
) {
    if (!out_buf || out_cap <= 1) return -1;
    out_buf[0] = '\0';
    if (!model_path || !model_path[0] || !vad_path || !vad_path[0] || !audio || count < 1600) {
        voco_write_str(out_buf, out_cap, "TinyASR 参数无效或录音过短");
        return -1;
    }

    pthread_mutex_lock(&g_tiny_mu);
    if (!g_tiny_models ||
        strcmp(g_tiny_model_path, model_path) != 0 ||
        strcmp(g_tiny_vad_path, vad_path) != 0) {
        if (g_tiny_models) {
            tinyasr_free(g_tiny_models);
            g_tiny_models = NULL;
            g_tiny_model_path[0] = '\0';
            g_tiny_vad_path[0] = '\0';
        }
        char err[512] = {0};
        tinyasr_models *m = tinyasr_load_file(model_path, vad_path, err, sizeof(err));
        if (!m) {
            pthread_mutex_unlock(&g_tiny_mu);
            char msg[600];
            snprintf(msg, sizeof(msg), "加载 TinyASR 失败：%s", err[0] ? err : "模型或 VAD 无效");
            voco_write_str(out_buf, out_cap, msg);
            return -1;
        }
        tinyasr_set_threads(m, 4);
        g_tiny_models = m;
        strncpy(g_tiny_model_path, model_path, sizeof(g_tiny_model_path) - 1);
        strncpy(g_tiny_vad_path, vad_path, sizeof(g_tiny_vad_path) - 1);
    }

    const char *chosen_lang = voco_tinyasr_resolve_lang(g_tiny_models, lang);
    char ferr[512] = {0};
    tinyasr_file *tf = tinyasr_file_new(g_tiny_models, chosen_lang, 0, ferr, sizeof(ferr));
    if (!tf) {
        pthread_mutex_unlock(&g_tiny_mu);
        char msg[600];
        snprintf(msg, sizeof(msg), "初始化 TinyASR 失败：%s", ferr[0] ? ferr : chosen_lang);
        voco_write_str(out_buf, out_cap, msg);
        return -1;
    }

    if (hotwords && hotwords[0]) {
        tinyasr_file_set_context(tf, hotwords, NULL, NULL, 0.0f);
    }

    size_t total = (size_t)count;
    float *pcm = (float *)malloc(total * sizeof(float));
    if (!pcm) {
        tinyasr_file_free(tf);
        pthread_mutex_unlock(&g_tiny_mu);
        voco_write_str(out_buf, out_cap, "TinyASR 内存分配失败");
        return -1;
    }
    for (size_t i = 0; i < total; i++) {
        pcm[i] = (float)audio[i] / 32768.0f;
    }

    size_t start_off = voco_trim_lead_silence_offset(pcm, total);
    const float *trimmed = pcm + start_off;
    size_t trimmed_len = total - start_off;

    int32_t out_pos = 0;
    const size_t chunk_sz = 5u * 16000u;
    size_t idx = 0;
    while (idx < trimmed_len) {
        size_t take = trimmed_len - idx;
        if (take > chunk_sz) take = chunk_sz;
        tinyasr_file_push(tf, trimmed + idx, take);
        idx += take;
        const char *seg_json;
        while ((seg_json = tinyasr_file_next(tf)) != NULL) {
            voco_tinyasr_append_words_json(seg_json, out_buf, out_cap, &out_pos);
        }
    }
    tinyasr_file_finish(tf);
    const char *seg_json;
    while ((seg_json = tinyasr_file_next(tf)) != NULL) {
        voco_tinyasr_append_words_json(seg_json, out_buf, out_cap, &out_pos);
    }

    free(pcm);
    tinyasr_file_free(tf);
    pthread_mutex_unlock(&g_tiny_mu);

    voco_trim_inplace(out_buf);
    return (int32_t)strlen(out_buf);
}

void voco_tinyasr_shutdown(void) {
    pthread_mutex_lock(&g_tiny_mu);
    if (g_tiny_models) {
        tinyasr_free(g_tiny_models);
        g_tiny_models = NULL;
    }
    g_tiny_model_path[0] = '\0';
    g_tiny_vad_path[0] = '\0';
    pthread_mutex_unlock(&g_tiny_mu);
}

// ---------------------------------------------------------------------------
// Cohere Transcribe 2.0 Nano (transcribe.cpp v0.6.0 via dlopen)
// ---------------------------------------------------------------------------
typedef struct {
    uint64_t size;
    int32_t backend;
    void *device;
    bool no_mmap;
    bool metadata_only;
} VocoCohereLoad;

typedef struct {
    uint64_t size;
    int32_t threads;
    int32_t kv_type;
    int32_t context;
} VocoCohereSession;

typedef struct {
    uint64_t size;
    int32_t task;
    int32_t timestamps;
    int32_t pnc;
    int32_t itn;
    int32_t diarize;
    const char *language;
    const char *target;
    bool special;
    const void *family;
    int32_t drafts;
    const char *const *vocab;
    int32_t n_vocab;
    const char *prompt;
    const char *prefix;
    int32_t style;
} VocoCohereRun;

typedef struct {
    uint64_t size;
    int64_t start_ms;
    int64_t end_ms;
    int32_t segment;
    int32_t first_token;
    int32_t n_tokens;
    const char *text;
} VocoCohereWord;

typedef size_t (*CohereStructSizeFn)(int32_t);
typedef int32_t (*CohereInitBackendsFn)(const char *);
typedef void (*CohereLoadInitFn)(VocoCohereLoad *);
typedef void (*CohereSessionInitFn)(VocoCohereSession *);
typedef void (*CohereRunInitFn)(VocoCohereRun *);
typedef int32_t (*CohereOpenFn)(const char *, const VocoCohereLoad *, const VocoCohereSession *, void **);
typedef void (*CohereFreeFn)(void *);
typedef int32_t (*CohereRunFn)(void *, const float *, int32_t, const VocoCohereRun *);
typedef const char *(*CohereReadFn)(const void *);
typedef const char *(*CohereStatusStrFn)(int32_t);

static pthread_mutex_t g_cohere_mu = PTHREAD_MUTEX_INITIALIZER;
static void *g_cohere_dylib = NULL;
static void *g_cohere_handle = NULL;
static char g_cohere_rt_dir[1024] = {0};
static char g_cohere_model_path[1024] = {0};
static bool g_cohere_use_ctx = true;
static CohereStructSizeFn g_ch_struct_size = NULL;
static CohereInitBackendsFn g_ch_init_backends = NULL;
static CohereLoadInitFn g_ch_load_init = NULL;
static CohereSessionInitFn g_ch_session_init = NULL;
static CohereRunInitFn g_ch_run_init = NULL;
static CohereOpenFn g_ch_open = NULL;
static CohereFreeFn g_ch_free = NULL;
static CohereRunFn g_ch_run = NULL;
static CohereReadFn g_ch_text = NULL;
static CohereStatusStrFn g_ch_status_str = NULL;

static void voco_cohere_close_locked(void) {
    if (g_cohere_handle && g_ch_free) {
        g_ch_free(g_cohere_handle);
        g_cohere_handle = NULL;
    }
    g_cohere_model_path[0] = '\0';
}

static void voco_cohere_unload_all_locked(void) {
    voco_cohere_close_locked();
    if (g_cohere_dylib) {
        dlclose(g_cohere_dylib);
        g_cohere_dylib = NULL;
    }
    g_cohere_rt_dir[0] = '\0';
    g_ch_struct_size = NULL;
    g_ch_init_backends = NULL;
    g_ch_load_init = NULL;
    g_ch_session_init = NULL;
    g_ch_run_init = NULL;
    g_ch_open = NULL;
    g_ch_free = NULL;
    g_ch_run = NULL;
    g_ch_text = NULL;
    g_ch_status_str = NULL;
}

static int voco_cohere_split_vocab(const char *hotwords, char *storage, size_t storage_cap, const char **ptrs, int max_ptrs) {
    if (!hotwords || !hotwords[0] || !storage || storage_cap < 4 || !ptrs || max_ptrs <= 0) return 0;
    size_t len = strlen(hotwords);
    if (len >= storage_cap) len = storage_cap - 1;
    memcpy(storage, hotwords, len);
    storage[len] = '\0';
    int n = 0;
    char *cur = storage;
    while (*cur && n < max_ptrs) {
        while (*cur && (*cur == ',' || *cur == ';' || isspace((unsigned char)*cur))) cur++;
        if (!*cur) break;
        char *start = cur;
        while (*cur && *cur != ',' && *cur != ';' && *cur != '\n') cur++;
        char *end = cur;
        if (*cur) {
            *cur = '\0';
            cur++;
        }
        while (end > start && isspace((unsigned char)end[-1])) {
            end[-1] = '\0';
            end--;
        }
        if (!start[0]) continue;
        // Skip replacement rules "wrong=>right", take right side
        char *arrow = strstr(start, "=>");
        if (arrow) {
            start = arrow + 2;
            while (*start && isspace((unsigned char)*start)) start++;
            if (!start[0]) continue;
        }
        ptrs[n++] = start;
    }
    return n;
}

int32_t voco_cohere_decode_pcm16(
    const char *model_path,
    const char *runtime_dir,
    const char *lang,
    const char *hotwords,
    const int16_t *audio,
    int32_t count,
    char *out_buf,
    int32_t out_cap
) {
    if (!out_buf || out_cap <= 1) return -1;
    out_buf[0] = '\0';
    if (!model_path || !model_path[0] || !runtime_dir || !runtime_dir[0] || !audio || count < 1600) {
        voco_write_str(out_buf, out_cap, "Cohere 参数无效或录音过短");
        return -1;
    }

    pthread_mutex_lock(&g_cohere_mu);
    if (!g_cohere_dylib || strcmp(g_cohere_rt_dir, runtime_dir) != 0) {
        voco_cohere_unload_all_locked();
        char lib_path[1200];
        snprintf(lib_path, sizeof(lib_path), "%s/libtranscribe.dylib", runtime_dir);
        void *lib = dlopen(lib_path, RTLD_NOW | RTLD_LOCAL);
        if (!lib) {
            const char *derr = dlerror();
            pthread_mutex_unlock(&g_cohere_mu);
            char msg[600];
            snprintf(msg, sizeof(msg), "无法加载 Cohere 引擎：%s", derr ? derr : lib_path);
            voco_write_str(out_buf, out_cap, msg);
            return -1;
        }

        g_ch_struct_size = (CohereStructSizeFn)dlsym(lib, "transcribe_abi_struct_size");
        g_ch_init_backends = (CohereInitBackendsFn)dlsym(lib, "transcribe_init_backends");
        g_ch_load_init = (CohereLoadInitFn)dlsym(lib, "transcribe_model_load_params_init");
        g_ch_session_init = (CohereSessionInitFn)dlsym(lib, "transcribe_session_params_init");
        g_ch_run_init = (CohereRunInitFn)dlsym(lib, "transcribe_run_params_init");
        g_ch_open = (CohereOpenFn)dlsym(lib, "transcribe_open");
        g_ch_free = (CohereFreeFn)dlsym(lib, "transcribe_session_free");
        g_ch_run = (CohereRunFn)dlsym(lib, "transcribe_run");
        g_ch_text = (CohereReadFn)dlsym(lib, "transcribe_full_text");
        g_ch_status_str = (CohereStatusStrFn)dlsym(lib, "transcribe_status_string");
        g_cohere_dylib = lib;

        if (!g_ch_struct_size || !g_ch_init_backends || !g_ch_load_init ||
            !g_ch_session_init || !g_ch_run_init || !g_ch_open ||
            !g_ch_free || !g_ch_run || !g_ch_text) {
            voco_cohere_unload_all_locked();
            pthread_mutex_unlock(&g_cohere_mu);
            voco_write_str(out_buf, out_cap, "Cohere 运行库缺少必要接口");
            return -1;
        }

        if (g_ch_struct_size(0) != sizeof(VocoCohereLoad) ||
            g_ch_struct_size(1) != sizeof(VocoCohereSession) ||
            g_ch_struct_size(2) != sizeof(VocoCohereRun) ||
            g_ch_struct_size(7) != sizeof(VocoCohereWord)) {
            voco_cohere_unload_all_locked();
            pthread_mutex_unlock(&g_cohere_mu);
            voco_write_str(out_buf, out_cap, "Cohere 引擎 ABI 版本不匹配");
            return -1;
        }

        if (g_ch_init_backends(runtime_dir) != 0) {
            voco_cohere_unload_all_locked();
            pthread_mutex_unlock(&g_cohere_mu);
            voco_write_str(out_buf, out_cap, "无法初始化 Cohere 计算后端");
            return -1;
        }
        strncpy(g_cohere_rt_dir, runtime_dir, sizeof(g_cohere_rt_dir) - 1);
    }

    if (!g_cohere_handle || strcmp(g_cohere_model_path, model_path) != 0) {
        voco_cohere_close_locked();
        VocoCohereLoad load = {0};
        VocoCohereSession sess = {0};
        g_ch_load_init(&load);
        g_ch_session_init(&sess);
        sess.threads = 4;
        void *handle = NULL;
        int32_t rc = g_ch_open(model_path, &load, &sess, &handle);
        if (rc == 8) { // STATUS_BACKEND_ERROR -> fallback to CPU
            load.backend = 1;
            handle = NULL;
            rc = g_ch_open(model_path, &load, &sess, &handle);
        }
        if (rc != 0 || !handle) {
            pthread_mutex_unlock(&g_cohere_mu);
            char msg[256];
            snprintf(msg, sizeof(msg), "无法打开 Cohere 模型（%d）", rc);
            voco_write_str(out_buf, out_cap, msg);
            return -1;
        }
        g_cohere_handle = handle;
        g_cohere_use_ctx = true;
        strncpy(g_cohere_model_path, model_path, sizeof(g_cohere_model_path) - 1);
    }

    size_t total = (size_t)count;
    float *pcm = (float *)malloc(total * sizeof(float));
    if (!pcm) {
        pthread_mutex_unlock(&g_cohere_mu);
        voco_write_str(out_buf, out_cap, "Cohere 内存分配失败");
        return -1;
    }
    for (size_t i = 0; i < total; i++) {
        pcm[i] = (float)audio[i] / 32768.0f;
    }

    const char *eff_lang = (lang && lang[0] && strcmp(lang, "auto") != 0) ? lang : NULL;
    char vocab_storage[2048];
    const char *vocab_ptrs[40];
    int n_vocab = voco_cohere_split_vocab(hotwords, vocab_storage, sizeof(vocab_storage), vocab_ptrs, 40);

    const size_t chunk_max = 20u * 16000u;
    int32_t out_pos = 0;
    size_t off = 0;
    int32_t last_err = 0;

    while (off < total) {
        size_t take = total - off;
        if (take > chunk_max) take = chunk_max;
        if (take < 1600) break;

        VocoCohereRun params = {0};
        g_ch_run_init(&params);
        params.task = 0;
        params.timestamps = 0;
        params.style = 2;
        params.language = eff_lang;
        bool used_ctx = g_cohere_use_ctx && n_vocab > 0;
        if (used_ctx) {
            params.vocab = vocab_ptrs;
            params.n_vocab = n_vocab;
        }

        int32_t rc = g_ch_run(g_cohere_handle, pcm + off, (int32_t)take, &params);
        bool recoverable = (rc == 17 || rc == 18 || rc == 19 || rc == 21);
        if (rc != 0 && !recoverable && used_ctx) {
            g_cohere_use_ctx = false;
            VocoCohereRun plain = {0};
            g_ch_run_init(&plain);
            plain.task = 0;
            plain.timestamps = 0;
            plain.style = 2;
            plain.language = eff_lang;
            rc = g_ch_run(g_cohere_handle, pcm + off, (int32_t)take, &plain);
        }

        if (rc == 0) {
            const char *txt = g_ch_text(g_cohere_handle);
            if (txt && txt[0]) {
                while (*txt && isspace((unsigned char)*txt)) txt++;
                size_t tl = strlen(txt);
                while (tl > 0 && isspace((unsigned char)txt[tl - 1])) tl--;
                if (tl > 0) {
                    if (out_pos > 0) {
                        char sp = ' ';
                        voco_buf_append(out_buf, out_cap, &out_pos, &sp, 1);
                    }
                    voco_buf_append(out_buf, out_cap, &out_pos, txt, tl);
                }
            }
        } else if (rc != 21) { // ignore AUDIO_TOO_SHORT
            last_err = rc;
        }
        off += take;
    }

    free(pcm);
    if (out_pos == 0 && last_err != 0) {
        const char *detail = g_ch_status_str ? g_ch_status_str(last_err) : NULL;
        pthread_mutex_unlock(&g_cohere_mu);
        char msg[320];
        if (detail && detail[0]) {
            snprintf(msg, sizeof(msg), "Cohere 识别失败：%s（%d）", detail, last_err);
        } else {
            snprintf(msg, sizeof(msg), "Cohere 识别失败（%d）", last_err);
        }
        voco_write_str(out_buf, out_cap, msg);
        return -1;
    }

    pthread_mutex_unlock(&g_cohere_mu);
    voco_trim_inplace(out_buf);
    return (int32_t)strlen(out_buf);
}

void voco_cohere_shutdown(void) {
    pthread_mutex_lock(&g_cohere_mu);
    voco_cohere_unload_all_locked();
    pthread_mutex_unlock(&g_cohere_mu);
}
