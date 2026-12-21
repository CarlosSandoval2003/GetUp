# GetUp — Master Engineering Plan (START HERE)

**Version:** 1.0 · **Research basis:** December 21, 2026 · **Product:** native Windows streaming studio  
**Audience:** Claude Code and other engineering agents implementing GetUp from an empty repository to a tested release  
**Companion:** `DESIGN.md` is the authoritative UI/UX & material specification. Read it before UI work.  
**Status:** planned, not implemented. No platform account, live transmission, Windows build, GPU benchmark, or dependency installation was performed while preparing this plan.

> **Agent mandate:** implement this plan in dependency order. Build real end-to-end vertical slices, not disconnected mockups. Each phase has a verification gate; do not advance past a gate by pretending tests passed. Do not silently replace technologies, invent SDK functions, embed secrets, or claim capabilities without evidence. If an implementation detail differs in the pinned upstream version, consult its source, write an ADR, and update the plan/lockfile as needed. Requirements explicitly approved by the owner take precedence. Ask only for external decisions/permissions that cannot be resolved safely; continue independent unblocked work.

## 0. The product, in one paragraph

GetUp is a distinct, premium, local-first Windows desktop application for streamers who want to capture games, displays, windows, camera/capture cards and audio; compose scenes; stream to Twitch, YouTube, TikTok and custom RTMP(S) endpoints independently or simultaneously; record locally; and save instant clips. Its first engineering goal is reliability and performance comparable to OBS under equivalent conditions. Its long-term goal is to minimize overhead through shared encoding, selective module loading, efficient rendering and a lightweight, original Liquid Glass-inspired Qt interface. Performance improvements must be measured, not assumed. No subscriptions or hosted backend are required for basic broadcast transport.

### 0.1 Product decisions (resolved unless evidence forces revision)

| Area | Decision | Reason |
|---|---|---|
| Operating system | Windows 11 x64 first; Windows 10 compatibility later, only after tested | Primary gaming environment; avoid expanding platform matrix prematurely. |
| Engine | Embed official, pinned libobs + selected first-party OBS modules | Reuse battle-tested capture, scene graph, audio, encoding, muxing and RTMP; no OBS process/control API required. |
| Product shape | Independent desktop frontend, same mature media engine | Custom UX and direct ownership of outputs; no cloned OBS UI. |
| UI | Native C++/Qt 6 Quick/QML, original GetUp theme | Hardware-accelerated declarative UI; reusable controls, accessibility, custom shaders. |
| Language | C++20 minimum for GetUp, C for plugin dependencies, QML/JS for UI bindings only, PowerShell for build/packaging, Python 3 for optional offline test tools | Keep capture/encoding native. Follow any stricter C++ standard required by chosen upstream/Qt. |
| GPU/render | Direct3D 11 via libobs on Windows; Qt Quick D3D11 RHI; no mandatory cross-GPU readback | Match Windows capture/OBS ecosystem. |
| Output | Native libobs outputs, H.264/AAC over RTMP/RTMPS initially | Broad compatibility; no third-party multistream service. |
| Recording | Encoded MKV by default; remux to MP4 without transcoding; Hybrid MP4 optional after verified | Crash recovery and editor compatibility; preserve original files. |
| Multistream | In-process encoder pool and independent output sessions | Share encoders only for truly compatible streams; separate network failure domains. |
| Secrets | Windows user-scoped DPAPI vault; metadata references only | No plaintext keys in project files, logs or Git. |
| Persistence | Versioned local JSON via atomic saves; SQLite optional for indexed clip library in later stage | Simple, durable projects without a database server. |
| Source control | One Git repository for GetUp; pinned OBS submodule; third-party dependencies tracked in lockfiles | Reproducible builds; one coordinated release. |
| License | Plan as GPL-3.0-or-later project for distribution; legal/license audit before release | libobs/OBS is GPL-2.0-or-later; Qt commonly offers GPLv3/LGPLv3. Do not assume a closed-source linked binary is distributable. Verify every dependency's exact license. |
| Cloud | None by default; optional relay only if user later wants it | No unavoidable infrastructure costs; preserve local control. |
| CI | Windows native builds; deterministic tests; physical GPU/manual acceptance separate | Hosted VMs do not establish real-world graphics/capture performance. |

The current official OBS website identifies **33.0.3** as a stable release; GitHub release data identifies its short commit as `f2aa9ce` [R1]. Use **33.0.3 as the initial candidate pin**; confirm the actual tag, full commit and toolchain from Git before implementation. Current online libobs docs contain 33.1.0 material [R2]; they are a useful guide, NOT evidence that every API exists in 33.0.3. Compile against the pinned headers and inspect repo source at that commit. Do not track master automatically. Upgrade only with a documented, tested dependency change.

### 0.2 Milestone boundaries

- **M0 Engine proof:** reproducible build, initialize libobs, enumerate runtime capabilities, generate deterministic video/audio, record/inspect a real media file.
- **M1 Local studio alpha:** original GetUp UI, live preview, working scene editor, game/window/display/webcam/audio capture, mixers, profiles, recording/replay and persistence.
- **M2 Broadcast MVP:** direct individual RTMP(S) transmission and tested independent multistream (same encoded profile where compatible), Twitch/YouTube/TikTok manual onboarding, optional live verification where account permissions allow.
- **M3 Creator beta:** independently composed vertical & horizontal outputs, polished settings, filters, hotkeys, clips library, optional integrations, robust recovery, accessibility.
- **M4 Release:** comprehensive testing, performance benchmarks, installation, source/notice compliance, documentation, stable release candidate.
- **M5 Advanced:** measured optimizations, richer codec modes, chat integrations/relay/features only when justified.

First build M0 with a console probe, not a pretty disconnected frontend. In parallel as appropriate, build UI components using fixtures clearly labeled as mock; never market fixtures as actual engine data.

### 0.3 Out of scope for first release

No plugin marketplace or arbitrary OBS frontend plugins; no Electron/webview-based core UI; no cloud relay/SaaS requirement; no custom capture injection/hook implementation; no reimplementation of codecs, RTMP or muxing; no proprietary TikTok endpoints, session-cookie scraping, account permission workarounds or unofficial anti-cheat bypasses; no automatic public broadcasting on startup; no HDR, 4K/120, Enhanced Broadcasting, custom VST, virtual camera, NDI/SRT/WHIP, OBS collection import or advanced browser capture until explicitly scheduled and tested. Some belong to future roadmap, not requirements for the initial working app.

---

## 1. Repository, dependency and build specification

### 1.1 Repository layout

Create one private or public Git repository owned by the project owner (do not create/publish externally without their explicit authorization). Use standalone GetUp build with an OBS source submodule, **not** patching upstream UI or linking its private Qt frontend. Proposed structure:

```text
GetUp/
  CLAUDE.md                 # short agent directives: read PLAN.md + DESIGN.md
  AGENTS.md                 # same references; maintain one source of truth
  PLAN.md                   # this document
  DESIGN.md                 # original design system
  README.md
  LICENSE
  THIRD_PARTY_NOTICES.md
  SECURITY.md
  CHANGELOG.md
  CMakeLists.txt
  CMakePresets.json
  .gitmodules
  .gitignore
  .editorconfig
  .clang-format
  .clang-tidy
  .github/
    workflows/
      build-windows.yml
      test.yml
      release.yml
  cmake/
    GetUpOptions.cmake
    ObsRuntime.cmake
    QtRuntime.cmake
    DependencyManifest.cmake
    Packaging.cmake
  dependencies/
    lock.json
    runtime-manifest.json
    patches/                # only audited, minimal patches + rationale
  third_party/
    obs-studio/             # recursive Git submodule, pinned full commit
  src/
    app/                    # main, app lifecycle, composition root
    domain/                 # IDs, configs, validation, state, pure algorithms
    application/            # commands, controllers, orchestrators, use cases
    engine/
      api/                  # engine interface, typed results, events, DTOs
      obs/                  # all libobs headers/types behind adapter
        ObsRuntime.*
        ObsRefs.*
        ObsCapabilities.*
        ObsSourceAdapter.*
        ObsSceneAdapter.*
        ObsAudioAdapter.*
        ObsPreviewBridge.*
        ObsEncoderPool.*
        ObsOutputAdapter.*
        ObsTransitionAdapter.*
      capture/
      scene/
      audio/
      output/
      recording/
      telemetry/
    platform/
      windows/             # HWNDs, device info, DPAPI, paths, hotkeys
    integrations/
      common/              # PlatformAdapter, HTTP, OAuth, rate-limits
      twitch/
      youtube/
      tiktok/
      custom_rtmp/
    storage/               # atomic JSON, migration, vault interface, clip index
    ui/
      bridge/              # QObject controllers, QAbstractListModel projections
      qml/
        GetUp/
          Theme/
          Components/
          Screens/
          Studio/
          Settings/
          Effects/
          qmldir            # if required by QML module build
      shaders/             # compiled .qsb outputs at build time, sources in Git
      assets/              # original icons/assets or licensed assets + attribution
      translations/
  tools/
    engine_probe/          # non-production synthetic input/record/network probe
    inspect_media/         # ffprobe-based test runner
    benchmarks/
  scripts/
    bootstrap.ps1
    build.ps1
    test.ps1
    stage-runtime.ps1
    package.ps1
    run-local-ingest.ps1
    benchmark.ps1
    verify-runtime.ps1
  tests/
    unit/
    integration/
    engine/
    media/
    ui/
    fixtures/              # synthetic media only, no private keys/data
    testdata/
  docs/
    adr/
    architecture.md
    build-windows.md
    platform-setup.md
    api-mapping.md
    capabilities.md
    compatibility-matrix.md
    security-threat-model.md
    test-matrix.md
    benchmark-methodology.md
    development-status.md
    release-checklist.md
  packaging/
    windows/
  artifacts/                # ignored; build outputs
  out/                      # ignored; CMake intermediates
```

Names are planned, not mandatory for internal files if clear equivalence exists. Do not generate dozens of empty files/classes up front. Add modules when their first vertical slice uses them. Build separate library targets e.g. `getup_domain`, `getup_application`, `getup_storage`, `getup_obs`, `getup_integrations`, `getup_ui`, executable `GetUp`, probe and tests. Domain must not depend on Qt/OBS when reasonably possible. The application owns abstractions, storage/OBS/network implement ports. QML may call only validated bridge APIs, not C functions or raw pointers. No hidden global engine state beyond libobs's necessary process context.

### 1.2 Toolchain and dependency strategy

Upstream Windows build instructions at research time [R3] specify Windows 10 1909+ / 11, Visual Studio 2026 18.7+, MSVC v145, Windows SDK 10.0.26100.0+, ATL x86/x64 components, Git for Windows, CMake 4.2+; they flag a CMake 4.5.0 RC issue. Select compatible non-preview versions, initially **VS 2026 18.7+ and CMake 4.4.4** if available, and verify the selected tag's presets. Prefer the same MSVC toolset, C runtime, architecture and dependency builds used by upstream. GetUp's own CMake minimum can separately be 3.28+, but configure using the validated installed CMake. Do not override OBS's Visual Studio generator to Ninja unless a supported, tested build path is found for the pin.

Select Qt 6 **>= 6.8** (D3D11/WindowContainer capability) with exact version from matching, compatible OBS dependency package or an independently pinned compatible Qt SDK. Only one Qt runtime version per process. Choose a supported non-preview Qt release; record version and source hash in lock.json, including Qt Quick, QuickControls2, Core, Gui, Network, Test, ShaderTools, optionally Widgets, WebSockets, Sql. Avoid unnecessary Qt WebEngine. If browser sources later require CEF, use OBS browser module and matching CEF runtime, not a second WebEngine stack.

Use the OBS superbuild/presets to acquire the exact compatible dependency bundle. Do not randomly install FFmpeg, zlib or codec DLLs into the app PATH. FFmpeg is part of OBS dependencies; keep a single compatible ABI set. For independent clips/remux tooling, choose a matching licensed FFmpeg/ffprobe distribution or build tools from the pinned dependency revision; avoid competing DLLs. Start from the OBS-built import lib/headers/runtime export, then use an imported target in GetUp CMake. If the upstream CMake installs `OBS::libobs` as a supported package target, use it. If not, create an imported target with explicit import library, include/generated-header paths, runtime DLL path; expose via CMake variables and validate version. Do NOT hard-code build-cache paths in source or import whole upstream project via naive add_subdirectory. OBS internally uses target `OBS::libobs` [R4]; confirm export/install mechanism in the pinned source.

Pin all:
- OBS tag and full SHA, recursive submodule SHAs.
- OBS dependency package version, source URL/hash, CMake generator and compiler versions.
- Qt release, architecture, runtime modules, shader compiler.
- MSVC runtime, SDK, FFmpeg build/configure/license, auxiliary test tool versions (MediaMTX/ffprobe).
- Fonts/icons/license metadata. Optional third-party libs only if justified.

`dependencies/lock.json` must describe artifact URL/version/SHA-256/expected platform/license/origin and whether runtime or test-only. Initial phase generates actual values; never write fabricated SHAs.

### 1.3 Exact first build workflow (PowerShell)

Run on a genuine Windows x64 development host with required tools. If current machine is non-Windows, only write/verify source and non-GPU tests; do not falsely claim a native Windows build. Confirm user-provided repository path.

```powershell
# From GetUp repository; after git init if new
git submodule add https://github.com/obsproject/obs-studio.git third_party/obs-studio
git -C third_party/obs-studio fetch --tags
git -C third_party/obs-studio checkout 33.0.3
git submodule update --init --recursive
git -C third_party/obs-studio rev-parse HEAD
Push-Location third_party/obs-studio
cmake --list-presets
# Validate flags/preset in the pinned revision. First build stock upstream:
cmake --preset windows-x64
cmake --build --preset windows-x64
Pop-Location
```

These commands are from the official build route [R3] with project-specific pin; prove them locally. No unconditional package downloads/install scripts without inspecting vendor source/checksums. Upstream runtime is staged under its build configuration rundir; wiki example: `build_x64/rundir/RelWithDebInfo/bin/64bit`. Discover actual artifacts rather than relying on a fixed copied layout. First run stock OBS on test hardware to establish reference, not as a GetUp dependency. Build a second headless/minimal variant after stock success; inspect `ENABLE_FRONTEND`, `ENABLE_BROWSER`, scripting and module options for tag. Disable frontend/browser/scripting where supported and safe; do not omit required helper modules. Retain necessary third-party files and debug symbols.

Then implement `scripts/bootstrap.ps1` (idempotent tool/version checks then pin verification), `stage-runtime.ps1` (collect only known artifacts plus transitive dependencies), and GetUp CMake presets:
- `windows-x64-debug`: debug development, matching debug/release CRT boundary audited.
- `windows-x64-release`: RelWithDebInfo for development benchmarks; shipping Release or RelWithDebInfo with external symbols.
- `windows-x64-ci`: deterministic CI, build and tests.
- `windows-x64-sanitized`: ASan where supported and compatible; domain/mock tests may be separate from upstream binaries.
- `cmake --preset <preset>`, `cmake --build --preset <build-preset>`, `ctest --preset <test-preset> --output-on-failure`.
- Keep all machine-local overrides in ignored CMakeUserPresets.json/environment; no developer paths in Git.

Commit useful commands in README and docs/build-windows.md after validation. A clean Windows machine without OBS installed must run the staged GetUp runtime.

### 1.4 Module manifest and ABI boundaries

