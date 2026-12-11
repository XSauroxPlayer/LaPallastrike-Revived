/* The window, the display modes and the mouse position.

   The Blitz3D runtime makes its window ("Blitz Runtime Class", WS_CAPTION, hidden) at start-up. The game first asks
   for Graphics 400,300,16,6: its start page in a window (the resolution and the effects, dati\inizio.mnz), which the
   port shows larger ([display] start_scale). Then Graphics3D w,h,0 or 16,1 (640x480 to 1600x1200): full screen. The
   runtime changes the window's style to WS_POPUP | WS_VISIBLE and asks DirectDraw for the exclusive mode,
   SetDisplayMode and a flip chain.
   The port's renderer keeps the desktop's mode: full screen is the window over the monitor (not on top of the other
   windows, so Alt+Tab works), the game's picture scaled to it keeping its shape and drawn by the GPU at the
   monitor's resolution (game_render_scale). [display] mode=window keeps a framed window instead.

   The runtime's own full screen ("mode 3", 0x10131260) reads the mouse from DirectInput (input.c): moves in mickeys
   added up and kept on the picture, and buttons; it hides the cursor itself (WM_SETCURSOR). Losing the activation
   (WM_ACTIVATEAPP) pauses the game until it comes back, as in the original. */
#include "port.h"
#include "log.h"
#include "dd7.h"
#include <stdlib.h>

static HWND g_hwnd;
static BOOL g_windowed;
static DWORD g_mode_w = 1024, g_mode_h = 768;   /* the game's picture */
static BOOL g_start_page;                        /* the game's own window (Graphics in a window): its start page */

HWND game_window(void) { return g_hwnd; }

/* ---- the window ---- */

#define FRAMED_STYLE (WS_OVERLAPPEDWINDOW & ~(WS_MAXIMIZEBOX | WS_THICKFRAME))

/* The scale of the framed window: [display] window_scale times the mode (0 = as large as the work area allows). The
   game's start page (Graphics 400,300 in a window) has its own: [display] start_scale, 0 = the whole number of times
   that makes it about 3/5 of the work area's height. Tests: 1, or PLS_TEST_SCALE (screenshots at a larger size). */
static float window_scale(int work_h)
{
    char v[16];
    float k;
    if (g_test) {
        k = GetEnvironmentVariableA("PLS_TEST_SCALE", v, sizeof v) ? (float)atof(v) : 1.0f;
    } else if (g_start_page) {
        ini_str("display", "start_scale", "0", v, sizeof v);
        k = (float)atof(v);
        if (k <= 0) k = (float)max(1, work_h * 3 / 5 / (int)g_mode_h);
    } else {
        ini_str("display", "window_scale", "1", v, sizeof v);
        k = (float)atof(v);
    }
    return k;
}

/* A framed window with a client area of the mode's shape, window_scale times the mode, centred in the monitor's work
   area. */
static void window_rect(int *x, int *y, int *w, int *h)
{
    MONITORINFO mi = { sizeof mi };
    GetMonitorInfoA(MonitorFromWindow(g_hwnd, MONITOR_DEFAULTTOPRIMARY), &mi);
    int aw = mi.rcWork.right - mi.rcWork.left, ah = mi.rcWork.bottom - mi.rcWork.top;
    RECT frame = { 0, 0, 0, 0 };
    AdjustWindowRectEx(&frame, FRAMED_STYLE, FALSE, 0);
    int fw = frame.right - frame.left, fh = frame.bottom - frame.top;
    float k = window_scale(ah);
    int cw = k > 0 ? (int)(g_mode_w * k) : aw, ch = k > 0 ? (int)(g_mode_h * k) : ah;
    if (cw > aw - fw || ch > ah - fh) {   /* too large for the work area: shrunk, same shape */
        cw = aw - fw;
        ch = (int)((LONGLONG)cw * g_mode_h / g_mode_w);
        if (ch > ah - fh) {
            ch = ah - fh;
            cw = (int)((LONGLONG)ch * g_mode_w / g_mode_h);
        }
    }
    *w = cw + fw;
    *h = ch + fh;
    *x = mi.rcWork.left + (aw - *w) / 2;
    *y = mi.rcWork.top + (ah - *h) / 2;
}

