# Engineering progress

Current branch / commit: `main`, local commits only (no remote, nothing pushed)
Plan version: PLAN.md 1.0 / DESIGN.md 1.0
Dependency pins: OBS Studio tag `33.0.3` = `f2aa9ce69caa7239ef26660b5889de4f53d9880e` (submodule `third_party/obs-studio`, recursive submodules checked out). Qt / obs-deps / MSVC / SDK: see "Toolchain findings"; `dependencies/lock.json` NOT written yet (no fabricated hashes).
Current phase / gate: P01 done, G01 passed on the dev machine (report `docs/test-reports/2026-12-21-G01.md`); next P02
Environment (2026-12-21): Windows 11 Home 10.0.26300 x64 · i7-11800H, 31.8 GB RAM · Intel UHD + NVIDIA RTX 3050 Ti Laptop (driver 32.0.16.1062, hybrid GPU) · C: 25 GB free

| Task | Status | Evidence | Next action |
|---|---|---|---|
| P00-01 | PASS | `git init -b main`; `.gitignore`, `.editorconfig`; owner docs untouched | — |
| P00-02 | IN_PROGRESS | `CMakeLists.txt`, `CMakePresets.json` written. UNVERIFIED: CMake is not installed, never configured | Install toolchain, run `cmake --preset windows-x64-debug`; create `src/`, `scripts/` etc. only with first slice |
| P00-03 | IN_PROGRESS | OBS 33.0.3 resolved with `git ls-remote` and pinned as submodule; gitlink verified = `f2aa9ce6…`. Upstream preset `windows-x64`: generator `Visual Studio 18 2026`, toolset `v143,version=14.44`, SDK `10.0.26100.0`. Deps (CMakePresets `dependencies` preset): obs-deps `2026-10-23` (prebuilt + Qt6), CEF `7871` | Write `dependencies/lock.json` from real hashes after toolchain install; resolve Qt patch release from the Qt6 archive |
| P00-04 | PASS (build) / UNVERIFIED (launch) | `cmake --preset windows-x64` exit 0 (438 s, `out/logs/obs-configure-windows-x64.log`); `cmake --build --preset windows-x64` exit 0 (501 s, 0 warnings / 0 errors by log grep, `out/logs/obs-build-windows-x64.log`). `obs64.exe` FileVersion 33.0.3, PE machine 0x8664 (x64), VS 2026 BuildTools 18.13 + MSVC 14.44. Layout: `build_x64/rundir/RelWithDebInfo/{bin/64bit,core/<module>/,data}`; modules e.g. `core/win-capture/win-capture.dll`, `core/obs-outputs/obs-outputs.dll`, `core/obs-x264/obs-x264.dll`, `core/win-wasapi/win-wasapi.dll` | Baseline OBS not launched on purpose: it would write `%APPDATA%\obs-studio` (owner's stock config) unless run in portable mode. Launch with `-p` only with owner OK |
| P00-03 (lock) | PASS | `dependencies/lock.json` written; archive SHA-256 of obs-deps x64/x86, Qt6 (6.11.1) and CEF recomputed locally and equal to the pinned preset hashes | Licenses per artifact still null (P10-02) |
| P00-05 | PASS | `cmake --preset windows-x64-release` exit 0; `scripts/stage-runtime.ps1` staged 13 allowlisted modules, 236 MB; build exit 0; `getup_engine_probe` prints `libobs version: 33.0.3` and exits 0; `ctest` engine_probe_startup Passed | Version check is by `obs_get_version_string` only; module loading starts in P01-02 |
| P00-06 | PASS | `src/domain/Redact` + sentinel test; README; ADR-0001; Qt 6.10.3 installed (Quick/QuickControls2/Qml/ShaderTools/Test verified on disk); `GetUp.exe` (Qt Quick window + `Theme` singleton, text "Engine not connected") builds; `ctest` 3/3 Passed: app_shell_smoke (offscreen, software scene graph, asserts QML root objects), redact_sentinels, engine_probe_startup | UI skills (ui-ux-pro-max, frontend-design) not installed: placeholder only, no visual review, window never shown on a real display or checked at DPI/themes; app icon not created |
| P00-07 | PASS (local) / UNVERIFIED (hosted) | `.github/workflows/build-windows.yml` (runner `windows-2025-vs2026`: VS 18.13, MSVC 14.44, SDK 26100 per runner-images readme; actions pinned by SHA: checkout v7.0.1, cache v6.1.0). Its build/test commands were run locally with preset `windows-x64-ci`: configure, stage, build exit 0, ctest 3/3 Passed. Hosted limits (no game capture, GPU encoders, OAuth, live accounts, no keys) stated in the workflow header | Never executed on GitHub (no remote). Runner CMake is 4.5.0 (PLAN flagged a 4.5.0 RC problem; final not tested here); the vs2026 label is announced as deprecating |
| P01-01 | PASS | `src/engine/obs`: `ObsRuntime` (RAII owner of libobs startup/shutdown, D3D11 1920x1080@60 NV12 Rec.709 adapter 0, 48 kHz stereo, working dir `bin/64bit`, owner-thread check, redacted log sink, structured `Error`), `ObsRefs.h` unique_ptr deleters. Event channel / thread executor deferred to P02 (nothing consumes them yet) | Adapter choice on hybrid GPU documented in the report |
| P01-02 | PASS | Explicit `obs_open_module`/`obs_init_module` for the 13 allowlisted modules; `capabilitiesJson()`: 13/13 loaded, 26 encoders, 11 outputs, 2 services | Registered encoders are not proof hardware works |
| P01-03 | PASS | `TestSources.cpp`: `getup_test_pattern` (bars + sliding marker) and `getup_test_tone` (440 Hz) as real libobs sources in a private scene | — |
| P01-04 | PASS | `recordFixture`: `obs_x264` + `ffmpeg_aac` -> `ffmpeg_muxer` MKV, real `stop` signal; ffprobe JSON + `scripts/verify-fixture.py` (pixels + FFT) all pass | Last frame before stop absent (901 vs 900 packets) |
| P01-05 | PASS | `getup_engine_probe --capabilities / --record-fixture / --duration-seconds / --cycles / --adapter`; 20 processes and 20 in-process cycles, leaks=0 | No long soak |
| P01-06 | PASS (output start failure and stop timeout paths untested) | `tests/engine/engine_tests.cpp` ctest `engine_failure_paths` | See report |
| G01 | PASS (dev machine) | `docs/test-reports/2026-12-21-G01.md`, ctest 7/7 | Hosted CI, other machines, hardware-encoder use: UNVERIFIED |

Statuses: TODO, IN_PROGRESS, PASS, FAIL, BLOCKED, UNVERIFIED, NOT_APPLICABLE.
PASS requires command/test artifact or dated manual evidence.

## Toolchain findings (2026-12-21)
- Present: Git 2.53.0, Python 3.13, Node, ffmpeg/ffprobe 9.0.2 (essentials build), Visual Studio Community 2022 17.11.5 (no MSVC toolset folders found, no Windows 10/11 SDK `Include` dir).
- Missing: CMake, Ninja, MSBuild/cl on PATH, `gh`, `winget`, Qt, clang-format/tidy.
- Required by pinned OBS: Visual Studio 2026 (generator "Visual Studio 18 2026") with MSVC v143 14.44, Windows SDK 10.0.26100.0, CMake >= 3.28 (PLAN suggests 4.4.4).
- Disk: ~25 GB free. OBS build + obs-deps + Qt6 + CEF is large; may be tight. Confirm before building.
- Correction logged: `git submodule add` recorded the master commit, and a later `submodule update` reverted the checkout from 33.0.3 to master. Re-checked out 33.0.3 and re-staged the gitlink; verified with `git ls-files -s` and `git submodule status`. Anything inspected before that fix came from master, so only post-fix values are listed above.

## Toolchain installed (2026-12-21, owner-approved)
- CMake 4.4.6 (Kitware release zip, SHA-256 `fb1f7679…9938` matched the release's SHA-256.txt), extracted per-user to `%LOCALAPPDATA%\Programs\cmake-4.4.6-windows-x86_64`, added to the user PATH. `cmake --version` -> 4.4.6.
- Visual Studio 2026 Build Tools 18.13.12514.329 (installer from aka.ms/vs/18/stable, Authenticode signature valid, Microsoft Corporation), exit code 0. Components: VCTools workload, MSVC v143 14.44.35207 + ATL (also 14.52.37025), Windows SDK 10.0.26100.0. Verified on disk; `atlbase.h` present.
- Fix needed: first VS install lacked `Microsoft.VisualStudio.Component.VC.Tools.x86.x64`, so CMake reported "could not find any instance of Visual Studio". Added it with `vs_BuildTools.exe modify --installPath "<quoted path>"` (an unquoted path with spaces made the installer read `C:\Program` and exit 1). vswhere now matches; configure and build succeed.
- Qt 6.10.3 installed with aqtinstall 3.3.0 (pip, venv in `out/tools/aqt-venv`, ignored by Git), ~2 GB under `%LOCALAPPDATA%\Qt`. 6.11.x is not installable with this aqtinstall version.
- Free disk: 18.7 GB after install, 40.8 GB after the OBS build (free space changed outside my actions; OBS `build_x64` is ~2.9 GB). `third_party/obs-studio` stays clean in `git status` (build_x64 and .deps are ignored upstream).

## Git / GitHub identity
- Repo-local only: `user.name=CarlosSandoval2003`, `user.email=98406391+CarlosSandoval2003@users.noreply.github.com` (id from public GitHub profile), `credential.https://github.com.username=CarlosSandoval2003`.
- Global config untouched (global has only `user.email`, not this account's). Windows Credential Manager holds a second account (`dev3retailtecno`); not used and not modified.
- `gh` CLI not installed, so the authenticated GitHub account is verified only through Git Credential Manager (`git credential-manager github list` shows CarlosSandoval2003). No remote created, nothing pushed.

## Skills (CLAUDE.md section 2)
- Ponytail: installed (`ponytail@ponytail`), active, full level.
- UI/UX Pro Max and Frontend Design: NOT installed (only ponytail and watch plugins). Not needed until UI work (P07 / P00-06 shell); owner must install them. Will not be reported as used.

## G00 evidence (2026-12-21)
Clean clone of the local repo (`git clone --recursive`, 4+ commits) into `C:\Users\jawic\getup-g00`, then the README sequence, every step exit 0: clone 43 s, pin check = `f2aa9ce6…`, OBS configure 447 s, OBS build 437 s, aqtinstall Qt 6.10.3 109 s, GetUp configure 26 s, stage 2 s, build 33 s, `ctest` 3/3 Passed. Log: `out/logs/g00-clean-clone.log`. Clone deleted afterwards.
Limits: same machine, so the toolchain (VS 2026 BT, CMake) and the Qt directory already existed (Qt reinstalled over the same path); not a clean Windows machine (that is G10). The submodule URL was fetched from GitHub, the root repo from the local path. First attempt failed (clone under a virtualized, longer `LOCALAPPDATA` path inherited by background tasks); rerun with explicit short paths passed. Note: background tasks of this agent may see a virtualized `%LOCALAPPDATA%`; use explicit paths in scripts run that way.

## Latest verification (P01 / G01, 2026-12-21)
- `cmake --build --preset windows-x64-release` exit 0 with 0 warnings; `ctest --test-dir out/windows-x64-release -C RelWithDebInfo` 7/7 Passed (app_shell_smoke, redact_sentinels, engine_failure_paths, engine_probe_capabilities, fixture_clean, fixture_record, fixture_verify). Details, commands and defects found: `docs/test-reports/2026-12-21-G01.md`.
- Dev-only dependency added: Python numpy (used by `scripts/verify-fixture.py`; not shipped). The fixture ctests need `-DGETUP_FFMPEG_DIR=<ffmpeg bin dir>`.

## Blockers and prerequisites
- Owner decision: launching baseline OBS (P00-04 remainder) in portable mode, needed for the PLAN's performance comparison (P09), not before.
- Owner action for real UI work: install the `ui-ux-pro-max` and `frontend-design` skills (CLAUDE.md section 2) before P07 or any visible UI change.
- Owner decision: a GitHub remote (CI has never run) and whether `windows-x64-ci` should skip/handle GPU-less runners.

## Next session
- P02: live preview, capture sources and device handling (PLAN 12.3). Start by reading PLAN 12.3 and the preview/compositor sections; remember that user-visible scenes are canvas objects (`obs_source_remove` + release) and that producers must stop before `obs_shutdown`.
- Deferred from P01-01: engine thread executor and event channel, to be added with the first real consumer (UI adapter).
