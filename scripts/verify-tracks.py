"""Verify a two-track recording written by `getup_engine_probe --record-fixture <stem> --tracks <container>`.

Scenario (tools/engine_probe/main.cpp): strip A (0 dB) is mixed into track 1 only, strip B (-20 dB) into track 2 only; both play the
same 440 Hz tone. So the file must hold two audio streams whose levels differ by 20 dB, each a clean 440 Hz.
usage: python -I scripts/verify-tracks.py <ffmpeg-bin-dir> <file-stem-glob-dir> <stem> [--fragmented]   (needs numpy)
"""
import json
import subprocess
import sys
import tempfile
import wave
from pathlib import Path

import numpy as np

bindir, folder, stem = Path(sys.argv[1]), Path(sys.argv[2]), sys.argv[3]
fragmented = "--fragmented" in sys.argv
ffmpeg, ffprobe = str(bindir / "ffmpeg.exe"), str(bindir / "ffprobe.exe")
results = []


def check(name, ok, detail):
    results.append({"check": name, "pass": bool(ok), "detail": detail})


def run(*args):
    return subprocess.run(args, check=True, capture_output=True).stdout


files = sorted(folder.glob(stem + ".*"))
check("one recording file was written", len(files) == 1, [f.name for f in files])
if len(files) == 1:
    f = files[0]
    streams = json.loads(run(ffprobe, "-v", "error", "-show_streams", "-of", "json", str(f)))["streams"]
    kinds = [s["codec_type"] for s in streams]
    check("one video and two audio streams", kinds.count("video") == 1 and kinds.count("audio") == 2, kinds)
    if fragmented:
        data = f.read_bytes()
        check("fragmented MP4: moof boxes present", b"moof" in data, f"{len(data)} bytes")
    rms = []
    with tempfile.TemporaryDirectory() as td:
        for i in range(2):
            wav = Path(td) / f"t{i}.wav"
            run(ffmpeg, "-v", "error", "-y", "-i", str(f), "-map", f"0:a:{i}", "-ac", "1", "-ar", "48000", "-c:a", "pcm_s16le", str(wav))
            with wave.open(str(wav)) as w:
                sig = np.frombuffer(w.readframes(w.getnframes()), np.int16).astype(float) / 32768.0
            seg = sig[int(1.5 * 48000):int(3.5 * 48000)]
            peak = int(np.argmax(np.abs(np.fft.rfft(seg[:48000] * np.hanning(48000)))))
            rms.append(float(np.sqrt((seg ** 2).mean())))
            check(f"track {i + 1} carries a 440 Hz tone", abs(peak - 440) <= 2 and rms[-1] > 0.02, f"peak bin {peak}, RMS {rms[-1]:.4f}")
    if len(rms) == 2 and rms[1] > 0:
        db = 20 * np.log10(rms[1] / rms[0])
        check("track 2 is 20 dB below track 1 (each strip went to its own track)", -21.5 < db < -18.5, f"{db:.1f} dB")

print(json.dumps({"file": stem, "results": results}, indent=1))
sys.exit(0 if all(r["pass"] for r in results) else 1)
