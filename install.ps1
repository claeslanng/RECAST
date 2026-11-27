# Copies the freshly built RECAST.vst3 into C:\Program Files\Common Files\VST3\CLAES LANNG PLUGINS\
# Run it from an *administrator* PowerShell (writing to Program Files needs admin):
#   Right-click the Start button > "Terminal (Admin)" or "Windows PowerShell (Admin)",
#   cd to this folder, then:  powershell -ExecutionPolicy Bypass -File .\install.ps1

$ErrorActionPreference = "Stop"
$src  = Join-Path $PSScriptRoot "build\RECAST_artefacts\Release\VST3\RECAST.vst3"
$vst3 = "C:\Program Files\Common Files\VST3"
$dest = Join-Path $vst3 "CLAES LANNG PLUGINS\RECAST.vst3"

# Earlier builds (named SPECTRA before v1.1.0). They share RECAST's plugin ID, so remove them
# to avoid FL Studio seeing the same plugin twice.
$old = @(
    (Join-Path $vst3 "SPECTRA.vst3"),
    (Join-Path $vst3 "CLAES LANNG PLUGINS\SPECTRA.vst3"),
    (Join-Path $vst3 "RECAST.vst3")
)

if (-not (Test-Path $src)) { throw "Build output not found at $src. Build first (see README.md)." }

$isAdmin = ([Security.Principal.WindowsPrincipal][Security.Principal.WindowsIdentity]::GetCurrent()).IsInRole(
    [Security.Principal.WindowsBuiltInRole]::Administrator)
if (-not $isAdmin) { throw "Please run this from an administrator PowerShell (see the comment at the top of this file)." }

foreach ($o in $old) {
    if (Test-Path $o) { Remove-Item $o -Recurse -Force; Write-Host "Removed older copy: $o" }
}
New-Item -ItemType Directory -Force (Split-Path $dest) | Out-Null
if (Test-Path $dest) { Remove-Item $dest -Recurse -Force }
Copy-Item $src $dest -Recurse
Write-Host "Installed RECAST.vst3 to $dest"
Write-Host "In FL Studio: Options > Manage plugins > Find installed plugins. Projects that used SPECTRA open with RECAST."
