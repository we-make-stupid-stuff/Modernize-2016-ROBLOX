# Configure-All.ps1 - convenience: configure all three app projects via the
# root CMakePresets.json (folder-architecture.md 3.1). Not a build graph:
# no root build tree, no root cache, apps never configure into one tree.
$ErrorActionPreference = 'Stop'

# Production root is the parent of tools\. Quote everything: the production
# path contains spaces and '!'.
$root = (Resolve-Path -LiteralPath (Join-Path $PSScriptRoot '..')).Path

$apps = @(
    @{ Preset = 'robloxstudio-msvc-x64-debug'; SourceDir = 'RobloxStudio' },
    @{ Preset = 'robloxplayer-msvc-x64-debug'; SourceDir = 'RobloxPlayer' },
    @{ Preset = 'rccservice-msvc-x64-debug';   SourceDir = 'RCCService' }
)

foreach ($app in $apps) {
    $sourceDir = Join-Path $root $app.SourceDir
    Write-Host "Configuring $($app.SourceDir) (preset $($app.Preset)) ..."
    & cmake -S $sourceDir --preset $app.Preset
    if ($LASTEXITCODE -ne 0) {
        throw "CMake configure failed for $($app.SourceDir) (preset $($app.Preset)), exit code $LASTEXITCODE"
    }
}

Write-Host 'All three projects configured.'
