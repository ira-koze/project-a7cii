<#
.SYNOPSIS
    Packages the Sony a7C II Desktop Loader GUI into a standalone Windows .exe using PyInstaller.

.DESCRIPTION
    Builds apps/desktop/dist/a7cii-loader.exe from a7cii_loader_gui.py and loader_model.py.
    Does NOT bundle any proprietary Sony firmware, keys, or .so payloads.

.EXAMPLE
    .\apps\desktop\build_windows.ps1
#>
[CmdletBinding()]
param(
    [string]$PythonExe = "python"
)

Set-StrictMode -Version Latest
$ErrorActionPreference = "Stop"

$DesktopDir = Split-Path -Parent $MyInvocation.MyCommand.Path
$RepoRoot = Resolve-Path (Join-Path $DesktopDir "..\..")

Write-Host "Checking Python and PyInstaller..."
& $PythonExe -B -c "import tkinter, PyInstaller; print('OK:', PyInstaller.__version__)"

Push-Location $DesktopDir
try {
    & $PythonExe -B -m PyInstaller `
        --noconfirm `
        --clean `
        --onefile `
        --windowed `
        --name "a7cii-loader" `
        --paths "$DesktopDir" `
        --hidden-import "loader_model" `
        "a7cii_loader_gui.py"

    Write-Host ""
    Write-Host "Build succeeded: $DesktopDir\dist\a7cii-loader.exe"
    Write-Host "Place next to your local tools/apply_a7cii_suite.py checkout (or set A7CII_MOD_ROOT)."
}
finally {
    Pop-Location
}