Use only approved, pinned and shipped modules. Prefer explicit `obs_open_module` + `obs_init_module` for allowlisted modules after video/audio initialization; use automatic load only within isolated app-private path + restricted allowlist verified at startup. Never load modules from user's installed OBS or arbitrary plugin folders. `obs_post_load_modules` must execute after all chosen modules load [R2].

Required candidate module families (actual IDs, DLL names, transitive files and availability must be enumerated at Phase 1):
| Family | Responsibility | Initial status |
|---|---|---|
| libobs + libobs-d3d11, Windows graphics support | engine, D3D11, Windows runtime where needed | mandatory |
| win-capture / libobs-winrt dependencies | game/window/display capture and WGC/DXGI options | mandatory for capture |
| win-wasapi | mic, desktop output, per-process audio | mandatory |
| win-dshow | webcam, video capture devices/cards | mandatory |
| image-source | static images, slide sources if provided | mandatory for image source |
| obs-ffmpeg | media inputs, FFmpeg/AAC encoders, file muxer, replay buffer | mandatory |
| obs-outputs | RTMP(S) output | mandatory |
| rtmp-services | service definitions/custom service | mandatory |
| obs-x264 | CPU H.264 fallback | mandatory |
| upstream NVENC, QSV, AMF modules | hardware encoder providers; names/capability depend on pin | load when available |
| obs-filters, obs-transitions | common effects and transitions | M1/M3 |
| text source (Windows GDI+ etc.) | text overlay | M1 |
| obs-browser + matching CEF | browser overlays/alerts | deferred, load on demand only after audit |
| other plugins | DeckLink, AJA, NDI, virtualcam, VST, scripting, web socket/frontend plugins | not staged unless later justified |

Packaging MUST include the module's corresponding data directories, effects/shaders, locales, service definitions, media mux helper executables, WinRT runtime and official capture helpers for applicable 32-/64-bit target games, not only top-level .dlls. OBS x64 may need upstream 32-bit capture helper components; don't confuse that with shipping a 32-bit GetUp executable. Obtain paths and helper names from pinned OBS build install manifests (e.g. cmake/windows/helpers.cmake and win-capture packaging) [R5]. Use first-party upstream capture functionality unchanged, not a homegrown injection or anti-cheat workaround. Use secure DLL search paths for own app directory and system APIs. Do not overwrite stock OBS install, its scene collections, plugins or virtual camera registration.

Probe registration: iterate `obs_enum_input_types`, `obs_enum_filter_types`, `obs_enum_transition_types`, `obs_enum_encoder_types`, `obs_enum_output_types` and protocol/service capabilities [R2]. Log IDs and nonsecret capabilities to docs/capabilities.md or a generated report. Modules can load yet fail a driver-dependent source/encoder; add real create/start tests. Use OBS properties/default values rather than hardcoded guessed names. Maintain a compatibility mapping in `docs/api-mapping.md`, populated from exact pinned code. If required ID is absent, fail with clear diagnosis; optional features remain disabled, not silently replaced.

---

## 2. Runtime architecture and object lifecycle

### 2.1 Pipeline and control/data separation

```mermaid
flowchart LR
  GUI["Qt Quick UI / accessible models"] --> APP["Application commands and state"]
  APP --> E["Libobs adapter / scene controller"]
  CAP["Game/display/window/camera/media"] --> IN["OBS sources"]
  AUDIO["Mic / desktop / per-app audio"] --> MIX["OBS audio mixer / selected tracks"]
  IN --> SC["OBS scene / canvas compositor"]
  E --> IN
  E --> SC
  E --> MIX
  SC --> PRE["Native preview only"]
  SC --> VP["Video encoder pool"]
  MIX --> AP["Audio encoder pool"]
  VP --> O1["Twitch output"]
  VP --> O2["YouTube output"]
  VP --> O3["TikTok or custom output"]
  VP --> REC["File muxer / replay"]
  AP --> O1
  AP --> O2
  AP --> O3
  AP --> REC
  O1 --> ST["Independent state & stats"]
  O2 --> ST
  O3 --> ST
  REC --> ST
  ST --> APP
  APP --> INT["Platform API clients / settings"]
  INT --> VAULT["Credential vault"]
```

Plane separation: media plane (OBS threads/capture/compositor/mix/encode/output) never depends on QML frame rendering, synchronous REST, disk DB updates or animation. Control plane issues validated commands, owns desired configuration and subscribes to observed state. API clients handle authorization/control/metadata separately; transport uses OBS outputs. UI renders DTOs and state snapshots. Backend events are the single truth for stream/record status. A preview failure must not kill a healthy broadcast; a platform adapter/API failure should not break local capture/record.

### 2.2 Class contracts (names and conceptual C++ shapes, not invented libobs API)

- `IEngine`: initialize/shutdown, capabilities, apply idle video config, create/update/remove source/scene, select preview/program, set transforms, configure audio route, attach preview, acquire encoder, create/start/stop output, read stats, typed event sink.
- `ObsRuntime`: lifecycle, module paths/registration, GPU/audio initialization, engine version, dependency diagnostics, contextual logging.
- `ObsRefs`: move-only RAII wrappers with correct deleter for source, scene, sceneitem owned refs, encoder, output, service, data, properties, display, canvas, fader, volmeter. Explicit `adoptRef` vs `addRef`; borrowed pointers never released without ownership; disconnect callbacks before destruction.
- `CaptureCatalog`: capability, source kind → upstream type ID mapping, property adapter, device list, fallback guidance. No secrets.
- `SceneRepository/SceneController`: stable IDs, scene graph transforms, ordering, visibility, source ownership, transition logic.
- `AudioRouter`: track bitmask policy, volume/mute, monitoring, filters, timestamp/sync, device changes.
- `PreviewBridge`: native HWND/OBS display lifetime, aspect fitting, resize/exposure, pointer coordinate mapping. UI presentation independent from program output.
- `EncoderPool`: immutable encode key → resource, lease owner count, capability validation, reference lifecycle, typed failure and stats.
- `OutputCoordinator`: per-destination / recorder / replay sessions, admission/preflight, start-all, stop-one/all, independent backoff, command generations, finalization; no UI assumptions.
- `PlatformClient`: optional control plane adapter (identity, session/auth, ingest/key lookup, metadata/start/stop if supported, online verification); manual key works without this.
- `CredentialVault`: store/read/delete encrypted secrets by opaque ref; never return secrets in UI data snapshots.
- `TelemetryCollector`: monotonic counters and deltas, sampling, health classifications, diagnostics and export.
- `ProjectStore`: versioned, validated metadata, OBS source settings migration, atomic saves/recovery.
- `ClipService`: finalized clip catalog, thumbnails/metadata, remux/export, nonblocking jobs.
- `AppController`: orchestration and explicit state queries; `QAbstractListModel` presentation models with coalesced application events.

Domain DTOs use UUID strings, strongly typed enums and explicit units (Hz, ms, ns, logical px, kbps, Mbps, bytes). Do not expose raw OBS objects to QML or serializable data. `Result<T,Error>` or equivalent type, structured error code + sanitized message + recoverability + context, distinguish permission, config, device, graphics, encoder, network, auth, disk, unsupported.

### 2.3 Initialization sequence (actual libobs API families [R2])

1. Process startup before UI engine: resolve installation root independent of working directory; configure secure DLL/module path and data path as required by pin (core effects/graphics module must resolve before video initialization); create local config/log directories, configure redacted OBS log sink and crash marker. Never use OBS application's default profiles.
2. Call `obs_startup(locale,moduleConfigDir,profilerStore)`; handle false.
3. Fill `obs_video_info`: graphics_module `libobs-d3d11`, 1920×1080 base and output, 60/1 fps, NV12 (8-bit SDR), Rec.709 limited/partial range, GPU conversion, suitable scale type, default/preferred video adapter. Validate every chosen enum/field with pinned header. Initial supported alternative 1280×720, 30/60. Avoid changing GPU while active.
4. `obs_reset_video(&ovi)` and inspect return: success vs unsupported/active/missing module/invalid config/fail. If hardware unavailable, explain and offer lower or supported preset; do not claim software streaming works without validated graphics backend.
5. Configure `obs_audio_info`: 48,000 Hz stereo; call `obs_reset_audio` and verify. OBS frontend docs warn audio reset may require full shutdown/reinitialization; lock sample rate/speaker layout during output and restart safely if necessary. Video reset only when outputs inactive.
6. Load allowlisted plugin DLLs with corresponding data directories; call post-load; build runtime capability report.
7. Create a deterministic scene + color/test pattern + test audio source in probe. Register sources and assign program scene via `obs_set_output_source(0, obs_scene_get_source(scene))` or verified main-canvas API. Keep audio routing explicit. Capture begins only with user-approved sources.
8. Load validated project or create safe empty default. Initialize preview window only when native handle exists, create draw callback. Register signal subscriptions and hotkeys. Do not go live automatically.
9. Start command processing and health monitoring. UI indicates EngineReady only after verified modules and configuration.

Use OBS helpers for references and source settings where suitable. `obs_save_sources`, `obs_load_sources`, `obs_save_source`, `obs_load_source` exist; they alone do not persist all output/service settings, and global/private source behavior must be understood. Plan stores project metadata + explicit engine/settings payload with secret stripping; do not blindly save all obs_data or plugin objects.

### 2.4 Threading and shutdown correctness

Single process, one libobs context initially. Define single serialized engine/control command owner (initially Qt main/control thread if upstream frontend/module requirements demand it). Only use engine worker context when pinned API/thread affinity verified. libobs owns actual render/audio/encoding/network workers. OBS signal/draw/audio callbacks can run off UI thread; copy bounded data/IDs, queue notifications, never invoke QML directly, block on disk/network, allocate unbounded buffers or reenter conflicting lifecycle calls. Use Qt queued connections, weak refs, lifecycle tokens/generation counters; deliver snapshots on UI thread. Keep blocking file/export/HTTP work in cancellable workers. Use locks only around necessary state; document ownership and lock ordering; no engine mutex held across callbacks or waits. Ensure native displays are created/destroyed/resized on permitted threads and render resources accessed in OBS graphics context. No manual Qt scenegraph GPU access across thread boundaries.

Graceful shutdown: ask about active outputs; stop/reject new commands; signal all outputs to stop and wait for stop/finalize (bounded, UI still responsive); force-stop only on confirmed timeout/explicit force with loss warning; unregister hotkeys; detach callbacks and await in-flight references; stop preview/remove draw callback/destroy display; release outputs/services/encoder leases then mixers/scene/source references, settings and other handles; flush metadata and call `obs_shutdown` last. On device-lost or engine failure, isolate where possible; if complete restart required, no surprise auto-rebroadcast. Do not unload arbitrary module while resources are in use.

---

## 3. Real media features: capture, scene graph and preview

### 3.1 Capture catalog (implement actual sources, not screenshots)

OBS sources expose `obs_source_create`, `obs_source_update`, `obs_source_get_settings`, `obs_source_properties` and type/default/property APIs; use `obs_properties_t` types, list choices, visibility, modified callbacks and validation [R6]. Adapt to original GetUp controls rather than clone upstream property dialog. Query available types and use exact registered IDs on pinned version. Candidate IDs below are starting mappings, verify in source/runtime; source versions may differ.

| Source type | Module / candidate ID | Required UI/options | Validation and fallback |
|---|---|---|---|
| Game capture | win-capture / game_capture | specific window/process, fullscreen or supported foreground hotkey, cursor/overlays/capture limit when exposed | Real moving game, alt-tab, fullscreen/borderless, supported anti-cheat compatibility via upstream only; offer WGC/window/display if incompatible; never capture without consent. |
| Display capture | win-capture / monitor_capture | choose monitor by stable descriptor, cursor, capture method exposed by plugin, SDR handling | Multi-monitor incl negative coordinates/DPI, screen changes, DXGI vs WGC capability, minimize and permissions. |
| Window capture | win-capture / window_capture | window/process list, title/class/exe identity, matching priority, WGC/legacy if supported | Resize, close/reopen, occlusion, exclusive fullscreen limits; no protected-content workaround. |
| Webcam / capture card | win-dshow / dshow_input | device, supported resolution/framerate/color format, audio device, buffering/availability | 1080p30 first, 60 only if reported; disconnect/reconnect, exclusive access, latency, capture cards, privacy toggles. |
| Microphone | win-wasapi / wasapi_input_capture | input device, default vs explicit, mute/gain | Hotplug, default-device changes, silence/clipping, permission. |
| Desktop/system audio | win-wasapi / wasapi_output_capture | output device/loopback, default vs explicit | Verify not capturing same signal twice; device changes, headphone use; warn of monitor feedback. |
| Per-application audio | win-wasapi / wasapi_process_output_capture | process/window selector, match rules, availability | Win 10 2004+/Win11 per OBS guide, verify same process not also included via global loopback [R7]. |
| Images | image-source / image_source | path, fit, alpha, optional supported slide source later | PNG alpha, JPEG, invalid/missing path; no upload needed. |
| Color/background | registered color input | color, dimensions | deterministic color bars for tests. |
| Text | upstream Windows text plugin | user-entered text, font/color, bounds, transparent background | original fonts/licensed fallback, multilingual text. |
| Media file | obs-ffmpeg / ffmpeg_source | local file, loop, restart on activate, audio, hardware decode where supported | local test MP4, video/audio sync, end/restart, corrupt path, unsupported codecs. |
| Browser overlay | obs-browser + CEF (optional) | explicit URL or local overlay, viewport, FPS, visibility rules | deferred: isolated CEF runtime, opt-in network, no API login through embedded browser, no unrestricted scripts, not loaded when not used. |
| Scene as source / groups | libobs scene | reusable nested layout | prevent cycles; source refs/ownership and recursive render cost. |

Use official upstream capture as supplied [R5,R7,R8]. No game hook modification, bypass of DRM/protected content/anti-cheat, capture of credentials or elevation by default. Explain why a source is unavailable. Window/display capture can reveal GetUp or unrelated windows: show capture target, warning/preview, deliberate selection; no hidden capture. For GPU mismatch on hybrid laptop, advise correct Windows GPU assignment and supported methods instead of disabling protection. Support settings according to actual module property types; unavailable API/choice = feature unavailable, not UI pretending.

### 3.2 Scene collections and composition

Models:
- `SceneCollection` with ID, name, ordered scenes, source catalog, optional main/vertical canvas configuration and schema version.
- `SourceDef`: immutable project UUID; type ID/version/settings, display name, audio routing and enabled filters. Device settings by stable property value, not translated label. Shared source object may appear in >1 scene; distinguish duplicate item (same source) vs duplicate source (new device instance if supported).
- `Scene`: UUID, source items, name, optional counterpart for vertical. Program vs preview selection separate.
- `SceneItem`: unique UUID, source UUID, z-order, position (canvas coords), scale, rotation, crop (L/T/R/B), origin alignment, bounds mode/size, visible, locked, selected. Use parent group transform as appropriate.
- `TransitionSpec`: cut initially, fade next, duration and future transition plugin. Prevent another transition from invalidating source refs mid-animation.

Use `obs_scene_create`, `obs_scene_add`, source refs, sceneitem transform/visible/locked/order APIs and relevant signals [R6]. Do not create a brand-new capture instance simply for each item; share when intended. Start with a single selected program scene on the main canvas. Add Studio Mode (preview edits and explicit transition to program) after fundamental scene operations are correct. Test non-live edits and active live changes: move/crop/visibility may update scene atomically; video reconfiguration, destructive deletion of active resources, output profile changes need explicit safe behavior. Provide Undo/Redo command history for scene edits (bounded, no secrets), and keyboard alternatives.

