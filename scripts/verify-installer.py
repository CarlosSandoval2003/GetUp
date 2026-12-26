"""P10-01: the installer puts on this PC what the .zip has, updates it, and takes it all away without touching anything of the user.

usage: python -I scripts/verify-installer.py artifacts/GetUp-<version>-windows-x64.exe      the .zip has to be next to it
It installs GetUp for the current user in a temporary folder and uninstalls it, so it does not start if GetUp is installed or open.
"""
import os
import subprocess
import sys
import tempfile
import time
import winreg
import zipfile
import zlib
from pathlib import Path

setup = Path(sys.argv[1]).resolve()
KEY = r"Software\Microsoft\Windows\CurrentVersion\Uninstall\GetUp"
CAMERA = r"Software\Classes\CLSID\{A3FCE0F5-3493-419F-958A-ABA1250EC20B}\InprocServer32"
menu = Path(os.environ["APPDATA"]) / r"Microsoft\Windows\Start Menu\Programs\GetUp.lnk"
mine = Path(os.environ["LOCALAPPDATA"]) / "GetUp"
results = []


def check(name, ok, detail=""):
    results.append(bool(ok))
    print(("PASS " if ok else "FAIL ") + name + (f" ({detail})" if detail != "" else ""), flush=True)


def registry(root, key):
    try:
        with winreg.OpenKey(root, key) as k:
            return {n: v for n, v, _ in (winreg.EnumValue(k, i) for i in range(winreg.QueryInfoKey(k)[1]))}
    except FileNotFoundError:
        return None


def listing(folder):
    return {p.relative_to(folder).as_posix(): p.is_file() and (p.stat().st_size, p.stat().st_mtime_ns) for p in folder.rglob("*")} if folder.exists() else {}


def installed():
    return {p.relative_to(target).as_posix(): zlib.crc32(p.read_bytes()) for p in target.rglob("*") if p.is_file()}


def install():
    return subprocess.run(f'"{setup}" /S /D={target}', timeout=300).returncode  # NSIS wants /D= last and without quotes


if registry(winreg.HKEY_CURRENT_USER, KEY) is not None or menu.exists():
    sys.exit("GetUp is installed. Uninstall it first, this test would take it away.")
if b"GetUp.exe" in subprocess.run(["tasklist", "/fi", "imagename eq GetUp.exe"], capture_output=True).stdout:
    sys.exit("GetUp is open. Close it first.")
with zipfile.ZipFile(setup.with_suffix(".zip")) as z:
    want = {i.filename.split("/", 1)[1]: i.CRC for i in z.infolist() if not i.is_dir()}
before, camera = listing(mine), registry(winreg.HKEY_LOCAL_MACHINE, CAMERA)

with tempfile.TemporaryDirectory(prefix="getup_instalador ñ_", ignore_cleanup_errors=True) as folder:
    target = Path(folder).resolve() / "Get Up"
    program, uninstall = target / "bin/64bit/GetUp.exe", target / "Uninstall.exe"
    try:
        start = time.time()
        code = install()
        check("it installs", code == 0 and program.is_file(), f"code {code}, {time.time() - start:.0f} s")
        got = installed()
        check("the same files as in the .zip", got.pop("Uninstall.exe", None) and got == want, f"{len(got)} of {len(want)}")
        entry = registry(winreg.HKEY_CURRENT_USER, KEY) or {}
        check("Windows has it in its list of programs", entry.get("InstallLocation") == str(target) and entry.get("DisplayIcon") == str(program) and entry.get("EstimatedSize", 0) > 50_000, entry.get("EstimatedSize", ""))
        check("the Start menu opens this program", menu.is_file() and all(t.encode("utf-16-le") in menu.read_bytes() for t in (str(program.parent), r"\GetUp.exe")))

        with tempfile.TemporaryDirectory(prefix="getup_", ignore_cleanup_errors=True) as data:
            app = subprocess.Popen([str(program), "--data-dir", data], env=os.environ | {"TEMP": data, "TMP": data, "QML_DISABLE_DISK_CACHE": "1", "QSG_RHI_DISABLE_DISK_CACHE": "1"})  # Qt keeps those two in the folder of the user, whatever --data-dir says
            time.sleep(3)
            codes = app.poll(), install(), subprocess.run(f'"{uninstall}" /S _?={target}', timeout=120).returncode  # _?= makes it wait and answer
            app.kill()
            app.wait()
        check("with GetUp open it neither updates nor uninstalls", codes == (None, 2, 2) and installed().items() >= want.items(), codes)

        # An update: a changed and a missing file come back, and a file of the user in the folder stays.
        (target / "notes.txt").write_text("mine")
        (target / "data/libobs/default.effect").write_text("old")
        (target / "bin/64bit/Qt6Core.dll").unlink()
        code = install()
        got = installed()
        check("an update leaves the new version complete", code == 0 and got.pop("Uninstall.exe", None) and got.pop("notes.txt", None) and got == want, f"code {code}, {len(got)} of {len(want)}")
    finally:
        if uninstall.is_file():
            subprocess.run([str(uninstall), "/S"], timeout=120)  # it goes on from a copy in the temporary folder
            end = time.time() + 60
            while uninstall.exists() and time.time() < end:
                time.sleep(0.5)
            time.sleep(1)
    left = sorted(p.relative_to(target).as_posix() for p in target.rglob("*"))
    check("it uninstalls all of its own and nothing else", left == ["notes.txt"], ", ".join(left[:6]))
    check("nothing is left in Windows", registry(winreg.HKEY_CURRENT_USER, KEY) is None and not menu.exists())
    check("the scenes and the settings of the user are the same", listing(mine) == before, f"{len(before)} files and folders")
    check("the virtual camera is the same", registry(winreg.HKEY_LOCAL_MACHINE, CAMERA) == camera, (camera or {}).get("", "none"))

print(f"verify-installer: {results.count(False)} FAILED" if False in results else "verify-installer: all passed")
sys.exit(0 if all(results) else 1)
