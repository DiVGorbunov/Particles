<#
.SYNOPSIS
    Installs the build dependencies into <repo>/.deps (no admin rights, nothing system-wide).

.DESCRIPTION
    - .deps/venv   Python venv with CMake, Ninja and aqtinstall (tools/requirements.txt)
    - .deps/Qt     Qt for WebAssembly + the matching desktop Qt (host tools: moc, rcc, ...)
    - .deps/emsdk  Emscripten SDK at the version this Qt release is built with

    Safe to re-run: installed parts are skipped.
    When bumping versions, also update the paths in CMakePresets.json.

    Requires: Python 3.9+ and git on PATH. Downloads about 2.5 GB.
#>
param(
    [string]$QtVersion = '6.10.3',
    [string]$QtHostArch = 'win64_msvc2022_64',
    [string]$QtHostDir = 'msvc2022_64',
    [string]$QtWasmArch = 'wasm_singlethread',
    # Must match QT_EMCC_RECOMMENDED_VERSION of the Qt release above.
    [string]$EmsdkVersion = '4.0.7'
)

$ErrorActionPreference = 'Stop'

$RepoRoot = Split-Path -Parent $PSScriptRoot
$Deps = Join-Path $RepoRoot '.deps'
$Venv = Join-Path $Deps 'venv'
$QtRoot = Join-Path $Deps 'Qt'
$Emsdk = Join-Path $Deps 'emsdk'

function Invoke-Checked {
    param([string]$Description, [scriptblock]$Command)
    Write-Host "==> $Description" -ForegroundColor Cyan
    # Run from .deps so tool side files (e.g. aqtinstall.log) stay out of the repo.
    Push-Location $Deps
    try { & $Command } finally { Pop-Location }
    if ($LASTEXITCODE -ne 0) {
        throw "$Description failed with exit code $LASTEXITCODE"
    }
}

New-Item -ItemType Directory -Force $Deps | Out-Null

# 1. Python venv with CMake, Ninja, aqtinstall
$VenvPython = Join-Path $Venv 'Scripts\python.exe'
if (-not (Test-Path $VenvPython)) {
    Invoke-Checked 'Creating Python venv' { python -m venv $Venv }
}
Invoke-Checked 'Installing CMake, Ninja, aqtinstall' {
    & $VenvPython -m pip install --quiet --disable-pip-version-check -r (Join-Path $PSScriptRoot 'requirements.txt')
}
$Aqt = Join-Path $Venv 'Scripts\aqt.exe'

# 2. Qt: desktop (host tools, later also the desktop editor) + WebAssembly
if (-not (Test-Path (Join-Path $QtRoot "$QtVersion\$QtHostDir\bin\moc.exe"))) {
    Invoke-Checked "Installing Qt $QtVersion $QtHostArch" {
        & $Aqt install-qt windows desktop $QtVersion $QtHostArch -O $QtRoot
    }
}
else {
    Write-Host "==> Qt $QtVersion $QtHostArch already installed" -ForegroundColor DarkGray
}

if (-not (Test-Path (Join-Path $QtRoot "$QtVersion\$QtWasmArch\lib\cmake\Qt6\qt.toolchain.cmake"))) {
    Invoke-Checked "Installing Qt $QtVersion $QtWasmArch" {
        & $Aqt install-qt all_os wasm $QtVersion $QtWasmArch -O $QtRoot
    }
}
else {
    Write-Host "==> Qt $QtVersion $QtWasmArch already installed" -ForegroundColor DarkGray
}

# 3. Emscripten SDK
if (-not (Test-Path (Join-Path $Emsdk 'emsdk.bat'))) {
    Invoke-Checked 'Cloning emsdk' {
        git clone --depth 1 https://github.com/emscripten-core/emsdk.git $Emsdk
    }
}
$EmsdkBat = Join-Path $Emsdk 'emsdk.bat'
Invoke-Checked "Installing Emscripten $EmsdkVersion" { & $EmsdkBat install $EmsdkVersion }
Invoke-Checked "Activating Emscripten $EmsdkVersion" { & $EmsdkBat activate $EmsdkVersion }

Write-Host ''
Write-Host 'Dependencies are ready. Next:' -ForegroundColor Green
Write-Host '  powershell -ExecutionPolicy Bypass -File tools/build-web.ps1'
Write-Host '  python tools/serve.py'