Transform UI details:
- Letterbox/pillarbox mapping from canvas coordinates into viewport; device pixel ratio and logical units separately.
- Mouse selection hit testing in z-order with transformed quad/crop, resize handles, constrain aspect, crop modifier, rotate, snap guides to canvas/other items, arrow-key nudge.
- Context actions: fit/fill/stretch to canvas, center, reset position, order, duplicate, lock, hide, rename/delete with confirmation where appropriate.
- Bounds/cropping computed in media canvas pixels, not QML pixels.
- Overlay selection boxes/guides are **editor-only**, never rendered into the outgoing scene. Validate by recording while editing and comparing the saved file.

### 3.3 Preview (high-risk integration spike, do this early)

**Phase 1/2 baseline:** use libobs's native display route [R2]. Create a real QWindow child HWND, embedded via Qt Quick `WindowContainer` (Qt 6.8+) or a validated native child-window alternative. After HWND is valid, prepare `gs_init_data` using handle, framebuffer size and appropriate formats. Create `obs_display_create`, add draw callback; use `obs_render_main_texture()` to render program (or selected source/canvas via verified graphics-thread API and balanced source showing refs). Set projection/viewport/letterboxing correctly. `obs_display_resize` on actual physical size change, not every mouse event; `obs_display_set_enabled(false)` when hidden/minimized; remove callback before destroy. Recreate when window handle/device changes; do not stop output.

Qt native child windows can paint above the Qt Quick scene and cannot arbitrarily be overlaid by normal QML items [R9]. **Do not promise glass over the video or QML editor handles over the embedded native surface in baseline**. Use non-overlapping adjacent toolbar and controls; draw editor-only overlay in OBS preview callback or a validated separate overlay child window. Keep interaction hit-testing in bridge. Accept simple opaque preview for M0/M1 rather than CPU readback.

**Advanced path after benchmark gate:** evaluate texture sharing via D3D11 shared GPU resources or supported libobs graphics APIs and Qt RHI interop. Confirm adapter identity, permitted graphics threads, texture formats, lifetime, keyed mutex/fence synchronization, device loss, color matching and cost. Render preview as a QQuickItem/native texture only if proven stable. No per-frame CPU screenshot/readback, no QImage conversion on render thread. If zero-copy not viable, keep native preview baseline and employ glass on functional surfaces around it. Pin a tested interop design with ADR; no reliance on Qt private API without maintenance/ABI review.

---

## 4. Audio architecture and filters

- Initialize OBS stereo 48 kHz before sources. Mixer model includes logical input ID, device name, availability, muted, volume dB, peak/RMS if available, clipping, monitoring state, assigned track mask, sync offset ms, filter chain.
- Use `obs_fader_t`/`obs_volmeter_t` APIs (`obs_fader_attach_source`, `obs_volmeter_add_callback`, etc.) after verifying pinned header [R10]; UI samples coalesced at ~20–30 Hz max; audio processing continues at native clock. Attach/detach callbacks with resource lifecycle. Do not poll audio samples through UI.
- Set gain/mute/volume using OBS source APIs. Set `obs_source_set_audio_mixers(source, bitmask)` for track assignments and correctly map bit 0 to mixer track 1. Source monitoring API may have changed in OBS 33: consult pinned header and use current functions (avoid deprecated if new API available). Respect explicit monitoring device; prevent self-capture/loop feedback. Sync offset uses correct units (OBS APIs often ns); UI displays ms. Use mute to disable mixing, do not automatically disable capture unless explicit.
- First-party filter plugins: gain, noise suppression (e.g. RNNoise if built), noise gate, compressor, limiter, expander, basic EQ if available. Enumerate registered filters, use properties/defaults, show availability, validate the filter processing cost. Start with defaults/minimal filtering; no always-on filters that alter sound silently. Permit filter chain order/enable/delete. Basic video filters: crop/pad, chroma key, color correction, scaling/sharpening if supported; high-cost effects opt-in.
- Default **track 1** full live mix. **Track 2** mic-only, **3** game/system, **4** voice/Discord, **5** music or selected audio, **6** optional duplicate clean mix/VOD track (subject to supported endpoint). Set source masks explicitly; live sends chosen track, recording can mux multiple concurrently (up to supported OBS limit, guide describes six tracks [R11]). Don't equate mixer indexes with output stream slot indexes.
- Anti-duplication: if capture source includes its per-app audio and separate loopback also includes it, warn and allow exclusion/muting; test a tone played in one process. Don't name a device available based on a persisted ID alone. Use reconnect/missing-source state.
- Per-destination volume/routing: each shared AAC encoder is bound to one mix index/layout/sample rate/bitrate. If live mixes differ, share video independently but instantiate distinct audio encoders. Twitch optional VOD track only when tested per service; not part of generic RTMP guarantee. Music rights and platform compliance remain user's responsibility.
- Test lip-sync/clap marker, real stereo tone, deliberate sync offset, device unplug, drift over long duration, clipping, audio monitoring, duplicate prevention, recording separate tracks and simultaneous streaming.

---

## 5. Encoding and output admission

### 5.1 Encoding capabilities, presets and selection

OBS has software x264 and GPU-assisted NVENC, AMF, Intel Quick Sync depending on hardware, drivers and upstream modules [R12]. Use `obs_enum_encoder_types`, codec/type/capability/default/property APIs; map display labels to actual encoder IDs only after enumeration. Candidate names vary (NVENC texture-based variant across OBS versions, AMF texture variant, QSV, x264, FFmpeg AAC); no hardcoded names from deprecated examples in production. Detect actual adapter/driver and validate by attempting safe local test encode; registration is not equivalent to availability or concurrent capacity.

Default decision: encoder on the same GPU as captures/composition when supported; hardware H.264 first, software x264 fallback only with user-visible CPU warning or explicit selection. Do not silently switch to x264 during active stream. Encoders are created with `obs_video_encoder_create` / `obs_audio_encoder_create`, settings are type-specific `obs_data_t`, then bind video with `obs_encoder_set_video(encoder, video_t*)`, audio with `obs_encoder_set_audio(encoder, obs_get_audio())` and chosen mixer index at audio construction [R13]. Call OBS properties/default functions; validate allowed preset strings/boolean flags for encoder ID. No "one preset key works for all GPU vendors." Use `obs_service_apply_encoder_settings` on a copy where service-specific limits are available, then solve common compatibility before acquisition; never mutate a shared active encoder while starting another service. `obs_encoder_set_scaled_size` is resizing, not aspect-aware recomposition.

Starter profiles (initial conservative, not universal platform limits):
| Profile | Video | Frame rate | Target video bitrate | Audio | Use |
|---|---|---:|---:|---|---|
| Common horizontal competitive | H.264 1920×1080 SDR Rec.709 | 60 | 6000 kbps CBR | AAC LC 48k stereo 160 kbps | Twitch recommended starting point; YouTube 1080p60 H.264 currently lists 6 Mbps minimum / 17 recommended, so this is compatible low end, not ideal quality. |
| Common low bandwidth | H.264 1280×720 SDR | 60 | 4500 kbps CBR | AAC 128–160 kbps | Twitch guide reference; verify each selected platform. |
| Common economy | H.264 1280×720 SDR | 30 | 3000 kbps CBR | AAC 128 kbps | constrained PC/network, validate receiver. |
| YouTube standalone quality | H.264 1920×1080 | 60 | policy/config driven; current guide recommends 17 Mbps | AAC 160–192 kbps | independently encoded only with upload/encoder capacity and policy considerations. |
| Vertical | H.264 1080×1920 or 720×1280 | 30 initially; 60 opt-in if approved/verified | initial 3000–6000 kbps proposal | AAC 128–160 kbps | TikTok or vertical YouTube when account accepts these settings; not a guaranteed TikTok published limit. |
| Recording quality | H.264 hardware or x264; HEVC/AV1 optional | canvas/validated | quality-based CQP/CRF, initial 18–23 range | AAC configured tracks | separate encoder; larger local files. |

Default stream GOP keyframe target 2 s, CBR, H.264 Main/High supported by target, conservative B-frames (e.g. 2 if encoder/service supports), SDR 8-bit/NV12, square pixels. Tune actual settings by platform, codec and verified hardware. YouTube current bitrate table differs from older advice; refresh online guide before changing presets [R14,R15]. Do not treat 6000 or any other value as universal hard limit. HDR, AV1, HEVC, Enhanced RTMP and platform-specific enhanced features later only when encoder, output, container and ingest all support them. Compare NVENC/AMF/QSV with same output quality first; user chooses quality/performance preset. Query actual GPU concurrent sessions and resource limits; cannot promise number of encoders based on GPU brand alone [R12].

### 5.2 Shared encode pool (core optimization)

Use a pool of shared **actual encoder objects**, not multiple independent encoders with identical names. Candidate `VideoEncodeKey`: canvas identity, media output identity, width/height, effective FPS/timebase, pixel format/color space/range, codec, device/adapter, encoder implementation ID, full normalized settings (rate control, bitrate/quality, GOP, profile, B-frames, preset, multipass, lookahead, etc.). `AudioEncodeKey`: output/mixer identity, track, codec, bitrate, sample rate, layout and normalized settings. Include any other setting that changes encoded packet compatibility. Each requested output either leases matching immutable key or creates new allowed encoder; exact equality only. Do not pool because platform says H.264 alone.

Upstream libobs internally supports multiple encoder packet callbacks [R16]; test using actual `obs_output_set_video_encoder` and indexed `obs_output_set_audio_encoder`, same strong ref across two RTMP outputs and optionally a compatible muxer. Per-output service/connection is distinct. Start late join on keyframe and verify receiver timeline; do not introduce a custom packet distributor until measured need. Keep idle encoder lease alive until all attached output sessions have fully stopped and refs cleared. If stopping one output causes another to stop or resetting active encoder violates ownership, fix the pool before release. Do not change bitrate while shared unless ALL dependent outputs agree and implementation proves safe. Disable per-output dynamic bitrate/pausing that could affect others on shared encoder; for independently controlled outputs use distinct encoder sessions where necessary. Recording pause with shared encoder must be explicitly tested or unavailable.

**Encoding vs uplink:** one encoding still sends packets separately to every direct endpoint. Estimate sum = sum(video kbps + sent audio kbps per destination) / 1000, plus protocol/retransmission headroom; local recording does not consume WAN upload. Example 3 x (6.000 + .160) = 18.48 Mbps payload; target 24.6 Mbps sustained if allocating <=75% measured usable upload. Use a conservative default 25–35% headroom; warn or block only when preflight clearly fails and offer quality reduction. No hidden saturated public speed test; test with explicit action and selected safe endpoint. Explain that two formats mean two encoders and additional composition cost. Upload and GPU capacity are separate constraints.

### 5.3 Admission/preflight (before starting ANY output)

Validate configuration/endpoint scheme, service capability, credentials present (not necessarily valid until handshake), source readiness, permissions, disk space/path writeability for local outputs, available encoder/format/track support, output/adapter compatibility and estimated bandwidth. Compute planned groups and shared/extra encode count; show summary with exact destinations and quality, warnings and explicit consent. Start All snapshots an immutable plan. If some destination fails preflight or runtime, start others only if user selected partial mode/explicitly confirms; in strict mode do not start any until all preflight pass. Runtime failures always isolated. Never allow an invalid or unknown account to change the destination silently. No automatic public start due to reconnect of unrelated API, crash restore, app launch or device hotplug.

## 6. Broadcast transport — Twitch, YouTube, TikTok and custom RTMP(S)

### 6.1 Do not confuse media transport with platform APIs

GetUp sends encoded audiovisual data directly to platform ingest infrastructure using RTMP(S). A user-provided ingest URL and valid stream key are enough for the basic transport when the account is eligible. No paid API, OBS companion app, Restream subscription, cloud server, developer app or OAuth is required for this manual-key path. The platform may still require account verification, live permission, dashboard setup and a separate publication action; keys can expire. Internet, optional infrastructure, hardware and possible public distribution costs are separate. API access/quotas/partner review may apply to **optional** login, metadata, chat, status or scheduling. Do not promise free unlimited API use or guaranteed TikTok partner access.

Use a common transport interface. Every destination has distinct `DestinationConfig`, credential reference, service instance, RTMP output, encoder leases, retry policy, observed state and stats. Create a custom service for the validated server/key using the pinned OBS service registration (OBS source uses `rtmp_custom`, `server`, `key`, optional auth fields [R17]); do not copy OBS's frontend auth credentials or hardcode their OAuth client IDs. `rtmp_common` service presets may be used when supported and appropriate, but GetUp owns UI and validated stored data. Do not persist service settings with keys. Select registered output via service preferred output/protocol or validated `rtmp_output` (candidate); confirm with type/protocol enumeration and exact pinned source. `rtmps://` preferred whenever platform provides TLS; use normal certificate validation; don't strip validation to fix bugs. No automatic downgrade from TLS to plaintext.

Implementation sequence (pseudocode; project functions illustrative, C calls correspond to libobs families; use pinned signature and RAII):
```cpp
// Control owner; validated plan has a distinct destination ID + generation.
auto v = encoderPool.acquireVideo(profile.videoKey);
auto a = encoderPool.acquireAudio(profile.audioKey);
auto serviceSettings = makeSecureObsSettings(server, streamKey); // ephemeral only
auto service = createRegisteredCustomService(serviceSettings);
auto output = createRegisteredOutput(preferredProtocol, uniqueName, outputSettings);
// If any step fails: unwind current destination only and release leases.
obs_output_set_video_encoder(output.get(), v.get());
obs_output_set_audio_encoder(output.get(), a.get(), 0);
obs_output_set_service(output.get(), service.get());
attachOutputSignals(output, destinationId, generation);
obs_output_set_reconnect_settings(output.get(), retryCount, firstWaitSeconds);
if (!obs_output_start(output.get())) {
    // This is a synchronous initiation failure, not proof about the remote platform.
    reportSanitizedStartFailure(output);
}
// Keep output, service and encoder leases until the matching terminal stop event.
```

The actual libobs output APIs and signal/event contract are documented in [R18]. Use a fresh signal connection with per-session identity; copy event payload before returning callback. Set output options only while safe/inactive. An output starts asynchronously from the user's perspective. Success of an initiation call does not mean viewers are seeing the stream. Distinguish transport status vs remote publication status.

### 6.2 State machine and independent recovery

```text
NotConfigured -> Ready -> Checking -> Starting -> Sending
                                           |       |  \
                                           v       v   v
                                         Failed  Reconnecting -> Sending
                                                    |
                                                    v
                                                  Failed
Sending/Reconnecting/Starting -> Stopping -> Stopped -> Ready
```

- `NotConfigured`: missing/invalid local config. `Ready`: inputs appear valid; not an account verification.
- `Checking`: local preflight and optional async platform check. `Starting`: waiting for output event.
- `Sending`: OBS output start/active and data moving; remote publication may be Unknown/Preview/Testing/Live depending on adapter.
- `Reconnecting`: explicit OBS reconnect event or proven transient disconnect. Display next retry/last cause where known.
- `Failed`: terminal/auth/config/unsupported or retries exhausted. Show sanitized actionable reason, Retry or Edit settings.
- `Stopping`: user requested stop, no new retry; final state on stop signal / verified inactivity. `Stopped`: finalized session stats.
- Auxiliary separate enum `RemoteState {Unknown, Preview, Testing, Live, Ended, Unavailable}`. Never derive remote Live solely from bytes sent. Manual key mode can say "Sending — confirm live in dashboard". Track per-destination session ID/elapsed monotonic time, not only global timer.

