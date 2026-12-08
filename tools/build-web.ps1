<#
.SYNOPSIS
    Configures and builds the web (Qt for WebAssembly) version of the editor.
    Output: build/<preset>/bin (index.html, particles_editor.js/.wasm, qtloader.js).
#>
param(
    [ValidateSet('web-release', 'web-debug')]
    [string]$Preset = 'web-release'
)

$ErrorActionPreference = 'Stop'

. (Join-Path $PSScriptRoot 'env.ps1')

$RepoRoot = Split-Path -Parent $PSScriptRoot
Push-Location $RepoRoot
try {
    cmake --preset $Preset
    if ($LASTEXITCODE -ne 0) { throw "CMake configure failed ($LASTEXITCODE)" }

    cmake --build --preset $Preset
    if ($LASTEXITCODE -ne 0) { throw "Build failed ($LASTEXITCODE)" }
}
finally {
    Pop-Location
}

Write-Host ''
Write-Host "Built: build/$Preset/bin" -ForegroundColor Green
Write-Host "Run:   python tools/serve.py --preset $Preset"
