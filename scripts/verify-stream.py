"""E3 streaming evidence: run `getup_engine_probe --stream` against a loopback RTMP receiver and check what arrived.

The receiver is ffmpeg itself in RTMP listen mode, bound to 127.0.0.1 only (nothing is downloaded, nothing leaves the machine).
usage: python -I scripts/verify-stream.py <ffmpeg-bin-dir> <getup_engine_probe.exe> --scenario basic|reconnect|delay|app [--app GetUp.exe] [--json out.json]   (needs numpy)

basic:     8 s stream; the received file must be H.264 + AAC, decode without errors, 60 fps, ~2 s keyframes, a 440 Hz tone,
           the key must not appear in the probe's output or report.
reconnect: the receiver is killed mid-stream and a second one starts on the same port; libobs must reconnect by itself and the
           second receiver must get decodable audio and video.
app:       the real GetUp window (--selftest --stream-to) goes live through the controller, then the same file checks.
delay:     the same stream with a 4 s delay reaches the receiver at least 3 s later than without delay.
"""
import json
import socket
import subprocess
import sys
import tempfile
import time
import wave
from pathlib import Path

import numpy as np

args = sys.argv[1:]
bindir, probe = Path(args[0]), Path(args[1])
scenario = args[args.index("--scenario") + 1]
out_json = Path(args[args.index("--json") + 1]) if "--json" in args else None
ffmpeg, ffprobe = str(bindir / "ffmpeg.exe"), str(bindir / "ffprobe.exe")
KEY = "getupSENTINEL9f3c"
results = []
work = Path(tempfile.mkdtemp(prefix="getup_stream_"))


def check(name, ok, detail=""):
    results.append({"check": name, "pass": bool(ok), "detail": detail})
    print(("PASS " if ok else "FAIL ") + name + (f" ({detail})" if detail != "" else ""), flush=True)


def free_port():
    with socket.socket() as s:
        s.bind(("127.0.0.1", 0))
        return s.getsockname()[1]


def receiver(port, out):
    """ffmpeg waits for one RTMP publisher on loopback and copies what it receives into a Matroska file."""
    return subprocess.Popen([ffmpeg, "-hide_banner", "-loglevel", "error", "-y", "-listen", "1", "-i", f"rtmp://127.0.0.1:{port}/live/{KEY}",
                             "-c", "copy", "-f", "matroska", str(out)], stderr=subprocess.PIPE, stdout=subprocess.DEVNULL)


def probe_cmd(port, seconds, report, extra=()):
    return [str(probe), "--stream", f"rtmp://127.0.0.1:{port}/live", "--key", KEY, "--seconds", str(seconds), "--report", str(report), *extra]


def run(*a):
    return subprocess.run(a, check=True, capture_output=True).stdout