Signals: `starting`, `start`, `stopping`, `stop` (code), `reconnect`, `reconnect_success` (check pinned definitions), plus active/capture flags. Query `obs_output_get_last_error` immediately on relevant failure and sanitize. Configure OBS auto-reconnect once (e.g. 5 retries starting at 2 s, configurable); its retry delay expands [R18]. Do not layer a second simultaneous scheduler if OBS already retries. If need finer policy, use verified reconnect callback or disable OBS retry and implement one owner. Distinguish transient network/DNS/timeout from invalid key/account/auth/rejected codec; terminal errors should not loop. Stop cancels retries and generation ignores late callbacks. Restart after user action creates new session. Do not call blocking HTTP in callbacks; no synchronous cloud calls while encoding lock held.

Network backpressure: each RTMP connection must tolerate failure without blocking peer outputs or local recording. Test slow/paused receiver, disconnect, one invalid key, stop/start late join, cancellation while connecting, restart one destination while others run, encoder failure affecting only dependent groups. Bound buffering; default no preserve-delay backlog that grows indefinitely. If upstream internal queues cannot guarantee independence, document evidence, adjust output configuration or implement smallest compatible output isolation change after ADR; do not add per-destination re-encode as hidden workaround.

Collect per-output byte count, sent/dropped frames, congestion/connect time/error, and monotonic uptime through OBS stats API where supported. Rate = delta bytes × 8 / elapsed seconds; handle counter reset/amortization. Do not infer viewer count from network connection. Distinguish network drops from global renderer/encoder lag. Export redacted session diagnostics.

### 6.3 Twitch (MVP: manual key, no API)

Official Twitch ingest documentation [R14] supports RTMP stream keys and ingest selection. Use:
- User obtains stream key in Creator Dashboard, stores it via vault, chooses service.
- Optionally fetch public `GET https://ingest.twitch.tv/ingests` (no auth) for server choices; response offers ordinary and secure URL templates. Prefer secure template; parse placeholder into server/key correctly, never accidentally duplicate the key or expose it in text. Keep a manually configured fallback if lookup fails. Do not guess fastest region; user selects/retests. Link dashboard and Twitch Inspector.
- Start one independent output with validated settings. Twitch supports a bandwidth-test URL option (`bandwidthtest=true` per official guide); expose a separate, clearly labeled non-public Twitch test option only after verifying URL construction with pinned service. Never claim a test is private merely because it is labeled "test" in GetUp. Test with local receiver first.
- H.264, CBR, 2-second keyframe interval; Twitch 1080p60 guide 6000 kbps, 720p60 4500 kbps, 720p30 3000. Validate actual account/service capabilities and audio profile; choose compatible shared preset [R14].
- Stop sends no more packets; user can consult dashboard/Inspector. API remote status is optional.

**Simulcast compliance** [R19]: avoid degrading the Twitch experience relative to other concurrent services, do not direct Twitch viewers to a competing live stream, and do not display merged cross-platform chat/activity in the Twitch broadcast if that conflicts with guidelines. Personal monitoring of chats is allowed under current FAQ; GetUp's chat dock is private by default. Check current terms and any account-specific exclusivity before enabling multistream. Prefer matching quality for shared horizontal streams; do not automatically give Twitch a reduced profile while optimizing other outputs. User must decide on exceptions after reviewing obligations.

**Optional OAuth/control plane (M3/M5, not required for media):**
1. Owner registers a new GetUp application in Twitch Developer Console, public client. Never borrow OBS credentials.
2. Use official OAuth 2.0 PKCE-enhanced authorization-code flow for native desktop [R20]; system default browser, random state, S256 code challenge, short-lived loopback callback that matches registered redirect URI. Alternative official device-code flow only if suitable, with backoff/expiry/retry. No confidential secret embedded in client. Handle cancel, invalid state, expiry, denied scopes, occupied port.
3. Request minimum scope for each feature. Manual-key users need no OAuth. For automatic key retrieval, scope `channel:read:stream_key`; `GET /helix/streams/key?broadcaster_id=...` authorized as same broadcaster. Twitch may deny keys or report steps still required. For editing title/category use `PATCH /helix/channels?broadcaster_id=...` with documented `channel:manage:broadcast` (or permitted alternative), never request write if only reading. Get identity via official user lookup; check token subject and channel before operations.
4. Validate token on app start and hourly as Twitch requires; refresh with official rules, persist rotated tokens securely, prevent concurrent double-refresh, revoke/disconnect if user requests, clear cache on invalid/revoked session [R20].
5. Optional remote status via authenticated/public Helix as documented and EventSub online/offline if needed. Respect rate limit headers and 429/Retry-After; don't poll every UI frame. Auth loss should not abruptly stop good manual RTMP output unless provider requires it. Indicate metadata status separate.
6. Chat later: use official EventSub WebSocket + required user scopes/subscriptions or documented chat API, keepalive, reconnect/resubscribe as documented, dedupe message IDs. No private aggregation on outgoing overlay by default [R21].

### 6.4 YouTube Live (MVP: manual key)

Official YouTube encoder guide [R15,R22]:
- User must have Live enabled and satisfy account restrictions. Direct them to YouTube Studio > Go Live/Live Control Room. First-time enablement and restrictions are platform controlled; do not assume mobile subscriber requirements apply to desktop encoder.
- Create or select scheduled broadcast/custom reusable key; choose RTMPS URL when provided. Paste URL and key separately; no Google OAuth necessary for this transport.
- Use safe initial horizontal profile. For manual 1080p60 H.264: current official table lists **6 Mbps minimum, 17 Mbps recommended**; older guides may say 12 Mbps and may refer to AV1/H.265. Shared 6 Mbps is a lower-quality compromise; warn and provide standalone higher-quality options only within measured capacity and current simulcast rules. Do not assume YouTube ingest accepts every OBS codec/format automatically; inspect official supported protocols/settings.
- Test with an expressly chosen private/unlisted broadcast (unlisted is link-accessible, not private), confirm target channel, preview/audio quality, explicit publishing choice. The output may be sending to Live Control Room but broadcast still not publicly live until platform settings/action permit it. Respect auto-start/auto-stop toggles. Do not call Go Live or end an unrelated event automatically.
- Stop encoder only when requested; distinguish stopping packets vs ending event, show dashboard link for manual workflow.

**Optional YouTube OAuth/API integration (M3/M5):**
1. Owner creates Google Cloud project, enables YouTube Data API v3, configures OAuth consent screen and Desktop app client. Testing users, external publishing, OAuth verification, scope review and quota/audit may apply; do not invent approvals or bundle a confidential backend secret.
2. Native OAuth Authorization Code + PKCE with external browser and loopback IP redirect following current Google guidance [R23]. Secure token storage/refresh/revocation; enumerate authorized channel, including brand account issues, and confirm exact channel; request least privilege scope permitted by operation (read-only first; documented YouTube write scopes only for opted-in management).
3. Separate `liveStream` ingestion resource from `liveBroadcast` viewer event. List existing owned events/streams; create only if explicitly requested. For creation use `liveStreams.insert` (CDN resolution/frame rate/ingestion type etc.) and `liveBroadcasts.insert` (title, scheduled start, privacy and content flags; validate documented required parameters).
4. `liveBroadcasts.bind` with broadcast ID and stream ID, read `liveStreams.cdn.ingestionInfo.rtmpsIngestionAddress` and `streamName` (the key), store key securely; handle missing fields/permissions. [R24]
5. Start local output; monitor `liveStreams.status.streamStatus` and health; wait for appropriate active state. Optional transition to testing / live requires preconditions. Use `liveBroadcasts.transition` only with explicit user intent and correct resource state; account for autoStart/autoStop and invalidTransition errors. Get remote state through list and do not retry non-idempotent creation/transition blindly; reconcile IDs after timeout. Stop and complete only the currently managed event, with confirmation when appropriate.
6. UI shows event identity, time/privacy, transport vs remote state. Metadata management offline or quota exhaustion must not break manual streaming. Read current API quota calculator (allocation and unit costs can change); manage calls centrally, backoff 429/403/Retry-After and expose actionable quota warning [R25].
7. Optional chat: authenticated/authorized `liveChatMessages.list` respecting `pollingIntervalMillis` and tokens, or `streamList` (server-streaming, resume page token per current spec, preferred for efficient receipt). No high-frequency polling, scraping, or chat messages injected into video without user action [R26].

### 6.5 TikTok LIVE (the main external dependency)

**Important finding:** TikTok's official LIVE Center has a Go LIVE with OBS onboarding page explicitly describing eligible accounts copying a server URL and stream key into OBS or other streaming software [R27]. Separately, TikTok's eligibility documentation and partner integration guidance show LIVE access and third-party access are conditional [R28]. The developer product catalog reviewed does not establish a generally available public LIVE RTMP-key generation/start/chat API; Login Kit or Content Posting API is not proof of LIVE broadcasting permission. Therefore:

- Implement TikTok as a first-class manual RTMP(S) destination from day one, **not** as unofficial authentication integration. Onboarding includes a link to the official LIVE Center OBS flow, explains eligibility/permissions, user copies valid server URL and key issued for their account/session, configures title/cover/topic/permissions in official dashboard.
- Validate platform-provided scheme exactly; don't assume universal static server URL/key reuse, resolution, frame rate, key lifetime or external publication button. User can update session credentials securely before reconnect. If key unavailable/expired, show `Needs RTMP access` or `Needs new key`, not "TikTok down" or workaround.
- Support horizontal if the selected official event permits it, and dedicated vertical (9:16) after M3. Prefer 1080×1920 @30 or 720×1280 as initial testing candidates; actual allowed settings are obtained from account/dashboard/current TikTok requirements. Do not label provisional bitrate/FPS as an official TikTok limit.
- Start media only after explicit user selection, distinguish Sending vs LIVE confirmation in browser; handle key expiry/permission rejection. TikTok LIVE Studio availability alone does not guarantee stream keys in GetUp. The user's account is reported LIVE-enabled, not proven RTMP-authorized.
- Do not use login scraping, reverse-engineered signatures/tokens/cookies, unapproved partner credentials, unofficial LIVE control/chat endpoints, fake device identity, proxying someone else's keys or evading permission checks. Do not present a no-key authentication option until a real official integration agreement/API is approved for GetUp.
- If the owner later obtains documented TikTok partner access, add a separate integration behind feature flag; validate scopes, review terms, credential ownership, quotas, consent and transport requirements. Do not block the core app on approvals. Manual workflow remains fallback.

### 6.6 Generic custom RTMP(S)

Allow user-supplied server URL + stream key (and optional supported auth fields); validate URL parsing, host/scheme and obvious malformed values, preserve meaningful query segments without truncating keys. Store server configuration after stripping embedded credentials and move secrets into vault. Prefer RTMPS, require clear warning for external plaintext RTMP; allow loopback/local insecure RTMP for development. Never log full URLs with tokens/path credentials. Generic targets have no provider-specific metadata, statistics or verification unless supported; show Unknown remote status. User must explicitly authorize streaming to any server; no hidden sends. For local test, use private loopback, not public destinations.

### 6.7 Local test ingest and platform acceptance tests

Use a **pinned test-only MediaMTX** release [R29], configured to bind RTMP listener to loopback, firewall/unexposed, separate paths (e.g. `live/a`, `live/b`, `live/c`) and publish/play synthetic video. Inspect actual version config keys. The full destination path may be built from server `rtmp://127.0.0.1:1935/live` + key `a`; confirm exactly one join slash and resulting target using server logs. No secrets or real personal stream. Use two local receivers/ports or containers when fault-isolation tests require dropping only a single server. Read back with compatible ffprobe/FFmpeg/VLC, save a short fixture reference and verify video/audio packets, decode and timing.

Required integration tests:
- 1 output -> actual packets readable; generated moving pattern and continuous audio.
- 2/3 outputs -> each has correct duration, timeline, sound; actual shared encoder identity and count proved.
- Start destination B after A has been running; keyframe join works. Stop B while A stays stable.
- Wrong endpoint, invalid auth (local fixture), TLS fail (local trusted test cert scenario), slow/throttled receiver, forced server disconnect and reconnect, second server unaffected; concurrent local recorder remains intact.
- Outbound bytes sum reflects independent connections. Local network tests do not establish public platform eligibility.
- Real Twitch bandwidth-test mode only after validation and user consent; YouTube private event with dashboard verification; TikTok authorized RTMP session only if owner supplies access and explicitly allows actual transmission. Do not place real key in test harness/CI. Record real user test results separately and mark skipped gates explicitly.

---

## 7. Multi-canvas and true dual-format streaming

Do not treat vertical video as a stretched horizontal frame. Media dimensions, composition and encoder profile matter.

**Stage A (M2):** one horizontal canvas, shared source/capture and compatible encoding across RTMP outputs. Optional same-frame scaled output only if valid aspect; no vertical claim.

**Stage B (M3) — mandatory spike before vertical release:**
- Research the pinned `libobs/obs.h`, `obs-canvas.c`, OBS frontend and current canvas API docs [R30]. Current docs expose `obs_canvas_create`, `obs_canvas_set_channel`, `obs_canvas_scene_create`, `obs_canvas_get_video`, `obs_canvas_reset_video`, and rendering/get-ref/release helpers. The docs mention canvas reset uses global rendering FPS, not necessarily per-canvas FPS. Verify APIs/version/flags at exact 33.0.3 pin; do not assume 33.1-only functions exist. If absent/inadequate, evaluate upgrading to a stable compatible tag under ADR or use *verified* libobs view/video-output APIs; do not fork compositor or add unnecessary standalone OBS process.
- Create main landscape canvas and secondary vertical canvas with dimensions appropriate to independent layouts. Reuse the **same underlying capture source** where supported; verify OBS permits sharing across canvas/scene ownership, only one capture instance, timestamps/render and source reference lifetime. If a source cannot safely be shared, identify cost/fallback explicitly. Use independent scene items, crop/position/scale; optional synchronized scene pairs, independently editable.
- Bind landscape video encoder to main video output; vertical encoder to secondary canvas video_t. Each composition differs so cannot share one video encoder; audio mix/encoder can still be shared if matching. Validate fps, dimensions, aspect, no letterbox/stretch unless intentional, color/timestamp correctness.
- Provide vertical layout presets: full crop subject, game framed with camera in free space, split layout; user can override every transformation. Do not automatically reframe/crop live without preview/confirmation.
- Test dual capture on real GPU, compare single vs dual encode cost, multiple session capacity, stop vertical without affecting horizontal, source edits/visibility, fail/missing vertical scene, record either canvas, output session IDs and telemetry. Canvas reset only in idle/safe state.
- If unsupported on hardware or current pin, feature must be disabled with explanation, not silently stretch the video. M2 one-format release still works. Do not mark M3 vertical complete until actual receiver/video inspection validates both.

---

## 8. Local recording, remux, replay and clips

### 8.1 Recording pipeline

Use embedded OBS encoded file output and first-party muxer rather than piping decoded frames to a separate encoder or installing an external recording tool. Candidate `ffmpeg_muxer` for MKV; exact output IDs, settings keys, helper paths and format support verify with pinned obs-ffmpeg source/OBS frontend [R31]. Default MKV for crash tolerance, H.264/AAC. Optional Hybrid MP4 supported in OBS (introduced 30.2) retains fragment recoverability with normal finalization, Hybrid MOV introduced 32.0 [R32]; expose only after test and exact registered output IDs verified (e.g. `mp4_output` candidate, not generic MP4). Traditional MP4 requires clean finalization, so do not default to it.

