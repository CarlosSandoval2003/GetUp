"""Verify the P02-05 scene-switch recording written by `getup_engine_probe --record-fixture f.mkv --switch`.

Timeline (see tools/engine_probe/main.cpp): 0-2 s red | 2 s cut to blue | 3 s green 400x400 square added
at (200,200) | 4 s that source deleted while on program | 5 s cut to red | 7 s end. 440 Hz tone throughout.
usage: python -I scripts/verify-switch.py <ffmpeg-bin-dir> <file.mkv>   (needs numpy)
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


info = json.loads(run(ffprobe, "-v", "error", "-show_format", "-show_streams", "-of", "json", str(mkv)))
dur = float(info["format"]["duration"])
check("container duration ~7 s", abs(dur - 7) < 0.5, f"{dur:.3f}s")
pk = run(ffprobe, "-v", "error", "-select_streams", "v:0", "-show_entries", "packet=pts_time", "-of", "csv=p=0", str(mkv)).decode().split()
pts = np.sort(np.array([float(x) for x in pk]))
# The last 0.25 s is the output stopping: 30 recordings had 4 gaps of 34-66 ms, all in the final two frames (t >= 5.96 s of 6 s),
# none anywhere else. The transitions end well before, so they are checked up to there and the tail is only reported.
body = pts[pts < pts[-1] - 0.25]
gaps = np.diff(body)
tail = np.diff(pts[pts >= pts[-1] - 0.25 - 0.1]).max() if len(pts) > 2 else 0.0
check("no video gap across switches", gaps.max() < 0.0334, f"{len(pk)} packets, max gap {gaps.max()*1000:.1f} ms before the last 0.25 s (stop tail gap {tail*1000:.1f} ms, not checked)")

RED, BLUE, GREEN = (255, 0, 0), (0, 0, 255), (0, 255, 0)
for t, name, bg, sq in [(1.0, "red before cut", RED, None), (2.5, "blue after cut", BLUE, False), (3.6, "blue + green square", BLUE, True),
                        (4.6, "blue after source deleted", BLUE, False), (6.2, "red after cut back", RED, None)]:
    f = frame(t)
    corner = f[900, 1700]  # outside the green square in every state
    ok = near(corner, bg)
    detail = f"t={t}s corner={corner.tolist()}"
    if sq is not None:
        inside = f[400, 400]  # inside (200..600, 200..600)
        want = GREEN if sq else BLUE
        ok = ok and near(inside, want)
        detail += f" square-px={inside.tolist()} expected {want}"
    check(name, ok, detail)

with tempfile.TemporaryDirectory() as td:
    wav = Path(td) / "a.wav"
    run(ffmpeg, "-v", "error", "-y", "-i", str(mkv), "-vn", "-ac", "1", "-ar", "48000", "-c:a", "pcm_s16le", str(wav))
    with wave.open(str(wav)) as w:
        sig = np.frombuffer(w.readframes(w.getnframes()), np.int16).astype(float) / 32768.0
    bad = []
    for s in range(1, int(len(sig) / 48000) - 1):
        seg = sig[s * 48000:(s + 1) * 48000]
        peak = int(np.argmax(np.abs(np.fft.rfft(seg * np.hanning(len(seg))))))
        rms = float(np.sqrt((seg ** 2).mean()))
        if abs(peak - 440) > 2 or abs(rms - 0.3535) > 0.03:
            bad.append((s, peak, round(rms, 3)))
    check("tone 440 Hz continuous across switches", not bad, f"{len(bad)} bad 1-second windows {bad}")
    # 20 ms windows around each cut: no dropout (RMS stays near the steady value)
    for cut in (2.0, 5.0):
        seg = sig[int((cut - 0.1) * 48000):int((cut + 0.1) * 48000)]
        win = np.array([np.sqrt((seg[i:i + 960] ** 2).mean()) for i in range(0, len(seg) - 960, 960)])
        check(f"no audio dropout around cut at {cut}s", win.min() > 0.25, f"min 20 ms RMS {win.min():.3f}")

print(json.dumps({"file": mkv.name, "results": results}, indent=1))
sys.exit(0 if all(r["pass"] for r in results) else 1)
