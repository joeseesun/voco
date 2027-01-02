// [INPUT]: 两端主线程按原文顺序提供已通过词边界检查的词对。
// [OUTPUT]: 合并同一段的歧义候选。返回仅对本段有效的选择位。终稿只上报实际命中的词。
// [POS]: 不联网，不等待模型。Blood 校验授权和回复。仅在录音期间发起请求。
// [PROTOCOL]: Update this header on change, then check AGENTS.md
#pragma once
#include <stdint.h>
#include <string.h>
#include <time.h>

enum { VOCO_LOOKUP, VOCO_PREVIEW, VOCO_FINAL, VOCO_DISPLAY };
typedef struct {
    char text[2049], choices[2049];
    int ticket, mask, sent;
    double changed, lastSent;
} VocoTermContext;
static VocoTermContext voco_context;
static int voco_context_serial;
static void voco_context_clear(void) {
    memset(&voco_context,0,sizeof(voco_context));
}
static int voco_context_reply(int ticket,int mask) {
    if (ticket<=0 || ticket!=voco_context.ticket || !voco_context.sent) return 0;
    if (mask>=0) voco_context.mask=mask;
    return 1;
}
// 尾部标点由不同识别器补齐。正文任何变化均要求重新判断。
static size_t voco_context_length(const char *text) {
    size_t n=strlen(text);
    while (n) {
        if (strchr(" \r\n\t.,?!",text[n-1])) { --n; continue; }
        if (n>=3 && (!memcmp(text+n-3,"。",3) || !memcmp(text+n-3,"？",3) ||
            !memcmp(text+n-3,"！",3) || !memcmp(text+n-3,"，",3))) { n-=3; continue; }
        break;
    }
    return n;
}
// 忽略识别器对英文大小写及中文边界空格的差异。保留英文单词之间的空格。
static unsigned char voco_fold_ascii(unsigned char c) {
    return c>='A' && c<='Z' ? (unsigned char)(c+32) : c;
}
static int voco_context_equal(const char *a, size_t n, const char *b) {
    size_t i=0,j=0;
    while (i<n && b[j]) {
        if (a[i]==' ' && ((i && (unsigned char)a[i-1]>=128) || (unsigned char)a[i+1]>=128)) { ++i; continue; }
        if (b[j]==' ' && ((j && (unsigned char)b[j-1]>=128) || (unsigned char)b[j+1]>=128)) { ++j; continue; }
        if (voco_fold_ascii(a[i++])!=voco_fold_ascii(b[j++])) return 0;
    }
    return i==n && !b[j];
}
typedef struct {
    int phase, count, equal;
    size_t length, usedSize, choiceSize;
    char choices[2049], used[4097];
} VocoTermScan;
static void voco_scan_start(VocoTermScan *s,int phase,const char *text) {
    s->phase=phase;
    s->count=0;
    s->choiceSize=s->usedSize=0;
    s->choices[0]=s->used[0]=0;
    s->length=voco_context_length(text);
    s->equal=voco_context.ticket && voco_context_equal(text,s->length,voco_context.text);
}
static int voco_append_term(char *list,size_t cap,size_t *length,const char *word) {
    size_t n=strlen(word);
    if (n+*length+2>cap || !n || strchr(word,'\n')) return 0;
    if (*length) list[(*length)++]='\n';
    memcpy(list+*length,word,n+1);
    *length+=n;
    return 1;
}
static int voco_use_term(VocoTermScan *s,const char *word,int judge) {
    if (judge) {
        if (s->phase==VOCO_LOOKUP || s->count>=12 || s->length>=sizeof(voco_context.text) ||
            !voco_append_term(s->choices,sizeof(s->choices),&s->choiceSize,word)) return 0;
        if (s->equal && (s->choiceSize>strlen(voco_context.choices) ||
            memcmp(s->choices,voco_context.choices,s->choiceSize))) s->equal=0;
        int bit=1<<s->count++;
        if (!s->equal || !(voco_context.mask & bit)) return 0;
    }
    if (s->phase==VOCO_FINAL) voco_append_term(s->used,sizeof(s->used),&s->usedSize,word);
    return 1;
}
static void voco_scan_end(VocoTermScan *s,const char *text,const char *app,double now) {
    if (s->phase==VOCO_PREVIEW && !s->count && !voco_context.ticket) return;
    if (s->phase==VOCO_PREVIEW && (!s->equal || strcmp(s->choices,voco_context.choices))) {
        double last=voco_context.lastSent;
        voco_context_clear();
        voco_context.lastSent=last;
        if (!s->count) return;
        memcpy(voco_context.text,text,s->length);
        memcpy(voco_context.choices,s->choices,s->choiceSize+1);
        voco_context.changed=now;
        if (voco_context_serial>=2147483646) voco_context_serial=0;
        voco_context.ticket=++voco_context_serial;
    }
    if (s->phase==VOCO_FINAL && s->usedSize) {
        time_t raw=time(NULL);
        struct tm local;
#ifdef _WIN32
        localtime_s(&local,&raw);
#else
        localtime_r(&raw,&local);
#endif
        char stamp[320]={0};
        size_t n=strftime(stamp,sizeof(stamp),"%m-%d %H:%M",&local);
        if (app && *app) voco_append_term(stamp,sizeof(stamp),&n,app);
        VOCO_TERM_EVENT(VOCO_EV_TERM_USED,s->used,stamp,0);
    }
}
static void voco_context_tick(double now,const char *app) {
    if (!voco_context.ticket || voco_context.sent || now-voco_context.changed<0.18 ||
        now-voco_context.lastSent<0.9) return;
    char choices[2400]={0};
    if (!app || strlen(app)>300 || strchr(app,'\n')) return;
    size_t n=strlen(app);
    memcpy(choices,app,n);
    choices[n]='\n';
    memcpy(choices+n+1,voco_context.choices,strlen(voco_context.choices)+1);
    voco_context.sent=1;
    voco_context.lastSent=now;
    VOCO_TERM_EVENT(VOCO_EV_CONTEXT,voco_context.text,choices,voco_context.ticket);
}
#undef VOCO_TERM_EVENT
