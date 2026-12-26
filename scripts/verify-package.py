"""P10-01: the folder that is packed holds what the manifest says, and the program starts from it with nothing else on the PC.

usage: python -I scripts/verify-package.py <folder, or .zip> [--write files.json]
       python -I scripts/verify-package.py <build folder> --cmake <cmake.exe> --config RelWithDebInfo      installs it first
A .zip and a build go to a temporary folder with a space and an accent in its name, as the one of a user can have.
 1. every file belongs to one component of dependencies/runtime-manifest.json, and every component is there
 2. every component has a license that somebody looked at, and is in the notices; no logo of OBS
 3. every library that a program or a library asks for is in the folder, or is one that Windows brings
 4. started with only Windows on the PATH and no Qt settings, the engine loads all its modules, and none of what GetUp brings comes from another place
"""
import argparse
import ctypes
import hashlib
import json
import os
import struct
import subprocess
import sys
import tempfile
import time
import zipfile
from ctypes import wintypes
from fnmatch import fnmatchcase
from pathlib import Path

args = argparse.ArgumentParser()
args.add_argument("what", type=Path)
args.add_argument("--write", type=Path)
args.add_argument("--cmake")
args.add_argument("--config", default="RelWithDebInfo")
args = args.parse_args()
root = args.what.resolve()
if args.cmake or args.what.suffix == ".zip":
    unpacked = tempfile.TemporaryDirectory(prefix="getup_paquete ñ_", ignore_cleanup_errors=True)  # deleted at exit
    root = Path(unpacked.name).resolve()
    if args.cmake:
        subprocess.run([args.cmake, "--install", str(args.what), "--config", args.config, "--prefix", str(root)], check=True, stdout=subprocess.DEVNULL)
    else:
        zipfile.ZipFile(args.what).extractall(root)
        root = next(root.iterdir())
manifest = json.loads((Path(__file__).resolve().parent.parent / "dependencies/runtime-manifest.json").read_text("utf-8"))
results = []


def check(name, ok, detail=""):
    results.append(ok)
    print(("PASS " if ok else "FAIL ") + name + (f" ({detail})" if detail != "" else ""), flush=True)


def imports(path):
    """Names of the DLLs in the import and delay-import tables, lower case."""
    d = path.read_bytes()
    pe = struct.unpack_from("<I", d, 0x3C)[0]
    count, size = struct.unpack_from("<H", d, pe + 6)[0], struct.unpack_from("<H", d, pe + 20)[0]
    tables = pe + 24 + (112 if struct.unpack_from("<H", d, pe + 24)[0] == 0x20B else 96)
    sections = [struct.unpack_from("<IIII", d, pe + 24 + size + 40 * i + 8) for i in range(count)]

    def at(rva):
        return next(rva - va + raw for vs, va, rs, raw in sections if va <= rva < va + max(vs, rs))

    for index, step, name in ((1, 20, 12), (13, 32, 4)):
        rva = struct.unpack_from("<I", d, tables + 8 * index)[0]
        entry = at(rva) if rva else 0
        while entry and (n := struct.unpack_from("<I", d, entry + name)[0]):
            yield d[at(n) : d.index(b"\0", at(n))].decode("ascii").lower()
            entry += step


files = sorted(p.relative_to(root).as_posix() for p in root.rglob("*") if p.is_file())
owners = {f: [c for c in manifest["components"] if any(fnmatchcase(f, g) for g in c["files"])] for f in files}
wrong = [f for f, o in owners.items() if len(o) != 1]
check("every file belongs to one component", files and not wrong, ", ".join(wrong[:8]) or f"{len(files)} files")
unused = [g for c in manifest["components"] for g in c["files"] if not any(fnmatchcase(f, g) for f in files)]
check("every component is complete", not unused, ", ".join(unused))
unresolved = [c["name"] for c in manifest["components"] if not c["license"]]
notices = (root / "licenses/THIRD-PARTY-NOTICES.txt").read_text("utf-8") if (root / "licenses/THIRD-PARTY-NOTICES.txt").is_file() else ""
unnamed = [p["name"] for c in manifest["components"] if c["name"] not in ("GetUp", "Notices") for p in [c, *(c.get("inside", []) if c.get("inside") != "sbom" else [])] if f"\n{p['name']}" not in notices or f"License: {p['license']}\n" not in notices]
check("every component has a license and is in the notices", not unresolved and not unnamed, ", ".join(unresolved + unnamed))
camera = root / "core/win-dshow/data/placeholder.png"
check("the virtual camera shows GetUp's picture, not OBS's logo", camera.is_file() and camera.read_bytes() == (Path(__file__).resolve().parent.parent / "src/app/camera-off.png").read_bytes())
strays = [f for f in files if f.lower().endswith((".pdb", ".lib", ".exp", ".ilk")) or "test" in f.lower() and not f.endswith(("obs-amf-test.exe", "obs-nvenc-test.exe", "obs-qsv-test.exe"))]
check("no symbols and no tests", not strays, ", ".join(strays[:8]))

