"""E3 streaming evidence: run `getup_engine_probe --stream` against a loopback RTMP receiver and check what arrived.

The receiver is ffmpeg itself in RTMP listen mode, or MediaMTX in the server and faults scenarios, bound to 127.0.0.1 only (nothing is downloaded, nothing leaves the machine but one DNS query for a reserved name in faults).
usage: python -I scripts/verify-stream.py <ffmpeg-bin-dir> <getup_engine_probe.exe> --scenario basic|reconnect|delay|multi|srt|app|destinations|together|formats|server|faults [--app GetUp.exe] [--soak minutes] [--mediamtx mediamtx.exe] [--json out.json]   (needs numpy)

basic:     8 s stream; the received file must be H.264 + AAC, decode without errors, 60 fps, ~2 s keyframes, a 440 Hz tone,
           the key must not appear in the probe's output or report.
reconnect: the receiver is killed mid-stream and a second one starts on the same port; libobs must reconnect by itself and the
           second receiver must get decodable audio and video.
multi:     P05-02, several receivers at once. Streams with the same quality must share one encoder (counted in libobs, in frames per
           second, in CPU and by comparing the packets that arrive); with another bitrate they must not. Streams join and leave in
           every order, one of them while another is still connecting, and every receiver must get decodable audio and video.
destinations: P05-03, the real GetUp window with three destinations and a recording at once. The first one loses its server, gives up and starts
           again; they stop in both orders and right after starting. The third one must arrive whole, without a gap, through all of it.
           --soak N: instead of that, the three and the recording run for N minutes, with --encoder ID and --third-kbps N (a bitrate of its own).
formats:   P08-05, the real GetUp window with the horizontal picture for one server and the vertical one for another, while one, the other or both are
           recorded. The first server goes away and comes back; the second one must get all of its stream. --encoder ID as above.
together:  P05-05, the real GetUp window with two streams, a recording and the replay buffer at once, starting and ending in several orders. With
           the quality of the stream all of them must carry the same packets; with its own, the recording can be paused without the streams.
           With --benchmark recording, or --benchmark preview or vertical --encoder ID: the processor time and skipped frames of each combination instead.
app:       the real GetUp window (--selftest --stream-to) goes live through the controller, then the same file checks.
srt:       the other way round: a media source of GetUp plays what ffmpeg sends over SRT with a passphrase, and it is recorded. It must be a moving
           picture with its tone; with a wrong passphrase there must be nothing.
delay:     the same stream with a 4 s delay reaches the receiver at least 3 s later than without delay.
server:    P04-03, a real RTMP server (the pinned MediaMTX) over RTMP and over RTMPS: a viewer joins in the middle and gets the same
           checks as basic. The server refuses a wrong key; GetUp refuses a certificate that is untrusted, expired or for another host.
           The certificates are made here with Git's openssl and trusted only inside the probe, never in Windows.
faults:    P04-04, MediaMTX behind a relay that can slow down, freeze, refuse or say nothing: every failure must end in Idle with a
           reason, Stop must work in every state and cancel the retries, and a stream must survive a slow connection.
"""
import json
import re
import shutil
import socket
import subprocess
import sys
import tempfile
import threading
import time
from urllib.parse import unquote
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
    dec = subprocess.run([ffmpeg, "-v", "error", "-i", str(path), "-enc_time_base:v", "demux", "-f", "null", "-"], capture_output=True, text=True)
    check(f"{tag}: decodes without errors", dec.returncode == 0 and dec.stderr.strip() == "", dec.stderr.strip()[:200])
    check(f"{tag}: audio 48 kHz stereo", a[0]["sample_rate"] == "48000" and a[0]["channels"] == 2, [a[0]["sample_rate"], a[0]["channels"]])
    pk = run(ffprobe, "-v", "error", "-select_streams", "v:0", "-show_entries", "packet=pts_time,flags", "-of", "csv=p=0", str(path)).decode().splitlines()
    # Counted, because RTMP times are whole milliseconds and ffprobe can guess a wrong rate. Without the last frames: a cut leaves holes there (B-frames).
    pts = sorted(float(l.split(",")[0]) for l in pk)[:-8]
    fps = (len(pts) - 1) / (pts[-1] - pts[0]) if len(pts) > 1 else 0
    check(f"{tag}: 1920x1080 at 60 fps", v[0]["width"] == 1920 and v[0]["height"] == 1080 and abs(fps - 60) < 0.5, f'{v[0]["width"]}x{v[0]["height"]} {fps:.2f} fps')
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


