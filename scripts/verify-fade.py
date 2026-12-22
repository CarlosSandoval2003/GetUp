"""Verify the E6 transition recording written by `getup_engine_probe --record-fixture f.mkv --fade`.

Timeline (tools/engine_probe/main.cpp): 0-2 s red | 2.0-3.0 s fade to blue | 3.5 s type -> swipe (600 ms) while on air |
4.0-4.6 s swipe to red | 6 s end. 440 Hz tone (one source shared by both scenes) throughout.
usage: python -I scripts/verify-fade.py <ffmpeg-bin-dir> <file.mkv>   (needs numpy)
"""
import json
import subprocess
import sys
import tempfile
import wave
from pathlib import Path

import numpy as np

bindir, mkv = Path(sys.argv[1]), Path(sys.argv[2])
ffmpeg, ffprobe = str(bindir / "ffmpeg.exe"), str(bindir / "ffprobe.exe")
results = []


def check(name, ok, detail):
    results.append({"check": name, "pass": bool(ok), "detail": detail})


def run(*args):
    return subprocess.run(args, check=True, capture_output=True).stdout


def frame(t):
    raw = run(ffmpeg, "-v", "error", "-ss", str(t), "-i", str(mkv), "-frames:v", "1", "-vf", "format=rgb24", "-f", "rawvideo", "-")
    return np.frombuffer(raw, np.uint8).reshape(1080, 1920, 3).astype(int)


def near(px, rgb, tol=25):
    return np.abs(np.array(px) - np.array(rgb)).max() <= tol


info = json.loads(run(ffprobe, "-v", "error", "-show_format", "-of", "json", str(mkv)))
dur = float(info["format"]["duration"])
check("container duration ~6 s", abs(dur - 6) < 0.5, f"{dur:.3f}s")
pk = run(ffprobe, "-v", "error", "-select_streams", "v:0", "-show_entries", "packet=pts_time", "-of", "csv=p=0", str(mkv)).decode().split()
pts = np.sort(np.array([float(x) for x in pk]))
# The last 0.25 s is the output stopping: 30 recordings had 4 gaps of 34-66 ms, all in the final two frames (t >= 5.96 s of 6 s),
# none anywhere else. The transitions end well before, so they are checked up to there and the tail is only reported.
body = pts[pts < pts[-1] - 0.25]
gaps = np.diff(body)
tail = np.diff(pts[pts >= pts[-1] - 0.25 - 0.1]).max() if len(pts) > 2 else 0.0
check("no video gap across transitions", gaps.max() < 0.0334, f"{len(pk)} packets, max gap {gaps.max()*1000:.1f} ms before the last 0.25 s (stop tail gap {tail*1000:.1f} ms, not checked)")

RED, BLUE = (255, 0, 0), (0, 0, 255)
p = frame(1.0)[540, 960]
check("red before the fade", near(p, RED), f"{p.tolist()}")
p = frame(3.3)[540, 960]
check("blue after the fade", near(p, BLUE), f"{p.tolist()}")
# the fade is a real blend: mid-fade both channels are partway, and red falls / blue rises monotonically
mid = [frame(t)[540, 960] for t in (2.15, 2.35, 2.5, 2.65, 2.85)]
reds = [int(m[0]) for m in mid]
blues = [int(m[2]) for m in mid]
check("mid-fade frame is a blend (not a cut)", 70 < mid[2][0] < 190 and 70 < mid[2][2] < 190, f"t=2.5 {mid[2].tolist()}")
check("red falls and blue rises through the fade", all(a > b for a, b in zip(reds, reds[1:])) and all(a < b for a, b in zip(blues, blues[1:])), f"R {reds} B {blues}")
# swipe: part of the frame is already red, part still blue
f = frame(4.3)
row = f[540]
isred = (np.abs(row - np.array(RED)).max(axis=1) <= 40).mean()
isblue = (np.abs(row - np.array(BLUE)).max(axis=1) <= 40).mean()
check("swipe shows both scenes side by side", isred > 0.1 and isblue > 0.1, f"t=4.3 row: {isred:.0%} red, {isblue:.0%} blue")
p = frame(5.4)[540, 960]
check("red after the swipe", near(p, RED), f"{p.tolist()}")

with tempfile.TemporaryDirectory() as td:
    wav = Path(td) / "a.wav"
    run(ffmpeg, "-v", "error", "-y", "-i", str(mkv), "-vn", "-ac", "1", "-ar", "48000", "-c:a", "pcm_s16le", str(wav))
    with wave.open(str(wav)) as w:
        sig = np.frombuffer(w.readframes(w.getnframes()), np.int16).astype(float) / 32768.0
    for name, lo, hi in (("during the fade", 1.9, 3.1), ("around the type change", 3.4, 3.7), ("during the swipe", 3.9, 4.7)):
        seg = sig[int(lo * 48000):int(hi * 48000)]
        win = np.array([np.sqrt((seg[i:i + 960] ** 2).mean()) for i in range(0, len(seg) - 960, 960)])
        check(f"audio has no dropout {name}", win.min() > 0.25, f"min 20 ms RMS {win.min():.3f}, max {win.max():.3f}")
    seg = sig[int(4.7 * 48000):int(5.7 * 48000)]  # exactly 1 s: FFT bin = Hz
    peak = int(np.argmax(np.abs(np.fft.rfft(seg * np.hanning(len(seg))))))
    check("tone still 440 Hz at the end", abs(peak - 440) <= 2, f"peak bin {peak}")

print(json.dumps({"file": mkv.name, "results": results}, indent=1))
sys.exit(0 if all(r["pass"] for r in results) else 1)
