"""P03-05: MKV -> MP4 copies made by `getup_engine_probe --remux <folder>` (the RemuxQueue the app uses).

Checks with ffprobe/ffmpeg, independently of the queue's own check: every track holds the same bytes, the
recording is unchanged, no file is overwritten; damaged, unsupported, busy, cancelled and killed conversions leave no wrong MP4.
usage: python -I scripts/verify-remux.py <ffmpeg-bin-dir> <probe.exe> <two-track recording.mkv>
"""
import hashlib
import json
import shutil
import subprocess
import sys
import tempfile
import time
from pathlib import Path

bindir, probe, fixture = Path(sys.argv[1]), str(Path(sys.argv[2]).resolve()), Path(sys.argv[3])
ffmpeg, ffprobe = str(bindir / "ffmpeg.exe"), str(bindir / "ffprobe.exe")
results = []


def check(name, ok, detail=""):
    results.append({"check": name, "pass": bool(ok), "detail": detail})


def run(*args):
    return subprocess.run([str(a) for a in args], check=True, capture_output=True).stdout.decode("utf-8")


def remux(folder, *extra):
    lines = run(probe, "--remux", folder, *extra).splitlines()
    return {j["source"]: j for j in map(json.loads, lines)}


def sha(f):
    return hashlib.sha256(f.read_bytes()).hexdigest()


def hashes(f, *codec):
    """MD5 per stream: of the stored packets with "-c copy", of the decoded pictures and samples with no codec given."""
    out = run(ffmpeg, "-v", "error", "-xerror", "-i", f, "-map", "0", *codec, "-f", "streamhash", "-hash", "md5", "-")
    return [line.split(",", 1)[1] for line in out.splitlines()]


def streams(f):
    keys = "index,codec_type,codec_name,width,height,r_frame_rate,sample_rate,channels,nb_read_packets,start_time"
    return json.loads(run(ffprobe, "-v", "error", "-count_packets", "-show_entries", "stream=" + keys, "-of", "json", f))["streams"]


def names(folder):
    return sorted(p.name for p in folder.iterdir())


