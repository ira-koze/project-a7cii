<#
.SYNOPSIS
    Packages Project a7C II — Cinema Lab Studio Hub into a standalone Windows .exe via PyInstaller.

.DESCRIPTION
    Bundles launcher.py, server.py, hub_model.py, and static/ (HTML/CSS/JS) into
    dist\a7cii-studio-hub.exe. Zero proprietary Sony firmware, keys, or .so payloads are bundled.

.EXAMPLE
    .\build_windows.ps1
#>
[CmdletBinding()]
param(
    [string]$PythonExe = "python"
)

Set-StrictMode -Version Latest
$ErrorActionPreference = "Stop"

$HubDir = Split-Path -Parent $MyInvocation.MyCommand.Path

Write-Host "Checking Python and PyInstaller..."
& $PythonExe -B -c "import PyInstaller; print('PyInstaller OK:', PyInstaller.__version__)"

Push-Location $HubDir
try {
    & $PythonExe -B -m PyInstaller `
        --noconfirm `
        --clean `
        --onefile `
        --windowed `
        --name "a7cii-studio-hub" `
        --paths "$HubDir" `
        --hidden-import "hub_model" `
        --hidden-import "server" `
        --add-data "static;static" `
        "launcher.py"

    Write-Host ""
    Write-Host "Build succeeded: $HubDir\dist\a7cii-studio-hub.exe"
    Write-Host "Place beside your local project-a7cii checkout (or set A7CII_MOD_ROOT)."
}
finally {
    Pop-Location
}
