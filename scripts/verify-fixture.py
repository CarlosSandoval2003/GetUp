"""Verify a GetUp fixture recording (P01-04): known video pattern + 440 Hz tone, A/V timing.

usage: python -I scripts/verify-fixture.py <ffmpeg-bin-dir> <file.mkv> [--duration 15]
Exit 0 only if every check passes. Needs numpy and the ffmpeg/ffprobe pinned in dependencies/lock.json.
"""
import json
import subprocess
import sys
import tempfile
import wave
from pathlib import Path

import numpy as np

bindir, mkv = Path(sys.argv[1]), Path(sys.argv[2])
expected_dur = float(sys.argv[sys.argv.index("--duration") + 1]) if "--duration" in sys.argv else 15.0
ffmpeg, ffprobe = str(bindir / "ffmpeg.exe"), str(bindir / "ffprobe.exe")
results = []


def check(name, ok, detail):
    results.append({"check": name, "pass": bool(ok), "detail": detail})


def run(*args):
    return subprocess.run(args, check=True, capture_output=True).stdout


info = json.loads(run(ffprobe, "-v", "error", "-show_format", "-show_streams", "-of", "json", str(mkv)))
v = next(s for s in info["streams"] if s["codec_type"] == "video")
a = next(s for s in info["streams"] if s["codec_type"] == "audio")
check("video codec/size/fps", (v["codec_name"], v["width"], v["height"], v["r_frame_rate"]) == ("h264", 1920, 1080, "60/1"),
      f'{v["codec_name"]} {v["width"]}x{v["height"]} {v["r_frame_rate"]}')
check("video color tagging", (v.get("color_space"), v.get("color_range")) == ("bt709", "tv"), f'{v.get("color_space")}/{v.get("color_range")}')
check("audio codec/rate/channels", (a["codec_name"], a["sample_rate"], a["channels"]) == ("aac", "48000", 2),
      f'{a["codec_name"]} {a["sample_rate"]} Hz x{a["channels"]}')
dur = float(info["format"]["duration"])
check("container duration", abs(dur - expected_dur) < 0.5, f"{dur:.3f}s vs requested {expected_dur}s")

# --- video packet timing: constant 1/60 s cadence, no drops ---
pk = run(ffprobe, "-v", "error", "-select_streams", "v:0", "-show_entries", "packet=pts_time", "-of", "csv=p=0", str(mkv)).decode().split()
pts = np.sort(np.array([float(x) for x in pk]))
gaps = np.diff(pts)
check("video frame count", abs(len(pts) - expected_dur * 60) <= 2, f"{len(pts)} packets (expected ~{expected_dur * 60:.0f})")
check("video cadence", gaps.max() < 0.0334 and gaps.min() > 0.0, f"gap min {gaps.min()*1000:.2f} ms, max {gaps.max()*1000:.2f} ms (nominal 16.67)")

with tempfile.TemporaryDirectory() as td:
    def frame(t):
        raw = run(ffmpeg, "-v", "error", "-ss", str(t), "-i", str(mkv), "-frames:v", "1", "-vf", "format=rgb24", "-f", "rawvideo", "-")
        return np.frombuffer(raw, np.uint8).reshape(1080, 1920, 3).astype(int)

    # --- colour bars (top half) ---
    expected = [(255, 255, 255), (255, 255, 0), (0, 255, 255), (0, 255, 0), (255, 0, 255), (255, 0, 0), (0, 0, 255), (0, 0, 0)]
    f2 = frame(2.0)
    worst = 0
    for i, rgb in enumerate(expected):
        x = int(240 * i + 120)
        px = f2[270, x - 10:x + 10].mean(axis=0)
        worst = max(worst, np.abs(px - np.array(rgb)).max())
    check("colour bars order+value", worst <= 20, f"max channel error {worst:.1f} (limit 20, limited-range round trip)")

    # --- moving marker (bottom half, white 120 px square at y~0.65h, 480 px/s) ---
    def marker_x(img):
        band = img[int(1080 * 0.65) + 20: int(1080 * 0.65) + 100, :, :].min(axis=2) > 200
        cols = np.where(band.any(axis=0))[0]
        return (cols.min() + cols.max()) / 2 if cols.size else None

    x2, x3 = marker_x(f2), marker_x(frame(3.0))
    ok = x2 is not None and x3 is not None and abs((x3 - x2) % 1800 - 480) < 60  # travel = 1920-120; seek lands on a frame boundary
    check("marker moves ~480 px/s", ok, f"x(2s)={x2} x(3s)={x3}")

    # --- audio: 440 Hz sine, 0.5 amplitude, steady over the whole file ---
    wav = Path(td) / "a.wav"
    run(ffmpeg, "-v", "error", "-y", "-i", str(mkv), "-vn", "-ac", "1", "-ar", "48000", "-c:a", "pcm_s16le", str(wav))
    with wave.open(str(wav)) as w:
        sig = np.frombuffer(w.readframes(w.getnframes()), np.int16).astype(float) / 32768.0
    check("audio length matches video", abs(len(sig) / 48000 - dur) < 0.15, f"audio {len(sig)/48000:.3f}s vs container {dur:.3f}s")
    bad = []
    for s in range(1, int(len(sig) / 48000) - 1):  # skip first/last second (encoder priming / flush)
        seg = sig[s * 48000:(s + 1) * 48000]
        peak = np.argmax(np.abs(np.fft.rfft(seg * np.hanning(len(seg))))) # 1 Hz bins
        rms = float(np.sqrt((seg ** 2).mean()))
        if abs(peak - 440) > 2 or abs(rms - 0.3535) > 0.03:
            bad.append((s, int(peak), round(rms, 3)))
    check("tone 440 Hz @ -9 dBFS every second", not bad, f"{len(bad)} bad windows {bad[:3]}")

print(json.dumps({"file": mkv.name, "results": results}, indent=1))
sys.exit(0 if all(r["pass"] for r in results) else 1)
