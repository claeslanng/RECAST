# Copies the freshly built SPECTRA.vst3 into the standard Windows VST3 folder.
# Run it from an *administrator* PowerShell (writing to Program Files needs admin):
#   Right-click the Start button > "Terminal (Admin)" or "Windows PowerShell (Admin)", then:
#   powershell -ExecutionPolicy Bypass -File "$env:USERPROFILE\Documents\SPECTRA\install.ps1"

$ErrorActionPreference = "Stop"
$src  = Join-Path $PSScriptRoot "build\SPECTRA_artefacts\Release\VST3\SPECTRA.vst3"
$vst3 = "C:\Program Files\Common Files\VST3"
$dest = Join-Path $vst3 "CLAES LANNG PLUGINS\SPECTRA.vst3"
$old  = Join-Path $vst3 "SPECTRA.vst3"   # location used by earlier builds

if (-not (Test-Path $src)) { throw "Build output not found at $src. Build first (see README.md)." }

$isAdmin = ([Security.Principal.WindowsPrincipal][Security.Principal.WindowsIdentity]::GetCurrent()).IsInRole(
    [Security.Principal.WindowsBuiltInRole]::Administrator)
if (-not $isAdmin) { throw "Please run this from an administrator PowerShell (see the comment at the top of this file)." }

if (Test-Path $old)  { Remove-Item $old -Recurse -Force; Write-Host "Removed the older copy at $old" }
New-Item -ItemType Directory -Force (Split-Path $dest) | Out-Null
if (Test-Path $dest) { Remove-Item $dest -Recurse -Force }
Copy-Item $src $dest -Recurse
Write-Host "Installed SPECTRA.vst3 to $dest"
Write-Host "In FL Studio: Options > Manage plugins > Find installed plugins, then add SPECTRA from the plugin list."