static void picture_rect(RECT *d);

/* The scaled start page: in a window the runtime takes WM_MOUSEMOVE's position as the game's pixels (only its
   "scaled window" mode scales it), so the position is scaled back to the mode's size before it gets there. */
static WNDPROC g_runtime_proc;

static LRESULT CALLBACK game_proc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp)
{
    if (msg == WM_MOUSEMOVE && g_start_page) {
        RECT d;
        picture_rect(&d);
        int dw = max(1, d.right - d.left), dh = max(1, d.bottom - d.top);
        int x = (int)((LONGLONG)((short)LOWORD(lp) - d.left) * (LONG)g_mode_w / dw);
        int y = (int)((LONGLONG)((short)HIWORD(lp) - d.top) * (LONG)g_mode_h / dh);
        lp = MAKELPARAM(x, y);
    }
    return CallWindowProcA(g_runtime_proc, hwnd, msg, wp, lp);
}

static HWND (WINAPI *real_CreateWindowExA)(DWORD, LPCSTR, LPCSTR, DWORD, int, int, int, int, HWND, HMENU, HINSTANCE, LPVOID);

static HWND WINAPI my_CreateWindowExA(DWORD ex, LPCSTR cls, LPCSTR name, DWORD style, int x, int y, int w, int h,
                                      HWND parent, HMENU menu, HINSTANCE inst, LPVOID param)
{
    BOOL main = !parent && !g_hwnd && cls && !IS_INTRESOURCE(cls) && !lstrcmpA(cls, "Blitz Runtime Class");
    if (main) {
        ex &= ~WS_EX_TOPMOST;
        if (g_test) ex |= WS_EX_NOACTIVATE;
    }
    HWND hwnd = real_CreateWindowExA(ex, cls, name, style, x, y, w, h, parent, menu, inst, param);
    if (hwnd && main) {
        g_hwnd = hwnd;
        g_runtime_proc = (WNDPROC)SetWindowLongPtrA(hwnd, GWLP_WNDPROC, (LONG_PTR)game_proc);
        input_watch_window(hwnd);
        log_line("game window %p: style %08lx ex %08lx %d,%d %dx%d", hwnd, style, ex, x, y, w, h);
    }
    return hwnd;
}

/* Full screen: the runtime makes the window a popup; in a window it keeps its frame. */
static LONG (WINAPI *real_SetWindowLongA)(HWND, int, LONG);

static LONG WINAPI my_SetWindowLongA(HWND hwnd, int index, LONG value)
{
    if (hwnd == g_hwnd && index == GWL_STYLE) {
        log_debug("window: style %08lx asked", value);
        if (g_windowed) value = FRAMED_STYLE | (value & WS_VISIBLE);
    }
    return real_SetWindowLongA(hwnd, index, value);
}

static BOOL (WINAPI *real_SetWindowPos)(HWND, HWND, int, int, int, int, UINT);

static BOOL WINAPI my_SetWindowPos(HWND hwnd, HWND after, int x, int y, int w, int h, UINT flags)
{
    if (hwnd == g_hwnd) {
        log_debug("window: SetWindowPos %p %d,%d %dx%d flags %x", after, x, y, w, h, flags);
        if (after == HWND_TOPMOST) flags |= SWP_NOZORDER;
        if (g_test) flags |= SWP_NOACTIVATE | SWP_NOZORDER;
    }
    return real_SetWindowPos(hwnd, after, x, y, w, h, flags);
}

/* The scaled start page: the runtime takes its window's client area for the picture's size (its Flip copies that much
   of the back buffer to the window), so it is told the mode's size; dd7_ddraw.c shows the picture over the whole
   client area (game_scaled_window). */
static BOOL (WINAPI *real_GetClientRect)(HWND, LPRECT);

static BOOL WINAPI my_GetClientRect(HWND hwnd, LPRECT r)
{
    if (hwnd == g_hwnd && g_start_page && r) {
        SetRect(r, 0, 0, g_mode_w, g_mode_h);
        return TRUE;
    }
    return real_GetClientRect(hwnd, r);
}

BOOL game_scaled_window(void) { return g_start_page; }

