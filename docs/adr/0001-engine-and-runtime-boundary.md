# ADR-0001: Engine, runtime staging and Qt source

Status: accepted
Date: 2026-12-21

## Context
PLAN.md fixes the architecture: embedded, pinned libobs plus allowlisted first-party modules, Qt 6 Quick/QML UI. P00 verified the engine side on this machine.

## Decisions
1. **Engine:** OBS Studio 33.0.3 (`f2aa9ce6…`) built from the submodule with the upstream `windows-x64` preset (VS 2026 generator, MSVC v143 14.44, SDK 10.0.26100.0). GetUp links `obs.dll` through the imported target `getup::libobs` (`cmake/ObsRuntime.cmake`); nothing inside the OBS tree is modified.
2. **Runtime layout:** OBS 33.0.3 puts modules in `rundir/<cfg>/core/<module>/` (dll + `data/`), engine DLLs in `bin/64bit`, effects in `data/libobs`. `scripts/stage-runtime.ps1` copies only an explicit module allowlist (no Qt, no OBS frontend, no browser/vst/aja/decklink/webrtc/websocket/vlc) into an app-local stage root; GetUp executables are placed in `stage/bin/64bit` next to `obs.dll`.
3. **Qt:** the obs-deps Qt6 6.11.1 package contains Core/Gui/Widgets/Network/Svg/Xml/Multimedia/ShaderTools but **no Qt Quick, QML or QuickControls2**. GetUp therefore needs its own Qt SDK (>= 6.8 with Quick, QuickControls2, ShaderTools, Test; MSVC 2022-compatible x64). The allowlisted OBS modules do not link Qt, so a separate Qt does not conflict with libobs in the same process.

## Qt SDK resolution (owner approved aqtinstall, 2026-12-21)
Qt 6.10.3 `win64_msvc2022_64` (+ `qtshadertools`) installed with aqtinstall 3.3.0 into `%LOCALAPPDATA%\Qt`. Qt 6.11.1/6.11.3 were the first choice (match obs-deps) but aqtinstall 3.3.0 cannot fetch them (Updates.xml checksum download fails; the 6.11 repository layout changed). 6.10.3 satisfies the >= 6.8 requirement. Verified present: Qt6Quick, QuickControls2, Qml, QuickTest, Test, ShaderTools, `qsb`, `windeployqt`. Binaries are built with MSVC 2022 and used with MSVC v143 14.44 (same ABI family); only the passing app smoke test exercises this combination, there is no broader audit.

## Consequences
- Rebuilding OBS is only needed when the pin changes (`dependencies/lock.json`).
- Debug preset must be validated before use: OBS is RelWithDebInfo (/MD) and mixing CRT debug runtimes across the DLL boundary is not audited.
