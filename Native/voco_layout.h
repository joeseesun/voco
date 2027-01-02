// [INPUT]: 普通听写的本地稿与模型候选稿，均为 UTF-8。
// [OUTPUT]: 为含数字、日期或否定的同语言风格稿核对正文。拒绝路径改写和否定词内部断句。判定聊天终稿是否可去掉最后一个句号。仅放行标点、断行和新增列表标记。按原顺序核对正文。
// [POS]: Mac 与 Windows 终稿共用。只比较，不修改交付文字。
// [PROTOCOL]: Update this header on change, then check AGENTS.md
#pragma once
#include <stdlib.h>
#include <string.h>
#include <stdio.h>

// ==== 与 Blood 的 apply_chat_polish 保持一致。精校或改写会重新补句号 ====
static inline int voco_chat_period(const char *text) {
    if (!text) return 0;
    size_t n=strlen(text);
    return n>=6 && n<=120 && strstr(text,"。")==text+n-3 &&
           !strpbrk(text,"\r\n?!") && !strstr(text,"？") && !strstr(text,"！");
}

static inline int voco_ascii_word(unsigned char c) {
    return (c>='0' && c<='9') || (c>='a' && c<='z') || (c>='A' && c<='Z') || c=='_';
}

// ==== 只在候选行首识别新增标记。原文里的数字和符号必须保留 ====
static inline int voco_layout_key(const char *s, char *out, int lists) {
    int lineStart=1, space=0, bullets=0, number=0;
    size_t n=0;
    while (*s) {
        if (*s==' ' || *s=='\t' || *s=='\n' || *s=='\r') {
            if (*s=='\n' || *s=='\r') lineStart=1;
            space=1;
            s++;
            continue;
        }
        if (lineStart && lists) {
            char marker[24];
            int len=snprintf(marker,sizeof(marker),"%d. ",number+1);
            if (!strncmp(s,"• ",4) || !strncmp(s,"- ",2)) {
                bullets++;
                s+=(*s=='-' ? 2 : 4);
            } else if (len>0 && !strncmp(s,marker,(size_t)len)) {
                number++;
                s+=len;
            }
            if (!*s || *s=='\n' || *s=='\r') return 0;
        }
        lineStart=0;
        if ((unsigned char)*s>=0x80 && s[1] && s[2]) {
            const char *marks="，。！？、；：";
            const char *m=marks;
            while (*m && memcmp(s,m,3)) m+=3;
            if (*m) { s+=3; continue; }
        }
        if (strchr(".,!?;:",*s) && (!s[1] || strchr(" \t\r\n",s[1])) &&
            (!n || !strchr("0123456789",out[n-1]))) { s++; continue; }
        if (space && n && voco_ascii_word(out[n-1]) && voco_ascii_word(*s)) out[n++]=' ';
        space=0;
        out[n++]=*s++;
    }
    out[n]=0;
    return !lists || ((number==0 || number>=2) && (bullets==0 || bullets>=2) && number+bullets>=2);
}

static inline int voco_layout_matches(const char *local, const char *candidate) {
    if (!local || !candidate || !*local || !*candidate || strstr(local,"://") ||
        strchr(local,'`') || strchr(local,'/') || strchr(local,92) || strstr(local,"--")) return 0;
    size_t n=strlen(local), m=strlen(candidate);
    if (n>65536 || m>n*2+32) return 0;
    // 保留否定和条件的边界，防止“不要”被断成“不，要”。
    const char *guards[]={"不","别","没","勿","未","禁止","除非","如果","否则"};
    for (size_t i=0;i<sizeof guards/sizeof *guards;i++) {
        const char *a=local,*b=candidate;
        for (;;) {
            a=strstr(a,guards[i]); b=strstr(b,guards[i]);
            if (!a || !b) { if (a!=b) return 0; break; }
            a+=strlen(guards[i]); b+=strlen(guards[i]);
            size_t len=!*a ? 0 : (unsigned char)*a<128 ? 1 : 3;
            if (strncmp(a,b,len)) return 0;
        }
    }
    char *keys=(char *)malloc(n+m+2);
    if (!keys) return 0;
    char *other=keys+n+1;
    voco_layout_key(local,keys,0);
    voco_layout_key(candidate,other,0);
    int ok=keys[0] && (!strcmp(keys,other) ||
        (voco_layout_key(candidate,other,1) && !strcmp(keys,other)));
    free(keys);
    return ok;
}

// ==== 自动风格只对含关键信息的句子收紧。主动翻译和选文改写单独交付 ====
static inline int voco_sensitive_text(const char *s) {
    if (strpbrk(s,"0123456789/\\\x60$") || strstr(s,"--")) return 1;
    const char *terms[]={"不","没","别","勿","未","禁止","除非","否则","如果","金额","元","块钱",
                         "今天","明天","后天","昨天","星期","周","月底","月初","号","点钟","￥","¥"};
    for (size_t i=0;i<sizeof terms/sizeof *terms;i++) if (strstr(s,terms[i])) return 1;
    const char *words[]={"no","not","never","without","unless","today","tomorrow","yesterday"};
    for (const char *p=s;*p;) {
        if (!voco_ascii_word(*p)) { p++; continue; }
        char word[16]={0};
        size_t n=0;
        while (voco_ascii_word(*p) || *p=='\'') {
            if (n<sizeof word-1) word[n++]=*p>='A' && *p<='Z' ? (char)(*p+32) : *p;
            p++;
        }
        if (strstr(word,"n't")) return 1;
        for (size_t i=0;i<sizeof words/sizeof *words;i++) if (!strcmp(word,words[i])) return 1;
    }
    return 0;
}
static inline int voco_style_matches(const char *local, const char *candidate) {
    if (!local || !candidate || !*local || !*candidate) return 0;
    if (!voco_sensitive_text(local) && !voco_sensitive_text(candidate)) return 1;
    return voco_layout_matches(local,candidate);
}
