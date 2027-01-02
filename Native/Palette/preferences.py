# [INPUT]: 当前用户的输入源偏好、已签名的 Voco Palette 和配套 source 工具。
# [OUTPUT]: 只向第三方输入源追加面板，启动签名组件。失败只撤销本次写入的条目。
# [POS]: 本机兼容性实验。主应用、安装包与开机流程均不调用。
# [PROTOCOL]: Update this header on change, then check AGENTS.md
import argparse
import os
from pathlib import Path
import plistlib
import subprocess
import tempfile
import time

BID = "ai.qiaomu.voco.palette"
ENTRY = {"Bundle ID": BID, "InputSourceKind": "Non Keyboard Input Method"}
PREFS = {
    "third": ("com.apple.inputsources", "AppleEnabledThirdPartyInputSources"),
    "legacy": ("com.apple.HIToolbox", "AppleEnabledInputSources"),
}
ROOT = Path.home() / "Library/Application Support/Voco Backups"


def prefs(name):
    domain, key = PREFS[name]
    result = plistlib.loads(subprocess.check_output(["defaults", "export", domain, "-"]))
    items = result.get(key)
    if not isinstance(items, list) or not all(isinstance(x, dict) for x in items):
        raise RuntimeError("输入源数组不可用，停止写入")
    return items


def state(tool):
    lines = subprocess.check_output([tool, "status"], text=True).splitlines()
    keyboard, = [s for s in lines if s.startswith("keyboard=")]
    panel, = [s for s in lines if s.startswith(BID + " TISCategoryPaletteInputSource ")]
    return keyboard, panel


def save(folder, name, items):
    with (folder / (name + ".plist")).open("xb") as f:
        plistlib.dump(items, f)


def rollback(folder):
    marker = folder / "add-third"
    if not marker.is_file():
        raise RuntimeError("没有本次安装记录")
    current = prefs("third")
    if ENTRY in current:
        if current.count(ENTRY) != 1:
            raise RuntimeError("出现并发面板变更，请核对备份")
        current.remove(ENTRY)
        subprocess.run(["defaults", "write", *PREFS["third"], plistlib.dumps(current).decode()], check=True)
        if prefs("third") != current:
            raise RuntimeError("回滚复核失败")
    marker.rename(folder / "rolled-back")
    print("已移除本次新增面板偏好")


def start(app):
    subprocess.run(["open", "-g", app], check=True)
    print("已请求启动面板。以 Voco 的 palette connected 日志为连接依据。")


def attempt(tool):
    app = Path.home() / "Library/Input Methods/Voco Palette.app"
    req = 'anchor apple generic and certificate leaf[subject.OU] = "BRCU3DPFH4" and identifier "' + BID + '"'
    subprocess.run(["codesign", "--verify", "--strict", "-R=" + req, app], check=True)
    keyboard, panel = state(tool)
    if "enabled=1 selected=1" in panel:
        start(app)
        return
    if "enabled=0 selected=0" not in panel:
        raise RuntimeError("仅测试已注册但尚未启用的面板")
    original = {n: prefs(n) for n in PREFS}
    if any(row.get("Bundle ID") == BID for items in original.values() for row in items):
        raise RuntimeError("已有 Voco 输入源偏好，保留原状")
    ROOT.mkdir(mode=0o700, parents=True, exist_ok=True)
    folder = Path(tempfile.mkdtemp(prefix="palette-preferences-", dir=ROOT))
    print(folder, keyboard, panel, flush=True)
    for name, items in original.items():
        save(folder, name, items)
    keep = False
    try:
        if prefs("third") != original["third"] or state(tool)[0] != keyboard:
            raise RuntimeError("输入源已变化，停止试写")
        (folder / "add-third").touch(exist_ok=False)
        subprocess.run(["defaults", "write", *PREFS["third"], "-array-add",
                        plistlib.dumps(ENTRY).decode()], check=True)
        if prefs("third") != original["third"] + [ENTRY]:
            raise RuntimeError("写入结果不符")
        subprocess.run([tool, "register"], check=True)
        for delay in (0.3, 1, 2, 3):
            time.sleep(delay)
            now, panel = state(tool)
            print(now, panel, flush=True)
            if now != keyboard:
                raise RuntimeError("键盘变化，停止试验")
            if "enabled=1" in panel:
                if "selected=0" in panel:
                    subprocess.run([tool, "select"], check=True)
                    time.sleep(1)
                now, panel = state(tool)
                if now == keyboard and "enabled=1 selected=1" in panel:
                    if prefs("third") == original["third"] + [ENTRY] and prefs("legacy") == original["legacy"]:
                        start(app)
                        print("面板已选中", panel)
                        keep = True
                        return
    finally:
        if not keep and (folder / "add-third").exists():
            rollback(folder)
            print("原配置一致", all(prefs(n) == original[n] for n in PREFS), state(tool))
    raise SystemExit(1)


if __name__ == "__main__":
    os.umask(0o077)
    parser = argparse.ArgumentParser()
    parser.add_argument("tool", type=Path)
    parser.add_argument("action", choices=["enable", "rollback"])
    parser.add_argument("--backup", type=Path)
    args = parser.parse_args()
    if args.action == "rollback":
        if not args.backup or args.backup.resolve().parent != ROOT or not args.backup.name.startswith("palette-preferences-"):
            parser.error("请指定这次实验的备份目录")
        rollback(args.backup)
    else:
        attempt(args.tool.resolve())