here = {Path(f).name.lower() for f in files if f.startswith("bin/64bit/") and f.count("/") == 2}  # where Windows looks for every one of them
missing = {f"{Path(f).name} needs {n}" for f in files if f.lower().endswith((".exe", ".dll")) for n in imports(root / f)
           if n not in here and n not in manifest["windows"] and not n.startswith(("api-ms-win-", "ext-ms-win-"))}
check("every library is in the folder or in Windows", not missing, "; ".join(sorted(missing)[:8]))


def loaded(process):
    """Files of the modules loaded in the process."""
    psapi, handles, need = ctypes.WinDLL("psapi"), (wintypes.HMODULE * 1024)(), wintypes.DWORD()
    handle = wintypes.HANDLE(int(process._handle))
    if not psapi.EnumProcessModulesEx(handle, handles, ctypes.sizeof(handles), ctypes.byref(need), 3):
        return []
    name = ctypes.create_unicode_buffer(1024)
    return [name.value for h in handles[: need.value // ctypes.sizeof(wintypes.HMODULE)] if psapi.GetModuleFileNameExW(handle, wintypes.HMODULE(h), name, 1024)]


if not all(results):  # Windows would only show a message about the missing file
    print(f"verify-package: {results.count(False)} FAILED, not started")
    sys.exit(1)
if args.write:
    rows = [{"path": f, "sha256": hashlib.sha256((root / f).read_bytes()).hexdigest(), **{k: owners[f][0][k] for k in ("name", "version", "license")}} for f in files]
    args.write.write_text(json.dumps(rows, indent=1), "utf-8")

windows = os.environ["SystemRoot"]
env = {k: v for k, v in os.environ.items() if not k.upper().startswith(("QT", "QML", "PATH", "OBS"))} | {"PATH": rf"{windows}\System32;{windows}"}
modules = {Path(f).name.lower() for f in files if f.startswith("core/") and f.count("/") == 2 and f.endswith(".dll")}
want = modules | {"qt6quick.dll", "qwindows.dll", "libobs-d3d11.dll", "qtquickdialogsplugin.dll", "vcruntime140.dll"}
with tempfile.TemporaryDirectory(prefix="getup_package_", ignore_cleanup_errors=True) as data:
    app = subprocess.Popen([str(root / "bin/64bit/GetUp.exe"), "--data-dir", data], cwd=windows, env=env | {"TEMP": data, "TMP": data, "QML_DISABLE_DISK_CACHE": "1", "QSG_RHI_DISABLE_DISK_CACHE": "1"})  # killed below, it cannot tidy up; and Qt keeps those two in the folder of the user, whatever --data-dir says
    try:
        end, paths = time.time() + 40, []
        while time.time() < end and app.poll() is None and not want <= {Path(p).name.lower() for p in paths}:
            time.sleep(0.5)
            paths = loaded(app)
        time.sleep(3)  # it goes on after the last module
        alive = app.poll() is None
        check("the program starts and goes on", alive, "" if alive else f"exit {app.returncode:#x}")
        check("the engine loads all its modules", want <= {Path(p).name.lower() for p in paths}, ", ".join(sorted(want - {Path(p).name.lower() for p in paths})))
        check("the engine started", (Path(data) / "cache/win-capture").is_dir())  # made by a module, in the user's folder and not next to the program
        names = {Path(f).name.lower() for f in files}
        other = [p for p in paths if Path(p).name.lower() in names and not Path(p).resolve().is_relative_to(root)]
        check("nothing that GetUp brings comes from another place", not other, "; ".join(other[:6]))
    finally:
        app.kill()
        app.wait()
after = {p.relative_to(root).as_posix() for p in root.rglob("*") if p.is_file()}
check("it wrote nothing next to the program", after == set(files), ", ".join(sorted(after - set(files))[:6]))

print(f"verify-package: {results.count(False)} FAILED" if False in results else "verify-package: all passed")
sys.exit(0 if all(results) else 1)
