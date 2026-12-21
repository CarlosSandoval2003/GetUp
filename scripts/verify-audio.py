"""Verify an E2 audio recording written by `getup_engine_probe --record-audio`.

--mode tone:    the 8 s fader/mute timeline: 0 dB | -20 dB | muted | 0 dB on a 440 Hz tone of RMS 0.3535 (amplitude 0.5).
                Phases are found from the 100 ms RMS envelope, not from wall-clock, so encoder start-up delay does not matter.
--mode devices: real capture; passes when the audio stream exists and is not digital silence (needs --expect-signal).
usage: python -I scripts/verify-audio.py <ffmpeg-bin-dir> <file.mkv> --mode tone|devices [--expect-signal] [--expect-hz N] [--json out.json]   (needs numpy)
"""
import json
import subprocess
import sys
import tempfile
import wave
from pathlib import Path

import numpy as np

args = sys.argv[1:]
bindir, mkv = Path(args[0]), Path(args[1])
mode = args[args.index("--mode") + 1]
expect_signal = "--expect-signal" in args
out_json = Path(args[args.index("--json") + 1]) if "--json" in args else None
ffmpeg, ffprobe = str(bindir / "ffmpeg.exe"), str(bindir / "ffprobe.exe")
results = []


def check(name, ok, detail):
    results.append({"check": name, "pass": bool(ok), "detail": detail})


def run(*a):
    return subprocess.run(a, check=True, capture_output=True).stdout


info = json.loads(run(ffprobe, "-v", "error", "-show_format", "-show_streams", "-of", "json", str(mkv)))
audio = [s for s in info["streams"] if s["codec_type"] == "audio"]
check("one AAC audio stream", len(audio) == 1 and audio[0]["codec_name"] == "aac", [s.get("codec_name") for s in audio])
check("audio 48 kHz stereo", bool(audio) and audio[0]["sample_rate"] == "48000" and audio[0]["channels"] == 2, [audio[0].get("sample_rate"), audio[0].get("channels")] if audio else None)

with tempfile.TemporaryDirectory() as td:
    wav = Path(td) / "a.wav"
    run(ffmpeg, "-v", "error", "-y", "-i", str(mkv), "-vn", "-ac", "1", "-ar", "48000", "-c:a", "pcm_s16le", str(wav))
    with wave.open(str(wav)) as w:
        sig = np.frombuffer(w.readframes(w.getnframes()), np.int16).astype(float) / 32768.0

dur = len(sig) / 48000
rms_all = float(np.sqrt((sig ** 2).mean())) if len(sig) else 0.0
db = lambda x: 20 * np.log10(x) if x > 1e-9 else -120.0
check("audio is not digital silence", rms_all > 1e-5 if (mode == "tone" or expect_signal) else True, f"{dur:.2f}s, RMS {db(rms_all):.1f} dBFS")

if mode == "tone":
    env = np.array([np.sqrt((sig[i:i + 4800] ** 2).mean()) for i in range(0, len(sig) - 4800, 4800)])  # 100 ms
    cls = np.where(env > 0.2, "H", np.where(env > 0.02, "L", "S"))  # 0.3535 / 0.0354 / ~0
    runs = []
    for c in cls:
        if runs and runs[-1][0] == c:
            runs[-1][1] += 1
        else:
            runs.append([c, 1])
    seq = "".join(r[0] for r in runs if r[1] >= 8)  # phases are 2 s = 20 windows; ignore blips shorter than 0.8 s
    check("phases in order: unity, -20 dB, muted, unity", seq == "HLSH", f"{seq} from runs {runs}")
    if seq == "HLSH":
        big = [r for r in runs if r[1] >= 8]
        start = 0
        levels = []
        for c, n in runs:
            if n >= 8:
                core = env[start + 3:start + n - 3]  # skip 300 ms around each transition
                levels.append((c, float(core.mean())))
            start += n
        check("unity phase RMS ~0.3535", abs(levels[0][1] - 0.3535) < 0.03, f"{levels[0][1]:.4f}")
        check("-20 dB phase is 20 dB lower (+-1.5)", abs(db(levels[0][1]) - db(levels[1][1]) - 20) < 1.5, f"{db(levels[0][1]) - db(levels[1][1]):.2f} dB")
        check("muted phase is silent (< -70 dBFS)", db(levels[2][1]) < -70, f"{db(levels[2][1]):.1f} dBFS")
        check("last unity phase back to ~0.3535", abs(levels[3][1] - 0.3535) < 0.03, f"{levels[3][1]:.4f}")
    seg = sig[int(0.5 * 48000):int(1.5 * 48000)]
    peak = int(np.argmax(np.abs(np.fft.rfft(seg * np.hanning(len(seg))))))
    check("tone is 440 Hz", abs(peak - 440) <= 3, f"FFT peak at {peak} Hz")

if "--expect-hz" in args:  # a known tone was played through the device: its frequency must be what was recorded
    hz = float(args[args.index("--expect-hz") + 1])
    loud = sig[int(np.argmax(np.abs(sig) > 0.05)):]
    seg = loud[48000 // 4:48000 // 4 + 48000]
    peak = int(np.argmax(np.abs(np.fft.rfft(seg * np.hanning(len(seg))))))
    check(f"recorded audio is the {hz:.0f} Hz tone that was played", len(seg) == 48000 and abs(peak - hz) <= 3, f"FFT peak at {peak} Hz")

report = {"file": mkv.name, "mode": mode, "duration_s": round(dur, 3), "rms_dbfs": round(db(rms_all), 2), "results": results}
print(json.dumps(report, indent=1, default=str))
if out_json:
    out_json.write_text(json.dumps(report, indent=1, default=str), encoding="utf-8")
sys.exit(0 if all(r["pass"] for r in results) else 1)
