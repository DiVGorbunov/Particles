<#
.SYNOPSIS
    Publishes the web build of the editor to GitHub Pages.
.DESCRIPTION
    Builds the web-release preset (skip with -NoBuild), then replaces the gh-pages branch of the
    remote with one commit holding just the page files. The branch keeps no history, so the
    ~20 MB .wasm of earlier deploys does not pile up in the repository.

    GitHub Pages serves that branch at https://<owner>.github.io/<repo>/ once the repository's
    Pages source is set to branch gh-pages, folder / (done once, see README).
#>
param(
    [switch]$NoBuild,
    [string]$Remote = 'origin',
    [string]$Branch = 'gh-pages'
)

$ErrorActionPreference = 'Stop'

$RepoRoot = Split-Path -Parent $PSScriptRoot
$BuildDir = Join-Path $RepoRoot 'build/web-release/bin'
# What the page loads; particles_editor.html and qtlogo.svg are Qt's defaults and unused.
$PageFiles = @('index.html', 'particles_editor.js', 'particles_editor.wasm', 'qtloader.js')

function Invoke-Git {
    & git @args
    if ($LASTEXITCODE -ne 0) { throw "git $($args -join ' ') failed ($LASTEXITCODE)" }
}

$remoteUrl = (Invoke-Git -C $RepoRoot remote get-url $Remote).Trim()
$sourceCommit = (Invoke-Git -C $RepoRoot rev-parse --short HEAD).Trim()
if (Invoke-Git -C $RepoRoot status --porcelain) {
    Write-Warning "The working tree has uncommitted changes: the page will not match commit $sourceCommit."
}

if (-not $NoBuild) {
    & (Join-Path $PSScriptRoot 'build-web.ps1') -Preset web-release
}
foreach ($file in $PageFiles) {
    if (-not (Test-Path (Join-Path $BuildDir $file))) {
        throw "$file not found in $BuildDir. Build first: tools/build-web.ps1"
    }
}

$staging = Join-Path ([IO.Path]::GetTempPath()) ('particles-pages-' + [guid]::NewGuid().ToString('N'))
New-Item -ItemType Directory -Path $staging | Out-Null
try {
    foreach ($file in $PageFiles) {
        Copy-Item (Join-Path $BuildDir $file) $staging
    }
    # Serve the files as they are, without a Jekyll pass.
    New-Item -ItemType File -Path (Join-Path $staging '.nojekyll') | Out-Null

    Invoke-Git -C $staging init -q
    Invoke-Git -C $staging symbolic-ref HEAD "refs/heads/$Branch"
    Invoke-Git -C $staging config core.autocrlf false
    # The deploy commit carries the same identity as the project's own commits.
    Invoke-Git -C $staging config user.name (Invoke-Git -C $RepoRoot config user.name).Trim()
    Invoke-Git -C $staging config user.email (Invoke-Git -C $RepoRoot config user.email).Trim()
    Invoke-Git -C $staging add -A
    Invoke-Git -C $staging commit -q -m "Deploy web build of $sourceCommit"
    Invoke-Git -C $staging push -q --force $remoteUrl "HEAD:refs/heads/$Branch"
}
finally {
    Remove-Item -Recurse -Force $staging
}

Write-Host ''
Write-Host "Published the build of $sourceCommit to $Remote/$Branch." -ForegroundColor Green
if ($remoteUrl -match 'github\.com[:/](?<owner>[^/]+)/(?<repo>[^/]+?)(\.git)?$') {
    Write-Host "Site: https://$($Matches.owner.ToLower()).github.io/$($Matches.repo)/ (updates in a minute or two)"
}
