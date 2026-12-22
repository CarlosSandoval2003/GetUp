"""Verify the replay-buffer files written by `getup_engine_probe --record-fixture <dir> --replay`.

Scenario (tools/engine_probe/main.cpp): 5 s buffer; program is red 0-4 s then blue; 440 Hz tone; three saves with the same name (at
11 s, 12.5 s and 14 s, the last one followed at once by a stop) while a recording runs. Each file must hold only the tail (about 5 s, a
little more because the cut starts at a keyframe), be all blue (the red part is older than the buffer), carry the tone and last what
GetUp reported (clips.txt). The recording must not notice any of it. gone/ holds the one replay saved after a failed save.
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
expected = ["Replay 100% test (1).mp4", "Replay 100% test (2).mp4", "Replay 100% test.mp4"]
check("three saves with one name gave three files", [f.name for f in files] == expected, [f.name for f in files])
reported = dict(line.split("\t") for line in (folder / "clips.txt").read_text().splitlines())
gone = list((folder / "gone").iterdir())
check("the save after a failed one wrote its file", len(gone) == 1 and gone[0].stat().st_size > 10000, [f.name for f in gone])
times = sorted(float(t.rstrip(",")) for t in run(ffprobe, "-v", "error", "-select_streams", "v:0", "-show_entries", "packet=pts_time", "-of", "csv=p=0",
                                              str(folder / "peer.mkv")).decode().split())
gap = max(b - a for a, b in zip(times, times[1:]) if b < times[-1] - 0.25)  # the stop tail is not checked (see verify-fade.py)
check("the recording kept its frame cadence through three saves and the stop", times[-1] > 15 and gap < 0.025, f"{times[-1]:.2f} s, max gap {gap * 1000:.0f} ms")
for f in files:
    dur = float(json.loads(run(ffprobe, "-v", "error", "-show_format", "-of", "json", str(f)))["format"]["duration"])
    check(f"{f.name}: lasts what GetUp reported", abs(dur - float(reported[f.name])) < 0.1, f"{dur:.2f} s, reported {reported[f.name]}")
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
