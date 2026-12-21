# GetUp

Native Windows streaming studio on an embedded, pinned libobs. Early development: only the engine probe and a log-redaction library exist; there is no UI yet. See `PLAN.md`, `DESIGN.md` and `docs/progress.md`.

## Build (Windows 11 x64, validated 2026-12-21)

Requires Visual Studio 2026 Build Tools (MSVC v143 14.44, ATL, Windows SDK 10.0.26100) and CMake >= 3.28 (4.4.6 used).

```powershell
git clone --recursive <repo> GetUp; cd GetUp
# 1. Stock OBS 33.0.3 (about 16 minutes on the validation machine; downloads obs-deps, Qt6, CEF)
Push-Location third_party/obs-studio
cmake --preset windows-x64
cmake --build --preset windows-x64
Pop-Location
# 2. GetUp
cmake --preset windows-x64-release
powershell -File scripts/stage-runtime.ps1 -Out out/windows-x64-release/stage
cmake --build --preset windows-x64-release
ctest --test-dir out/windows-x64-release -C RelWithDebInfo --output-on-failure
```

Licensing is not audited yet (PLAN.md 13.2).
