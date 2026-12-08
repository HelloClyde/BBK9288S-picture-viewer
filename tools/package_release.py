"""Package the checked D300 build for installation on a BBK 9288S."""
import argparse
import hashlib
import json
from pathlib import Path
import re
import subprocess
import tempfile
from zipfile import ZIP_DEFLATED, ZipFile, ZipInfo


ROOT = Path(__file__).resolve().parents[1]
DIST = ROOT / 'dist'
EXE_NAME = 'PICVIEW.EXE'
INSTALL_PATH = f'系统/程序/{EXE_NAME}'


def sha256(data):
    return hashlib.sha256(data).hexdigest()


def checked_executable(version):
    sdk_commit = subprocess.check_output(['git', 'rev-parse', 'HEAD:sdk'], cwd=ROOT, text=True).strip()
    report = json.loads((ROOT / 'build/native/build-report.json').read_text(encoding='utf-8'))
    if report.get('sdk_commit') != sdk_commit or report.get('sdk_tracked_files_clean') is not True:
        raise ValueError('Build with a clean checkout of the SDK commit recorded by this repository.')
    executable = (DIST / '图片浏览.exe').read_bytes()
    if report.get('version') != version or report.get('d300_sha256') != sha256(executable):
        raise ValueError('The application does not match the build report or VERSION. Rebuild it first.')
    if executable[:4] != b'D300' or '图片浏览'.encode('gbk') not in executable[:0x100]:
        raise ValueError('Expected a D300 application titled 图片浏览.')
    return executable


def install_zip(path, executable):
    install = ('适用于步步高 9288S。\n'
               '将 系统/程序/PICVIEW.EXE 复制到设备 A 盘对应目录。\n'
               '正常退出 USB 磁盘模式，在「娱乐」中启动「图片浏览」。\n'
               '首次安装后若列表尚未刷新，正常重启设备。\n'
               '打开图片后单击画面切换工具栏，用放大镜缩放，放大后拖动浏览。\n')
    files = {INSTALL_PATH: executable, '安装说明.txt': install.encode('utf-8')}
    for name in ('LICENSE', 'NOTICE.md', 'third_party/NOTICE.md', 'third_party/LICENSES.txt',
                 'third_party/pngle/LICENSE', 'assets/Fusion-Pixel-OFL.txt'):
        files[name] = (ROOT / name).read_bytes()
    with ZipFile(path, 'w') as archive:
        for name, contents in sorted(files.items()):
            entry = ZipInfo(name, (1980, 1, 1, 0, 0, 0))
            entry.external_attr = 0o100644 << 16
            archive.writestr(entry, contents, compress_type=ZIP_DEFLATED, compresslevel=9)
    with ZipFile(path) as archive:
        if archive.testzip() is not None or any(archive.read(name) != contents for name, contents in files.items()):
            raise ValueError('Installation ZIP failed readback verification.')


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--tag', help='verify that the release tag matches VERSION')
    args = parser.parse_args()
    version = (ROOT / 'VERSION').read_text(encoding='ascii').strip()
    if not re.fullmatch(r'[0-9]+\.[0-9]+\.[0-9]+(?:-[A-Za-z0-9]+(?:[.-][A-Za-z0-9]+)*)?', version):
        parser.error('VERSION must contain a release version such as 0.1.0-alpha.1.')
    if args.tag is not None and args.tag != f'v{version}':
        parser.error('The release tag must be v followed by VERSION.')

    executable = checked_executable(version)
    archive_name = f'BBK9288S-picture-viewer-{version}.zip'
    with tempfile.TemporaryDirectory(prefix='.package-', dir=DIST) as directory:
        output = Path(directory)
        (output / EXE_NAME).write_bytes(executable)
        install_zip(output / archive_name, executable)
        checksums = ''.join(f'{sha256((output / name).read_bytes())}  {name}\n'
                            for name in (EXE_NAME, archive_name))
        (output / 'SHA256SUMS.txt').write_text(checksums, encoding='ascii', newline='\n')
        for name in (EXE_NAME, archive_name, 'SHA256SUMS.txt'):
            (output / name).replace(DIST / name)
    print(checksums, end='')


if __name__ == '__main__':
    main()
