"""Verify the recordings of `getup_engine_probe --dual-canvas <folder>` (P08-02): one set of sources, a horizontal and a vertical canvas.

usage: python -I scripts/verify-dual.py <ffmpeg-bin-dir> <folder>
Exit 0 only if every check passes. Needs numpy.
"""
import json
import subprocess
import sys
from pathlib import Path

import numpy as np

bindir, folder = Path(sys.argv[1]), Path(sys.argv[2])
wide, tall, slow = (str(folder / n) for n in ("horizontal.mkv", "vertical.mkv", "vertical-30fps.mkv"))
failed = 0


def check(name, ok, detail):
    global failed
    failed += not ok
    print("PASS" if ok else "FAIL", f"{name}: {detail}")


def run(tool, *args):
    return subprocess.run([str(bindir / tool), "-v", "error", *args], check=True, capture_output=True).stdout


def picture(path, second, w, h):
    return np.frombuffer(run("ffmpeg.exe", "-ss", str(second), "-i", path, "-frames:v", "1", "-pix_fmt", "rgb24", "-f", "rawvideo", "-"), np.uint8).reshape(h, w, 3).astype(int)


def is_color(img, x, y, rgb):
    return np.abs(img[y - 5:y + 5, x - 5:x + 5].reshape(-1, 3).mean(axis=0) - rgb).max() <= 20


def marker(path, w):  # left edge of the white square in every frame; -1 where it is not whole
    rows = np.frombuffer(run("ffmpeg.exe", "-i", path, "-vf", f"crop={w}:2:0:760,format=gray", "-fps_mode", "passthrough", "-f", "rawvideo", "-"), np.uint8).reshape(-1, 2, w)[:, 0] > 160
    return np.array([int(np.argmax(r)) if 118 <= r.sum() <= 122 and 0 < np.argmax(r) and not r[-1] else -1 for r in rows])


mw, mt = marker(wide, 1920), marker(tall, 1080)
mt = np.where(mt >= 0, mt + 420, -1)  # the vertical canvas shows the game from there on
best = max(range(0, 200), key=lambda d: sum(1 for i, x in enumerate(mt) if x >= 0 and 0 <= i + d < len(mw) and abs(mw[i + d] - x) <= 1))
later = best / 60  # how long after the horizontal one the vertical one starts

for path, w, h, fps, seconds in ((wide, 1920, 1080, 60, 8 + later), (tall, 1080, 1920, 60, 6), (slow, 1080, 1920, 30, 2)):
    info = json.loads(run("ffprobe.exe", "-show_format", "-show_streams", "-of", "json", path))
    v, a = (next(s for s in info["streams"] if s["codec_type"] == t) for t in ("video", "audio"))
    name = Path(path).stem
    check(f"{name} size and frame rate", (v["width"], v["height"], v["r_frame_rate"], v.get("sample_aspect_ratio", "1:1")) == (w, h, f"{fps}/1", "1:1"), f'{v["width"]}x{v["height"]} {v["r_frame_rate"]}')
    length = float(info["format"]["duration"])
    check(f"{name} length", abs(length - seconds) < 0.5, f"{length:.2f} s, asked for {seconds:.2f}")
    check(f"{name} sound starts with the picture", abs(float(v["start_time"]) - float(a["start_time"])) < 0.05, f'{float(a["start_time"]) - float(v["start_time"]):+.3f} s')
    gaps = np.diff(np.sort(np.array([float(x) for x in run("ffprobe.exe", "-select_streams", "v:0", "-show_entries", "packet=pts_time", "-of", "csv=p=0", path).decode().split()])))[:-4]  # x264 hands them over out of order, and the stop can leave out one of the last
    check(f"{name} has a frame every {1000 / fps:.1f} ms", np.abs(gaps - 1 / fps).max() < 0.002, f"{gaps.min() * 1000:.1f} to {gaps.max() * 1000:.1f} ms")
    sound = np.frombuffer(run("ffmpeg.exe", "-i", path, "-vn", "-ac", "1", "-ar", "48000", "-f", "s16le", "-"), np.int16) / 32768
    seconds_of = [sound[i * 24000:(i + 1) * 24000] for i in range(1, len(sound) // 24000 - 1)]
    loud = [float(np.sqrt((s ** 2).mean())) for s in seconds_of]
    pitch = {int(np.argmax(np.abs(np.fft.rfft(s * np.hanning(len(s))))) * 2) for s in seconds_of}
    check(f"{name} has the tone once, not twice as loud", pitch == {440} and max(abs(r - 0.3535) for r in loud) < 0.03, f"{pitch} Hz, {min(loud):.3f} to {max(loud):.3f} (0.354)")

GREEN, MAGENTA, BLACK = (0, 255, 0), (255, 0, 255), (0, 0, 0)
for second, name, in_wide, in_tall in ((1, "the camera is in both, each with its place and size", GREEN, GREEN), (3, "hidden in the vertical one, it stays in the horizontal one", GREEN, BLACK),
                                       (5, "another colour of the camera shows in both", MAGENTA, MAGENTA)):
    w, t = picture(wide, second + later, 1920, 1080), picture(tall, second, 1080, 1920)
    check(name, is_color(w, 1600, 940, in_wide) and is_color(t, 540, 1400, in_tall), f"second {second}")
    if second == 1:
        bars = [(255, 255, 0), (0, 255, 255), (0, 255, 0), (255, 0, 255), (255, 0, 0), (0, 0, 255)]
        check("the vertical one shows the middle of the game, not squeezed", all(is_color(t, x, 270, c) for x, c in zip((30, 180, 420, 660, 900, 1050), bars)), "bars at 60, 300, 540, 780, 1020")
        seen = next(i for i, x in enumerate(mt) if i > 20 and x >= 0) / 60 + 0.05
        white = picture(tall, seen, 1080, 1920)[600:900].min(axis=2) > 200
        check("a square is still a square there", abs(int(white.any(axis=0).sum()) - 120) <= 2 and abs(int(white.any(axis=1).sum()) - 120) <= 2, f"{white.any(axis=0).sum()}x{white.any(axis=1).sum()}, of 120x120")

pairs = [(mw[i + best], x) for i, x in enumerate(mt) if x >= 0 and i + best < len(mw) and mw[i + best] >= 0]
off = [abs(int(a) - int(b)) for a, b in pairs]
check("both show the same moment of the source, frame after frame", len(pairs) > 150 and max(off) <= 1, f"{len(pairs)} frames compared, {max(off)} px apart at most, the vertical file starts {later:.2f} s later")
steps = np.array([b - a for a, b in zip(mw, mw[1:]) if a >= 0 and b >= a])
check("the source moves at its own speed, not twice as fast", np.median(steps) == 8, f"{np.median(steps) * 60:.0f} px per second, of 480")
check("the vertical one starts and stops without freezing the horizontal one", (steps == 0).sum() <= 2, f"{(steps == 0).sum()} repeated frames")  # QuickSync does: libobs waits 1.2 s while it opens
sys.exit(1 if failed else 0)
