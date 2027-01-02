// [INPUT]: 两端主线程按原文顺序提供已通过词边界检查的词对。
// [OUTPUT]: 只提取含候选的句子。无关续句不触发重复请求。合并同一段的歧义候选。返回仅对本段有效的选择位。终稿只上报实际命中的词。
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
    while (i<n && b[j] && b[j]!='\n') {
        if (a[i]==' ' && ((i && (unsigned char)a[i-1]>=128) || (unsigned char)a[i+1]>=128)) { ++i; continue; }
        if (b[j]==' ' && ((j && (unsigned char)b[j-1]>=128) || (unsigned char)b[j+1]>=128)) { ++j; continue; }
        if (voco_fold_ascii(a[i++])!=voco_fold_ascii(b[j++])) return 0;
    }
    return i==n && (!b[j] || b[j]=='\n');
}
typedef struct {
    int phase, count, equal;
    const char *raw;
    size_t length, usedSize, choiceSize, end, cached, snippetSize;
    char snippet[2049];
    char choices[2049], used[4097];
} VocoTermScan;
static void voco_scan_start(VocoTermScan *s,int phase,const char *text) {
    s->phase=phase;
    s->count=0;
    s->choiceSize=s->usedSize=0;
    s->choices[0]=s->used[0]=0;
    s->raw=text;
    s->length=strlen(text);
    s->cached=s->end=s->snippetSize=0;
    s->snippet[0]=0;
    s->equal=voco_context.ticket!=0;
}
static int voco_append_term(char *list,size_t cap,size_t *length,const char *word) {
    size_t n=strlen(word);
    if (n+*length+2>cap || !n || strchr(word,'\n')) return 0;
    if (*length) list[(*length)++]='\n';
    memcpy(list+*length,word,n+1);
    *length+=n;
    return 1;
}
// 句号后的域名后缀和小数点仍属于同一句。
static int voco_sentence_break(const char *t,size_t n,size_t i) {
    if (strchr("\r\n!?",t[i])) return 1;
    if (t[i]=='.' && (i+1==n || t[i+1]==' ')) return 1;
    return i+3<=n && (!memcmp(t+i,"。",3) || !memcmp(t+i,"！",3) || !memcmp(t+i,"？",3));
}
static int voco_collect_sentence(VocoTermScan *s,size_t offset) {
    if (offset>=s->length) return 0;
    if (offset<s->end) return 1;
    size_t start=offset,end=offset;
    while (start && !voco_sentence_break(s->raw,s->length,start-1)) --start;
    while (start<offset && ((s->raw[start]&0xc0)==0x80 || s->raw[start]==' ')) ++start;
    while (end<s->length && !voco_sentence_break(s->raw,s->length,end)) ++end;
    if (end<=offset || s->snippetSize+(end-start)+2>sizeof(s->snippet)) return 0;
    if (s->snippetSize) s->snippet[s->snippetSize++]='\n';
    char *sentence=s->snippet+s->snippetSize;
    memcpy(sentence,s->raw+start,end-start);
    sentence[end-start]=0;
    size_t len=voco_context_length(sentence);
    sentence[len]=0;
    s->end=end;
    s->snippetSize+=len;
    if (s->equal) {
        const char *prior=voco_context.text+s->cached;
        if (!voco_context_equal(sentence,len,prior)) s->equal=0;
        else {
            const char *next=strchr(prior,'\n');
            s->cached=next ? (size_t)(next-voco_context.text)+1 : strlen(voco_context.text);
        }
    }
    return 1;
}
static int voco_use_term(VocoTermScan *s,const char *word,int judge,size_t offset) {
    if (judge) {
        if (s->phase==VOCO_LOOKUP || s->count>=12 || !voco_collect_sentence(s,offset) ||
            !voco_append_term(s->choices,sizeof(s->choices),&s->choiceSize,word)) return 0;
        if (s->equal && (s->choiceSize>strlen(voco_context.choices) ||
            memcmp(s->choices,voco_context.choices,s->choiceSize))) s->equal=0;
        int bit=1<<s->count++;
        if (!s->equal || !(voco_context.mask & bit)) return 0;
    }
    if (s->phase==VOCO_FINAL) voco_append_term(s->used,sizeof(s->used),&s->usedSize,word);
    return 1;
}
static void voco_scan_end(VocoTermScan *s,const char *app,double now) {
    if (s->phase==VOCO_PREVIEW && !s->count && !voco_context.ticket) return;
    if (s->phase==VOCO_PREVIEW && (!s->equal || strcmp(s->choices,voco_context.choices))) {
        double last=voco_context.lastSent;
        voco_context_clear();
        voco_context.lastSent=last;
        if (!s->count) return;
        memcpy(voco_context.text,s->snippet,s->snippetSize+1);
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
static int voco_context_due(double now) {
    return voco_context.ticket && !voco_context.sent && now-voco_context.changed>=0.18 &&
        now-voco_context.lastSent>=0.9;
}
static void voco_context_tick(double now,const char *app) {
    if (!voco_context_due(now)) return;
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
