# La Pallastrike: notes

Italian children's game (Ferrero / Artematica, 2008: "La Pallastrike sull'isola di Pasqua"), a 3D team ball game
made with Blitz3D. Port goal: runs on Windows 10/11 from a folder, at high resolutions, with nothing installed and
nothing written to Windows or its registry.

## The disc

- `La Pallastrike.iso` (MD5 e2f93bec7c2e256e32e8fe2a67cbfdf3): `setup.exe` (Inno Setup 5.1.10, MD5
  cf6ee5a073ef40367145cf8750aefe43) + `setup-1.bin`, `setup-2.bin`; `DirectX\` (the DirectX 9.0c redistributable),
  `Codec\` (WMV9 VCM codec: wmv9vcm.dll into System32, Drivers32 registry entry), `Leggimi.txt`.
- `tools/build.py` reads the three setup files from the ISO with 7-Zip and the installer's `{app}` files with
  innoextract; setup.exe, DXSETUP and the codec's INF never run.

## The program

- `LaPallastrike.exe` (MD5 322dcb535de2428868be7f207891c479, PE time stamp 0x46a7a44c, image base 0x10000000): the
  Blitz3D runtime (DirectDraw 7 / Direct3D 7, DirectInput 7, FMOD for sound, DirectShow multimedia streams for the
  movies, d3dxof for .x files) with the game's compiled code in RCDATA resource 1111. The same runtime build as
  "Stra cars.exe" of Gli Straspeed (Straspeed Revived): gfx-mode global at 0x10131260 (1 scaled window, 2 window,
  3 full screen).
- `tools/blitz_link.py` links resource 1111 into `decomp/game/code.bin` + `symbols.tsv` (4150 symbols, 164 runtime
  commands); `tools/bdis.py <name|addr>` disassembles it with names, `tools/callers.py <name>` lists the functions
  calling a runtime command; `tools/disasm.py` disassembles the runtime itself.
- One userlib: `api_SetWindowPos` (user32 SetWindowPos), loaded by `__bbLoadLibs` with LoadLibrary/GetProcAddress.
- Files, all by relative paths from the current folder (the port sets it to the game's folder):
  `dati\inizio.mnz` (start page's choice: sceltareso 0..4, ombra_attiva, bloom_attivo, qualita_grafica 0..2,
  volume_music), `dati\salva.mnz` (the saved game), `dati\log.txt` / `log1.txt` (the game's own logs),
  `script\*.mnz` (tuning, layouts of the pages), `script\full.mnz` (0 full screen, 1 window; debug text; outline).

### Start-up

1. `Graphics 400,300,16,6` (window, auto-suspend), AppTitle, `api_SetWindowPos(apphwnd, HWND_TOPMOST, ...,
   SWP_NOSIZE|SWP_NOMOVE|SWP_NOREDRAW|SWP_FRAMECHANGED)`: the start page (FUN `_729` at 0x100097cb). Resolution
   buttons, effects (Bassi/Medi/Alti), OK; layout from `script\interfaccia_inizio.mnz`; keys and the choice saved to
   `dati\inizio.mnz`.
2. `Graphics3D w,h,depth,mode` (0x10003ac6): w,h from sceltareso (640x480, 800x600, 1024x768, 1280x960, 1600x1200),
   depth 16 with low effects else 0 (Blitz3D then takes the first enumerated mode of that size: 16-bit), mode 1
   (full screen) or 3 with full.mnz = 1.
3. Movies `grafica_2d\video\intro.avi`, then the menu (2D pictures drawn as 3D quads, fonts from
   `font_new\font_<width>`).

The start page's button loop stops at index 2 (`cmp dword ptr [ebp-0x38], 2` at 0x1000a2ba, encoded
`81 7D C8 02 00 00 00`), so only 640/800/1024 are offered, and interfaccia_inizio.mnz places the 1280 and 1600
buttons over the others; everything else (sizes, fonts, pictures for 1280 and 1600) is in the game. The Opzioni page
offers 640/800/1024 too (saved for the next start).

### Movies

`grafica_2d\video\*.avi` (16 files): Windows Media Video 9 (WMV3) 640x480 at 12-25 fps, PCM 44.1 kHz stereo.
OpenMovie fails → RuntimeError "video mancante o errato". Space, Enter, Esc or a click skip a movie.
`inizio.avi` (88 s) plays before the first match.

### Windowed mouse in the runtime

The window procedure (0x1003b8xx): WM_MOUSEMOVE in mode 3 reads GetCursorPos; in mode 1 (scaled window) it scales
lParam by the canvas size over GetClientRect; in mode 2 (plain window, the start page) it takes lParam as the
game's pixels. Window size for a windowed mode (0x1003d6c7): SetWindowLong(style 0x10ca0000), SetWindowPos(frame
changed), GetWindowRect - GetClientRect = frame, MoveWindow centred. Flip in a window copies the client area's size
of the back buffer to the primary at the client's screen position.

## What the original does to Windows, and what the port does instead

| Original | Port |
|---|---|
| installer: WMV9 VCM codec into System32 + HKLM Drivers32, DirectX redistributable, Start menu and Desktop links | nothing installed; the movies play with Windows' own Media Foundation (AVI source, WMV decoder) |
| DirectInput records the program under HKCU\...\MediaProperties\PrivateProperties\DirectInput | input.c: DirectInput of our own (raw input, XInput pads as joysticks) |
| SPI_SETFONTSMOOTHING off / on around its fonts (for all of Windows) | ignored; fonts asked unsmoothed per font |
| exclusive full screen, display mode changed (640x480..1600x1200, 16-bit) | borderless window over the monitor, desktop mode kept, 32-bit, 3D drawn at the monitor's size |
| start window always on top (userlib SetWindowPos HWND_TOPMOST) | not on top (GetProcAddress hook) |
| Extra page: copies wallpapers, screen saver installers and icons into folders on the Desktop | the folders go to `<game>\Extra\` (files.c) |

## The port (wrapper/src → ddraw.dll)

From the Skatenini Revived wrapper (DirectDraw 7 / Direct3D 7 on Direct3D 9Ex, DirectInput, multimedia stream on
Media Foundation, test mode), with:

- game.c: the start page shown larger (`[display] start_scale`, 0 = whole multiple near 3/5 of the work area):
  MoveWindow hook enlarges the window and records the mode size; GetClientRect hook answers the mode size (the
  runtime's Flip copies that much); the window procedure is subclassed to scale WM_MOUSEMOVE back; dd7_ddraw.c
  shows the primary Blt over the whole client area (`game_scaled_window`). GetProcAddress hook gives the userlib
  our SetWindowPos (topmost dropped). Five modes enumerated.
- startpage.c: `[display] all_resolutions=1`: LockResource hook hands the runtime a copy of resource 1111 with the
  loop's limit 4 (original bytes checked first), CreateFileA hook reads `Revived\interfaccia_inizio.mnz`
  (build.py: the original with the 1280 button at 120,118 and the 1600 button at 206,118, right of "Risoluzione").
- dd7_ddraw.c: `[display] true_color=1` runs 16-bit modes as 32-bit (the runtime follows the primary's format).
- dd7_ddraw.c / gpu9.c: the glow (bloom_attivo, `_fupdateblur`) does CopyRect from the back buffer into a
  1024x1024 TextureBuffer every frame. Done in memory that read the whole target back from the GPU and converted
  a million pixels: 130 ms a frame at 1600x1200. `tex_from_target` copies with StretchRect into a render target
  texture beside the game's texture (drawn from until the next upload; Lock reads it back): 25 ms, the game's own
  40 fps.
- movie.c: plays the AVIs directly (MF reads AVI + WMV3 on Windows 10/11); a `.mp4` beside an AVI wins.
- build.py: a new folder gets `dati\inizio.mnz` = 1600x1200, shadows, bloom, high effects; existing settings,
  saves and logs are never replaced.

## Tests

`pwsh -File tools/run_test.ps1 -Seconds 60 -Frames 3 -Events "..."`: framed window behind the others, never
activated, sound silenced, input from the script (game pixels of the current mode); frames in `scratch\frames`,
sheet in `scratch\sheet.png`; registry, font smoothing and Desktop checks. `PLS_TEST_SCALE=2` tests the scaled
start page; `PLS_TRACE_AT=<ms>` traces one frame's draws and Blts.

Route at 1024x768 (start page: 1024 at 200,80, 1600 at 246,133, OK at 350,260):
`3:move:200,80 4:click:200,80 6:move:350,260 7:click:350,260 10:key:space 18:move:296,258 19:click:296,258
23:move:448,390 24:click:448,390 28:move:698,102 29:click:698,102 33:move:288,672 34:click:288,672 38:key:space`
(Nuova partita, Principiante, Gioca, Yammo, skip inizio.avi; the match starts at ~40 s). Other places (1024x768):
Opzioni 327,320, Extra 700,320 (wallpapers 296,583 / 296,623, screen saver 511,623, icons 727,623; the page takes
clicks after ~14 s), Esci 731,624 then "Sì, voglio uscire" 512,382. At 1600x1200 multiply by 1.5625.
In-match keys: arrows move/turn, A pass, S shoot.
