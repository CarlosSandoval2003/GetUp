"""Verify the replay-buffer files written by `getup_engine_probe --record-fixture <dir> --replay`.

Scenario (tools/engine_probe/main.cpp): 5 s buffer; program is red 0-4 s then blue; 440 Hz tone; two saves (at 11 s and 12.5 s).
Each file must hold only the tail (about 5 s, a little more because the cut starts at a keyframe), be all blue (the red part is
older than the buffer) and carry the tone.
usage: python -I scripts/verify-replay.py <ffmpeg-bin-dir> <replay-dir>   (needs numpy)
"""
import json
import subprocess
import sys
import tempfile
import wave
from pathlib import Path

import numpy as np

bindir, folder = Path(sys.argv[1]), Path(sys.argv[2])
ffmpeg, ffprobe = str(bindir / "ffmpeg.exe"), str(bindir / "ffprobe.exe")
results = []


def check(name, ok, detail):
    results.append({"check": name, "pass": bool(ok), "detail": detail})


def run(*args):
    return subprocess.run(args, check=True, capture_output=True).stdout


files = sorted(p for p in folder.iterdir() if p.suffix == ".mp4")
check("two replay files were written, none overwritten", len(files) == 2, [f.name for f in files])
for f in files[:2]:
    dur = float(json.loads(run(ffprobe, "-v", "error", "-show_format", "-of", "json", str(f)))["format"]["duration"])
    # libobs purges the buffer one keyframe group (2 s) at a time, so it holds 5 s minus up to one group, plus up to one group
    check(f"{f.name}: only the last ~5 s +-2 s (not the whole 11-12 s)", 2.5 <= dur <= 8.5, f"{dur:.2f} s")
    for label, t in (("first", 0.2), ("last", max(dur - 0.5, 0.5))):
        raw = run(ffmpeg, "-v", "error", "-ss", str(t), "-i", str(f), "-frames:v", "1", "-vf", "format=rgb24", "-f", "rawvideo", "-")
        p = np.frombuffer(raw, np.uint8).reshape(1080, 1920, 3).astype(int)[540, 960]
        check(f"{f.name}: {label} frame is blue (the red part fell out of the buffer)", p[2] > 230 and p[0] < 25, f"{p.tolist()}")
    with tempfile.TemporaryDirectory() as td:
        wav = Path(td) / "a.wav"
        run(ffmpeg, "-v", "error", "-y", "-i", str(f), "-vn", "-ac", "1", "-ar", "48000", "-c:a", "pcm_s16le", str(wav))
        with wave.open(str(wav)) as w:
            sig = np.frombuffer(w.readframes(w.getnframes()), np.int16).astype(float) / 32768.0
        seg = sig[int(1 * 48000):int(2 * 48000)]
        peak = int(np.argmax(np.abs(np.fft.rfft(seg * np.hanning(len(seg))))))
        check(f"{f.name}: 440 Hz tone present", abs(peak - 440) <= 2 and np.sqrt((seg ** 2).mean()) > 0.2, f"peak bin {peak}")

print(json.dumps({"folder": folder.name, "results": results}, indent=1))
sys.exit(0 if all(r["pass"] for r in results) else 1)
