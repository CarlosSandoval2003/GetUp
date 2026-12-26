"""P10-02: writes licenses/THIRD-PARTY-NOTICES.txt, which goes in the package and which Settings opens: who made what GetUp carries, under which license, and the texts.

usage: python scripts/notices.py %LOCALAPPDATA%/Qt/6.10.3/msvc2022_64      after a change of dependencies/runtime-manifest.json, of the pinned OBS or of Qt
What Qt has inside comes from its own inventory (sbom/*.spdx.json). A part of Qt that is not in SHIPPED or LEFT_OUT stops the script: somebody has to look at it.
"""
import json
import re
import sys
from pathlib import Path

root = Path(__file__).resolve().parent.parent
deps = "third_party/obs-studio/.deps/obs-deps-2026-10-23-x64/licenses"
manifest = json.loads((root / "dependencies/runtime-manifest.json").read_text("utf-8"))
SHIPPED = {"Core", "Gui", "Network", "Qml", "QuickLayouts", "QWindowsIntegrationPlugin", "BundledPcre2", "BundledZLIB", "BundledLibpng", "BundledLibjpeg", "BundledFreetype", "BundledHarfbuzz"}
LEFT_OUT = {"Bootstrap", "DBus", "Test", "TestInternalsPrivate", "QSQLiteDriverPlugin", "Platform", "FreetypePrivate", "QuickControls2Material", "qtquickcontrols2materialstyleplugin",
            "BundledLibjpeg12bits", "BundledLibjpeg16bits"}  # not in the package, or the same as another one
SPDX = {"Apache-2.0": f"{deps}/mbedtls/LICENSE", "CC0-1.0": f"{deps}/simde/CC0-1.0.txt", "MPL-2.0": f"{deps}/srt/LICENSE", "Libpng": f"{deps}/libpng/LICENSE", "libpng-2.0": f"{deps}/libpng/LICENSE"}


def text(ref):
    path, _, header = ref.replace("{deps}", deps).partition("#")
    raw = (root / path).read_bytes()
    try:
        t = raw.decode("utf-8-sig")
    except UnicodeDecodeError:
        t = raw.decode("cp1252")
    t = t.replace("\r\n", "\n").replace("\f", "\n")
    if header:
        t = re.sub(r"^ ?\* ?", "", re.search(r"/\*+\n?(.*?)\*/", t, re.S)[1], flags=re.M)
    return "\n".join(line.rstrip() for line in t.strip("\n").split("\n"))


def qt_parts(folder):
    for name in ("qtbase", "qtdeclarative"):
        sbom = json.loads(next((folder / "sbom").glob(name + "-*.spdx.json")).read_text("utf-8"))
        extracted = {e["licenseId"]: e["extractedText"] for e in sbom["hasExtractedLicensingInfos"]}
        for p in sbom["packages"]:
            target, attribution, part = p["name"].partition("_Attribution_")
            if not attribution and not target.startswith("Bundled") or target in LEFT_OUT:
                continue
            if target not in SHIPPED:
                sys.exit(f"Is {p['name']} of Qt in the package? Put {target} in SHIPPED or in LEFT_OUT.")
            chosen = p["licenseConcluded"].split(" OR ")[0].split(" AND ")
            texts = [extracted[i] if i in extracted else text(SPDX.get(i, f"dependencies/licenses/qt/{i}.txt")) for i in chosen]
            version = re.sub(r"^[0-9a-f]{40}$", lambda m: m[0][:12], p["versionInfo"].replace("unknown", ""))
            yield {"name": part or target.removeprefix("Bundled").lower(), "version": version, "license": p["licenseConcluded"].replace("LicenseRef-", ""), "copyright": p["copyrightText"], "text": texts}


seen, out = {}, []


def entry(c, where, level):
    title = " ".join(filter(None, (c["name"], c.get("version"))))
    out.append("\n" + ("=" * 100 if level == 0 else "-" * 100) + f"\n{title}{where}\nLicense: {c['license']}")
    for key, label in (("copyright", "Copyright"), ("source", "Source")):
        if c.get(key):
            out.append(c[key] if key == "copyright" and re.match(r"\(c\)|copyright", c[key], re.I) else f"{label}: {c[key]}")
    for t in c.get("text") or [text(r) for r in c.get("texts", [])]:
        if t in seen:
            out.append(f"\nIts text is the same as the one under {seen[t]}.")
        else:
            seen[t] = title
            out.append("\n" + t)


components = [c for c in manifest["components"] if c["name"] not in ("GetUp", "Notices")]
for c in components + manifest["installer"]:
    entry(c, "", 0)
    parts = sorted(qt_parts(Path(sys.argv[1])), key=lambda p: p["name"].lower()) if c.get("inside") == "sbom" else c.get("inside", [])
    for i, p in enumerate(parts):
        if p not in parts[:i]:
            entry(p, f"      (inside {c['name'].split(' (')[0]})", 1)

intro = f"""GetUp is free software under the GNU General Public License, version 3 or later, without any warranty: see LICENSE.txt. It carries the work of other people. This file says who they are, under which license they give it, and has the text of each one.

GetUp is not part of the OBS Project, nor of any of the projects here, and none of them endorses it.
This software is based in part on the work of the Independent JPEG Group.
Portions of this software are copyright The FreeType Project (https://freetype.org). All rights reserved.

In this file:
""" + "\n".join(f"  {c['name']} {c['version']}: {c['license']}" for c in components + manifest["installer"])
target = root / "licenses/THIRD-PARTY-NOTICES.txt"
target.parent.mkdir(exist_ok=True)
target.write_text(intro + "\n" + "\n".join(out) + "\n", "utf-8", newline="\n")
print(target, target.stat().st_size, "bytes,", len(seen), "texts,", len([o for o in out if "\nLicense: " in o]), "entries")