**Recording modes**
- "Same quality as stream": share matching VideoEncodeKey and optionally matching AudioEncodeKey; no extra video encode if actual settings/canvas match. Multiple audio track AAC encoders when needed.
- "High-quality local": separate H.264 hardware CQP or x264 CRF (proposal default ~20; use supported properties), optional 1440p or other actual canvas sizes later; disk estimate/rate control and extra encode warning. HEVC/AV1 local only when encoder/mux/container/editor support confirmed.
- Record while not streaming available; record during one/multiple streams independently. Recorder has own start/stop/finalization states. Pausing/splitting optional after shared encoder isolation tested; don't pause peer streams through shared encoder. Consider time/file-size segmentation for long sessions after tests.
- Choose target folder with explicit write access; space check and monitor during recording; configurable minimum free space and alert threshold. Filename timestamp + sanitized scene/profile + collision-safe suffix; handle long paths, non-ASCII, reserved Windows names, case-insensitive collisions. Do not overwrite. Write to final-path or temp path according to muxer capability, track in-progress marker and only catalog finalized files, preserve partial recoverable file on crash. No deletion without confirmation.
- Show actual duration, current bytes/size estimate, path, quality/audio tracks and finalization. Disk write error isolated from streaming, no runaway retry. Never start recording without user action or opted-in start-with-stream preference.

### 8.2 Remux and media inspection

Prefer OBS-provided remux capability if usable independently via stable/public pinned implementation; otherwise ship an audited compatible FFmpeg CLI for repackaging and ffprobe for verification, invoked asynchronously using structured argument arrays (QProcess), no shell interpolation. Avoid duplicated conflicting FFmpeg DLLs; stage tool build separately/coordinated. Example local development command (for owned test file only):
```powershell
ffmpeg -hide_banner -nostdin -n -i "input.mkv" -map 0:v:0 -map 0:a? -c copy "output.mp4"
ffprobe -v error -show_streams -show_format -of json "output.mp4"
```
Use precise mapping based on inspected input; MP4 compatibility for codec/track types must be checked. Do not silently re-encode when stream copy unsupported; offer explicit transcode after showing cost. Preserve original until completed output validated. Remux is not quality improvement. Handle process exit, cancellation, partial files, progress and disk space. Verify all intended tracks, dimensions, frame rate, duration/timestamps, playback, seek, audio sync; store only necessary metadata. Do not send private paths to remote services.

### 8.3 Replay Buffer — instant highlights

Use first-party OBS replay output (candidate `replay_buffer` in obs-ffmpeg), bounded duration + memory. Source shows replay output registering proc handlers `save`, `get_last_replay` and `saving`/`saved` signals [R31]. Inspect pinned defaults/properties (candidate max time/memory/path/format keys); verify units and lifecycle. Bind encoder(s), start replay independently, save clip on configured hotkey, wait for saved signal and actual finalized path before UI reports success. Prevent overlapping save jobs or queue explicitly with bounded capacity. If buffer not yet full show actual captured duration; if keyframe alignment shortens/extends result, explain. No phantom clips.

MVP default 30 s (configurable 15/30/60/120) and capped memory chosen based on bitrate/available resources; e.g. 6.16 Mbps × 30 s / 8 ≈ 23.1 MB encoded payload, 120 s ≈ 92.4 MB, plus allocator/index overhead and peak mux/save copy memory; use measured safety headroom, enforce actual configured limit. Higher quality recording raises memory. Reuse matching stream/record encoder. Do not retain unbounded raw frames. Clip capture stays active only when user enables; start-with-stream opt-in only. On stop/crash unsaved recent buffer may be lost; distinguish saved files. Validate no encoder pause/dependent output break when saving or stopping replay.

### 8.4 Creator workflow (M3/M5)

Clips library indexes finalized local recordings/replays, shows thumbnail, duration, date, platform/canvas, path, size, track/codec/resolution, open folder and play. Start JSON index; SQLite (Qt Sql pinned driver) when large library/search warrants. Thumbnail extraction and media scanning on bounded worker queue, not UI thread, no continuous decode for off-screen thumbnails. Timeline with in/out markers, scrub, crop/vertical export as future feature. Lossless keyframe-aligned trim via stream copy with clear accuracy limitation; exact-frame trim/transcode only explicit (hardware acceleration if verified); queue/cancel/progress/space checks. Don't upload/publish clips without explicit separate action and approved API. Add optional TikTok Content Posting API only if officially approved and requested later; not required for LIVE.

---

## 9. Persistence, privacy, security and reliability

### 9.1 Local application data

Use Windows known/QStandardPaths app data; proposed logical layout:
```text
%LOCALAPPDATA%/GetUp/
  config/
    app.json
    profiles/<uuid>.json
    collections/<uuid>.json
    backups/
    migrations/
  vault/              # DPAPI encrypted blobs; no plaintext key
  obs-module-config/  # app-private, inspect for secrets
  logs/               # rotating, redacted; opt-in export
  cache/              # thumbnails, metadata; cleanable, bounded
  state/
    last-session.json # in-progress marker, no key
    recordings.json   # finalized index initially
  crash/              # optional restricted crash dump policy
  obs-runtime/        # only if staging genuinely requires it; default installed runtime
```
Recordings/clips default inside user-selected Videos/GetUp folder or whatever user sets. Do not put media or credentials in Git/project settings. Schema version, IDs, migration with backup, deterministic serialize/validate. Atomic writes via QSaveFile or equivalent; debounce scene edits, flush explicitly at stop/exit, keep last known good file. Recovery on corruption offers backup/safe empty profile, no auto-live. Use stable IDs independent of display name. No serializing libobs pointers, secrets, or translated device display labels as identity. Preserve unknown unsupported source types/settings during migration when safe; represent as missing, do not discard silently. Check source load dependency ordering, duplicate IDs, invalid references and cycles. Source templates must be separate from actual private projects.

Example shape (illustration only, no secrets):
```json
{
  "schemaVersion": 1,
  "activeProfileId": "profile-uuid",
  "video": {"baseWidth": 1920, "baseHeight": 1080, "fpsNum": 60, "fpsDen": 1, "format": "NV12", "colorSpace": "Rec709", "range": "limited"},
  "audio": {"sampleRate": 48000, "layout": "stereo"},
  "destinations": [
    {"id": "destination-uuid", "platform": "twitch", "serverPreference": "auto", "credentialRef": "vault:destination-uuid", "profileId": "profile-uuid", "enabled": true}
  ],
  "appearance": {"theme": "system", "quality": "balanced", "reduceMotion": false},
  "autoStartBroadcast": false
}
```
Do not treat example as final database schema. Separate application settings, collections, output profiles, credentials, active ephemeral session state. Fields subject to migration; validate transactionally before applying. Persist user-selected audio mixer/canvas/scene IDs, per-destination profile, panel layout, hotkeys and device prefs. Stop all output or safely defer changes that require resetting video/audio.

### 9.2 Secret management and threat model

Use DPAPI `CryptProtectData`/`CryptUnprotectData` under current Windows user scope, not machine-wide unless explicit required and audited; vault blobs only with restricted access [R33]. On failure prompt re-entry, no plaintext fallback. Treat stream keys, auth tokens, refresh tokens, client metadata containing secrets, URL query/path credentials, custom passwords and OAuth callback code as sensitive. No secrets in source, config JSON, telemetry, screenshots, exported profiles, crash snapshots if avoidable, fixtures, command-line args or Git. Separate display labels from secret objects; use masked UI, explicit reveal with auto-remask, copy by explicit action. Clear clipboard only when safe and matching value; do not claim can protect secrets against malicious local process with same user context. Zero buffers where practical; upstream libobs may retain strings during active output, do not promise perfect in-memory secrecy.

Log redaction centrally **before** writes and crash/diagnostic exports. Sanitize OBS log callback, HTTP errors/headers/URLs, exception strings and user filenames where required. Redact query/path values, token-like strings and known secret values; test with fixture sentinel secrets in every log sink. Never send logs automatically. Disable crash upload by default; ask before sharing logs/dumps, inform that dumps may contain memory secrets. Rotate log size, retention configurable. No analytics/network traffic by default except user-authorized platform calls; make any future telemetry opt-in.

Threat model: malicious/mismatched module DLL, local process, credential leakage, malformed project/URI/media, untrusted browser overlay, HTTP/TLS downgrade, OAuth redirect hijack/token replay, accidental broadcast to wrong channel, path traversal/overwrite, media/decoder vulnerability. Controls:
- Load only signed/verified distribution and allowlisted app-owned modules; no untrusted plugin path, safe DLL search, pinned dependencies/patches.
- Strict URL parsing, length/format bounds, TLS cert checks, timeouts, redirect restrictions (never forward authorization header to unrelated host), allow OAuth endpoints only as appropriate. No credentials in query logs. Custom local/private host explicitly allowed by user; no automatic network probing of arbitrary hosts.
- System browser auth + PKCE and random state, loopback listener bound only to local host, temporary port respecting provider redirect registration, one valid callback, stop listener after completion/timeout. Refuse unexpected state/path/provider. Serialize refresh, rotate securely, handle revocation. No persistent embedded web login/cookie scraping.
- Validate paths/names, ensure canonical path confinement for app-controlled files, input size limits, protect user-owned output. Do not parse/execute settings as code; external media/overlays are untrusted.
- Control live start/stop as explicit operations with destination names, backend confirmations. Credentials update doesn't launch broadcast. No hidden capture.
- Use stable first-party OBS capture components; do not advise users to disable anti-cheat/antivirus, circumvent protected content, install arbitrary hook patches or run elevated routinely.
- Add dependency license/scanner processes, revoke compromised credentials, publish security reporting instructions. Opt-in updates only from trusted origin; no arbitrary self-update executable downloads.

### 9.3 Robust failure classifications

Represent user-actionable errors: missing capture module, device removed, permission denied, adapter mismatch, protected/unavailable content, encoder unsupported/out of capacity, configuration changed while active, insufficient upload, invalid key/rejected service, TLS/network outage, local disk full/unwritable, media corruption, quota exceeded, OAuth revoked, stale auth callback, lost device, missing runtime dependency, unexpected crash. Each clearly indicates impact (which output, other outputs unaffected or shared group impacted), suggested recovery and whether auto-retry eligible. No blanket restart, fake progress or silent fallback to lower quality. Protect active session on unrelated settings errors. On crash recovery, restore scene/profile metadata but never resume public streaming automatically.

---

## 10. Frontend implementation and user experience

**Mandatory:** follow DESIGN.md. It defines visual tokens, materials, geometry, motion, component contracts, accessibility and Performance/Balanced/Ultra profiles. This plan supplies functional architecture; DESIGN.md is visual authority. Planned implementation:
- QML modules: Theme singleton, semantic colors/type/space/radius/elevation, standard Buttons/Controls, Sidebar/Toolbar, form fields, dialogs/popovers, lists/status elements, audio meter, telemetry, PreviewHost. Original design, no exact reproduction of proprietary interface.
- C++ bridge controllers and typed list models expose commands and state; QML never starts/owns libobs or services. Do not render secrets through QML settings models. Use properties/roles, signals and coalesced updates. No busy loop bindings. Build with qmlcache/compiler and compiled shader assets where applicable.
- Views: first-run capability/config wizard; Studio; Destinations; Recordings/Clips; Settings (Video, Audio, Outputs, Recording, Hotkeys, Appearance, Accessibility, Performance); diagnostics. Preview/program/scene state, audio and platform states as per DESIGN.md.
- Start with native display and simple opaque/low-cost surfaces; then add original regular glass in function layer; dynamic refraction only after validating GPU integration. Test all appearances and density states. No performance-intensive effects solely to simulate Apple's rendering.
- App state: Idle, Configuring, Ready, Active, PartialFailure, Closing, Error/Recoverable; derived aggregate status never overrides per-output truth.
- Performance menu: Balanced default candidate, Ultra after profiling, Performance always available. Switch appearance independently of media. Pause decorative animation and preview on hidden/minimize (capture/encoding still running). Meter update 20–30 Hz candidate, system metrics ~2–4 Hz; tune. Use one graphics pass for related material where possible; no per-button full-resolution readbacks/blur.
- Keyboard accessibility: visible focus, localized labels, shortcut conflict handling, keyboard navigation, accessible names/roles, scalable text, contrast, reduced transparency/motion. Use native Win32 RegisterHotKey for selected global hotkeys after explicit user setup and conflict reporting; test while game focused. No global raw keylogging or intercepting game input. Optional OBS hotkey API if compatible; one owner per shortcut. In-app Qt shortcuts for local actions.
- Streaming/record/replay hotkeys distinct, user-configurable; protect critical stop/launch against accidental key press; no global keyboard capture without opt-in. Show whether app/global hotkey registered; support disabled and unassign.
- Critical controls available with preview disabled and compact mode. No accidental display of keys in preview (display capture warnings). Commands remain functional on keyboard-only and low GPU profile.

---

## 11. Measurement, performance and test engineering

### 11.1 Benchmark methodology (cannot claim faster than OBS until done)

Use pinned stock OBS release reference and GetUp build with the same engine version/driver/toolchain if achievable, same game settings/resolution/map/replay and frame cap, same capture type, source count/scene geometry, canvas/output dimensions/FPS, same encoder implementation/preset/bitrate/GOP/audio/filters, preview config, and same destination(s). Single output compare stock OBS; for direct multistream comparison use equivalent supported/pinned baseline configuration or explicitly label asymmetry (OBS plugin version, relay vs local, number of encodes). Don't compare one-encode GetUp with forced three-encode OBS without labeling the difference. Start with controlled synthetic motion + audio and loopback, then Overwatch or another repeatable game workload on the owner's PC. Record hardware (CPU/GPU/driver/RAM/storage), OS, display/refresh, power plan, build/config and test steps. Randomize/trade run order, allow warm-up, repeat >=3 trials each with consistent duration, report medians and variance, not best run. Capture raw CSV/JSON artifacts and redacted logs. Network platform variability tested separately.

Measure:
| Metric | Method/meaning |
|---|---|
| Game frame performance | Game FPS and 1% lows/frametimes p95/p99 via compatible authorized tool (e.g. PresentMon/ETW); test tool overhead, no game hook bypass. |
| Engine render health | OBS available total/lagged render frames, avg render time; verify actual APIs in pin. Count/ratio and units; separate from network. |
| Encode health | Encoder lag/skipped frames, encode count, codec/preset and active sessions where queryable; inspect engine logs/stats. |
| Network | Output bytes/bitrate, frame loss, congestion, reconnect, external receiver decode. |
| Resources | GetUp process CPU (normalize documented), working/private memory, GPU engine utilization (3D/copy/video encode) and VRAM if measurable, disk writes, upload rate. Distinguish whole system vs process. |
| UI | Frame times, input-to-feedback latency, preview resize/minimize, shader overhead, dropped UI frames. |
| Quality | Actual media decode, resolution, FPS, A/V sync, tracks, codec, bitrate, sample visual comparison; optional quality metric offline. |

Targets (engineering acceptance proposals, not measured facts):
- M0 stable synthetic local recording/test transport.
- M2 one-encode identity for compatible outputs; decoder success across independent outputs; no avoidable extra copies/encodes. Compare equal conditions before asserting gains.
- M4 on tested hardware sustain representative 1080p60 workload for >=2 hours without crash, unrecoverable leak, unintended stream stop or repeated attributable render/encode drops; intentionally induced network failures excluded from "healthy" run and documented. Each destination independent under fault injection.
- GetUp Performance mode should target similar or better game frametimes/output health than comparable OBS baseline; set numeric thresholds after first benchmark and document hardware-specific variance. If slower, report, profile and prioritize regressions before promotional claims.
- Repeated 20–50 cycles source add/remove, stream start/stop, recording/replay, preview enable/disable; inspect counters, retained refs/resources/trends and final file validity. Avoid asserting leak-free based on a single screenshot.
- Glass costs separately measured with identical conditions (Off/Balanced/Ultra); if UI impacts output, simplify or disable graphics automatically only with configured policy. No decorative effect running when hidden.

