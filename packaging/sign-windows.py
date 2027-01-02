#!/usr/bin/env python3
# [INPUT]: 读取已验收的 x64 完整包和增量包、各自摘要，以及本机专用私钥。
# [OUTPUT]: 指定 --linux 后单独签署 Linux 安装包与便携包。生成 Voco-windows-x64.json。签署版本、平台、文件大小与 SHA-256。
# [POS]: 在发布者本机运行。构建机仅嵌入公钥。签名后先自验再写文件。
# [PROTOCOL]: Update this header on change, then check AGENTS.md
import argparse
import base64
import hashlib
import json
from pathlib import Path
import re
import subprocess
import tempfile


def describe(path):
    digest = hashlib.sha256(path.read_bytes()).hexdigest()
    if path.with_name(path.name + '.sha256').read_text().strip() != digest + '  ' + path.name:
        raise ValueError('摘要不符 ' + path.name)
    return dict(bytes=path.stat().st_size, sha256=digest)


def sign(directory, version, linux=False):
    if not re.fullmatch(r'(?:0|[1-9]\d{0,3})(?:\.(?:0|[1-9]\d{0,3})){2}', version):
        raise ValueError('版本号无效')
    if linux:
        stem = 'Voco-' + version + '-linux-x64'
        data = dict(product='voco', platform='linux-x64', version=version,
                    deb=describe(directory / (stem + '.deb')),
                    portable=describe(directory / (stem + '.tar.gz')))
    else:
        stem = 'Voco-' + version + '-windows-x64'
        full = describe(directory / (stem + '.exe'))
        patch = describe(directory / (stem + '-patch.exe'))
        data = dict(product='voco', platform='windows-x64', version=version, full=full)
        if patch['bytes'] * 10 <= full['bytes'] * 9:
            data['patch'] = dict(patch, base='sensevoice-20240717')
    raw = json.dumps(data, sort_keys=True, separators=(',', ':')).encode()
    key = Path.home() / '.config/voco-release-keys/windows.pem'
    if key.stat().st_mode & 0o077:
        raise PermissionError('请检查私钥权限')
    pub = Path(__file__).with_name('windows-public.pem')
    with tempfile.TemporaryDirectory() as temp:
        sig = Path(temp) / 'signature'
        subprocess.run(['openssl','dgst','-sha256','-sign',key,'-out',sig],input=raw,check=True)
        subprocess.run(['openssl','dgst','-sha256','-verify',pub,'-signature',sig],input=raw,check=True)
        envelope = dict(payload=base64.b64encode(raw).decode(),
                        signature=base64.b64encode(sig.read_bytes()).decode())
    (directory / ('Voco-' + data['platform'] + '.json')).write_text(json.dumps(envelope) + '\n')
    print(raw.decode())


if __name__ == '__main__':
    parser = argparse.ArgumentParser()
    parser.add_argument('directory', type=Path)
    parser.add_argument('version')
    parser.add_argument('--linux', action='store_true')
    args = parser.parse_args()
    sign(args.directory, args.version, args.linux)
