"""Check that a real capture recording is neither black nor flat (P02 capture classes), then delete it.

usage: python -I scripts/verify-capture.py <ffmpeg-bin-dir> <file.mkv>
The recording contains whatever was on the captured screen/window/camera, so only numbers are printed and the
file is always deleted. Pass = median frame mean luma > 6/255 (not black) and median std > 4 (not one flat colour).
A static desktop legitimately has no motion, so motion is reported but not required.
"""
import json
import subprocess
import sys
from pathlib import Path

import numpy as np

bindir, mkv = Path(sys.argv[1]), Path(sys.argv[2])
try:
    info = json.loads(subprocess.run([str(bindir / "ffprobe.exe"), "-v", "error", "-select_streams", "v:0", "-show_entries",
                                      "stream=width,height,nb_frames", "-show_entries", "format=duration", "-of", "json", str(mkv)],
                                     check=True, capture_output=True).stdout)
    raw = subprocess.run([str(bindir / "ffmpeg.exe"), "-v", "error", "-i", str(mkv), "-vf", "fps=2,scale=320:180,format=gray", "-f", "rawvideo", "-"],
                         check=True, capture_output=True).stdout
    frames = np.frombuffer(raw, np.uint8).reshape(-1, 180, 320).astype(float)
    means, stds = frames.mean(axis=(1, 2)), frames.std(axis=(1, 2))
    motion = float(np.abs(np.diff(frames, axis=0)).mean()) if len(frames) > 1 else 0.0
    ok = len(frames) >= 4 and np.median(means) > 6 and np.median(stds) > 4
    print(json.dumps({"file": mkv.name, "pass": bool(ok), "duration_s": float(info["format"]["duration"]),
                      "size": [info["streams"][0]["width"], info["streams"][0]["height"]], "sampled_frames": len(frames),
                      "median_mean_luma": round(float(np.median(means)), 1), "median_std_luma": round(float(np.median(stds)), 1),
                      "mean_frame_to_frame_change": round(motion, 2)}))
    sys.exit(0 if ok else 1)
finally:
    mkv.unlink(missing_ok=True)
