# [INPUT]: 使用固定摘要的官方 NeuTTS wheel 与 Pokka Rust 构建。
# [OUTPUT]: 本机 NeuTTS 独立封装为可签名插件。第三个参数指定 Cargo 目录。默认只打包 Pokka。可选 NeuTTS 和许可。生成词典与音色摘要，支持离线升级包。
# [POS]: 在应用签名前运行。构建机无需安装 Python 推理依赖。
# [PROTOCOL]: Update this header on change, then check AGENTS.md
import hashlib
import json
import os
import plistlib
from pathlib import Path
import shutil
import sys
import urllib.request
import zipfile

here = Path(__file__).resolve().parent
app = Path(sys.argv[1]) / "Contents"
lib = app / "Frameworks"
res = app / "Resources"
lib.mkdir(exist_ok=True)
target = sys.argv[2]
shutil.copy2(here / "pokka.json", res)
cargo_dir = Path(sys.argv[3]) if len(sys.argv) > 3 else here / "target"
shutil.copy2(cargo_dir / target / "release/libvoco_pokka.dylib", lib)
if os.environ.get("VOCO_NEUTTS") != "1":
    sys.exit(0)
if target != "aarch64-apple-darwin":
    sys.exit("NeuTTS 仅提供 Apple Silicon 版。")
name = "neutts-2.0.1-py3-none-macosx_11_0_arm64.whl"
digest = "70d7bbab02e3ddc6d646acc1afeb31b5015ab15a8fbcc936f87f1574d814b8dc"
wheel = here.parents[2] / "voco-assets" / name
sip = Path.home() / "Library/Caches/sip-build/neutts-2.0.1" / name
if not wheel.exists() and sip.exists():
    wheel = sip
if not wheel.exists():
    with urllib.request.urlopen("https://pypi.org/pypi/neutts/2.0.1/json", timeout=30) as response:
        url = next(item["url"] for item in json.load(response)["urls"] if item["filename"] == name)
    if not url.startswith("https://files.pythonhosted.org/"):
        raise ValueError("NeuTTS 下载地址异常")
    with urllib.request.urlopen(url, timeout=90) as response:
        blob = response.read()
    if hashlib.sha256(blob).hexdigest() != digest:
        raise ValueError("NeuTTS 下载校验失败")
    wheel.write_bytes(blob)
if hashlib.sha256(wheel.read_bytes()).hexdigest() != digest:
    raise ValueError("NeuTTS 运行库校验失败")
bundled = os.environ.get("VOCO_BUNDLE_NEUTTS") == "1"
# ==== 将动态库、许可和清单作为一个可独立验签的组件 ====
plugin = app / "PlugIns/NeuTTS.bundle/Contents"
lib = plugin / "MacOS"
res = plugin / "Resources"
lib.mkdir(parents=True)
res.mkdir()
(plugin / "Info.plist").write_bytes(plistlib.dumps({
    "CFBundleIdentifier": "ai.qiaomu.voco.neutts",
    "CFBundleExecutable": "libneutts.dylib",
    "CFBundlePackageType": "BNDL",
    "CFBundleVersion": "2.0.1",
}))
resources = []
with zipfile.ZipFile(wheel) as z:
    (lib / "libneutts.dylib").write_bytes(z.read("neutts/libneutts.dylib"))
    (lib / "libneutts.dylib").chmod(0o755)
    for filename in z.namelist():
        if filename.endswith("/"):
            continue
        if filename.startswith(("neutts/neutts-data/", "neutts/voices/")):
            if not bundled and filename != "neutts/voices/VOICES.md":
                resources.append({"path": filename[len("neutts/"):],
                                  "sha256": hashlib.sha256(z.read(filename)).hexdigest()})
                continue
            path = res / filename
        elif "/licenses/" in filename:
            path = res / "Notices/NeuTTS" / filename.split("/licenses/", 1)[1]
        else:
            continue
        path.parent.mkdir(parents=True, exist_ok=True)
        path.write_bytes(z.read(filename))
if not bundled and not resources:
    raise ValueError("NeuTTS 资源清单为空")
(res / "neutts.json").write_text(json.dumps({"files": resources}), encoding="utf-8")
