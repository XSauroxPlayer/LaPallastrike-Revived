# La Pallastrike Revived

*[Read in English](README.md)*

[![Support me on Ko-fi](https://ko-fi.com/img/githubbutton_sm.svg)](https://ko-fi.com/xsauroxplayer)

![La prima partita a 1600x1200](docs/screenshot.png)

**La Pallastrike sull'isola di Pasqua** (2008), il gioco di squadra in 3D per bambini, ora funziona su Windows 10
e 11 da una cartella, fino a 1600x1200 e disegnato alla risoluzione del monitor.

Il gioco è fatto con Blitz3D per DirectX 7 (DirectDraw e Direct3D 7, DirectInput 7, filmati DirectShow). Questo
progetto gli dà una nuova `ddraw.dll`: DirectDraw e Direct3D 7 scritti sopra Direct3D 9, un DirectInput proprio e
un lettore di filmati su Media Foundation. L'eseguibile del gioco resta invariato; Windows carica la DLL accanto a
lui.

## Giocare

1. Scarica `LaPallastrike-Revived.zip` dalla pagina [Releases](../../releases) ed estrailo.
2. Avvia `LaPallastrike\LaPallastrike.exe`.
3. La prima finestra sceglie risoluzione ed effetti: 1600x1200 e Alti sono i più belli; premi OK.

Nessuna installazione, nessun CD, nessun diritto di amministratore, e nel registro non viene scritto niente.
Salvataggi, impostazioni e log restano nella cartella del gioco.

## Cosa sistema

- **Nessuna installazione.** Il setup del CD, il suo pacchetto DirectX e il codec WMV9 che metteva in System32 non
  servono: il gioco è la cartella che avrebbe installato.
- **Filmati.** L'introduzione e le scene (Windows Media Video 9 in file AVI) sono riprodotte con Media Foundation,
  quello di Windows, con il loro audio; nessun codec da installare.
- **Risoluzioni alte.** Il gioco ha immagini e caratteri anche per 1280x960 e 1600x1200, ma la sua prima finestra
  offriva solo fino a 1024x768: il port le mostra tutte e cinque. Qualunque si scelga, il 3D è disegnato alla
  dimensione a cui è mostrato, e i colori a 16 bit (effetti bassi) diventano a 32 bit, senza bande.
- **Grafica.** Il nuovo renderer implementa ciò che Blitz3D usa di DirectDraw e Direct3D 7 e lo disegna con
  Direct3D 9: ombre, il bagliore (bloom), i menu e l'interfaccia di gioco.
- **Schermo intero.** Una finestra senza bordi sopra il monitor, senza cambiare la modalità video; Alt+Tab
  funziona. L'immagine mantiene le proporzioni 4:3 e il mouse la segue. Può anche andare in una finestra. La
  piccola prima finestra è mostrata più grande e non resta più sopra tutte le altre.
- **Tastiera, mouse e controller.** Il port risponde a DirectInput con dispositivi propri, così il DirectInput di
  Windows non registra il gioco nel registro. I controller Xbox e compatibili (XInput) funzionano come joystick del
  gioco (attiva "Rilevamento joystick" in Opzioni).
- **Windows lasciato in pace.** Il gioco spegneva l'antialiasing dei caratteri di Windows, e la sua pagina Extra
  copiava sfondi, l'installazione dello screensaver e icone sul Desktop. L'antialiasing resta com'è; le copie vanno
  nella cartella `Extra` accanto al gioco.

## Impostazioni

`PallastrikeRevived.ini`, accanto al gioco (aprilo con il Blocco note):

| Sezione | Chiave | Valori (predefinito per primo) | Effetto |
| --- | --- | --- | --- |
| `[display]` | `mode` | `fullscreen`, `window` | fullscreen è una finestra senza bordi sopra il monitor |
| `[display]` | `window_scale` | `1`, `0`, `1.5`... | dimensione della finestra, in multipli della risoluzione del gioco (0 = la più grande possibile) |
| `[display]` | `start_scale` | `0`, `1`, `2`... | dimensione della prima finestra, in multipli di 400x300 (0 = circa 3/5 dell'altezza dello schermo) |
| `[display]` | `all_resolutions` | `1`, `0` | 0 = la prima finestra offre solo da 640x480 a 1024x768, come l'originale |
| `[display]` | `stretch` | `0`, `1` | 1 = riempie lo schermo invece di mantenere la forma dell'immagine |
| `[display]` | `render_scale` | `0`, `1`..`4` | risoluzione del 3D: 0 = la dimensione mostrata, 1 = quella del gioco (come l'originale) |
| `[display]` | `true_color` | `1`, `0` | 0 = colori a 16 bit con gli effetti bassi, come l'originale |
| `[display]` | `vsync` | `1`, `0` | attende il refresh del monitor |
| `[display]` | `max_fps` | `60`, `0` | massimo di fotogrammi al secondo (0 = nessun limite) |
| `[port]` | `log` | `1`, `0`, `2` | `PallastrikeRevived.log`: 0 niente, 1 avvio e problemi, 2 tutto |

Le opzioni del gioco: risoluzione ed effetti nella sua prima finestra, audio e joystick nella pagina Opzioni.

## Compilare

Servono Python 3 (con `capstone` e `pefile` solo per gli strumenti di analisi), 7-Zip,
[innoextract](https://constexpr.org/innoextract/) in `deps\innoextract\` e Visual Studio 2022 con C++. Il gioco
non è in questo repository: `tools\build.py` legge l'immagine del CD originale (`La Pallastrike.iso`, oppure una
cartella o ZIP con `setup.exe`, `setup-1.bin`, `setup-2.bin`, Inno Setup 5.1.10; `LaPallastrike.exe` MD5
`322dcb535de2428868be7f207891c479`).

```
powershell -ExecutionPolicy Bypass -File tools/make_dist.ps1 -Src "percorso\di\La Pallastrike.iso"
```

Esegue `build.bat` (la DLL) e `tools\build.py` (la cartella del gioco dai file dell'installer), poi scrive
`dist\LaPallastrike\` e `dist\LaPallastrike-Revived.zip`. Si ferma se la cartella contiene il log del port o le
copie della pagina Extra. Per lo sviluppo, `python tools\build.py` (con l'ISO nella cartella del repository) crea
`game\` e `build.bat` ci mette la DLL.

| Percorso | Contenuto |
| --- | --- |
| `wrapper\src\` | i sorgenti di `ddraw.dll` (C): `dd7_ddraw.c` / `dd7_device.c` DirectDraw e Direct3D 7, `gpu9.c` Direct3D 9, `movie.c` il multimedia stream DirectShow su Media Foundation, `input.c` DirectInput, `game.c` finestra e mouse, `startpage.c` le cinque risoluzioni della prima finestra, `files.c` le copie sul Desktop, `main.c` hook, `test.c` test in background |
| `wrapper\PallastrikeRevived.ini` | le impostazioni predefinite |
| `tools\` | `build.py`, `make_dist.ps1`, `run_test.ps1` (test automatici), `blitz_link.py`, `bdis.py` e `callers.py` (il codice Blitz3D compilato del gioco: collegamento, disassemblaggio, riferimenti), script Ghidra in `ghidra\` |
| `NOTES.md` | come funzionano il gioco e il port, e le scoperte dietro ogni correzione (in inglese) |

## Test

`tools\run_test.ps1` avvia il gioco, invia input ai secondi indicati, salva i fotogrammi del renderer, lo chiude e
stampa cosa è successo, compresi i controlli su registro, Desktop e antialiasing dei caratteri. Un test resta in
background, così il computer resta usabile: la finestra del gioco non viene mai attivata e resta dietro le altre,
il gioco è muto e l'input gli arriva attraverso il port. Dall'avvio alla prima partita a 1024x768:

```
pwsh -File tools/run_test.ps1 -Seconds 70 -Frames 3 -Events "3:move:200,80 4:click:200,80 6:move:350,260 7:click:350,260 10:key:space 18:move:296,258 19:click:296,258 23:move:448,390 24:click:448,390 28:move:698,102 29:click:698,102 33:move:288,672 34:click:288,672 38:key:space"
```

Variabili d'ambiente lette da `ddraw.dll`:

| Variabile | Effetto |
| --- | --- |
| `PLS_TEST=1` | la modalità di test in background descritta sopra |
| `PLS_INPUT=eventi` | l'input del test (la sintassi di `-Events`) |
| `PLS_LOG_LEVEL=n` | livello del log, sostituisce `[port] log` |
| `PLS_FRAMES=s`, `PLS_FRAMES_DIR=cartella` | salva l'immagine mostrata dal gioco ogni s secondi |
| `PLS_SAMPLE=s` | registra dove si trova il thread principale del gioco ogni s secondi |
| `PLS_TRACE_AT=ms` | registra disegni e copie di un fotogramma |
| `PLS_TEST_SCALE=k` | dimensione della finestra di test, in multipli della risoluzione del gioco |

## Licenza

Il codice di questo repository è sotto [licenza MIT](LICENSE). La Pallastrike e i suoi dati appartengono ai
rispettivi titolari dei diritti.

## Supporto

Questo progetto è gratuito. Se ti è utile, puoi [offrirmi un caffè su Ko-fi](https://ko-fi.com/xsauroxplayer).
