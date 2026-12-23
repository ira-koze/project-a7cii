<#
.SYNOPSIS
    Packages Project a7C II — Cinema Lab Studio Hub v26.0 into a standalone Windows .exe via PyInstaller.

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
        --name "$Name" `
        --distpath "$DistDir" `
        --workpath "$BuildDir" `
        --specpath "$SpecDir" `
        --paths "$HubDir" `
        --hidden-import "hub_model" `
        --hidden-import "server" `
        --add-data "${StaticDir};static" `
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