static BOOL (WINAPI *real_MoveWindow)(HWND, int, int, int, int, BOOL);

/* Graphics in a window (the start page, Graphics 400,300,16,6): the runtime gives the window its frame
   (WS_CAPTION | WS_SYSMENU | WS_MINIMIZEBOX), then MoveWindow centres a window with a client area of the mode's size.
   The port makes it window_scale times larger: the picture is scaled when shown, the mouse scaled back (game.c's
   mouse position, input.c's window messages). */
static BOOL WINAPI my_MoveWindow(HWND hwnd, int x, int y, int w, int h, BOOL repaint)
{
    LONG style = hwnd == g_hwnd ? GetWindowLongA(hwnd, GWL_STYLE) : 0;
    if ((style & WS_CAPTION) == WS_CAPTION && !(style & WS_POPUP)) {
        /* the runtime adds its window's frame as GetWindowRect less GetClientRect (my_GetClientRect's) */
        RECT wr, cr;
        GetWindowRect(hwnd, &wr);
        my_GetClientRect(hwnd, &cr);
        int cw = w - (wr.right - wr.left - cr.right), ch = h - (wr.bottom - wr.top - cr.bottom);
        if (cw > 0 && ch > 0) {
            g_mode_w = cw;
            g_mode_h = ch;
            g_start_page = TRUE;
            window_rect(&x, &y, &w, &h);
            log_line("display: the game's window %dx%d shown as %dx%d", cw, ch, w, h);
        }
    }
    return real_MoveWindow(hwnd, x, y, w, h, repaint);
}

/* The game's one userlib (__bbLoadLibs: LoadLibrary("user32.dll"), GetProcAddress) is SetWindowPos: the start
   window (Graphics 400,300, the resolution page) is put on top of every window, centred (api_SetWindowPos). */
static FARPROC (WINAPI *real_GetProcAddress)(HMODULE, LPCSTR);

static FARPROC WINAPI my_GetProcAddress(HMODULE mod, LPCSTR name)
{
    if (!IS_INTRESOURCE(name) && !lstrcmpA(name, "SetWindowPos") && mod == GetModuleHandleA("user32.dll"))
        return (FARPROC)my_SetWindowPos;
    return real_GetProcAddress(mod, name);
}

/* dd7_ddraw.c, when the game takes the full screen (SetCooperativeLevel, SetDisplayMode): TRUE = cover the monitor. */
BOOL game_place_window(HWND hwnd, DWORD w, DWORD h)
{
    if (hwnd != g_hwnd) return FALSE;
    g_start_page = FALSE;
    if (w && h && (w != g_mode_w || h != g_mode_h)) {
        g_mode_w = w;
        g_mode_h = h;
        log_line("display: the game's picture is %lux%lu", w, h);
    }
    if (!g_windowed) return TRUE;
    int x, y, ww, wh;
    window_rect(&x, &y, &ww, &wh);
    real_SetWindowPos(hwnd, NULL, x, y, ww, wh, SWP_NOZORDER | SWP_NOACTIVATE | SWP_FRAMECHANGED | SWP_SHOWWINDOW);
    return FALSE;
}

/* The modes offered: the five of the game's start page (all 4:3). */
int game_modes(DWORD sizes[][2], int max)
{
    static const DWORD std[][2] = { { 640, 480 }, { 800, 600 }, { 1024, 768 }, { 1280, 960 }, { 1600, 1200 } };
    int n = 0;
    for (int i = 0; i < ARRAYSIZE(std) && n < max; i++, n++) {
        sizes[n][0] = std[i][0];
        sizes[n][1] = std[i][1];
    }
    return n;
}

/* The game's pictures are drawn on the GPU at the size they are shown at (gpu_set_render_scale): the 3D sharp, the
   menus and the interface (pictures made for 1024x768) scaled smoothly. [display] render_scale: 0 = so (auto),
   1 = off, more = that factor. */
