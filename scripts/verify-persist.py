"""E4 persistence across real restarts of GetUp.exe.

usage: python -I scripts/verify-persist.py <GetUp.exe>      (Qt bin on PATH)
 1. write:  edit scenes/settings/key/mixer, wait for the autosave, die without a clean exit (TerminateProcess, exit 42)
 2. verify: relaunch on the same data folder: the crash is reported, everything is restored, collections and profiles work, exit normally
 3. clean:  relaunch: no crash notice, data still there
 Then scan the whole data folder: the stream key must not appear in plaintext in any file, and the vault blob must exist while the profile lives.
"""
import ctypes
import json
import shutil
import subprocess
import sys
import tempfile
from pathlib import Path

exe = Path(sys.argv[1])
ffbin = Path(sys.argv[2]) if len(sys.argv) > 2 else None  # optional: directory with ffprobe.exe/ffmpeg.exe
data = Path(tempfile.mkdtemp(prefix="getup_persist_"))
SECRET = b"PERSIST-SENTINEL-KEY-"  # of the three destinations
results = []
folders = [data]  # removed at the end when everything passed


def check(name, ok, detail=""):
    results.append(ok)
    print(("PASS " if ok else "FAIL ") + name + (f" ({detail})" if detail != "" else ""), flush=True)


def phase(name, expect):
    p = subprocess.run([str(exe), "--persist-phase", name, "--data-dir", str(data)], cwd=exe.parent, capture_output=True, text=True, timeout=300)
    print("\n".join(l for l in p.stdout.splitlines() if l.startswith(("FAIL", "persist", "SKIP"))))
    if p.returncode == 77:
        sys.exit(77)
    check(f"phase {name} ends as expected", p.returncode == expect, f"exit {p.returncode}")
    check(f"phase {name}: the key is not in its output", SECRET not in p.stdout.encode() and SECRET not in p.stderr.encode())
    return p.returncode


def launch(name):
    return subprocess.Popen([str(exe), "--persist-phase", name, "--data-dir", str(data)], cwd=exe.parent, stdout=subprocess.PIPE, stderr=subprocess.STDOUT, text=True)


phase("write", 42)
marker = json.loads((data / "state" / "session.json").read_text())
check("after the crash the session marker says the app was running", marker.get("running") is True)
phase("verify", 0)
marker = json.loads((data / "state" / "session.json").read_text())
check("after a normal exit the marker says it closed cleanly", marker.get("running") is False)
phase("failsave", 0)
held = ctypes.windll.user32.RegisterHotKey(None, 1, 7, 0x84)  # Ctrl+Alt+Shift+F21, saved by the write phase: here another program has it first
check("another program takes the keys of a saved shortcut", held != 0)
phase("video", 0)
ctypes.windll.user32.UnregisterHotKey(None, 1)
app_doc = data / "config/app.json"
doc = json.loads(app_doc.read_text(encoding="utf8"))
doc["layout"] = {"x": 9000, "y": -5000, "width": 1000, "height": 600, "leftWidth": "wide", "rightWidth": -7, "rightTab": "nope"}
app_doc.write_text(json.dumps(doc), encoding="utf8")
phase("clean:layout", 0)
phase("clean:moved", 0)

# A second window while the first one is open: it must not write anything.
holder = launch("hold")
ready = holder.stdout.readline()
while ready and "READY" not in ready:
    ready = holder.stdout.readline()
check("the first window is holding the data folder", "READY" in ready)
own = ("instance.lock", "session.txt")  # the first window goes on writing its log
snapshot = {str(f): (f.stat().st_mtime_ns, f.stat().st_size) for f in data.rglob("*") if f.is_file() and f.name not in own}
phase("second", 0)
after = {str(f): (f.stat().st_mtime_ns, f.stat().st_size) for f in data.rglob("*") if f.is_file() and f.name not in own}
check("no document changed while the second window ran", snapshot == after, [k for k in after if snapshot.get(k) != after[k]])
(data / "release").write_text("x")
out, _ = holder.communicate(timeout=60)
check("the first window exits cleanly after the second one", holder.returncode == 0, holder.returncode)
phase("clean", 0)

