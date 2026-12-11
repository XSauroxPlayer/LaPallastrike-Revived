# La Pallastrike Revived

*[Leggi in italiano](README.it.md)*

[![Support me on Ko-fi](https://ko-fi.com/img/githubbutton_sm.svg)](https://ko-fi.com/xsauroxplayer)

![The first match at 1600x1200](docs/screenshot.png)

**La Pallastrike sull'isola di Pasqua** (2008), the Italian children's 3D team ball game, now runs on Windows 10
and 11 from a folder, at up to 1600x1200 and drawn at your monitor's resolution.

The game is made with Blitz3D for DirectX 7 (DirectDraw and Direct3D 7, DirectInput 7, DirectShow movies). This
project gives it a new `ddraw.dll`: DirectDraw and Direct3D 7 written on top of Direct3D 9, its own DirectInput and
a movie player on Media Foundation. The game's executable stays unchanged; Windows loads the DLL beside it.

## Play

1. Download `LaPallastrike-Revived.zip` from the [Releases](../../releases) page and extract it.
2. Run `LaPallastrike\LaPallastrike.exe`.
3. The first window picks the resolution and the effects: 1600x1200 and Alti look best; press OK.

No installation, no CD, no administrator rights, and nothing is written to the registry. Saves, settings and logs
stay in the game's folder.

## What it fixes

- **No installation.** The CD's setup, its DirectX package and the WMV9 codec it put in System32 are not needed:
  the game is the folder it would have installed.
- **Movies.** The intro and the cut scenes (Windows Media Video 9 in AVI files) play through Media Foundation,
  Windows' own, with their sound; no codec to install.
- **High resolutions.** The game has pictures and fonts for 1280x960 and 1600x1200 too, but its first window
  offered only up to 1024x768: the port shows all five. Whatever you pick, the 3D is drawn at the size it is shown
  at, and 16-bit colour (low effects) becomes 32-bit, without banding.
- **Graphics.** The new renderer implements what Blitz3D uses of DirectDraw and Direct3D 7 and draws it with
  Direct3D 9: shadows, the bloom glow, the menus and the HUD.
- **Full screen.** A borderless window over the monitor, without changing the screen mode; Alt+Tab works. The
  picture keeps its 4:3 shape and the mouse follows it. It can also run in a window. The small first window is
  shown larger, and no longer stays on top of every other window.
- **Keyboard, mouse and controllers.** The port answers DirectInput with devices of its own, so Windows'
  DirectInput does not record the game in the registry. Xbox and compatible controllers (XInput) work as the
  game's joystick (turn on "Rilevamento joystick" in Opzioni).
- **Windows left alone.** The game switched off Windows' font smoothing, and its Extra page copied wallpapers,
  the screensaver's setup and icons to the Desktop. Font smoothing is left as it is; the copies go to the `Extra`
  folder beside the game.

## Settings

`PallastrikeRevived.ini`, beside the game (open it with Notepad):

| Section | Key | Values (default first) | Effect |
| --- | --- | --- | --- |
| `[display]` | `mode` | `fullscreen`, `window` | fullscreen is a borderless window over the monitor |
| `[display]` | `window_scale` | `1`, `0`, `1.5`... | the window's size, times the game's resolution (0 = as large as the screen allows) |
| `[display]` | `start_scale` | `0`, `1`, `2`... | the first window's size, times 400x300 (0 = about 3/5 of the screen's height) |
| `[display]` | `all_resolutions` | `1`, `0` | 0 = the first window offers only 640x480 to 1024x768, as the original |
| `[display]` | `stretch` | `0`, `1` | 1 = fill the screen instead of keeping the picture's shape |
| `[display]` | `render_scale` | `0`, `1`..`4` | the 3D's resolution: 0 = the size shown, 1 = the game's own (as the original) |
| `[display]` | `true_color` | `1`, `0` | 0 = 16-bit colour with low effects, as the original |
| `[display]` | `vsync` | `1`, `0` | wait for the monitor's refresh |
| `[display]` | `max_fps` | `60`, `0` | the most frames a second (0 = no limit) |
| `[port]` | `log` | `1`, `0`, `2` | `PallastrikeRevived.log`: 0 nothing, 1 start-up and problems, 2 everything |

The game's own options: resolution and effects in its first window, audio and joystick in its Opzioni page.

## Building

You need Python 3 (with `capstone` and `pefile` only for the analysis tools), 7-Zip,
[innoextract](https://constexpr.org/innoextract/) in `deps\innoextract\` and Visual Studio 2022 with C++. The game
is not in this repository: `tools\build.py` reads the original CD image (`La Pallastrike.iso`, or a folder or ZIP
with `setup.exe`, `setup-1.bin`, `setup-2.bin`, Inno Setup 5.1.10; `LaPallastrike.exe` MD5
`322dcb535de2428868be7f207891c479`).

```
powershell -ExecutionPolicy Bypass -File tools/make_dist.ps1 -Src "path\to\La Pallastrike.iso"
```

It runs `build.bat` (the DLL) and `tools\build.py` (the game folder from the installer's files), then writes
`dist\LaPallastrike\` and `dist\LaPallastrike-Revived.zip`. It stops if the folder holds the port's log or the Extra
page's copies. For development, `python tools\build.py` (with the ISO in the repository folder) makes `game\` and
`build.bat` puts the DLL there.

| Path | Content |
| --- | --- |
| `wrapper\src\` | the sources of `ddraw.dll` (C): `dd7_ddraw.c` / `dd7_device.c` DirectDraw and Direct3D 7, `gpu9.c` Direct3D 9, `movie.c` the DirectShow multimedia stream on Media Foundation, `input.c` DirectInput, `game.c` window and mouse, `startpage.c` the first window's five resolutions, `files.c` the Desktop copies, `main.c` hooks, `test.c` background tests |
| `wrapper\PallastrikeRevived.ini` | the default settings |
| `tools\` | `build.py`, `make_dist.ps1`, `run_test.ps1` (automatic tests), `blitz_link.py`, `bdis.py` and `callers.py` (the game's compiled Blitz3D code: linking, disassembly, cross references), Ghidra scripts in `ghidra\` |
| `NOTES.md` | how the game and the port work, and the findings behind each fix |

## Testing

`tools\run_test.ps1` starts the game, sends input at given seconds, saves the renderer's frames, closes it and
prints what happened, including registry, Desktop and font smoothing checks. A test stays in the background, so
the computer stays usable: the game's window is never activated and stays behind the others, the game is silent,
and the input reaches it through the port. From the start to the first match at 1024x768:

```
pwsh -File tools/run_test.ps1 -Seconds 70 -Frames 3 -Events "3:move:200,80 4:click:200,80 6:move:350,260 7:click:350,260 10:key:space 18:move:296,258 19:click:296,258 23:move:448,390 24:click:448,390 28:move:698,102 29:click:698,102 33:move:288,672 34:click:288,672 38:key:space"
```

Environment variables read by `ddraw.dll`:

| Variable | Effect |
| --- | --- |
| `PLS_TEST=1` | the background test mode described above |
| `PLS_INPUT=events` | the test's input (the `-Events` syntax) |
| `PLS_LOG_LEVEL=n` | log level, replaces `[port] log` |
| `PLS_FRAMES=s`, `PLS_FRAMES_DIR=folder` | save the picture the game shows every s seconds |
| `PLS_SAMPLE=s` | log where the game's main thread is every s seconds |
| `PLS_TRACE_AT=ms` | log one frame's draws and copies |
| `PLS_TEST_SCALE=k` | the test window's size, times the game's resolution |

## License

The code in this repository is under the [MIT license](LICENSE). La Pallastrike and its data belong to their
rights holders.

## Support

This project is free. If you find it useful, you can [buy me a coffee on Ko-fi](https://ko-fi.com/xsauroxplayer).
