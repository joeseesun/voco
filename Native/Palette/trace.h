// [INPUT]: 两端共用的请求编号、固定阶段名称和布尔诊断状态。
// [OUTPUT]: 在当前用户 Logs 异步追加限长诊断，权限 0600。
// [POS]: 只记录投递路径。禁止记录正文、坐标、应用名称或异常详情。
// [PROTOCOL]: Update this header on change, then check AGENTS.md
#pragma once
#import <Foundation/Foundation.h>
#include <fcntl.h>
#include <sys/file.h>
#include <sys/stat.h>
#include <unistd.h>

static dispatch_queue_t paletteTraceQueue(void) {
    static dispatch_queue_t queue;
    static dispatch_once_t once;
    dispatch_once(&once, ^{
        queue=dispatch_queue_create("ai.qiaomu.voco.palette.trace",DISPATCH_QUEUE_SERIAL);
    });
    return queue;
}

static void paletteTrace(uint64_t token, NSString *event) {
#ifdef VOCO_PALETTE_SERVER
    NSString *side=@"panel";
#else
    NSString *side=@"app";
#endif
    NSTimeInterval now=NSProcessInfo.processInfo.systemUptime;
    NSDate *date=NSDate.date;
    dispatch_async(paletteTraceQueue(),^{
        NSString *line=[NSString stringWithFormat:@"[%@] t=%.4f %@ id=%016llx %@\n",
            date,now,side,(unsigned long long)token,event];
        NSString *dir=[NSHomeDirectory() stringByAppendingPathComponent:@"Library/Logs"];
        [NSFileManager.defaultManager createDirectoryAtPath:dir withIntermediateDirectories:YES attributes:nil error:nil];
        NSString *path=[dir stringByAppendingPathComponent:@"voco-palette.log"];
        int fd=open(path.fileSystemRepresentation,O_CREAT|O_WRONLY|O_APPEND|O_NOFOLLOW|O_CLOEXEC|O_NONBLOCK,0600);
        if (fd<0) return;
        struct stat st;
        if (!flock(fd,LOCK_EX) && !fstat(fd,&st) && S_ISREG(st.st_mode) && st.st_uid==geteuid() &&
            st.st_nlink==1 && !fchmod(fd,0600)) {
            NSData *data=[line dataUsingEncoding:NSUTF8StringEncoding];
            if (st.st_size+data.length<=512*1024 || !ftruncate(fd,0))
                (void)write(fd,data.bytes,data.length);
        }
        close(fd);
    });
}
