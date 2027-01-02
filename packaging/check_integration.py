# [INPUT]: Git 目标提交、归档标签、分支、工作树及可选的本机日用包。
# [OUTPUT]: 逐项报告提交关系。全量核对有遗漏或日用构建会丢补丁时返回失败。
# [POS]: 合并前后对照同一清单。只读检查，不切换分支或安装应用。
# [PROTOCOL]: Update this header on change, then check AGENTS.md
import argparse
import filecmp
import os
from pathlib import Path
import plistlib
import re
import subprocess
import sys


def git(*args):
    return subprocess.check_output(["git", *args], text=True).strip()


def revision(ref):
    return git("rev-parse", "--verify", "--end-of-options", ref + "^{commit}")


def classify(target, source):
    if not git("rev-list", "-1", source, "--not", target):
        return "已包含"
    # cherry 不比较合并提交。存在独有的合并决议时交给人工核对。
    if not git("rev-list", "-1", "--merges", source, "--not", target):
        marks = git("cherry", target, source).splitlines()
        if marks and all(mark.startswith("- ") for mark in marks):
            return "补丁等效"
    return "待核对"


def installed_revision(app, legacy):
    contents = app / "Contents"
    data = plistlib.loads((contents / "Info.plist").read_bytes())
    commit = data.get("VocoSourceCommit")
    if not commit and legacy:
        # 旧包没有内嵌提交号。先逐字节比对构建目录中的签名程序。
        binary = Path("Contents/MacOS/Voco")
        if not filecmp.cmp(app / binary, legacy / "Voco.app" / binary, shallow=False):
            raise ValueError("指定的旧构建与当前日用程序不一致")
        commit = (legacy / "commit.txt").read_text().strip()
    if not isinstance(commit, str) or not re.fullmatch(r"[0-9a-f]{40}", commit):
        raise ValueError("日用包缺少来源提交。旧版请用 VOCO_INSTALLED_BUILD 指定原构建目录")
    return revision(commit)


def inventory():
    refs = git("for-each-ref", "--format=%(refname)", "refs/tags/archive/",
               "refs/heads/", "refs/remotes/origin/").splitlines()
    for ref in refs:
        if ref != "refs/remotes/origin/HEAD":
            yield ref, revision(ref)
    for block in git("worktree", "list", "--porcelain", "-z").rstrip("\0").split("\0\0"):
        fields = {line.partition(" ")[0]: line.partition(" ")[2] for line in block.split("\0")}
        if "bare" in fields:
            continue
        path = fields["worktree"]
        if "detached" in fields:
            yield "独立检出 " + path, fields["HEAD"]
        if "prunable" in fields or git("-C", path, "status", "--porcelain", "--untracked-files=normal"):
            yield "工作树 " + path, None


def main():
    parser = argparse.ArgumentParser(description="检查候选提交是否覆盖本地、远程跟踪分支和归档")
    parser.add_argument("target", nargs="?", default="HEAD")
    parser.add_argument("--require-all", action="store_true", help="清单中有待核对项时失败")
    parser.add_argument("--daily", action="store_true", help="核对远程主干和已装版本，防止日用版回退")
    args = parser.parse_args()
    target = revision(args.target)
    print("目标", target)
    pending = 0
    for label, source in inventory():
        result = classify(target, source) if source else "待核对"
        pending += result == "待核对"
        print(result, (source or "未提交")[:10], label)
    if args.daily:
        if target != revision("HEAD") or git("status", "--porcelain"):
            raise ValueError("日用构建需要干净且与目标一致的检出")
        remote = git("ls-remote", "--exit-code", "origin", "refs/heads/main").split()[0]
        if remote != target:
            raise ValueError("日用构建与最新远程主干不一致")
        app = Path("/Applications/Voco.app")
        if app.exists():
            legacy = os.environ.get("VOCO_INSTALLED_BUILD")
            source = installed_revision(app, Path(legacy) if legacy else None)
            result = classify(target, source)
            print(result, source, app)
            if result != "已包含":
                raise ValueError("日用版有独立提交，需要复核后再替换")
    print("待核对项", pending)
    return int(args.require_all and pending > 0)


if __name__ == "__main__":
    try:
        sys.exit(main())
    except (OSError, ValueError, plistlib.InvalidFileException, subprocess.CalledProcessError) as exc:
        sys.exit("无法完成集成核对 " + str(exc))
