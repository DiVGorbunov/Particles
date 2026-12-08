<#
.SYNOPSIS
    Dot-source to get the toolchain from .deps on PATH in the current shell:
        . tools/env.ps1
    Adds CMake/Ninja from .deps/venv and the Emscripten environment from .deps/emsdk.
#>

$RepoRoot = Split-Path -Parent $PSScriptRoot
$Deps = Join-Path $RepoRoot '.deps'
$VenvScripts = Join-Path $Deps 'venv\Scripts'
$EmsdkEnv = Join-Path $Deps 'emsdk\emsdk_env.ps1'

if (-not (Test-Path (Join-Path $VenvScripts 'cmake.exe')) -or -not (Test-Path $EmsdkEnv)) {
    throw "Toolchain not found in $Deps. Run tools/bootstrap.ps1 first."
}

# Sets EMSDK, EM_CONFIG, EMSDK_PYTHON, EMSDK_NODE and PATH for this process.
$env:EMSDK_QUIET = '1'
& $EmsdkEnv | Out-Null
$env:PATH = "$VenvScripts;$env:PATH"
