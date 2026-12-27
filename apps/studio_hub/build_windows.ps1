<#
.SYNOPSIS
    Packages Project a7C II — Cinema Lab Studio Hub v44.2 into a standalone Windows .exe via PyInstaller.

.DESCRIPTION
    Bundles launcher.py, server.py, hub_model.py, and static/ (HTML/CSS/JS) into
    a standalone Windows x64 executable with zero proprietary Sony firmware, keys, or .so payloads.
    Pass -OutDir to keep the source tree completely clean (outputs dist/, build/, spec/ under -OutDir).

.EXAMPLE
    .\build_windows.ps1
    .\build_windows.ps1 -OutDir ..\..\packaging_out
#>
[CmdletBinding()]
param(
    [string]$PythonExe = "python",
    [string]$OutDir = "",
    [string]$Name = "a7cii-studio-hub-windows-x64"
)

Set-StrictMode -Version Latest
$ErrorActionPreference = "Stop"

$HubDir = Split-Path -Parent $MyInvocation.MyCommand.Path
$RepoRoot = Split-Path -Parent (Split-Path -Parent $HubDir)
$ToolsDir = Join-Path $RepoRoot "tools"
$StaticDir = Join-Path $HubDir "static"
$TargetRoot = if ([string]::IsNullOrWhiteSpace($OutDir)) { $HubDir } else { [System.IO.Path]::GetFullPath($OutDir) }
$DistDir = Join-Path $TargetRoot "dist"
$BuildDir = Join-Path $TargetRoot "build"
$SpecDir = Join-Path $TargetRoot "spec"

New-Item -ItemType Directory -Force -Path $DistDir, $BuildDir, $SpecDir | Out-Null

Write-Host "Checking Python and PyInstaller..."
& $PythonExe -B -c "import PyInstaller; print('PyInstaller OK:', PyInstaller.__version__)"
if ($LASTEXITCODE -ne 0) {
    throw "PyInstaller check failed. Install with: pip install pyinstaller"
}

Push-Location $HubDir
try {
    & $PythonExe -B -m PyInstaller `
        --noconfirm `
        --clean `
        --onefile `
        --windowed `
        --icon "$(Join-Path $StaticDir 'studio.ico')" `
        --name "$Name" `
        --distpath "$DistDir" `
        --workpath "$BuildDir" `
        --specpath "$SpecDir" `
        --paths "$HubDir" `
        --paths "$ToolsDir" `
        --hidden-import "hub_model" `
        --hidden-import "server" `
        --hidden-import "lut_lab_api" `
        --hidden-import "lut_lab_generator" `
        --hidden-import "ipsx_cube_compiler" `
        --hidden-import "post_bridge_api" `
        --hidden-import "cinema_post_bridge" `
        --hidden-import "cinema_dng_packager" `
        --hidden-import "sd_profile_sync" `
        --hidden-import "forensics_analyzer" `
        --hidden-import "still_to_lut_cloner" `
        --hidden-import "production_report_and_vfx" `
        --hidden-import "spectral_bw_zone_luts" `
        --hidden-import "clean_media_organizer" `
        --hidden-import "sooc_recipe_studio" `
        --hidden-import "qr_labs_gen" `
        --add-data "${StaticDir};static" `
        --add-data "$(Join-Path $ToolsDir 'forensics_analyzer.py');tools" `
        --add-data "$(Join-Path $ToolsDir 'lut_lab_generator.py');tools" `
        --add-data "$(Join-Path $ToolsDir 'ipsx_cube_compiler.py');tools" `
        --add-data "$(Join-Path $ToolsDir 'cinema_post_bridge.py');tools" `
        --add-data "$(Join-Path $ToolsDir 'cinema_dng_packager.py');tools" `
        --add-data "$(Join-Path $ToolsDir 'sd_profile_sync.py');tools" `
        --add-data "$(Join-Path $ToolsDir 'still_to_lut_cloner.py');tools" `
        --add-data "$(Join-Path $ToolsDir 'production_report_and_vfx.py');tools" `
        --add-data "$(Join-Path $ToolsDir 'spectral_bw_zone_luts.py');tools" `
        --add-data "$(Join-Path $ToolsDir 'clean_media_organizer.py');tools" `
        --add-data "$(Join-Path $ToolsDir 'sooc_recipe_studio.py');tools" `
        --add-data "$(Join-Path $ToolsDir 'qr_labs_gen.py');tools" `
        (Join-Path $HubDir "launcher.py")
    if ($LASTEXITCODE -ne 0) {
        throw "PyInstaller build failed with exit code $LASTEXITCODE"
    }

    $ExePath = Join-Path $DistDir "$Name.exe"
    $Hash = (Get-FileHash -Path $ExePath -Algorithm SHA256).Hash.ToLowerInvariant()
    $SumPath = Join-Path $DistDir "SHA256SUMS.txt"
    "$Hash  $Name.exe" | Set-Content -Path $SumPath -Encoding ascii

    Write-Host ""
    Write-Host "Build succeeded: $ExePath"
    Write-Host "SHA-256: $Hash"
    Write-Host "Checksums written: $SumPath"
    Write-Host "Place beside your local project-a7cii checkout (or set A7CII_MOD_ROOT)."
}
finally {
    Pop-Location
}
