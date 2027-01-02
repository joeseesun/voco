// [INPUT]: 接收本机文件路径与已编码的数据。
// [OUTPUT]: 用权限 0600 的同目录临时文件原子更新快照。
// [POS]: 录音、历史、收纳篮、个人词典和终稿导出复用写入流程，数据文件各自独立。
// [PROTOCOL]: Update this header on change, then check AGENTS.md
#pragma once
#import <Foundation/Foundation.h>
#include <unistd.h>
#include <sys/stat.h>

// ==== 本机快照。写入失败时不会截断上一版文件 ====
static BOOL voco_save_private(NSString *path, NSData *data) {
    NSFileManager *fm = NSFileManager.defaultManager;
    if (![fm createDirectoryAtPath:path.stringByDeletingLastPathComponent withIntermediateDirectories:YES
                         attributes:@{NSFilePosixPermissions:@0700} error:nil]) return NO;
    NSString *tmp = [path stringByAppendingFormat:@".%@",NSUUID.UUID.UUIDString];
    if (![fm createFileAtPath:tmp contents:data attributes:@{NSFilePosixPermissions:@0600}]) return NO;
    if (rename(tmp.fileSystemRepresentation,path.fileSystemRepresentation) == 0) return YES;
    [fm removeItemAtPath:tmp error:nil];
    return NO;
}
