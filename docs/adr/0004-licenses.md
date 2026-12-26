# ADR-0004: Licenses of what GetUp carries, and of GetUp

Status: accepted. The owner chose the license of GetUp on 2026-12-25, after the audit (P10-02). This is an engineering review of the licenses, not legal advice.
Date: 2026-12-25

## Context
GetUp loads libobs, its modules, FFmpeg and Qt in its own process. Nobody owes anything for using it privately; the duties start when a copy is given to someone. PLAN.md 13.2 assumed GPL-3.0-or-later and asked to check it against the real files.

## What was found
| Part | License | How it is known |
|---|---|---|
| OBS Studio 33.0.3 and the modules used | GPL-2.0-or-later | `COPYING` and the notice of each file |
| FFmpeg 8.1.2 | **GPL-3.0-or-later** | `avcodec_license()` of the DLL that ships; it was built with `--enable-gpl --enable-version3` |
| x264 | GPL-2.0-or-later | its `COPYING` |
| Qt 6.10.3, the parts used | LGPL-3.0 or GPL | its inventory (`sbom`). None of the parts used is GPL-only |
| curl, SRT, librist, zlib and 29 more inside the DLLs | curl, MPL-2.0, BSD, Zlib, MIT, ISC, Apache-2.0, LGPL | the link lines of the projects of OBS, and the texts that the bundle brings |
| C++ runtime of Microsoft | its own terms | files of the compiler that a program may carry. They count as system libraries for the GPL |
| NSIS | Zlib, and CPL-1.0 for LZMA with an exception for what it installs | its `COPYING` |

- All of them can go together, but only under **version 3 of the GPL**: FFmpeg asks for it, and Apache-2.0 (Mbed TLS) and the GPL-2.0 of others do not fit together in version 2.
- The QuickSync code of Intel can be taken as BSD or as GPL-2.0-only. GetUp takes it as BSD, because the second one does not allow version 3.
- `obs-deps` brings the text of version 2 for FFmpeg, which is not the one of its binaries. The notices have version 3.
- The picture of the virtual camera was the logo of OBS. It is now GetUp's (`src/app/camera-off.png`).
- `datachannel.dll` was in the package and nothing used it. It is out.

## Decisions
1. **`dependencies/runtime-manifest.json` is the only list**, with the license, the source and the texts of each part. `scripts/notices.py` writes `licenses/THIRD-PARTY-NOTICES.txt` from it, which is in the package and opens from Settings, Advanced. `verify-package.py` fails if a part has no license, is not in the notices, or if the logo of OBS is back.
2. **GetUp is GPL-3.0-or-later** (`LICENSE`). Whoever gets GetUp can then ask for its source, change it and share it; it can also be sold. With these parts a closed version cannot be given to others: that would need another engine, or a permission of all the authors of OBS and x264.
3. **The source, on the day of a release:** next to the package, in the same place and for the same time: GetUp at its tag, OBS at `f2aa9ce6` with its submodules, `obs-deps` at `2026-10-23` with the source of what it builds, and Qt at the two commits of the manifest. An address of somebody else is not enough by itself, because it can disappear. It is a task of P11-01.

## Consequences
- The package must not be given to anyone without its source (decision 3). What was already given with this license keeps it.
- H.264, HEVC and AAC have patents in some countries, whatever the license of the code. It has to be looked at before selling GetUp; it is not solved here.
- The name GetUp was not searched in the trademark registers. Do it before publishing.
