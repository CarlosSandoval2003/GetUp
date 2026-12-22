"""End to end check of the virtual camera with a real consumer: run `getup_engine_probe --vcam --hold N` (a red program on the camera)
and read one frame back through the registered DirectShow filter with ffmpeg, the way Zoom or a browser would.
Skips (exit 77) when the filter is not registered on this machine. The device name is whatever the filter is registered as.
usage: python -I scripts/verify-vcam.py <ffmpeg-bin-dir> <getup_engine_probe.exe>
"""
import re
import subprocess
import sys
import time
from pathlib import Path

ffmpeg, probe = str(Path(sys.argv[1]) / "ffmpeg.exe"), sys.argv[2]
KEY = r"HKLM\SOFTWARE\Classes\CLSID\{860BB310-5D01-11d0-BD3B-00A0C911CE86}\Instance\{A3FCE0F5-3493-419F-958A-ABA1250EC20B}"
q = subprocess.run(["reg", "query", KEY, "/v", "FriendlyName"], capture_output=True, text=True)
m = re.search(r"FriendlyName\s+REG_SZ\s+(.+)", q.stdout)
if q.returncode != 0 or not m:
    print("SKIP: the virtual camera DirectShow filter is not registered on this machine")
    sys.exit(77)
name = m.group(1).strip()
p = subprocess.Popen([probe, "--vcam", "--hold", "12"], stdout=subprocess.PIPE, stderr=subprocess.STDOUT, text=True)
time.sleep(6)
g = subprocess.run([ffmpeg, "-hide_banner", "-loglevel", "error", "-f", "dshow", "-i", f"video={name}", "-frames:v", "1", "-vf", "scale=64:36,format=rgb24", "-f", "rawvideo", "-"],
                   capture_output=True, timeout=30)
out, _ = p.communicate(timeout=60)
ok = []
def check(n, c, d):
    print(("PASS " if c else "FAIL ") + n, d)
    ok.append(c)
check("the probe's own checks passed", p.returncode == 0, f"exit {p.returncode}")
d = g.stdout
check("ffmpeg read a frame through the DirectShow filter", len(d) >= 64 * 36 * 3, f"{len(d)} bytes {g.stderr[-120:]!r}")
if len(d) >= 64 * 36 * 3:
    px = list(d[(18 * 64 + 32) * 3:(18 * 64 + 32) * 3 + 3])
    check("the consumer sees the red program", px[0] > 200 and px[1] < 40 and px[2] < 40, f"device '{name}' centre {px}")
sys.exit(0 if all(ok) else 1)
