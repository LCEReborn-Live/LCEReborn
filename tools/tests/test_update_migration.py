"""Measure a real Windows distribution and migrate an isolated official 1.3.6 copy."""

import argparse
import contextlib
import ctypes
from ctypes import wintypes
import os
from pathlib import Path
import shutil
import subprocess
import time
import uuid
import winreg
import zipfile

from test_partial_update import UNINSTALL, inno_install, put, update


OLD_ZIP_SHA = "5696ed6b729d484923916747de671c947ab964e40e4c94a76701ef12fc52d50d"
LAUNCHER = "LCERebornLauncher.exe"
HELPER = "LCERebornUpdateHelper.exe"


def replace_file(source, target):
    staging = target.with_suffix(".test-copy")
    shutil.copyfile(source, staging)
    staging.replace(target)


def safe_stop(exe, pid):
    """Close only a test process whose executable path matches our fixture."""
    kernel = ctypes.WinDLL("kernel32", use_last_error=True)
    kernel.OpenProcess.argtypes = [wintypes.DWORD, wintypes.BOOL, wintypes.DWORD]
    kernel.OpenProcess.restype = wintypes.HANDLE
    kernel.QueryFullProcessImageNameW.argtypes = [wintypes.HANDLE, wintypes.DWORD, wintypes.LPWSTR,
                                                 ctypes.POINTER(wintypes.DWORD)]
    kernel.TerminateProcess.argtypes = [wintypes.HANDLE, wintypes.UINT]
    kernel.WaitForSingleObject.argtypes = [wintypes.HANDLE, wintypes.DWORD]
    kernel.CloseHandle.argtypes = [wintypes.HANDLE]
    process = kernel.OpenProcess(0x101001, False, pid)
    if not process:
        return
    try:
        buffer = ctypes.create_unicode_buffer(32768)
        size = wintypes.DWORD(len(buffer))
        if not kernel.QueryFullProcessImageNameW(process, 0, buffer, ctypes.byref(size)):
            return
        assert Path(buffer.value).resolve() == exe.resolve(), "Unrelated process in test fixture"
        if not kernel.TerminateProcess(process, 0):
            raise ctypes.WinError(ctypes.get_last_error())
        assert kernel.WaitForSingleObject(process, 5000) == 0
    finally:
        kernel.CloseHandle(process)


def launcher_pid(root, previous=0):
    deadline = time.monotonic() + 25
    lock = root / "launcher-instance.lock"
    while time.monotonic() < deadline:
        try:
            pid = int(lock.read_text(encoding="utf-8").splitlines()[0])
            if pid != previous and pid > 0:
                return pid
        except (OSError, IndexError, ValueError):
            pass
        time.sleep(0.1)
    raise RuntimeError("Launcher did not open in the isolated installation.")


def prepared(work, args):
    assert update.fingerprint(args.legacy_zip)["sha256"] == OLD_ZIP_SHA, "Expected the official 1.3.6 portable ZIP"
    legacy, bootstrap, target = [work / name for name in ("legacy", "bootstrap", "target")]
    with zipfile.ZipFile(args.legacy_zip) as archive:
        archive.extractall(legacy)
    shutil.copytree(legacy, bootstrap, copy_function=os.link)
    for name in (LAUNCHER, HELPER):
        replace_file(args.build / name, bootstrap / name)
    base = update.from_folder(bootstrap, "v900.0.0", "bootstrap-" + update.fingerprint(bootstrap / LAUNCHER)["sha256"])
    put(bootstrap, update.LOCAL_MANIFEST, base)
    shutil.copytree(bootstrap, target, copy_function=os.link)
    for name in ("LCEReborn.exe", "LCEReborn-Live.exe"):
        replace_file(args.updated_game, target / name)
    (target / update.LOCAL_MANIFEST).unlink()
    put(target, update.LOCAL_MANIFEST, update.from_folder(target, "v900.0.1",
                                                        update.fingerprint(args.updated_game)["sha256"]))
    output = work / "release-assets"
    catalog = update.make_catalog(target, output, [base])
    return legacy, bootstrap, target, output, catalog


