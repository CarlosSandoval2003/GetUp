# Collects the allowlisted OBS runtime into an app-local root (PLAN.md 1.3 / 1.4).
# Idempotent. Never touches an installed OBS. Usage:
#   pwsh scripts/stage-runtime.ps1 -Out out/windows-x64-release/stage
param(
  [Parameter(Mandatory)][string]$Out,
  [string]$ObsBuild,
  [string]$Config = 'RelWithDebInfo'
)
$ErrorActionPreference = 'Stop'
# $PSScriptRoot is empty inside param defaults on Windows PowerShell 5.1, so default here.
if (-not $ObsBuild) { $ObsBuild = Join-Path (Split-Path -Parent $MyInvocation.MyCommand.Path) '..\third_party\obs-studio\build_x64' }
$rd = Join-Path $ObsBuild "rundir\$Config"
if (-not (Test-Path (Join-Path $rd 'bin\64bit\obs.dll'))) { throw "OBS runtime not found at $rd. Build OBS first." }

# Allowlist (PLAN 1.4). Browser, vst, aja, decklink, webrtc, websocket, vlc are deliberately absent.
$modules = 'image-source','obs-ffmpeg','obs-filters','obs-outputs','obs-text','obs-transitions','obs-x264',
           'obs-nvenc','obs-qsv11','rtmp-services','win-capture','win-dshow','win-wasapi'

function Copy-Tree($src, $dst, [string[]]$excludeDirs = @(), [string[]]$excludeFiles = @()) {
  $a = @($src, $dst, '/E', '/XO', '/NFL', '/NDL', '/NJH', '/NJS', '/NP')
  if ($excludeDirs) { $a += '/XD'; $a += $excludeDirs }
  if ($excludeFiles) { $a += '/XF'; $a += $excludeFiles }
  & robocopy @a | Out-Null
  if ($LASTEXITCODE -ge 8) { throw "robocopy failed ($LASTEXITCODE): $src" }
}

# Engine DLLs + FFmpeg/x264/curl deps. No Qt, no OBS frontend executable (GetUp has its own UI).
Copy-Tree (Join-Path $rd 'bin\64bit') (Join-Path $Out 'bin\64bit') `
  -excludeDirs 'iconengines','imageformats','platforms','styles' `
  -excludeFiles 'obs64.exe','obs64.pdb','Qt6*.dll','obs-frontend-api.*','obs-scripting.*','lua51.dll','datachannel.dll' # the last one is of obs-webrtc
Copy-Tree (Join-Path $rd 'data') (Join-Path $Out 'data') -excludeDirs 'obs-scripting','obs-studio'
foreach ($m in $modules) {
  $s = Join-Path $rd "core\$m"
  if (-not (Test-Path $s)) { throw "Allowlisted module missing in OBS build: $m" }
  Copy-Tree $s (Join-Path $Out "core\$m") -excludeFiles 'placeholder.png' # OBS's logo; src/app/CMakeLists.txt puts GetUp's picture
}
$LASTEXITCODE = 0
"Staged $($modules.Count) modules + engine to $Out"
