"""Verify the E6 filter recording written by `getup_engine_probe --record-fixture f.mkv --filters`.

Timeline (tools/engine_probe/main.cpp): red source + 440 Hz tone | 0-2 s no filters | 2-4 s video filter (saturation -1 = grey) on the
red source and audio filter (gain -20 dB) on the tone | 4-6 s both filters switched off again.
usage: python -I scripts/verify-filters.py <ffmpeg-bin-dir> <file.mkv>   (needs numpy)
"""
import json
import subprocess
import sys
import tempfile
import wave
from pathlib import Path

import numpy as np

bindir, mkv = Path(sys.argv[1]), Path(sys.argv[2])
ffmpeg = str(bindir / "ffmpeg.exe")
results = []


def check(name, ok, detail):
    results.append({"check": name, "pass": bool(ok), "detail": detail})


def run(*args):
    return subprocess.run(args, check=True, capture_output=True).stdout


def px(t):
    raw = run(ffmpeg, "-v", "error", "-ss", str(t), "-i", str(mkv), "-frames:v", "1", "-vf", "format=rgb24", "-f", "rawvideo", "-")
    return np.frombuffer(raw, np.uint8).reshape(1080, 1920, 3).astype(int)[540, 960]


for name, t in (("before the filter", 1.0), ("after it is switched off", 5.0)):
    p = px(t)
    check(f"red {name}", p[0] > 230 and p[1] < 25 and p[2] < 25, f"{p.tolist()}")
p = px(3.0)
check("video filter turns red into grey", abs(p[0] - p[1]) < 12 and abs(p[1] - p[2]) < 12 and 20 < p[0] < 235, f"{p.tolist()}")

with tempfile.TemporaryDirectory() as td:
    wav = Path(td) / "a.wav"
    run(ffmpeg, "-v", "error", "-y", "-i", str(mkv), "-vn", "-ac", "1", "-ar", "48000", "-c:a", "pcm_s16le", str(wav))
    with wave.open(str(wav)) as w:
        sig = np.frombuffer(w.readframes(w.getnframes()), np.int16).astype(float) / 32768.0

    def rms(lo, hi):
        seg = sig[int(lo * 48000):int(hi * 48000)]
        return float(np.sqrt((seg ** 2).mean()))

    before, during, after = rms(0.5, 1.8), rms(2.4, 3.8), rms(4.4, 5.8)
    ratio = during / before
    check("tone level before the filter", before > 0.2, f"RMS {before:.3f}")
    check("gain filter lowers the tone by ~20 dB", 0.07 < ratio < 0.14, f"RMS {during:.4f} = {20*np.log10(ratio):.1f} dB vs before")
    check("tone back to full level once the filter is off", abs(after / before - 1) < 0.1, f"RMS {after:.3f}")
    seg = sig[int(4.5 * 48000):int(5.5 * 48000)]
    peak = int(np.argmax(np.abs(np.fft.rfft(seg * np.hanning(len(seg))))))
    check("tone still 440 Hz at the end", abs(peak - 440) <= 2, f"peak bin {peak}")

print(json.dumps({"file": mkv.name, "results": results}, indent=1))
sys.exit(0 if all(r["pass"] for r in results) else 1)
