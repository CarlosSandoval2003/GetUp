"""P03-08: a local session end to end with real restarts of GetUp.exe, and its files read back.

usage: python -I scripts/verify-session.py <ffmpeg-bin> <GetUp.exe> [--mic]      (Qt bin on PATH)
 session:  screen capture + microphone on separate tracks, scene cuts, a pause, a saved replay, closed with the X while recording
 session2: everything restored, MP4 copy, another recording, closed maximized
 session3: Windows ends the session while recording to MP4; the process is killed as soon as the message is answered
The microphone is opened but recorded muted; --mic records it for real. Everything recorded is deleted at the end.
"""
import json
import re
import subprocess
import sys
import tempfile
from pathlib import Path

ff, exe = Path(sys.argv[1]), Path(sys.argv[2])
extra = [a for a in sys.argv[3:] if a == "--mic"]
results = []


def check(name, ok, detail=""):
    results.append(bool(ok))
    print(("PASS " if ok else "FAIL ") + name + (f" ({detail})" if detail != "" else ""), flush=True)


def probe(path):
    p = subprocess.run([str(ff / "ffprobe.exe"), "-v", "error", "-show_entries", "stream=codec_type,codec_name,width,height:format=duration", "-of", "json", str(path)], capture_output=True, text=True)
    info = json.loads(p.stdout or "{}")
    kinds = [s["codec_type"] for s in info.get("streams", [])]
    video = next((s for s in info.get("streams", []) if s["codec_type"] == "video"), {})
    return kinds, (video.get("width"), video.get("height")), float(info.get("format", {}).get("duration", 0))


def decodes(path):
    p = subprocess.run([str(ff / "ffmpeg.exe"), "-v", "error", "-i", str(path), "-map", "0", "-f", "null", "-"], capture_output=True, text=True)
    return p.returncode == 0 and not p.stderr.strip()


def scenes(path, fps=10):
    """'C' for the grey card (#555555 is luma 89), 'S' for the screen, 'b' for black: ten samples per second."""
    raw = subprocess.run([str(ff / "ffmpeg.exe"), "-v", "error", "-i", str(path), "-vf", f"fps={fps},scale=64:36:flags=area,format=yuv420p,extractplanes=y", "-f", "rawvideo", "-"], capture_output=True).stdout
    out = ""
    for i in range(0, len(raw) - 2303, 2304):
        f = raw[i:i + 2304]
        out += "b" if max(f) < 24 else "C" if min(f) >= 87 and max(f) <= 91 else "S"
    return out


def peak(path, track):
    p = subprocess.run([str(ff / "ffmpeg.exe"), "-hide_banner", "-i", str(path), "-map", f"0:a:{track}", "-af", "volumedetect", "-f", "null", "-"], capture_output=True, text=True)
    return next((float(l.split("max_volume:")[1].split()[0]) for l in p.stderr.splitlines() if "max_volume:" in l), None)


with tempfile.TemporaryDirectory(prefix="getup_session_", ignore_cleanup_errors=True) as tmp:
    data = Path(tmp)

    def phase(name, expect):
        p = subprocess.run([str(exe), "--persist-phase", name, "--data-dir", str(data), *extra], cwd=exe.parent, capture_output=True, text=True, timeout=90)
        lines = p.stdout.splitlines()
        print("\n".join(l for l in lines if l.startswith(("FAIL", "PASS", "SKIP", "  "))), flush=True)
        if p.returncode == 77:
            sys.exit(77)
        check(f"phase {name} ends as expected", p.returncode == expect, f"exit {p.returncode}")
        return dict(l.split(" ", 1) for l in lines if l.startswith(("RECORDING ", "REPLAY ", "MIC ")))

    def marker():
        return json.loads((data / "state/session.json").read_text())["running"]

    out = phase("session", 0)
    rec, replay = Path(out.get("RECORDING", "x")), Path(out.get("REPLAY", "x"))
    check("the session is marked as closed normally", marker() is False)
    kinds, size, seconds = probe(rec)
    check("the recording has 1080p video and four separate audio tracks", kinds == ["video"] + ["audio"] * 4 and size == (1920, 1080), f"{kinds} {size}")
    check("the recording decodes without errors", decodes(rec))
    seen = scenes(rec)
    check("it shows the screen, the card, the screen", re.fullmatch("S+C+S+", seen), seen)
    black = scenes(rec, 60).count("b")  # the capture stops while its scene is off air: GetUp starts it again before the cut
    check("no black frame at the cuts", black == 0, f"{black} of 60 per second")
    check("the pause is not in it: 1.5 s + 1 s of the card", 21 <= seen.count("C") <= 31, f"{seen.count('C') / 10} s of {seconds:.1f} s")
    if out.get("MIC") == "1":
        level = peak(rec, 2)
        if extra:
            check("the microphone track is not silent", level is not None and level > -80, f"peak {level} dB")
        else:
            check("the muted microphone track is silent", level is not None and level <= -90, f"peak {level} dB")
    kinds, size, seconds = probe(replay)
    check("the replay plays: 1080p, sound, 2 to 6 s", kinds == ["video", "audio"] and size == (1920, 1080) and 2 <= seconds <= 6 and decodes(replay), f"{kinds} {seconds:.1f} s")

    second = Path(phase("session2", 0).get("RECORDING", "x"))
    check("the session is marked as closed normally again", marker() is False)
    copy = rec.with_suffix(".mp4")
    check("the MP4 copy has the same tracks and length", probe(copy)[0] == probe(rec)[0] and abs(probe(copy)[2] - probe(rec)[2]) < 0.2 and decodes(copy), probe(copy))
    seen = scenes(second)
    check("the recording after the restart shows both scenes, without a black frame", second != rec and re.fullmatch("S+C+S+", seen) and "b" not in scenes(second, 60) and decodes(second), seen)

    last = Path(phase("session3", 43).get("RECORDING", "x"))
    check("Windows ending the session counts as a normal close", marker() is False)
    kinds, size, seconds = probe(last)
    check("the MP4 it interrupted is finished and plays", last.suffix == ".mp4" and kinds == ["video"] + ["audio"] * 4 and seconds > 1.5 and decodes(last), f"{kinds} {seconds:.1f} s")
    docs = [json.loads(p.read_text(encoding="utf8")) for p in (data / "config/collections").glob("*.json")]
    check("a change made in the last second is saved", len(docs) == 1 and [s["name"] for s in docs[0]["studio"]["scenes"]] == ["Last second", "Game"], [s["name"] for d in docs for s in d["studio"]["scenes"]])

print(f"session: {sum(results)}/{len(results)} checks passed")
sys.exit(0 if all(results) else 1)