def installed(work, args, legacy, bootstrap, target, output, catalog):
    root = work / "Старая установленная копия"
    identifier = "LCEReborn-Migration-Test-" + uuid.uuid4().hex
    key = UNINSTALL + "\\" + identifier + "_is1"
    old = inno_install(args.inno, legacy, root, work / "old-setup", identifier, "1.3.6")
    transition = inno_install(args.inno, bootstrap, root, work / "first-update", identifier, "900.0.0")
    environment = dict(os.environ, QT_QPA_PLATFORM="offscreen",
                       QT_QPA_PLATFORM_PLUGIN_PATH=str(args.qt_plugins / "platforms"))
    staged = work / "helper-copy"
    staged.mkdir()
    expected_launcher = root / LAUNCHER
    current = 0
    try:
        subprocess.run([str(old), "/VERYSILENT", "/SUPPRESSMSGBOXES", "/NORESTART"], check=True, timeout=180)
        assert update.fingerprint(expected_launcher) == update.fingerprint(legacy / LAUNCHER)
        assert not (root / update.LOCAL_MANIFEST).exists()
        put(root, "saves/test-world.bin", b"world from official 1.3.6")
        old_launcher = subprocess.Popen([str(expected_launcher)], cwd=root, env=environment)
        current = old_launcher.pid
        assert launcher_pid(root) == current
        shutil.copyfile(root / HELPER, staged / HELPER)
        old_helper = subprocess.Popen([str(staged / HELPER), str(transition), str(expected_launcher), str(current)],
                                      cwd=staged, env=environment)
        safe_stop(expected_launcher, current)
        assert old_helper.wait(timeout=180) == 0
        current = launcher_pid(root, current)
        assert (root / update.LOCAL_MANIFEST).read_bytes() == (bootstrap / update.LOCAL_MANIFEST).read_bytes()
        assert update.fingerprint(expected_launcher) == update.fingerprint(args.build / LAUNCHER)
        print("PASS: official 1.3.6 launcher and legacy helper installed the full bootstrap in an isolated Inno copy",
              flush=True)

        shutil.copyfile(root / HELPER, staged / HELPER)
        shutil.copyfile(root / "Qt6Core.dll", staged / "Qt6Core.dll")
        update_entry = catalog["packages"][0]
        helper = subprocess.Popen([str(staged / HELPER), "--partial", str(root), str(current),
                                   update_entry["sha256"], update_entry["from"], catalog["target"],
                                   str(output / update_entry["name"])], cwd=staged, env=environment)
        safe_stop(expected_launcher, current)
        assert helper.wait(timeout=180) == 0
        current = launcher_pid(root, current)
        assert (root / update.LOCAL_MANIFEST).read_bytes() == (target / update.LOCAL_MANIFEST).read_bytes()
        assert (root / "saves/test-world.bin").read_bytes() == b"world from official 1.3.6"
        with winreg.OpenKey(winreg.HKEY_CURRENT_USER, key, 0, winreg.KEY_READ | winreg.KEY_WOW64_64KEY) as registry:
            assert winreg.QueryValueEx(registry, "DisplayVersion")[0] == "900.0.1"
        print("PASS: normal partial-update helper waited for the launcher, applied the patch, and reopened it",
              flush=True)
    finally:
        if current:
            safe_stop(expected_launcher, current)
        with contextlib.suppress(FileNotFoundError):
            winreg.DeleteKeyEx(winreg.HKEY_CURRENT_USER, key, winreg.KEY_WOW64_64KEY)


def portable(work, qt_plugins, build, legacy, bootstrap, target, output, catalog):
    old = work / "Portable старая"
    migrated = work / "Portable новая"
    shutil.copytree(legacy, old, copy_function=os.link)
    shutil.copytree(bootstrap, migrated, copy_function=os.link)
    save = "saves/portable-world.bin"
    put(old, save, b"portable world from 1.3.6")
    environment = dict(os.environ, QT_QPA_PLATFORM="offscreen",
                       QT_QPA_PLATFORM_PLUGIN_PATH=str(qt_plugins / "platforms"))
    assert not (old / update.LOCAL_MANIFEST).exists()
    old_launcher = subprocess.Popen([str(old / LAUNCHER)], cwd=old, env=environment)
    try:
        assert launcher_pid(old) == old_launcher.pid
    finally:
        safe_stop(old / LAUNCHER, old_launcher.pid)
    put(migrated, save, (old / save).read_bytes())

    entry = catalog["packages"][0]
    subprocess.run([str(build / HELPER), "--apply-local", str(migrated), "0", entry["sha256"],
                    entry["from"], catalog["target"], str(output / entry["name"])], check=True, timeout=120)
    assert (migrated / update.LOCAL_MANIFEST).read_bytes() == (target / update.LOCAL_MANIFEST).read_bytes()
    assert (migrated / save).read_bytes() == (old / save).read_bytes()
    assert not (old / update.LOCAL_MANIFEST).exists()
    assert update.fingerprint(old / LAUNCHER) == update.fingerprint(legacy / LAUNCHER)
    print("PASS: original 1.3.6 portable launched, separate ZIP bootstrap updated in place and kept its save",
          flush=True)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    for option in ("legacy-zip", "build", "updated-game", "out", "inno", "qt-plugins"):
        parser.add_argument("--" + option, type=lambda value: Path(value).resolve(), required=True)
    args = parser.parse_args()
    args.out.mkdir(parents=True, exist_ok=False)
    legacy, bootstrap, target, output, catalog = prepared(args.out, args)
    installed(args.out, args, legacy, bootstrap, target, output, catalog)
    portable(args.out, args.qt_plugins, args.build, legacy, bootstrap, target, output, catalog)
    archive = args.out / "full-portable.zip"
    with zipfile.ZipFile(archive, "w", zipfile.ZIP_DEFLATED, compresslevel=9) as full:
        for file in sorted(update.parse((target / update.LOCAL_MANIFEST).read_bytes())["files"]) + [update.LOCAL_MANIFEST]:
            full.write(target / file, file)
    print(f"MEASURED bytes old ZIP={args.legacy_zip.stat().st_size} target ZIP={archive.stat().st_size} "
          f"partial package={catalog['packages'][0]['bytes']}", flush=True)


if __name__ == "__main__":
    main()
