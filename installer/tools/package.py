"""Package a compiled Setup executable. No game payload or signing credentials."""
import argparse
import hashlib
import os
from pathlib import Path
import plistlib
import shutil
import subprocess
import tarfile
import tempfile
import zipfile

ROOT = Path(__file__).resolve().parents[1]
OUT = ROOT / 'dist'
LOADER_HASH = '8427b1fc58ec707813e5c0a51eb5d69397bb333250a7b891be4d3b123f1e0f1c'

def package(args):
    windows = 'windows' in args.target
    mac = 'darwin' in args.target
    universal = args.target == 'universal-apple-darwin'
    system = 'Windows' if windows else 'macOS' if mac else 'Linux'
    cpu = 'ARM64' if args.target.startswith('aarch64-') else 'x64'
    if universal:
        cpu = 'Universal'
    base = 'LCEReborn-Setup-' + system + '-' + cpu
    OUT.mkdir(exist_ok=True)
    folder = ROOT / 'src-tauri' / 'target' / args.target / 'release'
    binary = folder / ('LCEReborn-Setup.exe' if windows else 'LCEReborn-Setup')
    if not universal and not binary.is_file():
        raise SystemExit(f'Missing {binary}. Build --release --target {args.target} first.')
    with tempfile.TemporaryDirectory() as temp:
        staging = Path(temp) / base
        staging.mkdir()
        shutil.copytree(ROOT / 'licenses', staging / 'licenses')
        shutil.copy2(ROOT / 'README.md', staging / 'README.md')
        if mac:
            bundle = staging / 'LCEReborn Setup.app'
            contents = bundle / 'Contents'
            (contents / 'MacOS').mkdir(parents=True)
            (contents / 'Resources').mkdir()
            exe = contents / 'MacOS' / binary.name
            if universal:
                lipo = shutil.which('lipo') or shutil.which('llvm-lipo')
                if not lipo:
                    raise SystemExit('A universal bundle requires lipo or llvm-lipo.')
                inputs = [ROOT / 'src-tauri/target' / (arch + '-apple-darwin') / 'release' / binary.name
                          for arch in ('x86_64', 'aarch64')]
                subprocess.run([lipo, '-create', *inputs, '-output', exe], check=True)
                subprocess.run([lipo, exe, '-verify_arch', 'x86_64', 'arm64'], check=True)
                exe.chmod(0o755)
            else:
                shutil.copy2(binary, exe)
            shutil.copy2(ROOT / 'src-tauri/icons/icon.icns', contents / 'Resources/icon.icns')
            with (contents / 'Info.plist').open('wb') as f:
                plistlib.dump(dict(CFBundleExecutable=binary.name, CFBundleIdentifier='xyz.lcereborn.live.setup',
                                    CFBundleIconFile='icon.icns', CFBundleName='LCEReborn Setup',
                                    CFBundleVersion='3', CFBundleShortVersionString='0.3.0',
                                    LSMinimumSystemVersion='11.0', CFBundlePackageType='APPL',
                                    NSHighResolutionCapable=True), f)
            if shutil.which('codesign'):
                subprocess.run(['codesign', '--force', '--sign', '-', bundle], check=True)
                subprocess.run(['codesign', '--verify', '--strict', bundle], check=True)
            else:
                subprocess.run(['rcodesign', 'sign', bundle], check=True)
        else:
            shutil.copy2(binary, staging / binary.name)
        if windows and args.target.endswith('-gnu'):
            cargo = Path(os.environ.get('CARGO_HOME', Path.home() / '.cargo'))
            source = next((cargo / 'registry/src').glob('*/webview2-com-sys-0.38.2/x64/WebView2Loader.dll'))
            if hashlib.sha256(source.read_bytes()).hexdigest() != LOADER_HASH:
                raise ValueError('WebView2 loader mismatch')
            shutil.copy2(source, staging / source.name)
        if not (windows or mac):
            filename = OUT / (base + '.tar.gz')
            with tarfile.open(filename, 'w:gz') as archive:
                archive.add(staging, arcname=base)
        else:
            filename = OUT / (base + '.zip')
            with zipfile.ZipFile(filename, 'w', zipfile.ZIP_DEFLATED, compresslevel=9) as archive:
                for path in sorted(staging.rglob('*')):
                    if path.is_file():
                        archive.write(path, path.relative_to(staging.parent))
        print(hashlib.sha256(filename.read_bytes()).hexdigest(), filename.name)

if __name__ == '__main__':
    parser = argparse.ArgumentParser()
    parser.add_argument('target', choices=['x86_64-pc-windows-gnu', 'x86_64-pc-windows-msvc',
        'x86_64-unknown-linux-gnu', 'aarch64-unknown-linux-gnu', 'x86_64-apple-darwin', 'aarch64-apple-darwin',
        'universal-apple-darwin'])
    package(parser.parse_args())