Tools: libobs logs/stats, OS performance counters/ETW, WPR/WPA, GPUView/PIX where appropriate, Qt profiling, code-level timings and external receiver ffprobe. Physical GPU tests required for DXGI/WGC, game capture, webcam, actual NVENC/AMF/QSV, dual canvas. Software/VM CI can prove headless/mock logic, local network fixtures and permitted renderer cases, but not universal hardware support.

### 11.2 Test pyramid

- Unit (CTest + Qt Test or Catch2 pinned as needed): encoder key canonicalization, pool leases/lifetimes via fake engine, admission calculations, bitmasks, state transitions/generation, retry/backoff, JSON validation/migration, URL parsing, redaction, secret-ref handling, filename collision, coordinate transform/hit tests, telemetry delta handling, API fixtures/error mapping.
- Integration (engine_probe): actual startup/shutdown, module/capability catalog, color/pattern and local file decode, audio tone, scene transforms, recording output/ffprobe, dual encoder identity, simulated network receiver, repeat/ref cleanup. Use RAII and fault tests. Do not initialize GPU engine in test process without supported device; mark capability skip.
- Platform mock API tests: local fake HTTP/WS server with OAuth callback, state mismatch, expiry, refresh rotation, 401/403/429, disconnect, retry, event dedupe, quota state, YouTube transition/creation reconciliation; no real secrets.
- UI tests: QML tests/snapshots/keyboard focus, view-model test commands and state, dynamic resize & DPI, all themes/profiles, long strings, accessibility, error and empty states. Actual visual inspection on Windows and screen reader where available.
- Media acceptance: ffprobe/FFmpeg decode on synthetic output, track/channel/format/codec/duration checks; frame markers/tones and A/V sync tolerance measured. Test corrupt/truncated file handling, remux failure/cancel, disk-full simulation in controlled disk fixture.
- Manual hardware/platform: supported games (including Overwatch user workload if user authorizes), desktop/window, camera/capture card, default devices/hotplug, hybrid GPU/multi-monitor, fullscreen/borderless, audio monitoring, real platform sessions opt-in. Document untested combinations as unsupported/unverified.
- Security/regressions: inject sentinel secrets into inputs, URLs, logs, exported diagnostics, error messages and CI fixtures; assert no leaks; TLS errors don't downgrade; no automatic public start; verify DLL dependencies and no external config path fallback.
- Packaging: fresh clean supported Windows machine no OBS installed; no internet required for local recording; start with standard user; ensure driver-dependent features display availability instead of crash.

CI default does not contact public streaming APIs or destinations and never holds live keys. Build smoke/debug/release artifacts, source lint/style, unit tests, integration safe subset, dependency manifest/license report. Pin action revisions appropriate for supply chain; secret scanning. Publish artifacts only after user-authorized release job. Do not run GPU-independent fake tests as substitute for hardware acceptance gate.

---

## 12. Execution roadmap — implement in this order

This is the operational backlog, not a list of hypothetical features. Use the IDs below in Git commits, issue titles, test reports and `docs/progress.md`. Every phase states its dependency, concrete implementation, and exit gate. Complete gates in order unless an independent task is explicitly marked parallel. A failed/unavailable hardware or account test must be marked **BLOCKED** or **UNVERIFIED**, not green. Continue unblocked work; record what is needed from the owner.

### 12.1 P00 — Bootstrap the repository and reproducible toolchain (M0)

**Dependencies:** permission to write the project directory. External repository creation is a separate owner decision.

- [ ] **P00-01:** Inspect existing files; preserve the owner's changes and both design/engineering documents. Initialize local Git only if absent. Establish `main` branch and small feature branches. Add .gitignore for build output, captures, logs, app data, credentials, IDE caches and fetched dependencies; never ignore required lockfiles.
- [ ] **P00-02:** Create the folder structure in §1, root CMake project, `CMakePresets.json`, compiler options and warnings, Debug/Release/RelWithDebInfo configurations, Windows x64 target, format/lint policies. Use target-specific settings; do not suppress warnings globally in GetUp code. Establish compile commands or the best available VS tooling.
- [ ] **P00-03:** Resolve the exact OBS stable tag/full commit, inspect its checked-in build instructions and dependency definitions, and pin a recursive submodule. Resolve Qt patch release and compiler/SDK compatibility. Document the selected versions, licenses, URLs, hashes and runtime artifact source. Confirm installation instructions match the actual pin.
- [ ] **P00-04:** Build stock OBS upstream once using the documented preset with its supported toolchain. Retain build logs and artifact layout locally; launch baseline OBS on a real supported machine when available. Record baseline executable version and compiler. Do not modify vendor code to get a quick success.
- [ ] **P00-05:** Add engine/core library + console probe CMake targets; configure dependency runtime paths; stage OBS DLL, graphics subsystem, selected plugins and data in a deterministic app-local root. Add explicit runtime version checks and diagnostic startup reporting.
- [ ] **P00-06:** Create minimal native GetUp shell (app icon placeholder clearly marked unapproved, single window), unit test target, smoke test, log sink/redaction scaffolding, initial README, architecture diagram and ADR-0001. Add `docs/progress.md` (format in §15).
- [ ] **P00-07:** Add CI build for deterministic Windows compilation/test subsets. Document what cannot run in hosted CI (game capture, GPU behavior, OAuth/live accounts). Never require live keys for CI.

**Gate G00:** clean checkout + pinned recursive dependencies builds through a documented command sequence on Windows; test target runs; runtime dependency audit starts; no unauthorized external repo or release. On a non-Windows machine, write scaffolding/build instructions but defer this gate pending real Windows execution.

### 12.2 P01 — Prove the actual media engine (M0)

**Dependencies:** G00.

- [ ] **P01-01:** Implement RAII handles and deleters for libobs objects, startup/shutdown guard, version check, application data/plugin paths, graphics module and video/audio reset, controlled thread executor, event channel.
- [ ] **P01-02:** Stage/load allowlisted module set; enumerate registered sources, filters, transitions, encoders, outputs, services; produce sanitized, machine-readable runtime capabilities. Cross-check IDs listed in this plan against actual registered types.
- [ ] **P01-03:** Implement deterministic test scene with color/pattern/moving frame marker and audio tone. Use actual libobs scene/source objects; measure initial frames and audio callbacks, verify known colors/test pattern in the media output.
- [ ] **P01-04:** Select an available H.264 encoder (software test path allowed with explicit test config) and AAC; create encoded MKV file output. Start/stop and finalize using actual signal sequence. Check for file decode, duration, frame timestamps, A/V tracks and output error reporting with ffprobe.
- [ ] **P01-05:** Build probe CLI: e.g. `getup_engine_probe --capabilities`, `--record-fixture <file>`, `--duration-seconds 15`. These are proposed app commands to implement, not existing tools. Repeat init/create/stop/release/shutdown 20 times; run resource diagnostics.
- [ ] **P01-06:** Test invalid output location, missing optional module, unsupported encoder and engine startup failure. No dangling callbacks or half-started output; sanitize logs; show meaningful errors in probe and shell.

**Gate G01 / M0:** a real playable file exists with known video and sound, engine reports actual capabilities, probe can close reliably; ffprobe JSON, exact commands and result go into a dated test report. Do not start full UI work on the assumption of a functional engine before the core probe succeeds.

### 12.3 P02 — Live preview, capture, composition and device handling (M1)

**Dependencies:** G01. Original design-system components may be developed in parallel against fixtures.

- [ ] **P02-01:** Native embedded video child window spike; show the scene output using `obs_display`; safe HWND lifecycle, resize/fit at 100/125/150/200% DPI, minimize/restore, detach callback before destruction, no pixel readback pipeline.
- [ ] **P02-02:** Implement `SourceRegistry`, stable source identifiers and `SourceFactory` adapters. Map discovery and source property data to typed descriptors. Provide actual sources: color/image, media, display, window, game, camera and capture hardware; runtime capability table drives visible choices. Test permission/driver/device absence.
- [ ] **P02-03:** Device/window/display selectors; application exclusions to avoid selecting GetUp by default; distinguish capture missing, inactive and permission-protected black screen. Async refresh, preserve last selection by stable identity, expose retry without erasing configuration. Support camera resolution/FPS/audio-device settings where available.
- [ ] **P02-04:** Create/rename/duplicate/delete scenes and sources; reorder, lock, visibility, source properties; transform handles for position/size/rotation/crop, snapping and selection; undo/redo transactions. If the native child cannot support safe overlays, implement side-panel numeric transform controls and native selection rendering first; do not fake edit handles.
- [ ] **P02-05:** Implement program scene switching and selected source preview; cut first, fade with verified transition source after that. Switch safely while recording; maintain active-source refcounts and preserve audio routing.
- [ ] **P02-06:** Test borderless/fullscreen game capture, alt-tab, display change, multiple monitors, camera disconnected/reconnected, window closed/reopened, mixed adapter cases, protected content, source deletion during activity and application exit. Use OBS upstream capture helpers only. Never weaken system/anti-cheat security.

**Gate G02:** interactive actual preview with at least one tested instance of each supported capture class; add/edit/reorder scenes and record switches. Generate a capability matrix with PASS/SKIP/FAIL per hardware, not a universal compatibility claim.

### 12.4 P03 — Audio, recording, replay and local persistence (M1)

**Dependencies:** G02 (audio/persistence can begin after G01).

- [ ] **P03-01:** Implement default input/output and selected-device WASAPI; per-application audio when exposed by module; source enumeration, mute/gain, real metering, balance, sync offset and monitoring modes; route via the thread-safe audio control API. Validate zero clipping from defaults and distinguish digital silence from unconfigured source.
- [ ] **P03-02:** Implement track assignment UI + persisted bitmask, live mix and isolated track presets, monitor device, duplicate-audio detection guidance, filter registry. Implement gain, noise suppression/gate, compressor/limiter using module-defined properties and typed validation. Provide reset-to-default.
- [ ] **P03-03:** Implement global settings/profile entity, safe migration/conversion, atomic JSON persistence, backups, portable export/import with explicit schema; secrets never part of JSON. Corrupt config path recovers from backup and explains what changed.
- [ ] **P03-04:** Implement `RecordingManager` states, file path validation, free-space warning, filename generation, encoder/track selection, actual pause/resume only if output supports it, finalize and stop/retry. Keep record timer from actual start signal. Separate recording state from stream state.
- [ ] **P03-05:** Implement local file remux queue with MKV → MP4 copy, progress/error/cancel, no source deletion. Use only version-matched audited tool/library. Test track preservation and interruption recovery.
- [ ] **P03-06:** Implement `ReplayManager` with duration/memory bounds, start/stop, save proc call, saved event verification, clip registry and open folder. Record/replay reuse compatible encode when tested; otherwise show separate resource requirements.
- [ ] **P03-07:** Implement local settings UI and keyboard controls for record/pause/stop, scene switch, mute, save replay. Hotkeys must be deliberate global bindings, display conflict detection, no unauthorized keyboard logging.
- [ ] **P03-08:** Finish initial workspace integration and tests: no-source state, active preview and controls, unsaved changes flow, persisted layouts/scene order, clear microphone/recording indicators. Run a local recording/replay session end to end, restart and restore the studio.

**Gate G03 / M1:** user can open a real desktop app, configure a scene with actual capture + microphone, record to MKV with isolated tracks, save replay, remux, reopen the project, and change scenes without corrupting data. Use ffprobe and file playback, actual audio meters, failure/recovery tests. If replay fails compatibility proof, it is not silently presented as complete.

### 12.5 P04 — Single destination RTMP(S) and lifecycle (M2)

**Dependencies:** G01 for output prototype, G03 for complete studio integration.

- [ ] **P04-01:** Implement `CredentialVault` abstraction and DPAPI provider, sentinel leak tests, secure destination metadata, manual server+key form with masking/reveal-on-request/replace/delete, no plaintext serialization and no credentials in command lines.
- [ ] **P04-02:** Implement real service/output construction and validation, choose compatible encoder profile, audio mix, connect/start/stop transitions, progress and telemetry, reconnect with bounded retry and cancel. Implement endpoint sanitization, TLS error behavior and capability discovery. Confirm pinned API/setting IDs with tests.
- [ ] **P04-03:** Run pinned local MediaMTX receiver; prove real video+audio over RTMP via decoder/playback and verify GOP/codec/bitrate. Keep test listener loopback only. Implement safe test fixtures and documented commands.
- [ ] **P04-04:** Inject bad address, bad key (where test receiver enforces), disconnected server, packet loss/limited bandwidth through authorized local test setup, disconnect/reconnect, application stop during connect and repeated sessions. Stop should cancel reconnect attempts.
- [ ] **P04-05:** Expose transport state and errors in UI with distinct connecting/active/reconnecting/failed/ended; show stream timer, outgoing kbps, dropped frames, clear local vs platform state. Require deliberate Start.

**Gate G04:** actual encoded media reaches a local receiver and remains decodable; stops/failures cleanly return to idle/failed without freezing UI; no secrets leaked; valid RTMPS test with cert verification where feasible (no disabling verification). Public platform delivery is not yet claimed.

### 12.6 P05 — Multi-output and resource optimization (M2)

**Dependencies:** G04.

- [ ] **P05-01:** Implement normalized profile key and encoder pool leases (§5); all-or-nothing acquisition per requested destination, independently tracked output refs; freeze active encoder parameters and release only after the last consumer stops.
- [ ] **P05-02:** Prove encoder sharing with two local receivers and identical compatible profiles; demonstrate one encoder object/workload via internal IDs plus hardware/CPU metrics. Then verify different profiles allocate distinct encoder objects and produce the intended media. Do not count references alone as proof of hardware behavior.
- [ ] **P05-03:** Implement per-destination lifecycle, concurrent Start All command with result summary, individual Start/Stop, partial success, failure isolation and retry. Test stream A disconnect while B/record remain active; stop A then B and reverse; rapidly stop after starting; 30-minute soak.
- [ ] **P05-04:** Build stream admission estimates (profiles, total upload, active encoders and constraints), preflight warnings, available headroom indicators and explicit conflict choices. Allow independent destinations or compatible shared presets. Never auto-change active output dimensions or bitrate as an invisible side effect.
- [ ] **P05-05:** Integrate stream + local record + replay policy; benchmark shared recording profile vs higher-quality distinct recording and prove behavior. Add a local option to disable preview and throttle UI work under load without stopping capture/encoding.

**Gate G05:** two or more real local output sessions (target three) can overlap with recording; loss of one does not stop others, received tracks/frames valid, shared encoder supported by evidence. Capacity estimator cannot guarantee an internet connection's stability; warn rather than misrepresent.

### 12.7 P06 — Manual Twitch, YouTube, TikTok onboarding (M2)

**Dependencies:** G05. No OAuth necessary for this phase.

