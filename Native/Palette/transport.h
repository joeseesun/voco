// [INPUT]: 使用本机私有临时目录、Unix 套接字和连接方审计令牌。
// [OUTPUT]: 在同用户同团队的签名进程间传递请求。按编号记录传输失败阶段。
// [POS]: 主应用和面板共用。正文不写文件、日志或通知中心。
// [PROTOCOL]: Update this header on change, then check AGENTS.md
#import <Security/Security.h>
#import "trace.h"
#include <sys/socket.h>
#include <sys/un.h>
#include <unistd.h>
#include <sys/stat.h>
#include <errno.h>

typedef NS_ENUM(uint8_t, VocoPaletteResult) {
    VocoPaletteAbsent, VocoPaletteSubmitted, VocoPaletteBlocked, VocoPaletteUncertain, VocoPaletteOnline
};
static const uint32_t paletteLimit=1024*1024;
static const NSTimeInterval paletteLifetime=0.30;
static double paletteClock(void) { return NSProcessInfo.processInfo.systemUptime; }

static BOOL paletteAddress(struct sockaddr_un *address) {
    address->sun_family=AF_UNIX;
    address->sun_len=sizeof(*address);
    NSString *path=[NSTemporaryDirectory() stringByAppendingPathComponent:@"ai.qiaomu.voco.im1"];
    return [path getFileSystemRepresentation:address->sun_path maxLength:sizeof(address->sun_path)];
}

static BOOL palettePeer(int fd, NSString *identifier) {
    uid_t uid;
    gid_t gid;
    audit_token_t token;
    socklen_t length=sizeof(token);
    if (getpeereid(fd,&uid,&gid) || uid!=geteuid() ||
        getsockopt(fd,SOL_LOCAL,LOCAL_PEERTOKEN,&token,&length) || length!=sizeof(token)) return NO;
    NSDictionary *attributes=@{(__bridge NSString *)kSecGuestAttributeAudit:
        [NSData dataWithBytes:&token length:sizeof(token)]};
    SecCodeRef peer=NULL;
    SecRequirementRef rule=NULL;
    NSString *requirement=[NSString stringWithFormat:
        @"anchor apple generic and certificate leaf[subject.OU] = \"BRCU3DPFH4\" and identifier \"%@\"",identifier];
    BOOL ok=SecCodeCopyGuestWithAttributes(NULL,(__bridge CFDictionaryRef)attributes,0,&peer)==errSecSuccess &&
        SecRequirementCreateWithString((__bridge CFStringRef)requirement,0,&rule)==errSecSuccess &&
        SecCodeCheckValidity(peer,0,rule)==errSecSuccess;
    if (peer) CFRelease(peer);
    if (rule) CFRelease(rule);
    return ok;
}
static BOOL paletteLimits(int fd) {
    int one=1;
    struct timeval interval={0,400000};
    return !setsockopt(fd,SOL_SOCKET,SO_NOSIGPIPE,&one,sizeof(one)) &&
        !setsockopt(fd,SOL_SOCKET,SO_SNDTIMEO,&interval,sizeof(interval)) &&
        !setsockopt(fd,SOL_SOCKET,SO_RCVTIMEO,&interval,sizeof(interval));
}
static BOOL paletteBytes(int fd,void *bytes,size_t count,BOOL writing) {
    uint8_t *p=bytes;
    double end=paletteClock()+0.4;
    while (count && paletteClock()<end) {
        ssize_t n=writing ? send(fd,p,count,0) : recv(fd,p,count,0);
        if (n<0 && errno==EINTR) continue;
        if (n<=0) return NO;
        p+=n;
        count-=n;
    }
    return !count;
}
#ifndef VOCO_PALETTE_SERVER
static VocoPaletteResult paletteExchange(NSDictionary *request) {
    uint64_t token=[request[@"trace"] unsignedLongLongValue];
    struct sockaddr_un address={0};
    if (!paletteAddress(&address) || access(address.sun_path,F_OK)) {
        paletteTrace(token,@"transport=socket_missing"); return VocoPaletteAbsent;
    }
    NSData *data=[NSJSONSerialization dataWithJSONObject:request options:0 error:nil];
    if (!data.length || data.length>paletteLimit) {
        paletteTrace(token,@"transport=invalid_size"); return VocoPaletteAbsent;
    }
    int fd=socket(AF_UNIX,SOCK_STREAM,0);
    if (fd<0) { paletteTrace(token,@"transport=socket_failed"); return VocoPaletteAbsent; }
    uint32_t length=(uint32_t)data.length;
    VocoPaletteResult result=VocoPaletteAbsent;
    NSString *stage=@"reply";
    if (!paletteLimits(fd)) stage=@"limits_failed";
    else if (connect(fd,(struct sockaddr *)&address,sizeof(address))) stage=@"connect_failed";
    else if (!palettePeer(fd,@"ai.qiaomu.voco.palette")) stage=@"peer_rejected";
    else if (!paletteBytes(fd,&length,sizeof(length),YES)) stage=@"header_failed";
    else if (!paletteBytes(fd,(void *)data.bytes,length,YES)) stage=@"body_failed";
    else if (!paletteBytes(fd,&result,sizeof(result),NO)) {
        // 已交给面板，回执超时不等于失败。禁止补发。
        stage=@"missing_reply";
        result=VocoPaletteUncertain;
    }
    close(fd);
    paletteTrace(token,[NSString stringWithFormat:@"transport=%@ result=%u",stage,result]);
    return result;
}
#endif