float game_render_scale(void)
{
    char v[16];
    ini_str("display", "render_scale", "0", v, sizeof v);
    float k = (float)atof(v);
    if (k > 0.0f) return min(k, 4.0f);
    RECT c = { 0, 0, 0, 0 };
    if (g_windowed || g_start_page) {
        int x, y, w, h;
        window_rect(&x, &y, &w, &h);
        RECT frame = { 0, 0, 0, 0 };
        AdjustWindowRectEx(&frame, FRAMED_STYLE, FALSE, 0);
        c.right = w - (frame.right - frame.left);
        c.bottom = h - (frame.bottom - frame.top);
    } else {
        MONITORINFO mi = { sizeof mi };
        GetMonitorInfoA(MonitorFromWindow(g_hwnd, MONITOR_DEFAULTTOPRIMARY), &mi);
        c.right = mi.rcMonitor.right - mi.rcMonitor.left;
        c.bottom = mi.rcMonitor.bottom - mi.rcMonitor.top;
    }
    float kx = (float)c.right / g_mode_w, ky = (float)c.bottom / g_mode_h;
    k = ini_int("display", "stretch", 0) ? max(kx, ky) : min(kx, ky);
    k = k > 1.0f ? min(k, 4.0f) : 1.0f;
    static float logged = 1.0f;
    if (k != logged) log_line("display: %lux%lu drawn at %.0fx%.0f", g_mode_w, g_mode_h, g_mode_w * k, g_mode_h * k);
    logged = k;
    return k;
}

/* ---- the mouse position ---- */

/* The part of the client area the game's picture is shown in (as gpu9.c's show() places it). */
static void picture_rect(RECT *d)
{
    RECT c;
    GetClientRect(g_hwnd, &c);
    int bw = c.right, bh = c.bottom;
    SetRect(d, 0, 0, bw, bh);
    if (ini_int("display", "stretch", 0) || !g_mode_w || !g_mode_h) return;
    if ((LONGLONG)bw * g_mode_h > (LONGLONG)bh * g_mode_w) {
        int w = (int)((LONGLONG)bh * g_mode_w / g_mode_h);
        SetRect(d, (bw - w) / 2, 0, (bw - w) / 2 + w, bh);
    } else {
        int h = (int)((LONGLONG)bw * g_mode_h / g_mode_w);
        SetRect(d, 0, (bh - h) / 2, bw, (bh - h) / 2 + h);
    }
}

/* A screen point to the game's: the client area's origin plus the game's pixels. */
void game_screen_to_game(POINT *p)
{
    if (!g_hwnd) return;
    POINT origin = { 0, 0 };
    ClientToScreen(g_hwnd, &origin);
    RECT d;
    picture_rect(&d);
    int dw = max(1, d.right - d.left), dh = max(1, d.bottom - d.top);
    LONG x = p->x - origin.x - d.left, y = p->y - origin.y - d.top;
    p->x = origin.x + (LONG)((LONGLONG)x * (LONG)g_mode_w / dw);
    p->y = origin.y + (LONG)((LONGLONG)y * (LONG)g_mode_h / dh);
}

void game_to_screen(POINT *p)
{
    if (!g_hwnd) return;
    POINT origin = { 0, 0 };
    ClientToScreen(g_hwnd, &origin);
    RECT d;
    picture_rect(&d);
    p->x = origin.x + d.left + (LONG)((LONGLONG)(p->x - origin.x) * (d.right - d.left) / max(1, (LONG)g_mode_w));
    p->y = origin.y + d.top + (LONG)((LONGLONG)(p->y - origin.y) * (d.bottom - d.top) / max(1, (LONG)g_mode_h));
}

/* Blitz3D's display mode (gxRuntime, 0x10131260 in the known build): 3 = full screen. There the runtime takes
   GetCursorPos and SetCursorPos as the game's pixels, the exclusive screen having started at (0, 0); in the other
   modes as screen points. */
static const LONG *g_gfx_mode;

static BOOL full_screen_points(void) { return g_gfx_mode && *g_gfx_mode == 3; }

static BOOL (WINAPI *real_GetCursorPos)(LPPOINT);

static BOOL WINAPI my_GetCursorPos(LPPOINT p)
{
    if (!p) return FALSE;
    if (full_screen_points() && test_cursor_game(p)) return TRUE;
    if (!test_cursor(p) && !real_GetCursorPos(p)) return FALSE;
    game_screen_to_game(p);
    if (full_screen_points() && g_hwnd) {
        POINT origin = { 0, 0 };
        ClientToScreen(g_hwnd, &origin);
        p->x -= origin.x;
        p->y -= origin.y;
    }
    return TRUE;
}