def run_srt():
    port, out = free_port(), work / "srt.mkv"
    address = f"srt://127.0.0.1:{port}"
    for tag, phrase in (("right", KEY), ("wrong", "not-the-passphrase")):
        tx = subprocess.Popen([ffmpeg, "-hide_banner", "-loglevel", "error", "-re", "-f", "lavfi", "-i", "testsrc2=size=640x360:rate=30", "-f", "lavfi", "-i", "sine=440:sample_rate=48000",
                               "-c:v", "libx264", "-preset", "ultrafast", "-tune", "zerolatency", "-g", "30", "-pix_fmt", "yuv420p", "-c:a", "aac", "-f", "mpegts",
                               f"{address}?mode=listener&passphrase={KEY}&pbkeylen=16"], stdin=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
        time.sleep(1.5)
        check(f"srt: the sender is waiting ({tag} passphrase)", tx.poll() is None)
        p = subprocess.run([str(probe), "--record-capture", str(out if tag == "right" else work / "wrong.mkv"), "--kind", "address", "--media", f"{address}?passphrase={phrase}", "--duration-seconds", "5"],
                           capture_output=True, text=True, timeout=90)
        tx.kill()
        tx.wait()
        if p.returncode == 77:
            sys.exit(77)
        if tag == "wrong":
            check("srt: nothing arrives with a wrong passphrase", p.returncode == 2 and "no frames" in p.stdout, p.stdout.strip()[:200])
            continue
        check("srt: the source has the size of the video", p.returncode == 0 and '"sourceWidth": 640, "sourceHeight": 360' in p.stdout, (p.stdout + p.stderr).strip()[:300])
        if p.returncode:
            continue
        # The source is in the top left corner, in its own size. The first second is the connection.
        hashes = run(ffmpeg, "-v", "error", "-ss", "1", "-t", "3", "-i", str(out), "-an", "-vf", "crop=640:360:0:0,fps=30,scale=64:36,format=gray", "-f", "framemd5", "-").decode().splitlines()
        frames = [l.split(",")[-1].strip() for l in hashes if l and not l.startswith("#")]
        check("srt: the picture moves", len(frames) >= 80 and len(set(frames)) >= len(frames) * 0.8, f"{len(set(frames))} different of {len(frames)}")
        pcm = np.frombuffer(run(ffmpeg, "-v", "error", "-ss", "1", "-t", "3", "-i", str(out), "-vn", "-ac", "1", "-ar", "48000", "-f", "s16le", "-"), np.int16).astype(float) / 32768
        hz = np.argmax(np.abs(np.fft.rfft(pcm * np.hanning(len(pcm))))) * 48000 / len(pcm)
        check("srt: the 440 Hz tone is intact", abs(hz - 440) < 5 and np.sqrt((pcm ** 2).mean()) > 0.02, f"{hz:.1f} Hz")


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


def make_certs():
    """A throwaway authority and three server certificates signed by it: valid, for another host, and expired."""
    ssl = shutil.which("openssl") or str(Path(shutil.which("git")).parents[1] / "mingw64/bin/openssl.exe")

    def cert(name, host, *extra):
        run(ssl, "req", "-x509", "-newkey", "rsa:2048", "-nodes", "-keyout", str(work / f"{name}.key"), "-out", str(work / f"{name}.crt"), "-subj", f"/CN={host}", *extra)

    cert("ca", "GetUp test CA", "-days", "2")
    signed = ["-CA", str(work / "ca.crt"), "-CAkey", str(work / "ca.key")]
    cert("good", "localhost", *signed, "-addext", "subjectAltName=DNS:localhost", "-days", "2")
    cert("other", "other.test", *signed, "-addext", "subjectAltName=DNS:other.test", "-days", "2")
    cert("old", "localhost", *signed, "-addext", "subjectAltName=DNS:localhost", "-not_before", "20200101000000Z", "-not_after", "20200201000000Z")
    run(ssl, "x509", "-in", str(work / "ca.crt"), "-outform", "DER", "-out", str(work / "ca.der"))


def start_server(exe, name, path=f"live/{KEY}"):
    """MediaMTX with everything but RTMP(S) off; the only path it accepts is the right key."""
    port, tls = free_port(), free_port()
    cfg, log = work / f"{name}.yml", work / f"{name}.log"
    cfg.write_text(f"""rtsp: false
hls: false
webrtc: false
srt: false
moq: false
rtmpEncryption: optional
rtmpAddress: 127.0.0.1:{port}
rtmpsAddress: 127.0.0.1:{tls}
rtmpServerKey: '{work / name}.key'
rtmpServerCert: '{work / name}.crt'
paths:
  '{path}':
""", encoding="utf8")
    proc = subprocess.Popen([exe, str(cfg)], stdout=log.open("wb"), stderr=subprocess.STDOUT)
    return proc, port, tls, log


def wait_log(log, pattern, limit, times=1):
    end = time.monotonic() + limit
    while time.monotonic() < end:
        if len(re.findall(pattern, log.read_text(encoding="utf8"))) >= times:
            return True
        time.sleep(0.05)
    return False


def go(url, seconds, *extra, key=KEY):
    return subprocess.Popen([str(probe), "--stream", url, "--key", key, "--seconds", str(seconds), *extra], stdout=subprocess.PIPE, stderr=subprocess.STDOUT, text=True)


def run_server(exe):
    make_certs()
    servers = {}
    try:
        for n in ("good", "other", "old"):
            servers[n] = start_server(exe, n)
        for n, (_, _, _, log) in servers.items():
            up = wait_log(log, r"\[RTMPS\] started", 15)
            where = re.findall(r"listener on (\S+)", log.read_text(encoding="utf8"))
            check(f"server: '{n}' listens on this computer only", up and len(where) == 2 and all(w.startswith("127.0.0.1:") for w in where), where)
        _, port, tls, log = servers["good"]
        ca = ["--trust-ca", str(work / "ca.der")]

        # The refusals never get to encode, so they run together. The untrusted one goes through the real Windows store.
        refusals = {
            "untrusted certificate": go(f"rtmps://localhost:{tls}/live", 20, "--expect-error", "certificate"),
            "certificate of another host": go(f"rtmps://localhost:{servers['other'][2]}/live", 20, "--expect-error", "certificate", *ca),
            "expired certificate": go(f"rtmps://localhost:{servers['old'][2]}/live", 20, "--expect-error", "certificate", *ca),
            "wrong key": go(f"rtmp://127.0.0.1:{port}/live", 20, "--expect-error", "stream key", key="getupWRONG77aa"),
            "wrong key of TikTok": go(f"rtmp://127.0.0.1:{port}/live", 20, "--expect-error", "Needs a new key.", "--service", "TikTok", key="getupWRONG77aa"),
        }
        for name, pr in refusals.items():
            text, _ = pr.communicate(timeout=60)
            if pr.returncode == 77:
                sys.exit(77)
            why = re.search(r"the error says why (.*)", text)
            check(f"server: {name} is refused", pr.returncode == 0, why.group(1) if why else text[-300:])
        check("server: nothing was published by the refused streams", all("is publishing" not in s[3].read_text(encoding="utf8") for s in servers.values()))

        # Keys and addresses are not made of letters only: they have to arrive as they were pasted.
        odd, app = "live_1-2+3/4=5%20%2F~!*'(),;:@$?expire=99&sign=aB%2Bc==&x=[y]{z}", "/a%20b/c+d?t=e%2Bf&g=h/i=="
        station = Station("odd")
        pr = go(station.url + app, 5, "--service", "TikTok", key=odd)
        text, _ = pr.communicate(timeout=60)
        check("odd key: probe passed, and it is not in its output", pr.returncode == 0 and odd not in text and unquote(odd) not in text, "" if pr.returncode == 0 else text[-600:])
        arrived = [re.search(b"[\xc2-\xcf]?".join(re.escape(bytes([c])) for c in said.encode()), station.sent) is not None for said in (unquote(odd), station.url + app)]  # RTMP puts a mark every 128 bytes
        check("odd key: it arrives as OBS sends it, whole and with its %XX decoded, and the address as it was typed", all(arrived), arrived)
        for p in station.procs:
            finish(p, 15)
        check("odd key: with the picture", station.files and station.files[0].exists() and station.files[0].stat().st_size > 50000)

        for n, (tag, url, extra) in enumerate([("rtmp", f"rtmp://127.0.0.1:{port}/live", []), ("rtmps", f"rtmps://localhost:{tls}/live", ca)], 1):
            pr = go(url, 11, *extra)
            check(f"{tag}: published to the exact path", wait_log(log, rf"\[{tag.upper()}\] \[conn \S+\] is publishing to path 'live/{KEY}'", 20))
            time.sleep(1)  # the viewer joins between two keyframes
            out = work / f"{tag}.mkv"
            subprocess.run([ffmpeg, "-v", "error", "-y", "-i", f"rtmp://127.0.0.1:{port}/live/{KEY}", "-t", "6", "-c", "copy", str(out)], timeout=30)
            text, _ = pr.communicate(timeout=60)
            check(f"{tag}: probe passed", pr.returncode == 0, "" if pr.returncode == 0 else text[-600:])
            check(f"{tag}: the key is not in the probe's output", KEY not in text)
            check(f"{tag}: the server saw the stream end cleanly", wait_log(log, "stream unpublished", 5, n))
            inspect(out, tag, 5.5)
    finally:
        for s in servers.values():
            s[0].kill()
            s[0].wait()


class Link:
    """The network between GetUp and the server: a TCP relay on loopback that can get slow or break."""

    def __init__(self, target=None):
        self.target = target  # None: accepts and says nothing
        self.rate = None      # bytes/s towards the server; 0: reads nothing
        self.refuse = False   # hangs up on every call
        self.hold = 0         # seconds until it answers a call
        self.sent = b""       # the first of what GetUp says
        self.calls, self.socks = [], []
        self.listener = socket.socket()
        self.listener.setsockopt(socket.SOL_SOCKET, socket.SO_RCVBUF, 16384)  # so that a slow link is felt at once
        self.listener.bind(("127.0.0.1", 0))
        self.listener.listen(8)
        self.url = f"rtmp://127.0.0.1:{self.listener.getsockname()[1]}/live"
        threading.Thread(target=self.accept, daemon=True).start()

    def accept(self):
        while True:
            a, _ = self.listener.accept()
            self.calls.append(time.monotonic())
            if self.refuse:
                a.close()
                continue
            self.socks.append(a)
            time.sleep(self.hold)
            if b := self.dial():
                self.socks.append(b)
                threading.Thread(target=self.pump, args=(a, b, True), daemon=True).start()
                threading.Thread(target=self.pump, args=(b, a, False), daemon=True).start()

    def dial(self):
        return self.target and socket.create_connection(("127.0.0.1", self.target))

    def pump(self, a, b, upload):
        try:
            while data := a.recv(4096):
                if upload and len(self.sent) < 20000:
                    self.sent += data
                b.sendall(data)
                if upload and self.rate:
                    time.sleep(len(data) / self.rate)
                while upload and self.rate == 0:
                    time.sleep(0.02)
        except OSError:
            pass
        for s in (a, b):
            try:
                s.shutdown(socket.SHUT_RDWR)
            except OSError:
                pass

    def cut(self):
        self.refuse = True
        for s in self.socks:
            s.close()


class Station(Link):
    """A server that takes one stream after another, each into its own file."""

    def __init__(self, name):
        self.name, self.files, self.procs = name, [], []
        super().__init__()

    def dial(self):
        port = free_port()
        self.files.append(work / f"{self.name}{len(self.files)}.mkv")
        self.procs.append(receiver(port, self.files[-1]))
        for _ in range(200):
            try:
                return socket.create_connection(("127.0.0.1", port))
            except OSError:
                time.sleep(0.05)


def gap(path, stream):
    """The longest time without a packet, and the length."""
    t = sorted(float(x) for x in run(ffprobe, "-v", "error", "-select_streams", stream, "-show_entries", "packet=pts_time", "-of", "csv=p=0", str(path)).decode().replace(",", "").split())
    t = t[:-8]  # see inspect()
    return (max(np.diff(t)), t[-1] - t[0]) if len(t) > 100 else (99, 0)


def intact(tag, path, least):
    """The file can be decoded to its end and nothing is missing in between."""
    dec = subprocess.run([ffmpeg, "-v", "error", "-i", str(path), "-enc_time_base:v", "demux", "-f", "null", "-"], capture_output=True, text=True)
    (gv, n), (ga, _) = gap(path, "v:0"), gap(path, "a:0")
    check(f"{tag}: decodes, no gap", dec.returncode == 0 and dec.stderr.strip() == "" and n > least and gv < 0.04 and ga < 0.05,
          dec.stderr.strip()[:200] or f"{n:.1f} s, longest step {gv * 1000:.0f} ms of video and {ga * 1000:.0f} ms of sound")


def run_together(app):
    a, b = Station("A"), Station("B")
    make_picture()
    pr = subprocess.run([str(app), "--selftest", "--together", f"{a.url},{b.url}", "--stream-key", KEY, "--record-to", str(work), "--picture", str(work / "picture.mp4"), "--screenshot", str(work / "app.png")] + [a for o in ("--benchmark", "--encoder") if o in args for a in args[args.index(o):][:2]],
                        cwd=app.parent, capture_output=True, text=True, encoding="utf8", errors="replace", timeout=200)
    text = pr.stdout + pr.stderr
    print(text, end="", flush=True)
    if pr.returncode == 77:
        sys.exit(77)
    check("the window passed", pr.returncode == 0, "; ".join(re.findall(r"^FAIL.*", text, re.M)) or f"exit {pr.returncode}")
    if "--benchmark" in args:
        return
    for s in (a, b):
        for p in s.procs:
            finish(p, 15)
    made = {tag: Path(re.search(rf"^{tag} (.*)", text, re.M).group(1).strip()) for tag in ("RECORDING1", "RECORDING2", "REPLAY1", "REPLAY2")}
    for tag, f, least in (("the shared recording", made["RECORDING1"], 14), ("the recording that was paused", made["RECORDING2"], 3.5), ("first replay", made["REPLAY1"], 3), ("second replay", made["REPLAY2"], 3),
                          ("Twitch, first time", a.files[0], 3), ("YouTube, first time", b.files[0], 4), ("Twitch, second time", a.files[1], 4), ("Twitch while the recording was paused", a.files[2], 6)):
        intact(tag, f, least)
    one, own = packets(made["RECORDING1"]), packets(made["RECORDING2"])
    for tag, f in (("Twitch", a.files[0]), ("YouTube", b.files[0]), ("first replay", made["REPLAY1"])):
        p = packets(f)
        check(f"{tag} and the recording were encoded once", len(p & one) >= 0.98 * len(p) > 50, f"{len(p & one)} of {len(p)} packets are the same")
    again = packets(a.files[1])  # it goes on after the recording ended
    check("a stream that starts later uses the encoding of the recording", len(again & one) > 120, f"{len(again & one)} of {len(again)} packets are the same")
    other = packets(a.files[2])
    check("with its own quality the recording has its own encoding", len(own & other) == 0 and len(own) > 200, f"{len(own & other)} of {len(own)} packets are the same")
    keep_shots()


def run_formats(app):
    a, b = Station("A"), Station("B")
    make_picture()
    pr = subprocess.Popen([str(app), "--selftest", "--formats", f"{a.url},{b.url}", "--stream-key", KEY, "--record-to", str(work), "--picture", str(work / "picture.mp4"), "--screenshot", str(work / "app.png")] + (args[args.index("--encoder"):][:2] if "--encoder" in args else []),
                          cwd=app.parent, stdout=subprocess.PIPE, stderr=subprocess.STDOUT, text=True, encoding="utf8", errors="replace")
    text = follow(pr, a)
    check("the window passed", pr.returncode == 0, "; ".join(re.findall(r"^FAIL.*", text, re.M)) or f"exit {pr.returncode}")
    check("the key is not in its output", KEY not in text)
    for s in (a, b):
        for p in s.procs:
            finish(p, 15)
    made = {tag: [Path(f.strip()) for f in re.findall(rf"^{tag} (.*)", text, re.M)] for tag in ("BOTH", "HORIZONTAL", "VERTICAL", "REPLAY", "OWN", "ONLY")}
    wide, tall = made["BOTH"]
    size = lambda f: tuple(json.loads(run(ffprobe, "-v", "error", "-select_streams", "v:0", "-show_entries", "stream=width,height", "-of", "json", str(f)))["streams"][0].values())
    H, V = (1920, 1080), (1080, 1920)
    for tag, f, want, least in (("Twitch after its cut", a.files[1], H, 2), ("TikTok", b.files[0], V, 6), ("the horizontal recording", wide, H, 5), ("the vertical recording", tall, V, 5), ("TikTok on its own", b.files[1], V, 2),
                                ("horizontal recorded while vertical goes out", made["HORIZONTAL"][0], H, 2), ("Twitch on its own", a.files[-1], H, 2), ("vertical recorded while horizontal goes out", made["VERTICAL"][0], V, 2),
                                ("the vertical replay", made["REPLAY"][0], V, 2)):
        check(f"{tag} is {want[0]}x{want[1]}", size(f) == want, size(f))
        intact(tag, f, least)
    check("without the format, both is the horizontal one", size(made["ONLY"][0]) == H, size(made["ONLY"][0]))
    check("Twitch before its cut is 1920x1080", size(a.files[0]) == H and gap(a.files[0], "v:0")[1] > 2, size(a.files[0]))
    for tag, sent, kept in (("horizontal", a.files[1], wide), ("vertical", b.files[0], tall)):
        p, q = packets(sent), packets(kept)
        check(f"the {tag} picture is encoded once for the stream and the recording", len(p & q) > 60, f"{len(p & q)} of {len(p)} packets are the same")
    p, q = packets(made["VERTICAL"][0]), packets(a.files[-1])
    check("nothing is shared between the two pictures", len(p) > 100 and not p & q, f"{len(p & q)} of {len(p)}")
    own = [float(json.loads(run(ffprobe, "-v", "error", "-show_format", "-of", "json", str(f)))["format"]["duration"]) for f in made["OWN"]]
    check("without a stream the two recordings start, pause and stop together", len(own) == 2 and min(own) > 2.5 and abs(own[0] - own[1]) < 0.1, own)
    tracks = [len(run(ffprobe, "-v", "error", "-select_streams", "a", "-show_entries", "stream=codec_name", "-of", "csv=p=0", str(f)).split()) for f in made["OWN"]]
    check("each of them has the two audio tracks that were chosen", tracks == [2, 2], tracks)
    for f, name in ((a.files[1], "app-received-horizontal.png"), (b.files[0], "app-received-vertical.png")):
        run(ffmpeg, "-v", "error", "-ss", "1.5", "-i", str(f), "-frames:v", "1", str(work / name))
    keep_shots()


def follow(pr, broken):
    """Prints what the window says, and breaks and restores the server when it asks."""
    text = ""
    for line in pr.stdout:
        text += line
        print(line, end="", flush=True)
        if line.startswith("DO cut"):
            broken.cut()
        elif line.startswith("DO restore"):
            broken.refuse = False
    if pr.wait() == 77:
        sys.exit(77)
    return text


def make_picture():
    run(ffmpeg, "-v", "error", "-f", "lavfi", "-i", "testsrc2=s=1280x720:r=60:d=10", "-f", "lavfi", "-i", "sine=f=440:d=10", "-c:v", "libx264", "-preset", "ultrafast", "-c:a", "aac", str(work / "picture.mp4"))


def keep_shots():
    for f in work.glob("app-*.png"):
        shutil.copy(f, Path(args[args.index("--keep-shots") + 1]) / f.name) if "--keep-shots" in args else None


def run_destinations(app, soak):
    a, b, c = Station("A"), Station("B"), Station("C")
    make_picture()
    cmd = [str(app), "--selftest", "--destinations", ",".join(s.url for s in (a, b, c)), "--stream-key", KEY, "--record-to", str(work), "--picture", str(work / "picture.mp4"), "--screenshot", str(work / "app.png")]
    for option in ("--encoder", "--third-kbps"):
        cmd += [option, args[args.index(option) + 1]] if option in args else []
    pr = subprocess.Popen(cmd + (["--soak", str(soak)] if soak else []), cwd=app.parent, stdout=subprocess.PIPE, stderr=subprocess.STDOUT, text=True, encoding="utf8", errors="replace")
    text = follow(pr, a)
    check("the window passed", pr.returncode == 0, "; ".join(re.findall(r"^FAIL.*", text, re.M)) or f"exit {pr.returncode}")
    check("the key is not in its output", KEY not in text)
    for s in (a, b, c):
        for p in s.procs:
            finish(p, 15)
    whole = c.files[0]  # from the first Go live to the first Stop all
    record = Path(re.search(r"^RECORDING (.*)", text, re.M).group(1).strip())
    for tag, f in (("the undisturbed stream", whole), ("the recording", record)):
        dec = subprocess.run([ffmpeg, "-v", "error", "-i", str(f), "-enc_time_base:v", "demux", "-f", "null", "-"], capture_output=True, text=True)
        check(f"{tag} decodes without errors", dec.returncode == 0 and dec.stderr.strip() == "", dec.stderr.strip()[:200])
        (gv, n), (ga, _) = gap(f, "v:0"), gap(f, "a:0")
        check(f"{tag} has no gap", n > (soak * 60 if soak else 20) and gv < 0.04 and ga < 0.05, f"{n:.1f} s, longest step {gv * 1000:.0f} ms of video and {ga * 1000:.0f} ms of sound")
    for f in (a.files[0], b.files[0]) if soak else (a.files[1], b.files[0], a.files[-1], b.files[-1], c.files[-1]):
        dec = subprocess.run([ffmpeg, "-v", "error", "-i", str(f), "-enc_time_base:v", "demux", "-f", "null", "-"], capture_output=True, text=True)
        check(f"{f.stem} decodes without errors", f.stat().st_size > 50000 and dec.returncode == 0 and dec.stderr.strip() == "", dec.stderr.strip()[:200] or f"{f.stat().st_size // 1024} KB")
    if not soak:
        late, all_of_c = set().union(*(packets(f) for f in a.files[1:4])), packets(whole)  # the first packet of each has an extra header
        check("the one that comes back uses the encoder of the others", len(late) > 200 and len(late - all_of_c) <= 3, f"{len(late & all_of_c)} of {len(late)} packets are the same")
    check("only the first server was called again after a drop", len(b.calls) == len(b.files) and len(a.calls) > len(a.files) if not soak else len(a.calls + b.calls + c.calls) == 3, [len(s.calls) for s in (a, b, c)])
    keep_shots()


def run_faults(exe):
    make_certs()
    proc, port, tls, log = start_server(exe, "good", f"~^live/{KEY}")

    def done(name, pr, limit=60):
        text, _ = pr.communicate(timeout=limit)
        if pr.returncode == 77:
            sys.exit(77)
        why = re.search(r"the error says why (.*)", text)
        check(f"{name}", pr.returncode == 0, "; ".join(re.findall(r"^FAIL.*", text, re.M)) or (why.group(1) if why else ""))
        stop = re.search(r"stream stops (\d+) ms", text)
        return text, int(stop.group(1)) if stop else 99999

    try:
        check("the server is up", wait_log(log, r"\[RTMPS\] started", 15))
        # First wave: the ones that break at a given moment. No more at once: each engine that starts runs OBS's tests of the graphics cards
        # and the antivirus reads it all, and with seven of them a stream needed from 3 to more than 20 s to be on the server.
        silent, dead, lost = Link(), Link(port), Link(port)
        gives_up = go(dead.url, 30, "--expect-error", "could not be restored", "--retries", "2", key=KEY + "-dead")
        waiting = go(silent.url, 2, "--stop-in", "connecting")
        retrying = go(lost.url, 12, "--stop-in", "reconnecting", key=KEY + "-lost")
        up = []
        for k, link in (("lost", lost), ("dead", dead)):  # each breaks as soon as it is up: the first has little time to retry
            up.append(bool(wait_log(log, rf"publishing to path 'live/{KEY}-{k}'", 20)))
            link.cut()
        check("two streams are on the server before it breaks", all(up), up)
        limit = time.monotonic() + 20
        while time.monotonic() < (silent.calls[0] + 4 if silent.calls else limit):  # it asks for Stop 2 s after it calls
            time.sleep(0.1)
        hung_up = time.monotonic()
        silent.cut()
        done("Stop while the server does not answer", waiting)
        check("the attempt ends when the server hangs up", time.monotonic() - hung_up < 5, f"{time.monotonic() - hung_up:.1f} s")
        runs = {  # second wave: failures, which hardly encode, and many short streams
            "a server that never comes back ends the stream after the retries": gives_up,
            "an address that does not exist is explained": go("rtmp://getup-test.invalid/live", 30, "--expect-error", "Hostname not found"),
            "rtmp:// to an encrypted port is explained": go(f"rtmp://127.0.0.1:{tls}/live", 30, "--expect-error", "RTMPS"),
            "rtmps:// to a plain port is explained": go(f"rtmps://localhost:{port}/live", 30, "--expect-error", "RTMPS"),
            "eight streams one after another": go(f"rtmp://127.0.0.1:{port}/live", 4, "--sessions", "8", key=KEY + "-many"),
        }
        done("Stop while reconnecting", retrying)
        end = time.monotonic()
        late = [round(end - t, 1) for t in lost.calls if end - t < 4.5]
        check("Stop cancels the retries", len(lost.calls) >= 2 and not late, f"{len(lost.calls)} calls, {len(late)} after Stop")
        for name, pr in runs.items():
            done(name, pr)
        check("the server saw every one of them", wait_log(log, "opened", 1, 8 + 2 + 2), "")

        # Second wave: a slow connection, and a server that stops reading. ffmpeg receives the slow one, because MediaMTX drops its
        # viewers when frames are missing ("too many reordered frames").
        out, rx_port = work / "slow.mkv", free_port()
        rx = receiver(rx_port, out)
        time.sleep(1.5)
        slow, frozen = Link(rx_port), Link(port)
        a = go(slow.url, 17, "--stop-in", "live")
        b = go(frozen.url, 6, "--stop-in", "live", key=KEY + "-frozen")
        check("both are on their servers", first_bytes_delay(out, time.monotonic(), 20) is not None and wait_log(log, f"publishing to path 'live/{KEY}-frozen'", 20))
        frozen.rate = 0
        time.sleep(1)
        slow.rate = 375_000  # 3000 kbps for a stream of 6160
        time.sleep(5)
        slow.rate = None
        _, ms = done("Stop while the server does not read", b)
        check("it takes 12 s at most", ms < 12000, f"{ms} ms")  # the module waits 5 s for the last packets, then for a blocked send
        text, ms = done("a slow connection does not end the stream", a)
        s = [tuple(float(x) for x in m) for m in re.findall(r"^sample \d+ live (\d+) (\d+) ([\d.]+)", text, re.M)]  # kbps, dropped, congestion
        check("frames are dropped while it is slow", len(s) > 10 and s[-1][1] > 30 and max(x[2] for x in s) > 0.8, f"{s[-1][1]:.0f} frames" if s else "")
        check("and none after it recovers", s[-1][1] == s[-4][1] and s[-1][0] > 5000, f"{s[-1][0]:.0f} kbps at the end")
        check("Stop is prompt again", ms < 3000, f"{ms} ms")
        finish(rx, 15)
        dec = subprocess.run([ffmpeg, "-v", "error", "-i", str(out), "-enc_time_base:v", "demux", "-f", "null", "-"], capture_output=True, text=True)
        check("the video that arrived has no damage", dec.returncode == 0 and dec.stderr.strip() == "", dec.stderr.strip()[:200])
        at = [float(x) for x in run(ffprobe, "-v", "error", "-select_streams", "a:0", "-show_entries", "packet=pts_time", "-of", "csv=p=0", str(out)).decode().replace(",", "").split()]
        check("and its sound has no gaps", len(at) > 300 and max(np.diff(at)) < 0.05, f"{at[-1] - at[0]:.1f} s, longest step {max(np.diff(at)) * 1000:.0f} ms" if len(at) > 1 else "")
    finally:
        proc.kill()
        proc.wait()


def packets(path):
    """The compressed video packets that arrived, as hashes: equal ones were encoded once."""
    text = run(ffprobe, "-v", "error", "-select_streams", "v:0", "-show_data_hash", "md5", "-show_entries", "packet=data_hash", "-of", "csv=p=0", str(path)).decode()
    return {l.strip().strip(",") for l in text.splitlines() if l.strip()}


def run_multi(encoder=()):
    def session(tag, names, *extra):
        outs, ports = [work / f"{tag}-{n}.mkv" for n in names], [free_port() for _ in names]
        rxs = [receiver(p, o) for p, o in zip(ports, outs)]
        time.sleep(1.5)
        urls = [f"rtmp://127.0.0.1:{p}/live" for p in ports]
        if len(names) == 4:
            late = Link(ports[3])
            late.hold = 4
            urls[3] = late.url
        pr = subprocess.run([str(probe), "--streams", ",".join(urls), "--key", KEY, *extra, *encoder], capture_output=True, text=True, timeout=120)
        if pr.returncode == 77:
            sys.exit(77)
        for rx in rxs:
            finish(rx, 15)
        print(pr.stdout, end="")
        check(f"{tag}: probe passed", pr.returncode == 0, "; ".join(re.findall(r"^FAIL.*", pr.stdout, re.M)) or f"exit {pr.returncode}")
        check(f"{tag}: the key is not in the probe's output", KEY not in pr.stdout + pr.stderr)
        load = re.search(r"^load (\d+) (\d+) ([\d.]+) ([\d.]+)", pr.stdout, re.M)
        return outs, float(load.group(4)) if load else 0

    shared, cpu1 = session("shared", ("A", "B", "B2", "C"))
    for out in shared:  # a stream that joins starts with the next keyframe, up to 2 s later
        inspect(out, out.stem, 8.5 if out is shared[0] else 2.5)
    a, b = packets(shared[0]), packets(shared[1])
    check("shared: B got the very packets that A got", len(b) > 100 and len(b - a) <= 1, f"{len(b & a)} of {len(b)}")  # the first one carries an extra header
    own, cpu2 = session("own", ("A", "B"), "--second-kbps", "3000")
    for out in own:
        inspect(out, out.stem, 2.5)
    a, b = packets(own[0]), packets(own[1])
    check("own: with another bitrate no packet is the same", len(b) > 100 and not a & b, f"{len(a & b)} of {len(b)}")
    size = [json.loads(run(ffprobe, "-v", "error", "-show_format", "-of", "json", str(o)))["format"] for o in own]
    rate = [float(s["bit_rate"]) / 1000 for s in size]
    check("own: B gets its own bitrate", rate[1] < rate[0] * 0.7, [round(r) for r in rate])
    check("one shared encoder costs less CPU than two", encoder or 0 < cpu1 < cpu2 * 0.85, f"{cpu1:.2f} and {cpu2:.2f} cores")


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
        for f in work.glob("app-*.png"):
            shutil.copy(f, Path(args[args.index("--keep-shots") + 1]) / f.name) if "--keep-shots" in args else None
        for f in work.glob("app-*.png"):
            print("screenshot", f)
    elif scenario == "delay":
        _, _, t0 = run_basic(8, 0, "nodelay")
        _, _, t4 = run_basic(14, 4, "delay4")
        check("delay: data reaches the receiver later with a 4 s delay", t0 is not None and t4 is not None and t4 - t0 >= 3.0,
              f"no delay {t0 and round(t0, 2)} s, delay {t4 and round(t4, 2)} s")
    elif scenario == "multi":
        run_multi(args[args.index("--video-encoder"):][:2] if "--video-encoder" in args else ())
    elif scenario == "srt":
        run_srt()
    elif scenario == "destinations":
        run_destinations(Path(args[args.index("--app") + 1]), int(args[args.index("--soak") + 1]) if "--soak" in args else 0)
    elif scenario == "together":
        run_together(Path(args[args.index("--app") + 1]))
    elif scenario == "formats":
        run_formats(Path(args[args.index("--app") + 1]))
    elif scenario == "server":
        run_server(str(Path(args[args.index("--mediamtx") + 1])))
    elif scenario == "faults":
        run_faults(str(Path(args[args.index("--mediamtx") + 1])))
    else:
        sys.exit("unknown scenario")
finally:
    if out_json:
        out_json.write_text(json.dumps({"scenario": scenario, "results": results}, indent=1))

failed = [r for r in results if not r["pass"]]
if not failed and (scenario != "app" or "--keep-shots" in args):  # the app scenario prints the screenshots it leaves there
    shutil.rmtree(work, ignore_errors=True)
print(f"{scenario}: {len(results) - len(failed)}/{len(results)} checks passed")
sys.exit(1 if failed else 0)