with tempfile.TemporaryDirectory(prefix="getup-remux-") as td:
    # ---- one folder, one queue: good, renamed, damaged and unsupported files ----
    a = Path(td) / "a"
    a.mkdir()
    good, taken = a / "Grabación ñ 日本.mkv", a / "taken.mkv"
    shutil.copy(fixture, good)
    shutil.copy(fixture, taken)
    (a / "taken.mp4").write_bytes(b"someone else's file")
    data = fixture.read_bytes()
    (a / "cut.mkv").write_bytes(data[: len(data) * 7 // 10])  # what a power loss leaves
    (a / "garbage.mkv").write_bytes(b"\0not a recording" * 5000)
    (a / "empty.mkv").write_bytes(b"")
    run(ffmpeg, "-v", "error", "-i", fixture, "-t", "0.5", "-map", "0:v", "-map", "0:a:0", "-c:v", "wmv2", "-c:a", "copy", a / "wmv2.mkv")
    before = {f.name: sha(f) for f in a.iterdir()}
    with open(shutil.copy(fixture, a / "busy.mkv"), "r+b"):  # a writer has it open, like a recording in progress
        jobs = remux(a)

    check("every recording got a result, one at a time", len(jobs) == 7 and all(j["maxWorking"] <= 1 for j in jobs.values()), len(jobs))
    j, mp4 = jobs[good.name], a / jobs[good.name]["target"]
    check("non-ASCII recording converted", j["state"] == "done" and mp4.name == good.stem + ".mp4" and j["note"] == "", j)
    if j["state"] == "done":
        s, d = streams(good), streams(mp4)
        check("1 video + 2 audio tracks", [x["codec_type"] for x in d] == ["video", "audio", "audio"], [x["codec_type"] for x in d])
        same = ("codec_name", "width", "height", "r_frame_rate", "sample_rate", "channels", "nb_read_packets")
        check("same codecs, sizes, rates and packet counts", [[x.get(k) for k in same] for x in s] == [[x.get(k) for k in same] for x in d], [x["nb_read_packets"] for x in d])
        off = [abs((float(x["start_time"]) - float(s[0]["start_time"])) - (float(y["start_time"]) - float(d[0]["start_time"]))) for x, y in zip(s, d)]
        check("track start offsets kept within 1 ms", max(off) < 0.001, off)
        hs, hd = hashes(good, "-c", "copy"), hashes(mp4, "-c", "copy")
        check("video and both audio tracks hold the same bytes, nothing re-encoded", len(set(hd)) == 3 and hs == hd, hd)
        check("decoded video is identical", hashes(good)[0] == hashes(mp4)[0])  # audio may be trimmed by up to one packet: MP4 stores the encoder delay as an edit list
        seek = run(ffprobe, "-v", "error", "-read_intervals", "4%+#1", "-select_streams", "v", "-show_entries", "packet=pts_time,flags", "-of", "csv=p=0", mp4).strip()
        check("seeking to 4 s lands on a keyframe", seek and float(seek.split(",")[0]) > 1.9 and "K" in seek, seek)
    check("existing MP4 kept, copy gets another name", jobs["taken.mkv"]["target"] == "taken (1).mp4" and sha(a / "taken.mp4") == before["taken.mp4"], jobs["taken.mkv"])
    j = jobs["cut.mkv"]
    check("recording cut short: the readable part is converted and says so", j["state"] == "done" and "cut short" in j["note"], j)
    if j["state"] == "done":
        check("  its copy holds the same packets and decodes", [x["nb_read_packets"] for x in streams(a / "cut.mkv")] == [x["nb_read_packets"] for x in streams(a / "cut.mp4")] and hashes(a / "cut.mp4"), "")
    for n, words in (("garbage.mkv", "no readable"), ("empty.mkv", "no readable"), ("wmv2.mkv", "track 1 (wmv2)"), ("busy.mkv", "still being recorded")):
        check(f"{n} fails with a reason", jobs[n]["state"] == "failed" and words in jobs[n]["note"], jobs[n]["note"])
    check("no source or existing file changed", all(sha(a / n) == h for n, h in before.items()))
    want = sorted([*before, "busy.mkv", mp4.name, "taken (1).mp4", "cut.mp4"])
    check("no other file left behind", names(a) == want, names(a))

    # ---- a longer recording: refused, cancelled, killed, then converted ----
    b = Path(td) / "b"
    b.mkdir()
    run(ffmpeg, "-v", "error", "-stream_loop", "150", "-i", fixture, "-map", "0", "-c", "copy", b / "long.mkv")
    long_sha, size = sha(b / "long.mkv"), (b / "long.mkv").stat().st_size
    j = remux(b, "--reserve-mb", "100000000")["long.mkv"]
    check("refused without enough free space", j["state"] == "failed" and "free space" in j["note"], j["note"])
    for at in (10, 45, 80):  # reading, copying, checking
        j = remux(b, "--cancel-at", at)["long.mkv"]
        check(f"cancelled at {at} %, nothing left behind", j["state"] == "cancelled" and at <= j["percent"] < 100 and names(b) == ["long.mkv"], [j["percent"], names(b)])
    remux(b, "--quit-at", 50)
    check("closing the app while copying leaves nothing behind", names(b) == ["long.mkv"], names(b))
    partial = b / "long.getup-partial.mp4"
    p = subprocess.Popen([probe, "--remux", str(b)], stdout=subprocess.DEVNULL)
    deadline = time.time() + 30
    while p.poll() is None and time.time() < deadline and not (partial.exists() and partial.stat().st_size > size // 10):
        time.sleep(0.002)
    p.kill()
    p.wait()
    check("killed while copying: only the partial file remains", names(b) == [partial.name, "long.mkv"], names(b))
    start = time.time()
    j = remux(b)["long.mkv"]
    secs = time.time() - start
    check("converted after the interruption, partial file gone", j["state"] == "done" and j["percent"] == 100 and names(b) == ["long.mkv", "long.mp4"], [j, names(b)])
    check("long recording unchanged", sha(b / "long.mkv") == long_sha)

print(json.dumps({"longFileMB": round(size / 1e6), "seconds": round(secs, 1), "results": results}, indent=1))
sys.exit(0 if all(r["pass"] for r in results) else 1)