- [ ] **P06-01:** Add Twitch adapter/preset plus links to official dashboard and ingest reference. Handle stream key/server selection and explicit Twitch test mode. Add simulcast notice/actionable status. Use OBS service metadata only if compatible and verified.
- [ ] **P06-02:** Add YouTube manual RTMPS adapter, resolution/FPS/bitrate profiles, connection instructions, preview/Go Live workflow note, privacy reminder. Test local output with same settings; do not conflate accepted RTMP transport with a public event.
- [ ] **P06-03:** Add TikTok manual URL/key form and official LIVE Center onboarding link; permission/state flow (eligible and authorized, access not granted or unknown, manual credentials missing, retry later). Allow horizontal/vertical actual platform-accepted presets. Preflight does not claim vertical format until P08 passes. No unofficial APIs.
- [ ] **P06-04:** Add custom RTMP(S) destination and certificate/security feedback; test keys/URLs with unusual encoding using synthetic values. Add empty, unauthorized and failed states.
- [ ] **P06-05:** Owner provides eligible accounts/keys locally through UI (never Git/chat/agent logs). With explicit permission for each session, verify public-platform media using Twitch test mode/Inspector, YouTube unlisted/private as appropriate and TikTok official private/test capability **only if offered**. Do not start a public stream to test. If an official private test is unavailable, request separate explicit approval for a public test; otherwise mark unverified.
- [ ] **P06-06:** Verify current platform policies and compatibility at test time, record actual account-independent evidence and blocked credentials/account permissions. Confirm that direct broadcast uses no paid intermediary and requires internet upload capacity.

**Gate G06 / M2:** common transport, real multistream and manual configuration feature complete; each platform status explicitly shows VERIFIED / locally proven transport — live platform unverified / account blocked. Do not declare all platforms live-verified merely because the local receiver works.

### 12.8 P07 — Complete original desktop UX and reliability (M3)

**Dependencies:** G03 and G06 for real controls. Design tokens/component work can start after G00.

- [ ] **P07-01:** Implement `DESIGN.md` tokens, typography, spacing, original icons, materials, controls, focus/disabled/pressed/hover/selected/error/loading states, dark/light themes, contrast and reduced motion/transparency. Do not copy iOS system screens or Apple artwork. Ensure performance fallback profile is visually coherent.
- [ ] **P07-02:** Real workspace: preview/program, scene list, source inspector, mixer, active destination cards, recording/replay controls, stats strip, empty states, context menus, shortcuts, accessibility labels. Support compact layouts and responsive/dockable behavior only with real window/DPI testing.
- [ ] **P07-03:** Studio setup flow: select hardware if needed, minimal capture choice, ask for mic/camera of choice, setup profile, manual stream destinations, output location; easy skip to local studio. Never request OAuth unless user selects that integration.
- [ ] **P07-04:** Settings categories, live-safe vs restart-required changes, validation and changes summary. Undoable scene edits; destructive actions confirm when genuinely destructive. Global hotkey editor and focus navigation. Add user-friendly diagnostics export.
- [ ] **P07-05:** Advanced local studio: cut/fade preview/program mode if feasible, source filters, collections, capture property inspector, clip list with thumbnails generated off the render thread, open/remux actions. Display unsupported properties explicitly.
- [ ] **P07-06:** Audit actual app with keyboard, screen readers where feasible, 100–200% DPI, resize, long localized text, multiple themes. Profile idle CPU/GPU, effects and screen preview; remove expensive visual effects based on measurements.

**Gate G07:** cohesive GetUp interface with real engine data, no placeholder button pretending to work, all critical features usable with keyboard, aesthetic and performance acceptance recorded. UI mockups are no substitute for end-to-end checks.

### 12.9 P08 — Independent horizontal & vertical composition (M3)

**Dependencies:** G05/G07; start the technical dual-canvas spike after G01 to reduce risk.

- [ ] **P08-01:** Verify pinned libobs canvas/video output API with real source and compile test. Document which simultaneous canvases are supported; use upstream stable upgrade only if necessary and re-run earlier gates. Do not introduce CPU readback or fake vertical support by stretching the landscape image.
- [ ] **P08-02:** Prototype two actual canvases with shared capture sources where safe, independent scene-item transforms and output dimensions, common audio, and independent encoders; render deterministic landscape and portrait fixtures to two files. Validate pixel geometry and timestamps.
- [ ] **P08-03:** Define scene pairing, per-canvas transforms, destination canvas binding, vertical presets and safe-area guides; persist both compositions. Source changes propagate without accidentally overwriting the other canvas's transforms.
- [ ] **P08-04:** Implement portrait preview toggle/side-by-side when hardware supports it; enable only active/needed preview rendering. Implement canvas/admission stats, aspect-ratio mismatch warnings and separate destination profile selection.
- [ ] **P08-05:** Simultaneous landscape + vertical actual RTMP to two local receivers, record with chosen canvas and track plan; test reconnect/failure isolation, shared source usage and performance. Validate 1920×1080 vs 1080×1920 in ffprobe and inspect framing.
- [ ] **P08-06:** If selected hardware/API cannot support independent canvases, ship clearly labeled single-canvas mode or supported aspect conversion with documented limitations. Keep independent composition block visible in roadmap; it is not completed until proven.

**Gate G08 / M3:** actual independent portrait and landscape output proven at the same time (not a stretched clone), complete editing/persistence and reasonable GPU overhead on documented hardware; if blocked, release may be explicitly scoped to horizontal/single canvas only after owner approval.

### 12.10 P09 — Optional official platform APIs (M3+)

**Dependencies:** G06, secure credential handling and owner authorization for application registration. Manual keys remain fully usable; this phase does not block local/direct broadcast.

- [ ] **P09-01:** Implement common system-browser OAuth adapter with PKCE/state, narrow scopes, redirect validation, vault, cancellation, expiry, refresh serialization, revocation/disconnect, mock-provider tests and API response sanitization.
- [ ] **P09-02:** Twitch: register app with official developer console, configure redirect URIs, authorize key retrieval only with necessary scope, validate and renew tokens, optional channel metadata/stream info; test user consent and errors. Optional EventSub chat later; honor simulcast guidelines.
- [ ] **P09-03:** Google: register desktop OAuth client and enabled YouTube Data API, consent screen, required verification if distributing, scopes and callbacks. Implement explicit broadcast creation/list/bind/select/run-state reconciliation. Respect quota/backoff; never automatically publish or transition without consent.
- [ ] **P09-04:** TikTok: do not implement an invented connector. Re-evaluate official developer product/partner access only when owner has approved access and authoritative documentation. Default remains official manual server/key. Track external limitations in `docs/platform-support.md`.
- [ ] **P09-05:** Optional separate chat pane: only documented APIs, opt-in, scoped token, backoff and dedupe; observe Twitch simulcast content rules. Never render combined cross-platform chat into Twitch program output. No chat feature required for broadcast MVP.
- [ ] **P09-06:** Test OAuth denied/revoked/expired/refresh-rotated, no internet, quota exhausted, missing scopes, remote entity deleted, duplicate/retry requests and API schema errors; independently verify manual streaming still works.

**Gate G09:** each exposed integration is approved/registered/authorized, works with official API in test account, validated and documented; features lacking access are hidden/marked unavailable. No mandatory server or paywall introduced.

### 12.11 P10 — Packaging, hardening and benchmark release candidate (M4)

**Dependencies:** G06, G07; G08 where independent vertical is part of release; approved scope of optional P09.

- [ ] **P10-01:** Implement Windows staging script and installer workflow (§13). Check ABI, runtime directory manifest, plugins/data, redistributables, translations, icons, helpers and required executables; clean-machine startup without installed OBS or global PATH dependencies.
- [ ] **P10-02:** Audit licensing per binary/linking model, third-party source/notices/redistribution; preserve OBS copyright and licensing, Qt obligations, FFmpeg build options and codec component licensing. Stop public distribution if violations are unresolved.
- [ ] **P10-03:** Security audit: DLL search paths, dependency integrity, settings validation, output/background lifecycle, crash dump consent/redaction, vault, no secrets in logs/config/exports/Git, network/TLS, no unexpected outbound requests or automatic broadcasting.
- [ ] **P10-04:** Functional release matrix: all supported capture sources, multiple audio sources/filters/tracks, scene edits, settings recovery, single+multi output, simultaneous record/replay, network losses, disk full, monitor/camera change, prolonged sessions, sleep/resume behavior, updater off until tested.
- [ ] **P10-05:** Benchmark exact OBS version on the same machines/settings and documented scenarios (§11); measure idle, preview, one/two/three destinations, shared/distinct encoders, record, vertical, GPU-limited gaming. Save raw logs, repeat runs, medians/p95, hardware, drivers and versions. Allocate improvements only where identified by profiling.
- [ ] **P10-06:** Implement lightweight UI switch/fallback, disable hidden previews and redundant filters, bound telemetry update rates; compare before/after each optimization without changing effective stream quality. Prefer upstream supported fixes over custom capture/encoder rewrites.
- [ ] **P10-07:** Run installation/upgrade/uninstall test, preserve user projects/recordings and vault by default; show explicit data-removal choice. Test unsigned-build warnings where appropriate, do not disable Defender/SmartScreen. Prepare reproducible release and hashes.
- [ ] **P10-08:** Write user guide, known limitations, troubleshooting, platform setup, privacy info, performance operating modes and recovery instructions. Create a release support matrix: PASS / UNVERIFIED / UNSUPPORTED with versions and tests.

**Gate G10:** clean machine installation succeeds; binaries/source/notices tested; all critical regressions fixed or explicitly blocked from release; no misleading performance claim; documented benchmark demonstrates actual results. If parity is not achieved on target workloads, fix bottlenecks or explicitly label performance as pre-release and do not claim it.

### 12.12 P11 — Release and maintenance (M4)

**Dependencies:** G10 and owner release approval.

- [ ] **P11-01:** Freeze release branch, tag only approved version; generate versioned x64 ZIP and installer, SHA-256 hashes, build/source/dependency manifest, notices and SBOM; attach corresponding source and modifications/offers as applicable to distribution obligations.
- [ ] **P11-02:** Stage release notes with actual verified features, hardware/platform limitations and upgrade instructions. Sign artifacts if owner obtains valid code-signing certificate; state unsigned status otherwise.
- [ ] **P11-03:** Run final acceptance on exact packaged binary, not just IDE Debug. Check files/playback/reconnect/UI; sanity test local backend offline.
- [ ] **P11-04:** Collect owner sign-off. Publish only to the approved location/audience. Verify availability of exact artifact/source, matching hashes, support docs and known issues.
- [ ] **P11-05:** Maintenance: dependency/security monitoring, upstream OBS change evaluation by pinned release, driver/platform policy changes, regression tests, notification of breaking changes; no automatic migration that overwrites a user's last recoverable config.

**Gate G11 / M4:** explicit go/no-go decision tied to test reports, version, hashes and platform support. A blocked platform integration is a documented limitation, not a reason to claim a nonexistent feature.

### 12.13 P12 — Post-release performance and creator roadmap (M5)

Do not begin expensive feature expansion to avoid fixing M4 regressions. Prioritize by measured user value: 1) parity bottlenecks, 2) creator workflow, 3) advanced formats/platform APIs.

- [ ] Trace D3D11/capture/render pipeline with ETW/GPUView/appropriate vendor profilers; identify CPU waits, frame copies, cross-adapter cost, NVENC/AMF/QSV limits, present latency, excessive Qt layers, memory and module startup. Maintain one change → hypothesis → before/after → rollback.
- [ ] Improve adaptive UI/render suspension, reusable render targets, bounded buffers, optional low-latency monitoring and source decoder activation. Investigate texture-sharing preview and native overlays only when safe and demonstrably faster; preserve original UI design.
- [ ] Add advanced encoding features (AV1/HEVC, separate VOD audio, multiple resolutions, Twitch Enhanced Broadcasting, platform-specific formats) only with actual service support and compatible current libobs modules. Do not silently change existing destination profiles.
- [ ] Creator enhancement: clip markers/library, optional automatic replay save events from official integrations, configurable hotkeys, optional split recording and additional local outputs, per-scene profile logic with safe boundaries, audio improvements.
- [ ] Optional browser source, virtual camera, OBS-independent plugin SDK, OBS import, Linux/macOS, hardware capture ecosystem and relay service: each gets its own feasibility ADR, license/security review, performance proof and test matrix before adoption.
- [ ] Future optional relay can reduce local uplink at hosting cost and privacy/trust tradeoff; never make it required. Keep direct streaming the default.

**Gate G12 for each improvement:** documented measurable gain OR explicit feature benefit; no regressions in quality, reliability, accessibility or privacy. No blanket promise to outperform OBS.

---

## 13. Distribution, compliance and runtime delivery

### 13.1 Shipping strategy

1. **Developer build:** reproducible CMake presets, vendor dependencies pinned, app/engine-probe/tests, portable artifact directory for smoke tests.
2. **Test release:** Windows x64 portable ZIP, no privileged install, isolated clean machine, all runtime components from the same build.
3. **Installer:** use CPack with a pinned NSIS generator/toolchain (or a documented replacement ADR if compatibility demands), per-user default when feasible, standard Windows shortcuts, install path selection, explicit uninstall options. Installer may require elevation only for genuinely privileged dependencies/features, with explainable consent.
4. **Release:** versioned binaries, SHA-256 manifest, release notes, reproducibility instructions, SBOM/notices and corresponding-source distribution meeting license obligations. No paid code-signing certificate is required for development; signed public releases are preferable. Never tell users to globally bypass OS security warnings.

Maintain `dependencies/runtime-manifest.json` including exact file names/relative paths, version, hash, originating component, license and required module. Stage Qt runtime/QML imports via supported `windeployqt`/CMake deployment tools and audit results; stage OBS runtime through upstream build/install artifacts and manifest. Do NOT mix arbitrary system DLLs or plugin binaries from another OBS version, or invoke installed OBS as a runtime requirement. Audit Qt plugin paths, OBS data paths, graphics module resolution, win-capture helper binaries of required architectures, mux helper, DLL load isolation, localizations and VC runtime redistributable rights. Run a missing-file test from a clean machine to find hidden dependencies.

### 13.2 Open-source and related legal obligations

Planning assumes GetUp can be released under GPL-3.0-or-later and linked to GPL-2.0-or-later libobs under compatible terms; exact licenses govern each selected plugin/dependency. This is an architectural assumption, not legal clearance.

- Include original OBS notices, license texts, corresponding source for distributed GPL-covered binaries/modifications, and build/install scripts as required. Audit combination licensing including Qt, FFmpeg build config, codec libraries and any redistributable GPU runtimes. Do not claim distributions are license-compatible before review.
- GPL does not require publishing private local modifications solely because the owner uses the software privately; obligations arise according to the applicable license and distribution conditions. For public distribution, choose a documented compliant source delivery strategy. If the owner wants proprietary distribution, stop and revisit architecture/licensing with competent advice, rather than assuming a DLL boundary eliminates obligations.
- Use Qt's applicable GPL/LGPL/commercial terms for each module; do not assume every Qt add-on is LGPL. FFmpeg's resulting license depends on configuration and linked components; use exact vendor metadata and audits. Hardware encoding APIs, codec patent licensing and platform/store distribution may impose different obligations depending on region and distribution model. Review before commercialization. [R34]
- Use GetUp's own branding, original assets, fonts and icon licenses; do not reuse OBS or Apple brand assets, proprietary typefaces, UI artwork or identity. Reference platform names descriptively, use official branding guidelines if showing logos. Confirm product name/trademark availability before public marketing.
- Platform API terms may require verification, privacy policy, consent, data deletion, and rate/usage limits. API approval/eligibility is external. Do not circumvent account restrictions or use undocumented endpoints.
- Keep security disclosure instructions, issue template with sanitized diagnostics, and privacy description. No implicit telemetry or analytics (local metrics only unless user separately consents).

---

## 14. Risks, decisions and known external blockers

