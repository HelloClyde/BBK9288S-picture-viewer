"""Build the native BBK 9288S picture viewer as a D300 executable."""
import argparse
import json
import os
from pathlib import Path
import shutil
import subprocess
import sys
import tempfile


ROOT = Path(__file__).resolve().parent


def sdk_git_info(sdk):
    if not (sdk / '.git').exists():
        return None, None
    git = ['git', '-C', str(sdk)]
    env = {**os.environ, 'GIT_OPTIONAL_LOCKS': '0'}
    try:
        commit = subprocess.check_output([*git, 'rev-parse', 'HEAD'], env=env, text=True).strip()
        changes = subprocess.check_output([
            *git, 'status', '--porcelain', '--untracked-files=no',
        ], env=env, text=True)
    except (OSError, subprocess.CalledProcessError):
        return None, None
    return commit, not changes


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--sdk', type=Path, help='BBK9288S SDK directory')
    parser.add_argument('--toolchain', type=Path, help='pinned S1C33 LLVM directory')
    args = parser.parse_args()

    sdk = Path(args.sdk or os.environ.get('BBK9288S_SDK', ROOT / 'sdk')).resolve()
    if not (sdk / 'tools/build.py').is_file():
        parser.error('找不到 BBK9288S SDK。运行 git submodule update --init sdk，或用 --sdk 指定路径。')

    toolchain = args.toolchain or Path(os.environ.get('BBK9288S_TOOLCHAIN', sdk / '.deps/toolchain'))
    toolchain = toolchain.resolve()
    if not (toolchain / 'bin/clang.exe').is_file():
        parser.error('找不到 S1C33 工具链，请运行 SDK 的 tools/bootstrap.py 或指定 --toolchain。')

    out = ROOT / 'build/native'
    env = os.environ.copy()
    # The Windows LLVM environment lookup mangles non-ASCII absolute paths.
    env['CPATH'] = 'src/freestanding'
    with tempfile.TemporaryDirectory(prefix='9288s-viewer-sdk-') as folder:
        stage = Path(folder)
        for component in ('include', 'runtime', 'tools', 'vendor/apmk', 'vendor/Down_Include'):
            shutil.copytree(sdk / component, stage / component)
        shutil.copyfile(ROOT / 'assets/viewer.ico.bin', stage / 'vendor/apmk/ico.bin')
        subprocess.run([
            sys.executable, str(stage / 'tools/build.py'),
            '--source', str(ROOT / 'src/app.c'), '--output', str(out),
            '--title', '图片浏览', '--toolchain', str(toolchain),
        ], cwd=ROOT, env=env, check=True)

    target = ROOT / 'dist/图片浏览.exe'
    target.parent.mkdir(exist_ok=True)
    shutil.copyfile(out / 'Hello9288S.exe', target)
    commit, clean = sdk_git_info(sdk)
    report_path = out / 'build-report.json'
    report = json.loads(report_path.read_text(encoding='utf-8'))
    report.update(version=(ROOT / 'VERSION').read_text(encoding='ascii').strip(),
                  sdk_commit=commit, sdk_tracked_files_clean=clean)
    report_path.write_text(json.dumps(report, indent=2) + '\n', encoding='utf-8')
    print(f'{target} ({target.stat().st_size:,} bytes)')


if __name__ == '__main__':
    main()
