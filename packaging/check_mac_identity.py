# [INPUT]: 读取源 Info.plist 或组装后的 Voco.app 和本地化覆盖。
# [OUTPUT]: 应用身份、图标读取权限或权限用途说明不符时，报告文件和字段并退出。
# [POS]: test.sh 检查源配置。build.sh 在签名前检查实际产物。
# [PROTOCOL]: Update this header on change, then check AGENTS.md
import os
from pathlib import Path
import plistlib
import subprocess
import sys

NAME = "Voco"
IDENTITY = {
    "CFBundleName": NAME,
    "CFBundleDisplayName": NAME,
    "CFBundleExecutable": NAME,
    "CFBundleIdentifier": "ai.qiaomu.voco",
}
PURPOSES = ("NSMicrophoneUsageDescription", "NSSpeechRecognitionUsageDescription",
            "NSScreenCaptureUsageDescription")


def check_fields(path, fields, *, localized=False):
    for key, expected in IDENTITY.items():
        if localized and key not in fields:
            continue
        if fields.get(key) != expected:
            raise ValueError(f"{path} 的 {key} 应为 {expected}")
    for key in PURPOSES:
        if localized and key not in fields:
            continue
        message = fields.get(key)
        if not isinstance(message, str) or NAME not in message or message.strip() == NAME:
            raise ValueError(f"{path} 的 {key} 需说明 {NAME} 申请权限的用途")


def check_app(app):
    if app.name != NAME + ".app":
        raise ValueError(f"应用包名称异常 {app.name}")
    contents = app / "Contents"
    info = contents / "Info.plist"
    check_fields(info, plistlib.loads(info.read_bytes()))
    executable = contents / "MacOS" / NAME
    if not executable.is_file() or not os.access(executable, os.X_OK):
        raise ValueError(f"缺少可执行文件 {executable}")
    resources = contents / "Resources"
    for icon in [resources / "Voco.icns", resources / "Assets.car"]:
        if icon.exists() and (icon.stat().st_mode & 0o444) != 0o444:
            raise ValueError(f"图标资源需允许所有账户读取 {icon}")
    for path in [resources / "InfoPlist.strings", *resources.glob("*.lproj/InfoPlist.strings")]:
        if path.is_file():
            data = subprocess.check_output(["plutil", "-convert", "xml1", "-o", "-", "--", path])
            check_fields(path, plistlib.loads(data), localized=True)


if __name__ == "__main__":
    if len(sys.argv) == 1:
        source = Path(__file__).resolve().parents[1] / "Info.plist"
        check_fields(source, plistlib.loads(source.read_bytes()))
    else:
        for arg in sys.argv[1:]:
            check_app(Path(arg))
