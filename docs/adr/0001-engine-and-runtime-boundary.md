# ADR-0001: Engine, runtime staging and Qt source

Status: accepted (engine, staging); OPEN (Qt SDK source, needs owner approval)
Date: 2026-12-21

## Context
PLAN.md fixes the architecture: embedded, pinned libobs plus allowlisted first-party modules, Qt 6 Quick/QML UI. P00 verified the engine side on this machine.

## Decisions
1. **Engine:** OBS Studio 33.0.3 (`f2aa9ce6…`) built from the submodule with the upstream `windows-x64` preset (VS 2026 generator, MSVC v143 14.44, SDK 10.0.26100.0). GetUp links `obs.dll` through the imported target `getup::libobs` (`cmake/ObsRuntime.cmake`); nothing inside the OBS tree is modified.
2. **Runtime layout:** OBS 33.0.3 puts modules in `rundir/<cfg>/core/<module>/` (dll + `data/`), engine DLLs in `bin/64bit`, effects in `data/libobs`. `scripts/stage-runtime.ps1` copies only an explicit module allowlist (no Qt, no OBS frontend, no browser/vst/aja/decklink/webrtc/websocket/vlc) into an app-local stage root; GetUp executables are placed in `stage/bin/64bit` next to `obs.dll`.
3. **Qt:** the obs-deps Qt6 6.11.1 package contains Core/Gui/Widgets/Network/Svg/Xml/Multimedia/ShaderTools but **no Qt Quick, QML or QuickControls2**. GetUp therefore needs its own Qt SDK (>= 6.8 with Quick, QuickControls2, ShaderTools, Test; MSVC 2022-compatible x64). The allowlisted OBS modules do not link Qt, so a separate Qt does not conflict with libobs in the same process.

## Open item
Qt SDK source and install (official Qt online installer needs a Qt account; `aqtinstall` is a third-party pip tool). Owner must choose and approve. Until then the native GetUp shell (P00-06) is BLOCKED; domain code and tests continue without Qt.

## Consequences
- Rebuilding OBS is only needed when the pin changes (`dependencies/lock.json`).
- Debug preset must be validated before use: OBS is RelWithDebInfo (/MD) and mixing CRT debug runtimes across the DLL boundary is not audited.
