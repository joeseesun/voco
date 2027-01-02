#!/usr/bin/python3 -I
# [INPUT]: 读取打包版本、发布者公钥、官网版本和 GitHub 签名清单。
# [OUTPUT]: 重装不完整的更新。保留运行版本。两种安装方式均在用户目录准备新版。下次启动选择已验证的新版本。
# [POS]: 启动不等待网络。由 Blood 桌面启动独立更新进程。系统目录保持只读。
# [PROTOCOL]: Update this header on change, then check AGENTS.md
import os
from pathlib import Path
import sys

BASE = Path(__file__).resolve().parent
DATA = Path(os.environ.get('XDG_DATA_HOME') or Path.home() / '.local/share') / 'voco/updates'


def version(text):
    fields = text.split('.')
    if len(fields) != 3 or any(not x.isascii() or not x.isdigit() or len(x) > 4 or str(int(x)) != x
                               for x in fields):
        raise ValueError('版本格式错误')
    return tuple(map(int, fields))


def complete(folder, release):
    return ((folder / 'version').read_text().strip() == release and
            all((folder / name).is_file() for name in ('voco-bin', 'voco-ui', 'voco-cli', 'libvoco-linux.so', 'libvoco-text.so',
                'libwgpu_native.so', 'fonts.conf', 'assets/icons/ai-deepseek.png', 'model.int8.onnx', 'tokens.txt', 'update.pem', 'voco')) and
            all(os.access(folder / name, os.X_OK) for name in ('voco-bin', 'voco', 'voco-ui', 'voco-cli')))


def selected(base, data):
    try:
        latest = (data / 'current').read_text().strip()
        if version(latest) > version((base / 'version').read_text().strip()):
            folder = data / latest
            if complete(folder, latest):
                return folder
    except (OSError, ValueError):
        pass
    return base


def download(url, dest, limit):
    import subprocess
    subprocess.run(['/usr/bin/curl', '-q', '-fsSL', '--proto', '=https', '--proto-redir', '=https',
                    '--connect-timeout', '10', '--max-time', '300', '--max-filesize', str(limit),
                    '-o', dest, url], check=True, timeout=310)
    if dest.stat().st_size > limit:
        raise ValueError('下载内容超限')


def install(work, data, key, release, fetch):
    import base64
    import hashlib
    import json
    import subprocess
    import tarfile
    version(release)
    root = f'https://github.com/joeseesun/voco/releases/download/linux-v{release}/'
    manifest = work / 'manifest'
    fetch(root + 'Voco-linux-x64.json', manifest, 12000)
    envelope = json.loads(manifest.read_bytes())
    raw = base64.b64decode(envelope['payload'], validate=True)
    sig = work / 'signature'
    sig.write_bytes(base64.b64decode(envelope['signature'], validate=True))
    subprocess.run(['/usr/bin/openssl', 'dgst', '-sha256', '-verify', key, '-signature', sig],
                   input=raw, check=True, stdout=subprocess.DEVNULL)
    plan = json.loads(raw)
    if (plan['product'], plan['platform'], plan['version']) != ('voco', 'linux-x64', release):
        raise ValueError('清单与版本不符')
    size = plan['portable']['bytes']
    if type(size) is not int or not 0 < size <= 512 * 1024**2:
        raise ValueError('包大小无效')
    archive = work / 'portable.tar.gz'
    fetch(root + f'Voco-{release}-linux-x64.tar.gz', archive, size)
    with archive.open('rb') as stream:
        if archive.stat().st_size != size or hashlib.file_digest(stream, 'sha256').hexdigest() != plan['portable']['sha256']:
            raise ValueError('包校验失败')
    folder = work / 'voco'
    with tarfile.open(archive, 'r:gz') as tar:
        tar.extractall(work, filter='data')
    if not complete(folder, release):
        raise ValueError('程序版本不符或更新包不完整')
    check = subprocess.check_output([folder / 'voco-bin', '--version'], timeout=15, text=True)
    if check.strip() != 'Voco ' + release:
        raise ValueError('程序验证失败')
    # 只替换更新器自己留下的同版本残包。不会覆盖运行中的版本。
    (folder / '.voco-update').write_text(release)
    dest = data / release
    if dest.exists() and not dest.is_symlink() and (dest / '.voco-update').read_text() == release:
        dest.rename(work / 'incomplete')
    folder.rename(dest)
    pointer = work / 'current'
    pointer.write_text(release)
    pointer.replace(data / 'current')


def update(base, data, fetch=download):
    import fcntl
    import json
    import tempfile
    data.mkdir(mode=0o700, parents=True, exist_ok=True)
    with (data / 'lock').open('a') as lock, tempfile.TemporaryDirectory(dir=data) as tmp:
        fcntl.flock(lock, fcntl.LOCK_EX | fcntl.LOCK_NB)
        work = Path(tmp)
        site = work / 'site.json'
        fetch('https://voco.qiaomu.ai/release.json', site, 65536)
        row = next(r for r in json.loads(site.read_bytes())['platforms'] if r['id'] == 'linux-x64')
        release = row['version']
        active = selected(base, data)
        current = (active / 'version').read_text().strip()
        if version(release) > version(current):
            install(work, data, base / 'update.pem', release, fetch)
            current = release
            # 已经运行新版时才回收更早的完整包。保留当前程序和下一版。
            if base.parent == data:
                import shutil
                for old in data.iterdir():
                    try:
                        if (not old.is_symlink() and old.is_dir() and old != active and
                                version(old.name) < version(base.name) and
                                (old / '.voco-update').read_text() == old.name):
                            shutil.rmtree(old)
                    except (ValueError, OSError):
                        continue
        return ('已是最新版本' if current == (base / 'version').read_text().strip()
                else current + ' 已就绪，重启后生效')


if __name__ == '__main__':
    if not os.geteuid() or not DATA.is_absolute():
        active = BASE
        if sys.argv[1:] == ['--check-update']:
            sys.exit('请使用普通用户检查更新。')
    elif sys.argv[1:] == ['--check-update']:
        try:
            print(update(BASE, DATA))
        except Exception:
            sys.exit('检查或验证失败，继续使用当前版本。')
        sys.exit(0)
    else:
        active = selected(BASE, DATA)
    try:
        os.execv(active / 'voco-bin', ['voco', *sys.argv[1:]])
    except OSError:
        if active == BASE:
            raise
        os.execv(BASE / 'voco-bin', ['voco', *sys.argv[1:]])
