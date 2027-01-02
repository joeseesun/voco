#!/usr/bin/env python3
# [INPUT]: 读取已公证的同架构 DMG、真实旧包及发布文案。
# [OUTPUT]: 拒绝含本机朗读插件的公开包。签署完整包与清单。仅发布可由旧更新器还原且节省至少 10% 的差分。
# [POS]: 每个架构单独执行。只使用本机钥匙串。上传由发布流程执行。
# [PROTOCOL]: Update this header on change, then check AGENTS.md
import argparse
import hashlib
import os
from email.utils import formatdate
from pathlib import Path
import plistlib
import subprocess
import tempfile
import xml.etree.ElementTree as XML
from contextlib import contextmanager

TOOLS = Path(__file__).resolve().parents[1] / '.voco-sdk/sparkle/bin'
ACCOUNT = 'ai.qiaomu.voco'
NS = 'http://www.andymatuschak.org/xml-namespaces/sparkle'
XML.register_namespace('sparkle', NS)


def run(*args):
    return subprocess.check_output(args, text=True).strip()


def check(ok, text):
    if not ok:
        raise ValueError(text)


def metadata(app):
    return plistlib.loads((app / 'Contents/Info.plist').read_bytes())


def snapshot(app):
    # 不跟随框架的符号链接，同时比较目标、权限与逐文件内容。
    def record(file):
        mode = file.lstat().st_mode
        if file.is_symlink():
            return mode, os.readlink(file)
        if file.is_dir():
            return mode, None
        return mode, hashlib.sha256(file.read_bytes()).digest()
    return {file.relative_to(app): record(file) for file in app.rglob('*')}


def validate(app, arch):
    run('codesign', '--verify', '--deep', '--strict', '-R',
        '=anchor apple generic and certificate leaf[subject.OU] = "BRCU3DPFH4"', app)
    check(metadata(app)['CFBundleIdentifier'] == ACCOUNT, '应用标识不符')
    check(run('lipo', '-archs', app / 'Contents/MacOS/Voco') == arch, '架构不符')
    check(not (app / 'Contents/PlugIns/NeuTTS.bundle').exists(), '不发布本机朗读插件')
    check(not (app / 'Contents/Frameworks/libneutts.dylib').exists(), '不发布本机定制版')


@contextmanager
def mount(image, arch):
    run('xcrun', 'stapler', 'validate', image)
    run('spctl', '-a', '-t', 'open', '--context', 'context:primary-signature', image)
    with tempfile.TemporaryDirectory() as path:
        run('hdiutil', 'attach', image, '-readonly', '-nobrowse', '-mountpoint', path)
        try:
            app = Path(path) / 'Voco.app'
            validate(app, arch)
            yield app
        finally:
            run('hdiutil', 'detach', path)


def sign(path):
    tool = TOOLS / 'sign_update'
    if path.suffix == '.xml':
        run(tool, '--account', ACCOUNT, path)
        run(tool, '--account', ACCOUNT, '--verify', path)
        return
    signature = run(tool, '--account', ACCOUNT, '-p', path)
    run(tool, '--account', ACCOUNT, '--verify', path, signature)
    return signature


def make_feed(args):
    image, arch = args.image.resolve(), args.arch
    with mount(image, arch) as target:
        info = metadata(target)
        version = info['CFBundleShortVersionString']
        build = info['CFBundleVersion']
        name = 'macos-' + arch + '.xml'
        key = run(TOOLS / 'generate_keys', '--account', ACCOUNT, '-p')
        check(info['SUPublicEDKey'] == key and info['SURequireSignedFeed'] and
              info['SUVerifyUpdateBeforeExtraction'], '更新公钥或验签策略不符')
        check(info['SUFeedURL'] == 'https://voco.qiaomu.ai/updates/' + name, '清单地址不符')
        check(image.name == f'Voco-{version}-macos-{arch}.dmg', '包名与版本不符')
        base = f'https://github.com/joeseesun/voco/releases/download/v{version}/'
        root = XML.Element('rss', version='2.0')
        channel = XML.SubElement(root, 'channel')
        XML.SubElement(channel, 'title').text = 'Voco · ' + arch
        XML.SubElement(channel, f'{{{NS}}}bundleIdentifier').text = ACCOUNT
        item = XML.SubElement(channel, 'item')
        XML.SubElement(item, 'title').text = 'Voco ' + version
        XML.SubElement(item, 'pubDate').text = formatdate(usegmt=True)
        XML.SubElement(item, 'description', type='text/plain').text = args.notes.read_text().strip()
        for field, value in [('version', build), ('shortVersionString', version),
                             ('minimumSystemVersion', info['LSMinimumSystemVersion'])]:
            XML.SubElement(item, f'{{{NS}}}' + field).text = value

        def enclosure(parent, file):
            entry = XML.SubElement(parent, 'enclosure', url=base + file.name,
                                   length=str(file.stat().st_size), type='application/octet-stream')
            entry.set(f'{{{NS}}}edSignature', sign(file))
            return entry

        enclosure(item, image)
        deltas = XML.Element(f'{{{NS}}}deltas')
        seen = set()
        for previous in args.previous:
            with mount(previous.resolve(), arch) as old, tempfile.TemporaryDirectory() as work:
                old_info = metadata(old)
                source = old_info['CFBundleVersion']
                check(int(source) < int(build) and source not in seen, '差分基线重复或未递增')
                seen.add(source)
                patch = Path(work) / f'{image.stem}-from-{source}.delta'
                restored = Path(work) / 'Voco.app'
                run(TOOLS / 'BinaryDelta', 'create', '--version', '4', old, target, patch)
                run(TOOLS / 'BinaryDelta', 'apply', old, restored, patch)
                validate(restored, arch)
                check(snapshot(target) == snapshot(restored), '差分还原与正式包不符')
                compatible = (old_info.get('SUFeedURL') == info['SUFeedURL'] and
                              old_info.get('SUPublicEDKey') == key and
                              (old / 'Contents/Frameworks/Sparkle.framework/Sparkle').is_file())
                useful = patch.stat().st_size * 10 <= image.stat().st_size * 9
                print(arch, 'from', source, 'reconstructed', patch.stat().st_size, 'full',
                      image.stat().st_size, 'compatible', compatible, 'useful', useful, flush=True)
                if compatible and useful:
                    dest = image.parent / patch.name
                    dest.write_bytes(patch.read_bytes())
                    enclosure(deltas, dest).set(f'{{{NS}}}deltaFrom', source)
        if len(deltas):
            item.append(deltas)
        dest = image.parent / name
        XML.indent(root)
        with tempfile.TemporaryDirectory(dir=image.parent) as tmp:
            feed = Path(tmp) / name
            XML.ElementTree(root).write(feed, encoding='utf-8', xml_declaration=True)
            sign(feed)
            XML.parse(feed)
            feed.replace(dest)
        print(dest)


if __name__ == '__main__':
    parser = argparse.ArgumentParser()
    parser.add_argument('arch', choices=['arm64', 'x86_64'])
    parser.add_argument('image', type=Path)
    parser.add_argument('notes', type=Path)
    parser.add_argument('previous', nargs='*', type=Path)
    make_feed(parser.parse_args())