| Risk / decision | Mitigation or required evidence |
|---|---|
| libobs version drift and 33.1 docs vs stable 33.0.3 | Pin full commit and build instructions; compile feature spikes against headers; controlled upgrade only with ADR and full regression. |
| Native child HWND layering vs glass/overlays | G02 native preview first; no CPU readbacks for cosmetic effect; tested GPU texture interop optional. |
| Embedded capture helpers and anti-cheat | Official module build/deployment only, real-game tests; no injection bypass; state limitations. |
| Independently composed portrait + landscape | G08 canvas spike early; separate frame geometry, audio sync, encoding proof; explicit fallback if unsupported. |
| One encoder consumed by multiple outputs | Actual test of encoded packets and hardware/meter evidence; separate leases/state; fallback independent encode if unsupported. |
| Hardware encoding availability/session limits | Runtime enum, driver-specific tests and conservative admission; no guarantee by GPU model alone. |
| Local uplink/headroom | Sum per-destination transport load; explicit warnings, independent reconnect; no necessary cloud fee; optional relay later. |
| TikTok permissions/key access | Official LIVE Center onboarding; no guaranteed key access or public generic LIVE publishing API. Do not circumvent. |
| Twitch and YouTube OAuth client setup | Optional feature, permission/registration/verification may be required; manual keys continue working. |
| Licensing/closed-source distribution | GPL-compatible assumption; owner decides release license after dependency audit. |
| Cost | Development/local use does not require relay subscription by design; account access, internet, optional code signing, distribution infrastructure, commercial licensing or optional relay may involve costs. |
| OBS performance comparison | Match workload, encoder, output and quality; benchmark repeatable scenarios; don't use unrelated settings or claim a win in advance. |
| Unsupported PC/OS/device combinations | Windows 11 x64 first; publish tested matrix; optional older OS/ARM/macOS/Linux after actual validation. |

**Owner input eventually required, but not an excuse to postpone independent local work:** repository owner/visibility and publication permission; target machine(s), installed toolchain and drivers; recording folder preferences and local disk/uplink; permission for installing dependencies when necessary; ability to obtain platform keys/eligible LIVE accounts; test/live consent; optional API app registration; license/distribution decision; code-signing and release authorization. Never ask the owner to paste a stream key, OAuth token, session cookie or secret into Claude's conversation.

---

## 15. Claude's operating protocol (read every session)

```text
Read PLAN.md, DESIGN.md, CLAUDE.md and docs/progress.md (if present).
Inspect the real repository and current Git diff. Do not erase owner changes.
Identify the earliest incomplete unblocked gate and its task IDs.
Implement a small, real vertical slice, including failure path and tests.
Check exact upstream APIs against pinned source and build actual code.
Run locally possible tests. Where hardware/platform approval is required,
record BLOCKED/UNVERIFIED + exact prerequisite. Do not invent results.
Update docs/progress.md, ADRs, dependency lock and support matrix as necessary.
Keep commits scoped. Summarize code changes, commands, evidence, remaining
risks and the next unblocked task. Never mark a mock as a real feature.
Do not publish, start live broadcasts, install privileged components,
change platform credentials or accept external charges without permission.
```

Recommended `CLAUDE.md` / `AGENTS.md` minimum at repository root:

```markdown
# GetUp — Instructions
- Read PLAN.md before changes. It defines architecture, phase order, gates,
  licensing assumptions, security and performance requirements.
- Read DESIGN.md before UI changes. It defines original design and all
  component/material/accessibility rules.
- Follow docs/progress.md and complete the earliest unblocked gate.
- Use the pinned upstream source and lockfile as implementation authority.
- Never fabricate media/platform behavior, test results, or SDK interfaces.
- Update the progress record and run tests before marking work complete.
- Do not expose secrets, auto-publish or auto-start a real live stream.
```

Progress template (`docs/progress.md`, initialize in P00):

```markdown
# Engineering progress
Current branch / commit:
Plan version:
Dependency pins:
Current phase / gate:
Environment (OS / GPU / driver / compiler):

| Task | Status | Evidence | Next action |
|---|---|---|---|
| P00-01 | TODO | — | inspect local directory |

Statuses: TODO, IN_PROGRESS, PASS, FAIL, BLOCKED, UNVERIFIED, NOT_APPLICABLE.
PASS requires command/test artifact or dated manual evidence.
Document all intentional scope deviations with ADR or owner approval.

## Latest verification
- Commands and exit codes:
- Artifacts / logs (sanitized local paths):
- Manual hardware or account checks and outcome:
- Unverified combinations:
- Regression/rollback notes:

## Blockers and prerequisites
- Task ID, external requirement, effect, independent work that may continue.

## Next session
- Next unblocked task and specific intended test.
```

Definition of done for any task: implementation and error path, tests (or explicit hardware blocker), documentation where behavior changes, no secrets, no null/stale refs, no duplicate business logic in QML, accessibility/performance implications checked, no unrelated rewrites. Build interfaces using actual observable capabilities. Avoid creating hundreds of empty files/classes upfront; use the repository layout as ownership boundaries, add files as working slices require them. Avoid premature generalization: a reusable abstraction must solve a demonstrated requirement.

### Initial prompt for Claude

Place both Markdown files at the project root. Then provide:

> This project is GetUp. Read PLAN.md and DESIGN.md in full. PLAN.md is the engineering execution contract; DESIGN.md is the visual and interaction contract. Inspect the repository, create/update the minimal CLAUDE.md and AGENTS.md references, then begin Phase P00 and proceed in dependency order. Record each task and evidence in docs/progress.md. Do not skip media-engine proof to create a fake UI. Build and test against the pinned upstream code. Keep working on unblocked tasks; ask me only for external decisions or permissions required to proceed. Report what actually works and what remains unverified. Do not start a live stream or publish anything without my authorization.

### Existing design specification

Do not duplicate the design system here. `DESIGN.md` owns aesthetic rules including tokens, hierarchy, materials, typography, borders, shadows, motion, density, iconography, themes, state behavior and accessibility. The engineering plan owns real media behavior and performance, and product functional requirements. If transparent material behind the live preview would require a costly or unsupported compositor path, keep preview separate, use a measured lower-cost visual treatment, and document the compromise. UI inventiveness does not override safe output state, legibility, testability or measured frame performance.

---

## 16. Official research and source index

Research was checked on December 21, 2026; platforms, upstream docs, and builds can change. Links below are primary/official unless identified otherwise. They provide starting evidence for engineering implementation; the exact pinned dependency source and current platform documentation take precedence over this plan's example IDs or settings. Verify current policy/API behavior before implementation and public distribution.

| Ref | Sources and purpose |
|---|---|
| R1 | OBS Project [official download/home](https://obsproject.com/) and [OBS Studio releases](https://github.com/obsproject/obs-studio/releases) — stable version, release notes and upstream tags. |
| R2 | OBS Developer docs: [Frontend integrations](https://docs.obsproject.com/frontends), [Core](https://docs.obsproject.com/reference-core), [Backend architecture](https://docs.obsproject.com/backend-design) — engine use, lifecycle and API concepts. |
| R3 | [OBS Windows build instructions](https://github.com/obsproject/obs-studio/wiki/Build-Instructions-For-Windows) — prerequisites, presets, architecture and building official source. |
| R4 | [libobs CMake source](https://github.com/obsproject/obs-studio/blob/master/libobs/CMakeLists.txt), [OBS dependencies](https://github.com/obsproject/obs-deps) — dependency/build definitions. Replace master links with the chosen commit when recording implementation evidence. |
| R5 | [Windows CMake helpers](https://github.com/obsproject/obs-studio/blob/master/cmake/windows/helpers.cmake), [win-capture source directory](https://github.com/obsproject/obs-studio/tree/master/plugins/win-capture) — Windows staging, capture module and helpers. |
| R6 | [Sources](https://docs.obsproject.com/reference-sources), [Scenes](https://docs.obsproject.com/reference-scenes), [Properties](https://docs.obsproject.com/reference-properties), [Settings/data](https://docs.obsproject.com/reference-settings) — concrete source, filter, transform, settings and enumeration APIs. |
| R7 | [Application audio capture](https://obsproject.com/kb/application-audio-capture-guide), [Audio sources](https://obsproject.com/kb/audio-sources), [WASAPI module source](https://github.com/obsproject/obs-studio/blob/master/plugins/win-wasapi/win-wasapi.cpp) — device and process audio availability. |
| R8 | [OBS Game Capture troubleshooting](https://obsproject.com/kb/game-capture-troubleshooting), Microsoft [Desktop Duplication API](https://learn.microsoft.com/en-us/windows-hardware/drivers/display/desktop-duplication-api) — Windows capture limitations and system graphics context. |
| R9 | Qt [WindowContainer QML type](https://doc.qt.io/qt-6/qml-qtquick-windowcontainer.html) — embedded native QWindow behavior and layering limitations. |
| R10 | OBS [audio-control implementation](https://github.com/obsproject/obs-studio/blob/master/libobs/obs-audio-controls.c), [audio-control header](https://github.com/obsproject/obs-studio/blob/master/libobs/obs-audio-controls.h), [mixer guide](https://obsproject.com/kb/audio-mixer-guide) — faders, meters and audio operation. |
| R11 | OBS [Advanced recording and multitrack audio](https://obsproject.com/kb/advanced-recording-guide-and-multi-track-audio) — recording track behavior. |
| R12 | OBS [Hardware encoding](https://obsproject.com/kb/hardware-encoding), NVIDIA [Video codec acceleration with FFmpeg](https://developer.nvidia.com/ffmpeg) — hardware encoder availability and platform capabilities; validate with actual drivers/module. |
| R13 | OBS [Encoder API](https://docs.obsproject.com/reference-encoders) and [Service API](https://docs.obsproject.com/reference-services) — encoder configuration and service binding. |
| R14 | Twitch [Video broadcast](https://dev.twitch.tv/docs/video-broadcast), [ingest endpoints](https://dev.twitch.tv/docs/video-broadcast/reference/ingest), [broadcasting guidelines](https://help.twitch.tv/s/article/broadcasting-guidelines?language=en_US) — stream transport and recommended profiles. |
| R15 | YouTube [Live encoder settings, bitrate and resolution](https://support.google.com/youtube/answer/2853702?hl=en) — target codec/profile settings. |
| R16 | OBS [encoder implementation](https://github.com/obsproject/obs-studio/blob/master/libobs/obs-encoder.c) — callback and packet delivery internals, starting point for multi-output encoder proof. |
| R17 | OBS [upstream stream settings frontend implementation](https://github.com/obsproject/obs-studio/blob/master/frontend/settings/OBSBasicSettings_Stream.cpp) — inspect service setup patterns, not UI to clone. |
| R18 | OBS [Output API](https://docs.obsproject.com/reference-outputs) — transport/output creation, encoder attachment, signals and stats. |
| R19 | Twitch [Simulcasting guidelines](https://help.twitch.tv/s/article/simulcasting-guidelines?language=en_US) — current simultaneous-broadcast requirements. |
| R20 | Twitch [OAuth token flows](https://dev.twitch.tv/docs/authentication/getting-tokens-oauth), [token validation](https://dev.twitch.tv/docs/authentication/validate-tokens/), [refresh](https://dev.twitch.tv/docs/authentication/refresh-tokens/), [API reference](https://dev.twitch.tv/docs/api/reference/) — approved authentication, scopes, Get Stream Key, metadata. |
| R21 | Twitch [EventSub WebSocket events](https://dev.twitch.tv/docs/eventsub/handling-websocket-events) — optional authorized events/chat and reconnect logic. |
| R22 | YouTube [Live streaming eligibility/enablement](https://support.google.com/youtube/answer/2907883), [encoder broadcast setup](https://support.google.com/youtube/answer/9854503?hl=en), [live streaming restrictions](https://support.google.com/youtube/answer/10364924) — qualification, workflow and restrictions. |
| R23 | Google [OAuth for installed/native apps](https://developers.google.com/identity/protocols/oauth2/native-app) — PKCE, system browser and desktop callback mechanisms. |
| R24 | YouTube Data API [Broadcasts/streams implementation](https://developers.google.com/youtube/data/live/guides/implementation/broadcasts-and-streams?hl=en), [liveStreams resource](https://developers.google.com/youtube/data/reference/rest/v3/liveStreams), [liveBroadcasts resource](https://developers.google.com/youtube/data/reference/rest/v3/liveBroadcasts) — binding, ingestion and event lifecycle. |
| R25 | YouTube [Data API quota calculator](https://developers.google.com/youtube/data/determine_quota_cost?hl=en) — actual method quota and limits; don't hard-code assumptions about approved quota. |
| R26 | YouTube [liveChatMessages.streamList](https://developers.google.com/youtube/data/reference/rest/v3/liveChatMessages/streamList?hl=es), [liveChatMessages.list](https://developers.google.com/youtube/data/reference/rest/v3/liveChatMessages/list) — optional documented chat transport. |
| R27 | TikTok [official LIVE Center OBS onboarding](https://livecenter.tiktok.com/activity/obs_onboarding) — official eligible-account server URL & stream key instructions for OBS/other streaming software. |
| R28 | TikTok [LIVE issues/eligibility](https://support.tiktok.com/en/live-gifts-wallet/tiktok-live/issues-with-tiktok-live?lang=en), [developer portal](https://developers.tiktok.com/), [developer guidelines](https://developers.tiktok.com/docs/en/our-guidelines-developer-guidelines); Streamlabs [partner integration announcement](https://support.streamlabs.com/hc/en-us/articles/24730717904795-Streamlabs-Announces-Integration-With-TikTok) is a third-party/partner example, not evidence of a general public TikTok LIVE API. |
| R29 | MediaMTX [Publish via RTMP](https://mediamtx.org/docs/publish/rtmp-clients), [Read via RTMP](https://mediamtx.org/docs/read/rtmp) — test-only local ingest and decoding. |
| R30 | OBS [Canvas API](https://docs.obsproject.com/reference-canvases) — current API documentation; verify availability and encoder binding feasibility at exact pinned tag. |
| R31 | OBS [FFmpeg muxer/replay source](https://github.com/obsproject/obs-studio/blob/master/plugins/obs-ffmpeg/obs-ffmpeg-mux.c) — mux/replay procedure and signal implementation. |
| R32 | OBS [Hybrid MP4](https://obsproject.com/kb/hybrid-mp4), [audio/video formats](https://obsproject.com/kb/audio-video-formats-guide/) — file integrity and format tradeoffs. |
| R33 | Microsoft [CryptProtectData (DPAPI)](https://learn.microsoft.com/en-us/windows/win32/api/dpapi/nf-dpapi-cryptprotectdata) — user-scoped encryption of local credentials. |
| R34 | OBS [repository](https://github.com/obsproject/obs-studio/) and [COPYING](https://github.com/obsproject/obs-studio/blob/master/COPYING), Qt [open-source LGPL obligations](https://www.qt.io/development/open-source-lgpl-obligations) and [licensing](https://doc.qt.io/QT-6/licensing.html), FFmpeg [legal information](https://ffmpeg.org/legal.html) — primary source for distribution review; verify exact build licenses and obligations. |
| R35 | OBS [Encoding performance troubleshooting](https://obsproject.com/kb/encoding-performance-troubleshooting), [Stream connection troubleshooting](https://obsproject.com/kb/stream-connection-troubleshooting) — profiling, saturation and network failures. |
| R36 | Qt [QQuickWindow](https://doc.qt.io/qt-6.8/qquickwindow.html), [ShaderEffect type](https://doc.qt.io/qt-6/qml-qtquick-shadereffect.html) — render loop, graphics context, shader/effect implementation boundaries. |

**Final rule:** GetUp wins by being a dependable media studio first, a beautiful interface second, then a measurably faster and more convenient product where engineering proves the improvement. Do not trade away the stream to beautify its controls.
