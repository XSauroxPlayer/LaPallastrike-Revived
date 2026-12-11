# Builds the playable release: the game folder from the original CD plus our ddraw.dll, settings and readme.
# Usage: powershell -ExecutionPolicy Bypass -File tools/make_dist.ps1 [-Src "path\to\La Pallastrike.iso (or folder, ZIP)"]
# Writes dist\LaPallastrike\ and dist\LaPallastrike-Revived.zip. Needs Python 3, 7-Zip, innoextract (deps\) and
# Visual Studio 2022 (C++).
param([string]$Src = "")
$ErrorActionPreference = "Stop"

$root = Split-Path -Parent $PSScriptRoot
$dist = Join-Path $root "dist"
$game = Join-Path $dist "LaPallastrike"
$zip = Join-Path $dist "LaPallastrike-Revived.zip"
$sevenZip = "$env:ProgramFiles\7-Zip\7z.exe"
if (-not (Test-Path $sevenZip)) { throw "7-Zip not found: $sevenZip" }

& (Join-Path $root "build.bat")
if ($LASTEXITCODE) { throw "build failed" }

Remove-Item $dist -Recurse -Force -ErrorAction SilentlyContinue
$srcArgs = @()
if ($Src) { $srcArgs += "--src", $Src }
python (Join-Path $root "tools\build.py") @srcArgs --out $game
if ($LASTEXITCODE) { throw "tools\build.py failed" }

# Everything the game needs (the movies play with Windows' own Media Foundation: nothing else to ship).
foreach ($f in "LaPallastrike.exe", "ddraw.dll", "PallastrikeRevived.ini", "README-Revived.txt",
               "Revived\interfaccia_inizio.mnz", "dati\inizio.mnz", "dati\salva.mnz", "script\full.mnz",
               "grafica_2d\video\intro.avi", "grafica_2d\video\inizio.avi", "grafica_2d\contenuti\yammo.ico",
               "font_new\font_1600\font0.bmp", "grafica_3d\arena\arena_0\ArenaDay01_ALL.b3d", "audio\Menu.ogg") {
    if (-not (Test-Path (Join-Path $game $f))) { throw "$f missing from $game" }
}
# Nothing of anyone's play: the folder is made from the installer's files only, but check (the port's log, the
# Extra page's copies).
$personal = @(Get-ChildItem $game -Recurse -File -Filter PallastrikeRevived.log) +
            @(Get-ChildItem $game -Directory -Filter Extra | Where-Object { $_.Parent.FullName -eq $game })
if ($personal.Count) { throw "not for the release: $($personal.FullName -join ', ')" }

& $sevenZip a -tzip -mx=7 $zip $game | Out-Null
if ($LASTEXITCODE) { throw "zip failed" }
Write-Output "$zip ($([math]::Round((Get-Item $zip).Length / 1MB, 1)) MB)"
