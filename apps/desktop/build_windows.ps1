<#
.SYNOPSIS
    Packages the Sony a7C II Desktop Loader GUI into a standalone Windows .exe using PyInstaller.

.DESCRIPTION
    Builds apps/desktop/dist/a7cii-loader.exe from a7cii_loader_gui.py and loader_model.py.
    Does NOT bundle any proprietary Sony firmware, keys, or .so payloads.

.EXAMPLE
    .\apps\desktop\build_windows.ps1
    .\apps\desktop\build_windows.ps1 -OutDir ..\..\packaging_out
#>
[CmdletBinding()]
param(
    [string]$PythonExe = "python",
    [string]$OutDir = ""
)

Set-StrictMode -Version Latest
$ErrorActionPreference = "Stop"

$DesktopDir = Split-Path -Parent $MyInvocation.MyCommand.Path
$RepoRoot = Resolve-Path (Join-Path $DesktopDir "..\..")
$TargetRoot = if ([string]::IsNullOrWhiteSpace($OutDir)) { $DesktopDir } else { [System.IO.Path]::GetFullPath($OutDir) }
$DistDir = Join-Path $TargetRoot "dist"
$BuildDir = Join-Path $TargetRoot "build"
$SpecDir = Join-Path $TargetRoot "spec"

New-Item -ItemType Directory -Force -Path $DistDir, $BuildDir, $SpecDir | Out-Null

Write-Host "Checking Python and PyInstaller..."
& $PythonExe -B -c "import tkinter, PyInstaller; print('OK:', PyInstaller.__version__)"
if ($LASTEXITCODE -ne 0) {
    throw "Python / tkinter / PyInstaller check failed with exit code $LASTEXITCODE"
}

Push-Location $DesktopDir
try {
    & $PythonExe -B -m PyInstaller `
        --noconfirm `
        --clean `
        --onefile `
        --windowed `
        --name "a7cii-loader" `
        --distpath "$DistDir" `
        --workpath "$BuildDir" `
        --specpath "$SpecDir" `
        --paths "$DesktopDir" `
        --hidden-import "loader_model" `
        "a7cii_loader_gui.py"
    if ($LASTEXITCODE -ne 0) {
        throw "PyInstaller build failed with exit code $LASTEXITCODE"
    }

    $ExePath = Join-Path $DistDir "a7cii-loader.exe"
    Write-Host ""
    Write-Host "Build succeeded: $ExePath"
    Write-Host "Place next to your local tools/apply_a7cii_suite.py checkout (or set A7CII_MOD_ROOT)."
}
finally {
    Pop-Location
}