static BOOL (WINAPI *real_SetCursorPos)(int, int);

static BOOL WINAPI my_SetCursorPos(int x, int y)
{
    POINT p = { x, y };
    if (full_screen_points() && g_hwnd) {
        if (test_move_cursor(p)) return TRUE;
        POINT origin = { 0, 0 };
        ClientToScreen(g_hwnd, &origin);
        p.x += origin.x;
        p.y += origin.y;
    }
    if (g_test) return TRUE;
    game_to_screen(&p);
    return real_SetCursorPos(p.x, p.y);
}

/* Full screen: while the game's window is the foreground window, the cursor (hidden: the game draws its own) stays
   on its picture, as it stayed on the screen in the exclusive mode of the time, so that a click never lands on
   another monitor. Called by input.c's thread ten times a second. */
void game_clip_cursor(void)
{
    static BOOL clipped;
    BOOL want = g_hwnd && !g_windowed && !g_start_page && !g_test && GetForegroundWindow() == g_hwnd && !IsIconic(g_hwnd);
    if (want) {
        RECT d;
        picture_rect(&d);
        POINT o = { 0, 0 };
        ClientToScreen(g_hwnd, &o);
        OffsetRect(&d, o.x, o.y);
        RECT now;
        if (!clipped || !GetClipCursor(&now) || !EqualRect(&now, &d)) ClipCursor(&d);
        clipped = TRUE;
    } else if (clipped) {
        ClipCursor(NULL);
        clipped = FALSE;
    }
}

/* ---- start-up ---- */

/* Windows' scaling of the desktop (125%, 150%...) would stretch a blurred window and give the game a smaller screen
   than the monitor's: the process sees real pixels. */
static void dpi_aware(void)
{
    HMODULE u = GetModuleHandleA("user32.dll");
    BOOL (WINAPI *ctx)(HANDLE) = (void *)GetProcAddress(u, "SetProcessDpiAwarenessContext");
    if (ctx && ctx((HANDLE)-4 /* DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2 */)) return;
    BOOL (WINAPI *aware)(void) = (void *)GetProcAddress(u, "SetProcessDPIAware");
    if (aware) aware();
}

void game_init(HMODULE exe)
{
    char mode[32];
    ini_str("display", "mode", "fullscreen", mode, sizeof mode);
    g_windowed = !lstrcmpiA(mode, "window") || g_test;
    log_line("display: %s", g_windowed ? "window" : "full screen");
    dpi_aware();
    hook_iat(exe, "USER32.dll", "CreateWindowExA", my_CreateWindowExA, (void **)&real_CreateWindowExA);
    hook_iat(exe, "USER32.dll", "SetWindowLongA", my_SetWindowLongA, (void **)&real_SetWindowLongA);
    hook_iat(exe, "USER32.dll", "SetWindowPos", my_SetWindowPos, (void **)&real_SetWindowPos);
    hook_iat(exe, "USER32.dll", "MoveWindow", my_MoveWindow, (void **)&real_MoveWindow);
    hook_iat(exe, "USER32.dll", "GetClientRect", my_GetClientRect, (void **)&real_GetClientRect);
    hook_iat(exe, "KERNEL32.dll", "GetProcAddress", my_GetProcAddress, (void **)&real_GetProcAddress);
    hook_iat(exe, "USER32.dll", "GetCursorPos", my_GetCursorPos, (void **)&real_GetCursorPos);
    hook_iat(exe, "USER32.dll", "SetCursorPos", my_SetCursorPos, (void **)&real_SetCursorPos);
    IMAGE_NT_HEADERS *nt = (IMAGE_NT_HEADERS *)((BYTE *)exe + ((IMAGE_DOS_HEADER *)exe)->e_lfanew);
    if (nt->FileHeader.TimeDateStamp == 0x46a7a44c && nt->OptionalHeader.ImageBase == 0x10000000)
        g_gfx_mode = (const LONG *)((BYTE *)exe + 0x131260);
    else log_line("display: unknown build: the mouse may be off in full screen");
}
