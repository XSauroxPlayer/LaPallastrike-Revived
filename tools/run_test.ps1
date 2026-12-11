# Background test run of game\LaPallastrike.exe: a framed window behind the others that is never activated, no sound, the
# real mouse and keyboard unused (wrapper/src/test.c), so the PC stays usable. The port saves the picture it shows
# every -Frames seconds in scratch\frames; a contact sheet goes to scratch\sheet.png. Prints the end of the run, any
# crash, the port's log, and checks that nothing was written to the registry.
# Usage: pwsh -File tools/run_test.ps1 [-Seconds 40] [-Frames 3] [-Events "10:key:esc 15:click:320,240"] [-Level 2]
#        [-Set "display.stretch=1"] [-Grep regex] [-GameDir dist\LaPallastrike] [-Sample 5]
# -Sample n: logs where the game's main thread is every n seconds (a hang or a busy loop).
# -Events: <s>:click:<x>,<y> | <s>:rclick:<x>,<y> | <s>:move:<x>,<y> | <s>:key:<name>[:<ms>] | <s>:down:<name> |
#          <s>:up:<name> | <s>:type:<text>   (x, y in the game's pixels)
# -Set: "section.key=value ..." written to PallastrikeRevived.ini for this run only (restored afterwards).
param([int]$Seconds = 40, [double]$Frames = 3, [string]$Events = "", [int]$Level = 2, [string]$Set = "",
      [string]$Grep = "", [string]$GameDir = "", [int]$Sample = 0)
$root = Split-Path -Parent $PSScriptRoot
$game = if ($GameDir) { (Resolve-Path $GameDir).Path } else { Join-Path $root "game" }
$exe = Join-Path $game "LaPallastrike.exe"
$ini = Join-Path $game "PallastrikeRevived.ini"
$log = Join-Path $game "PallastrikeRevived.log"
$frameDir = Join-Path $root "scratch\frames"
if (Get-Process LaPallastrike -ErrorAction SilentlyContinue) { "LaPallastrike.exe is already running (the user may be playing): not starting"; exit 1 }

$saved = if (Test-Path $ini) { Get-Content $ini -Raw } else { $null }
if ($Set) {
    Add-Type -Namespace W -Name P -MemberDefinition '[DllImport("kernel32.dll")] public static extern bool WritePrivateProfileString(string s, string k, string v, string f);'
    foreach ($kv in ($Set -split " " | Where-Object { $_ })) {
        $k, $v = $kv -split "=", 2
        $sec, $key = $k -split "\.", 2
        [W.P]::WritePrivateProfileString($sec, $key, $v, $ini) | Out-Null
    }
}
Add-Type -Namespace W -Name F -MemberDefinition '[DllImport("user32.dll")] static extern bool SystemParametersInfoA(uint a, uint u, out int v, uint w); public static int Smoothing() { int v; SystemParametersInfoA(0x4a, 0, out v, 0); return v; }'
$smoothBefore = [W.F]::Smoothing()
$regBefore = (reg.exe query "HKCU\System\CurrentControlSet\Control\MediaProperties\PrivateProperties\DirectInput" /s 2>$null | Select-String -SimpleMatch "LAPALLASTRIKE.EXE").Count

$env:PLS_TEST = "1"
$env:PLS_SAMPLE = $Sample
$env:PLS_INPUT = $Events
$env:PLS_LOG_LEVEL = $Level
$env:PLS_FRAMES = $Frames
$env:PLS_FRAMES_DIR = $frameDir
Remove-Item $frameDir -Recurse -ErrorAction SilentlyContinue
New-Item -ItemType Directory -Force $frameDir | Out-Null
$t0 = Get-Date
$p = Start-Process -FilePath $exe -WorkingDirectory $game -PassThru
if (-not $p.WaitForExit($Seconds * 1000)) {
    $p.Refresh(); "game still running after $Seconds s ({0:n1} s of CPU): closing it" -f $p.TotalProcessorTime.TotalSeconds
    Stop-Process -Id $p.Id -Force
} else { "game exited after {0:n1} s with code 0x{1:X8}" -f ((Get-Date) - $t0).TotalSeconds, $p.ExitCode }
Start-Sleep -Seconds 1
if ($null -ne $saved) { Set-Content -Path $ini -Value $saved -NoNewline }

Get-WinEvent -FilterHashtable @{ LogName = 'Application'; Id = 1000; StartTime = $t0 } -ErrorAction SilentlyContinue |
    Where-Object { $_.Message -match 'LaPallastrike.exe' } | ForEach-Object { "CRASH: " + (($_.Message -split "`n")[0..6] -join " | ") }
python (Join-Path $PSScriptRoot "sheet.py") $frameDir (Join-Path $root "scratch\sheet.png")

"---- registry"
# font smoothing: the runtime turns it off for the whole of Windows (files.c keeps it)
if ([W.F]::Smoothing() -ne $smoothBefore) { "CHANGED: Windows' font smoothing" }
$regAfter = (reg.exe query "HKCU\System\CurrentControlSet\Control\MediaProperties\PrivateProperties\DirectInput" /s 2>$null | Select-String -SimpleMatch "LAPALLASTRIKE.EXE").Count
if ($regAfter -gt $regBefore) { "WRITTEN: DirectInput's MediaProperties entry for LAPALLASTRIKE.EXE" } else { "no DirectInput entry written" }
$desk = [Environment]::GetFolderPath("Desktop")
foreach ($d in "WallPaper_1024", "WallPaper_800", "ScreenSaver", "Icone La Pallastrike") { if (Test-Path (Join-Path $desk $d)) { "WRITTEN: Desktop\$d" } }

if (Test-Path $log) {
    "---- PallastrikeRevived.log"
    $lines = Get-Content $log
    if ($Grep) { $lines = $lines | Select-String $Grep }
    $lines | Select-Object -First 200
}
