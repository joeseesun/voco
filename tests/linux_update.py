# [INPUT]: 临时发布者、模拟官网和可执行的本机测试包。
# [OUTPUT]: 拒绝签名不符的清单。修复残包。验证跨版本选择、签名、损坏回退和禁止降级。
# [POS]: 使用真实发布脚本。全程禁止读取正式密钥或访问网络。
# [PROTOCOL]: Update this header on change, then check AGENTS.md
import hashlib
import json
import os
from pathlib import Path
import runpy
import shutil
import subprocess
import sys
import tarfile
import tempfile

repo = Path(__file__).resolve().parents[1]
client = runpy.run_path(str(repo / 'Native/linux/update.py'))
with tempfile.TemporaryDirectory() as tmp:
    root = Path(tmp)
    data = root / 'updates'
    base = root / 'original'
    keys = root / '.config/voco-release-keys'
    keys.mkdir(parents=True)
    base.mkdir()
    (base / 'version').write_text('1.1.5')
    key = keys / 'windows.pem'
    pub = root / 'windows-public.pem'
    subprocess.run(['openssl', 'genrsa', '-out', key, '2048'], check=True)
    key.chmod(0o600)
    subprocess.run(['openssl', 'rsa', '-in', key, '-pubout', '-out', pub], check=True)
    shutil.copy(pub, base / 'update.pem')
    signer = root / 'sign.py'
    shutil.copy(repo / 'packaging/sign-windows.py', signer)
    stage = root / 'voco'
    stage.mkdir()
    (stage / 'version').write_text('1.1.6')
    (stage / 'voco-bin').write_text('#!/bin/sh\necho "Voco 1.1.6"\n')
    (stage / 'voco-bin').chmod(0o755)
    (stage / 'assets/icons').mkdir(parents=True)
    for name in ['voco', 'voco-ui', 'voco-cli', 'libvoco-linux.so', 'libvoco-text.so',
                 'libwgpu_native.so', 'fonts.conf', 'assets/icons/ai-deepseek.png', 'model.int8.onnx', 'tokens.txt', 'update.pem']:
        (stage / name).touch()
    for name in ['voco', 'voco-ui', 'voco-cli']:
        (stage / name).chmod(0o755)
    deb = root / 'Voco-1.1.6-linux-x64.deb'
    deb.write_bytes(b'deb')
    archive = root / 'Voco-1.1.6-linux-x64.tar.gz'
    with tarfile.open(archive, 'w:gz') as tar:
        tar.add(stage, arcname='voco')
    for file in [archive, deb]:
        digest = hashlib.sha256(file.read_bytes()).hexdigest()
        Path(str(file) + '.sha256').write_text(digest + '  ' + file.name)
    subprocess.run([sys.executable, signer, root, '1.1.6', '--linux'], env={**os.environ, 'HOME': tmp}, check=True)

    def fetch(url, dest, limit):
        if url.endswith('/release.json'):
            dest.write_text(json.dumps({'platforms': [{'id': 'linux-x64', 'version': advertised}]}))
        else:
            assert '/linux-v1.1.6/' in url
            shutil.copy(root / url.split('/')[-1], dest)
            if damaged == 'signature' and dest.name == 'manifest':
                doc = json.loads(dest.read_bytes())
                doc['signature'] = 'AA=='
                dest.write_text(json.dumps(doc))
            if dest.name == damaged:
                dest.write_bytes(b'{}')

    advertised = '1.1.6'
    for damaged in ['manifest', 'signature', 'portable.tar.gz']:
        try:
            client['update'](base, data, fetch)
            raise AssertionError('损坏包不能安装')
        except (KeyError, ValueError, subprocess.CalledProcessError):
            assert client['selected'](base, data) == base
    damaged = ''
    assert '1.1.6' in client['update'](base, data, fetch)
    assert client['selected'](base, data) == data / '1.1.6'
    advertised = '1.1.4'
    assert '1.1.6' in client['update'](base, data, fetch)
    (data / '1.1.6/libwgpu_native.so').unlink()
    assert client['selected'](base, data) == base
    advertised = '1.1.6'
    assert '1.1.6' in client['update'](base, data, fetch)
    assert client['selected'](base, data) == data / '1.1.6'
    print('OK: Linux update, verified install, restart selection, no downgrade, fallback')