def real_media(size, fps, num, den):
    """The canvas setting must reach a real file: record 3 s and read it back with ffprobe/ffmpeg."""
    d = Path(tempfile.mkdtemp(prefix="getup_vrec_"))
    folders.append(d)
    p = subprocess.run([str(exe), "--persist-phase", f"vrecord:{size}:{fps}", "--data-dir", str(d)], cwd=exe.parent, capture_output=True, text=True, timeout=300)
    out = [l[4:].strip() for l in p.stdout.splitlines() if l.startswith("OUT ")]
    check(f"record at {size} {fps} fps: the app finished", p.returncode == 0 and len(out) == 1, p.returncode)
    if not out or not Path(out[0]).exists():
        return
    info = json.loads(subprocess.run([str(ffbin / "ffprobe.exe"), "-v", "error", "-select_streams", "v:0", "-show_entries", "stream=width,height,r_frame_rate,codec_name:format=duration", "-of", "json", out[0]],
                                     capture_output=True, text=True).stdout)
    v = info["streams"][0]
    n, dd = (int(x) for x in v["r_frame_rate"].split("/"))
    w, h = (int(x) for x in size.split("x"))
    check(f"record at {size} {fps} fps: the file is {v['width']}x{v['height']} {v['r_frame_rate']}", v["width"] == w and v["height"] == h and abs(n / dd - num / den) < 0.1, v) # mkv stores milliseconds: 59.94 reads back as 19001/317
    dec = subprocess.run([str(ffbin / "ffmpeg.exe"), "-v", "error", "-i", out[0], "-f", "null", "-"], capture_output=True, text=True)
    check(f"record at {size} {fps} fps: decodes without errors and lasts about 3 s", dec.returncode == 0 and dec.stderr.strip() == "" and 2.5 <= float(info["format"]["duration"]) <= 6, dec.stderr.strip()[:200])


if ffbin:
    real_media("1080x1920", "30", 30, 1)
    real_media("1280x720", "59.94", 60000, 1001)
else:
    print("SKIP real-media canvas check: no ffmpeg directory given")

vault = list((data / "vault").glob("*.bin"))
kinds = sorted(v.name.split("-")[0] for v in vault)  # and the address of TikTok, which has a hidden part
check("the vault holds one encrypted key for each destination", kinds == ["server", "stream", "stream", "stream"], [v.name for v in vault])
leaks = [str(f) for f in data.rglob("*") if f.is_file() and SECRET in f.read_bytes()]
check("no file in the data folder contains the stream key", not leaks, leaks)

# A profile from before there could be several destinations, and one with a damaged list.
profile = next((data / "config/profiles").glob("*.json"))
doc = json.loads(profile.read_text(encoding="utf8"))
stream = doc["stream"]
first = stream.pop("destinations")[0]
stream.update({k: first[k] for k in ("service", "server", "customServer")})
profile.write_text(json.dumps(doc), encoding="utf8")
phase("onedestination", 0)
doc = json.loads(profile.read_text(encoding="utf8"))
check("it is saved in the new form", len(doc["stream"]["destinations"]) == 1 and "server" not in doc["stream"], list(doc["stream"]))
good = doc["stream"]["destinations"][0]
doc["stream"]["destinations"] = [good, dict(good), "junk", {"id": "../../x", "service": "No such service", "name": 7}]
profile.write_text(json.dumps(doc), encoding="utf8")
phase("baddestinations", 0)
docs = list((data / "config").rglob("*.json"))
check("settings and collections are plain JSON documents", len(docs) >= 3 and all(json.loads(d.read_text(encoding="utf8")) is not None for d in docs), len(docs))
if all(results):
    for d in folders:
        shutil.rmtree(d, ignore_errors=True)
print(f"persist: {sum(results)}/{len(results)} checks passed")
sys.exit(0 if all(results) else 1)