def inspect(path, tag, min_seconds, tone=True):
    """What a viewer would get: codecs, clean decode, frame rate, keyframe spacing, tone."""
    info = json.loads(run(ffprobe, "-v", "error", "-show_format", "-show_streams", "-of", "json", str(path)))
    v = [s for s in info["streams"] if s["codec_type"] == "video"]
    a = [s for s in info["streams"] if s["codec_type"] == "audio"]
    check(f"{tag}: H.264 video + AAC audio arrived", len(v) == 1 and v[0]["codec_name"] == "h264" and len(a) == 1 and a[0]["codec_name"] == "aac",
          [s["codec_name"] for s in info["streams"]])
    if not (v and a):
        return
    dec = subprocess.run([ffmpeg, "-v", "error", "-i", str(path), "-f", "null", "-"], capture_output=True, text=True)
    check(f"{tag}: decodes without errors", dec.returncode == 0 and dec.stderr.strip() == "", dec.stderr.strip()[:200])
    num, den = (int(x) for x in v[0]["r_frame_rate"].split("/"))
    check(f"{tag}: 1920x1080 at 60 fps", v[0]["width"] == 1920 and v[0]["height"] == 1080 and num == 60 * den, f'{v[0]["width"]}x{v[0]["height"]} {v[0]["r_frame_rate"]}')
    check(f"{tag}: audio 48 kHz stereo", a[0]["sample_rate"] == "48000" and a[0]["channels"] == 2, [a[0]["sample_rate"], a[0]["channels"]])
    pk = run(ffprobe, "-v", "error", "-select_streams", "v:0", "-show_entries", "packet=pts_time,flags", "-of", "csv=p=0", str(path)).decode().splitlines()
    keys = [float(l.split(",")[0]) for l in pk if "K" in l.split(",")[1]]
    gaps = np.diff(keys) if len(keys) > 1 else np.array([])
    check(f"{tag}: keyframes every 2 s at most", len(gaps) > 0 and gaps.max() <= 2.1, f"{len(keys)} keyframes, max gap {gaps.max():.2f}s" if len(gaps) else "fewer than 2 keyframes")
    dur = float(info["format"]["duration"])
    check(f"{tag}: at least {min_seconds:g} s received", dur >= min_seconds, f"{dur:.2f}s")
    vd, ad = float(v[0].get("duration", dur)), float(a[0].get("duration", dur))
    check(f"{tag}: audio and video lengths agree", abs(vd - ad) < 0.5, f"video {vd:.2f}s audio {ad:.2f}s")
    if not tone:  # the app streams the desktop audio, which is silent here: only the codec and the length are checked
        kbps = float(info["format"]["bit_rate"]) / 1000
        check(f"{tag}: bitrate within the 6160 kbps target", kbps <= 6160 * 1.25, f"{kbps:.0f} kbps")
        return
    wav = work / f"{tag}.wav"
    run(ffmpeg, "-v", "error", "-y", "-i", str(path), "-vn", "-ac", "1", "-ar", "48000", "-c:a", "pcm_s16le", str(wav))
    with wave.open(str(wav)) as w:
        sig = np.frombuffer(w.readframes(w.getnframes()), np.int16).astype(float) / 32768.0
    tail = sig[len(sig) // 4:]  # skip the encoder start-up
    spec = np.abs(np.fft.rfft(tail * np.hanning(len(tail))))
    hz = np.argmax(spec) * 48000 / len(tail)
    rms = float(np.sqrt((tail ** 2).mean()))
    check(f"{tag}: the 440 Hz tone is intact", abs(hz - 440) < 5 and 0.30 < rms < 0.40, f"{hz:.1f} Hz, RMS {rms:.4f}")
    kbps = float(info["format"]["bit_rate"]) / 1000
    check(f"{tag}: bitrate within the 6160 kbps target", kbps <= 6160 * 1.25, f"{kbps:.0f} kbps")


def finish(proc, timeout):
    try:
        return proc.wait(timeout)
    except subprocess.TimeoutExpired:
        proc.kill()
        proc.wait()
        return None


def first_bytes_delay(out, t_launch, limit):
    while time.monotonic() - t_launch < limit:
        if out.exists() and out.stat().st_size > 0:
            return time.monotonic() - t_launch
        time.sleep(0.02)
    return None


def run_basic(seconds=8, delay=0, tag="basic"):
    port, out, rep = free_port(), work / f"{tag}.mkv", work / f"{tag}.json"
    rx = receiver(port, out)
    time.sleep(1.5)
    check(f"{tag}: receiver is listening", rx.poll() is None)
    t_launch = time.monotonic()
    pr = subprocess.Popen(probe_cmd(port, seconds, rep, ["--delay", str(delay)] if delay else []), stdout=subprocess.PIPE, stderr=subprocess.STDOUT, text=True)
    first = first_bytes_delay(out, t_launch, 40)
    text, _ = pr.communicate(timeout=120)
    rc = pr.returncode
    finish(rx, 15)
    if rc == 77:  # no usable D3D11 adapter: ctest SKIP
        sys.exit(77)
    print(text, end="")
    check(f"{tag}: probe passed", rc == 0, f"exit {rc}")
    check(f"{tag}: the key is not in the probe's output or report", KEY not in text and KEY not in (rep.read_text() if rep.exists() else ""))
    return out, rep, first


try:
    if scenario == "basic":
        out, rep, _ = run_basic()
        inspect(out, "basic", 5.5)
        r = json.loads(rep.read_text())
        check("basic: outgoing rate measured by the engine", r["maxKbps"] > 500, f'{r["maxKbps"]:.0f} kbps')
        check("basic: Stop finished promptly", r["stopMs"] < 5000, f'{r["stopMs"]} ms')
        check("basic: no frames dropped on loopback", r["droppedFrames"] == 0, r["droppedFrames"])
    elif scenario == "reconnect":
        port, a_out, b_out, rep = free_port(), work / "a.mkv", work / "b.mkv", work / "rc.json"
        rx_a = receiver(port, a_out)
        time.sleep(1.5)
        t_launch = time.monotonic()
        pr = subprocess.Popen(probe_cmd(port, 18, rep, ["--expect-reconnect"]), stdout=subprocess.PIPE, stderr=subprocess.STDOUT, text=True)
        first_bytes_delay(a_out, t_launch, 30)
        time.sleep(3)
        rx_a.kill()
        rx_a.wait()
        print("receiver A killed", flush=True)
        time.sleep(2.5)
        rx_b = receiver(port, b_out)
        text, _ = pr.communicate(timeout=120)
        finish(rx_b, 20)
        print(text, end="")
        if pr.returncode == 77:
            sys.exit(77)
        check("reconnect: probe passed (saw the drop, came back, ended clean)", pr.returncode == 0, f"exit {pr.returncode}")
        check("reconnect: the key is not in the probe's output or report", KEY not in text and KEY not in (rep.read_text() if rep.exists() else ""))
        check("reconnect: receiver A got media before the drop", a_out.exists() and a_out.stat().st_size > 50000, a_out.stat().st_size if a_out.exists() else 0)
        inspect(b_out, "reconnect-B", 3)
    elif scenario == "app":
        app = Path(args[args.index("--app") + 1])
        port, out = free_port(), work / "app.mkv"
        rx = receiver(port, out)
        time.sleep(1.5)
        shot = work / "app.png"
        pr = subprocess.run([str(app), "--selftest", "--stream-to", f"rtmp://127.0.0.1:{port}/live", "--stream-key", KEY, "--screenshot", str(shot)],
                            cwd=app.parent, capture_output=True, text=True, timeout=240)
        finish(rx, 20)
        print("\n".join(l for l in pr.stdout.splitlines() if "stream" in l.lower() or "live" in l.lower() or l.startswith(("FAIL", "selftest"))))
        if pr.returncode == 77:
            sys.exit(77)
        check("app: selftest passed with the live stream", pr.returncode == 0, f"exit {pr.returncode}")
        check("app: the key is not in the app output", KEY not in pr.stdout and KEY not in pr.stderr)
        inspect(out, "app", 2.5, tone=False)
        import shutil
        for f in work.glob("app-*.png"):
            shutil.copy(f, Path(args[args.index("--keep-shots") + 1]) / f.name) if "--keep-shots" in args else None
        for f in work.glob("app-*.png"):
            print("screenshot", f)
    elif scenario == "delay":
        _, _, t0 = run_basic(8, 0, "nodelay")
        _, _, t4 = run_basic(14, 4, "delay4")
        check("delay: data reaches the receiver later with a 4 s delay", t0 is not None and t4 is not None and t4 - t0 >= 3.0,
              f"no delay {t0 and round(t0, 2)} s, delay {t4 and round(t4, 2)} s")
    else:
        sys.exit("unknown scenario")
finally:
    if out_json:
        out_json.write_text(json.dumps({"scenario": scenario, "results": results}, indent=1))

failed = [r for r in results if not r["pass"]]
print(f"{scenario}: {len(results) - len(failed)}/{len(results)} checks passed")
sys.exit(1 if failed else 0)
