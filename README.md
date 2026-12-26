# GetUp

Native Windows studio to stream and record, on an embedded, pinned libobs. In development, not released: what works, and what was tested, is in `docs/progress.md`. See also `PLAN.md` and `DESIGN.md`.

## Build (Windows 11 x64, validated 2026-12-21)

Requires Visual Studio 2026 Build Tools (MSVC v143 14.44, ATL, Windows SDK 10.0.26100) and CMake >= 3.28 (4.4.6 used).

```powershell
git clone --recursive <repo> GetUp; cd GetUp
# 1. Stock OBS 33.0.3 (about 16 minutes on the validation machine; downloads obs-deps, Qt6, CEF)
Push-Location third_party/obs-studio
cmake --preset windows-x64 "-DENABLE_SERVICE_UPDATES=OFF" "-DCOMPAT_URL="   # without them it asks obsproject.com for new lists at every start
cmake -S ../../cmake/deps -B ../../out/deps -G "Visual Studio 18 2026" -A x64 -T "v143,version=14.44"   # corrected Mbed TLS and SRT over the ones of obs-deps (ADR-0005)
cmake --build ../../out/deps --config Release
cmake --build --preset windows-x64
Pop-Location
# 2. Qt 6.10.3 with Quick/QML (obs-deps Qt has none); cmake/QtRuntime.cmake expects this default path
python -m venv out/tools/aqt-venv
out/tools/aqt-venv/Scripts/pip install aqtinstall
out/tools/aqt-venv/Scripts/aqt install-qt windows desktop 6.10.3 win64_msvc2022_64 --outputdir $env:LOCALAPPDATA/Qt -m qtshadertools
# 3. GetUp
cmake --preset windows-x64-release
powershell -File scripts/stage-runtime.ps1 -Out out/windows-x64-release/stage
cmake --build --preset windows-x64-release
ctest --test-dir out/windows-x64-release -C RelWithDebInfo --output-on-failure
```

The real-media tests (`fixture_record`, `fixture_verify`) are only registered when configuring with `-DGETUP_FFMPEG_DIR=<dir with ffmpeg.exe and ffprobe.exe>` and Python with `numpy` is available. G01 evidence: `docs/test-reports/`.

## Package

```powershell
# artifacts/GetUp-<version>-windows-x64.zip: unzip it and open bin\64bit\GetUp.exe. It needs neither Qt nor OBS on the PC.
# artifacts/GetUp-<version>-windows-x64.exe: the installer, for the current user and without an administrator.
cpack --config out/windows-x64-release/CPackConfig.cmake -C RelWithDebInfo
python -I scripts/verify-package.py artifacts/GetUp-0.0.1-windows-x64.zip
python -I scripts/verify-installer.py artifacts/GetUp-0.0.1-windows-x64.exe
```

The installer is only made when NSIS 3.13 is unzipped in `dependencies/downloads/nsis-3.13/` before configuring (address and SHA-256 in `dependencies/lock.json`).

What goes in is in `cmake/Package.cmake`, what may be there in `dependencies/runtime-manifest.json`, and what the installer does in `cmake/installer/NSIS.template.in`.

The licenses of what goes in were looked at one by one (`docs/adr/0004-licenses.md`), and `licenses/THIRD-PARTY-NOTICES.txt`, which `scripts/notices.py` writes, goes in the package.

## License

GetUp is free software: you can redistribute it and change it under the terms of the GNU General Public License, version 3 or (at your option) any later version. It comes without any warranty. The text is in `LICENSE`. Whoever gives a copy to someone has to give the source with it too, of GetUp and of what it carries (ADR-0004).
