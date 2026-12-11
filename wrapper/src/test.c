/* Background test runs (PLS_TEST=1, tools/run_test.ps1): the game plays in a framed window behind the others that
   never comes to the front, the real mouse and keyboard are not used and the process makes no sound, so the person
   at the PC can go on working (or playing) meanwhile.

   The input comes from PLS_INPUT, a list of events separated by spaces, run by a thread of ours:
     <seconds>:click:<x>,<y>   <seconds>:rclick:<x>,<y>   <seconds>:move:<x>,<y>   (x, y in the game's pixels)
     <seconds>:key:<name>[:<ms held>]   <seconds>:down:<name>   <seconds>:up:<name>
     <seconds>:type:<text>     (letters and digits, one key each)
   names: esc enter space tab back up down left right shift ctrl alt f1..f12, a letter or a digit.
   They reach the game as the port's DirectInput events (input.c), and as window messages (posted) for its window
   procedure; GetCursorPos answers the test's cursor (game.c). Frames: PLS_FRAMES=<seconds> with
   PLS_FRAMES_DIR=<folder> saves the picture shown every so often (gpu9.c). */
#include "port.h"
#include "log.h"
#include <objbase.h>
#include <mmsystem.h>
#include <stdio.h>
#include <stdlib.h>

static POINT g_cursor = { 320, 240 };   /* the game's pixels */
static DWORD g_start;

/* ---- the cursor ---- */

/* The screen point of the game's pixel g. */
static POINT screen_of(POINT g)
{
    HWND hwnd = game_window();
    POINT origin = { 0, 0 };
    if (hwnd) ClientToScreen(hwnd, &origin);
    POINT p = { origin.x + g.x, origin.y + g.y };
    game_to_screen(&p);
    return p;
}

BOOL test_cursor(POINT *screen)
{
    if (!g_test) return FALSE;
    *screen = screen_of(g_cursor);
    return TRUE;
}

BOOL test_cursor_game(POINT *game)
{
    if (!g_test) return FALSE;
    *game = g_cursor;
    return TRUE;
}

BOOL test_move_cursor(POINT game)
{
    if (!g_test) return FALSE;
    g_cursor = game;
    return TRUE;
}

/* ---- the input thread ---- */

static int key_code(const char *name)
{
    static const struct { const char *name; int vk; } keys[] = {
        { "left", VK_LEFT }, { "right", VK_RIGHT }, { "up", VK_UP }, { "down", VK_DOWN }, { "shift", VK_SHIFT },
        { "space", VK_SPACE }, { "enter", VK_RETURN }, { "esc", VK_ESCAPE }, { "tab", VK_TAB }, { "ctrl", VK_CONTROL },
        { "alt", VK_MENU }, { "back", VK_BACK },
    };
    for (int i = 0; i < ARRAYSIZE(keys); i++)
        if (!lstrcmpiA(name, keys[i].name)) return keys[i].vk;
    if ((name[0] == 'f' || name[0] == 'F') && atoi(name + 1) >= 1 && atoi(name + 1) <= 12) return VK_F1 + atoi(name + 1) - 1;
    if (name[0] && !name[1]) return (BYTE)(ULONG_PTR)CharUpperA((LPSTR)(ULONG_PTR)(BYTE)name[0]);
    return 0;
}

static void post_mouse(UINT msg, WPARAM buttons)
{
    HWND hwnd = game_window();
    POINT p = screen_of(g_cursor);
    ScreenToClient(hwnd, &p);
    PostMessageA(hwnd, msg, buttons, MAKELPARAM(p.x, p.y));
}

/* The cursor to (x, y): DirectInput's motion (in the game's pixels) and the window's message. */
static void move_to(int x, int y)
{
    input_test_motion(x - g_cursor.x, y - g_cursor.y, 0);
    g_cursor.x = x;
    g_cursor.y = y;
    post_mouse(WM_MOUSEMOVE, 0);
}

static void click(BOOL right)
{
    input_test_button(right ? 1 : 0, TRUE);
    post_mouse(right ? WM_RBUTTONDOWN : WM_LBUTTONDOWN, right ? MK_RBUTTON : MK_LBUTTON);
    Sleep(100);
    input_test_button(right ? 1 : 0, FALSE);
    post_mouse(right ? WM_RBUTTONUP : WM_LBUTTONUP, 0);
}

/* A key: DirectInput's event (its scan code) and the window's messages (the game types names with WM_CHAR). */
static void post_key(int vk, BOOL down)
{
    UINT sc = MapVirtualKeyA(vk, MAPVK_VK_TO_VSC);
    BOOL ext = vk == VK_LEFT || vk == VK_RIGHT || vk == VK_UP || vk == VK_DOWN;
    input_test_key((BYTE)(sc | (ext ? 0x80 : 0)), down);
    LPARAM lp = 1 | (sc << 16) | (ext ? 1 << 24 : 0) | (!down ? 3u << 30 : 0);
    UINT msg = vk == VK_MENU ? (down ? WM_SYSKEYDOWN : WM_SYSKEYUP) : (down ? WM_KEYDOWN : WM_KEYUP);
    PostMessageA(game_window(), msg, vk, lp);
    if (down && ((vk >= '0' && vk <= '9') || (vk >= 'A' && vk <= 'Z') || vk == VK_SPACE || vk == VK_RETURN ||
                 vk == VK_BACK || vk == VK_ESCAPE))
        PostMessageA(game_window(), WM_CHAR, vk >= 'A' && vk <= 'Z' ? vk + 32 : vk, lp);
}

static void press(int vk, int ms)
{
    post_key(vk, TRUE);
    Sleep(ms);
    post_key(vk, FALSE);
}

static DWORD WINAPI input_thread(void *arg)
{
    char *list = arg, *ctx = NULL;
    for (char *ev = strtok_s(list, " ", &ctx); ev; ev = strtok_s(NULL, " ", &ctx)) {
        char kind[16] = "", what[64] = "";
        double at = 0;
        int x = 0, y = 0, ms = 120;
        if (sscanf(ev, "%lf:%15[a-z]:%63[^ ]", &at, kind, what) < 2) {
            log_line("test: bad input event '%s'", ev);
            continue;
        }
        DWORD due = g_start + (DWORD)(at * 1000);
        while ((LONG)(GetTickCount() - due) < 0 || !game_window()) Sleep(10);
        if (!lstrcmpA(kind, "click") || !lstrcmpA(kind, "rclick") || !lstrcmpA(kind, "move")) {
            sscanf(what, "%d,%d", &x, &y);
            move_to(x, y);
            if (lstrcmpA(kind, "move")) {
                Sleep(60);
                click(kind[0] == 'r');
            }
            log_line("test: %s %d,%d", kind, x, y);
        } else if (!lstrcmpA(kind, "key") || !lstrcmpA(kind, "down") || !lstrcmpA(kind, "up")) {
            char name[16] = "";
            sscanf(what, "%15[^:]:%d", name, &ms);
            int vk = key_code(name);
            if (!vk) {
                log_line("test: unknown key '%s'", name);
                continue;
            }
            if (kind[0] == 'k') press(vk, ms);
            else post_key(vk, kind[0] == 'd');
            log_line("test: %s %s", kind, what);
        } else if (!lstrcmpA(kind, "type")) {
            for (char *c = what; *c; c++) {
                char one[2] = { *c, 0 };
                int vk = key_code(one);
                if (vk) press(vk, 60);
                Sleep(60);
            }
            log_line("test: typed %s", what);
        } else log_line("test: unknown event '%s'", ev);
    }
    return 0;
}

/* ---- the window never comes to the front ---- */

static BOOL (WINAPI *real_ShowWindow)(HWND, int);

static BOOL WINAPI my_ShowWindow(HWND h, int cmd)
{
    if (cmd == SW_SHOW || cmd == SW_SHOWNORMAL || cmd == SW_SHOWDEFAULT || cmd == SW_RESTORE || cmd == SW_SHOWMAXIMIZED)
        cmd = SW_SHOWNOACTIVATE;
    BOOL r = real_ShowWindow(h, cmd);
    if (h == game_window()) SetWindowPos(h, HWND_BOTTOM, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE);
    return r;
}

static BOOL WINAPI my_SetForegroundWindow(HWND hwnd) { return TRUE; }
static HWND WINAPI my_SetFocus(HWND hwnd) { return GetFocus(); }

static int WINAPI my_MessageBoxA(HWND hwnd, LPCSTR text, LPCSTR caption, UINT type)
{
    log_line("test: message box \"%s\": \"%s\" (answered OK)", caption ? caption : "", text ? text : "");
    return (type & 0xf) == MB_YESNO || (type & 0xf) == MB_YESNOCANCEL ? IDNO : IDOK;
}

/* The game believes its window is active: deactivation messages are not passed on, activation ones are refused. */
static WNDPROC g_proc;

static LRESULT CALLBACK background_proc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp)
{
    if (msg == WM_MOUSEACTIVATE) return MA_NOACTIVATE;
    if ((msg == WM_ACTIVATE && LOWORD(wp) == WA_INACTIVE) || (msg == WM_ACTIVATEAPP && !wp) || msg == WM_KILLFOCUS ||
        msg == WM_NCACTIVATE)
        return msg == WM_NCACTIVATE ? TRUE : 0;
    return CallWindowProcA(g_proc, hwnd, msg, wp, lp);
}

static DWORD WINAPI window_thread(void *arg)
{
    while (!game_window()) Sleep(20);
    HWND hwnd = game_window();
    g_proc = (WNDPROC)SetWindowLongPtrA(hwnd, GWLP_WNDPROC, (LONG_PTR)background_proc);
    SetWindowPos(hwnd, HWND_BOTTOM, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE);
    /* the game's own start-up sees an active window */
    PostMessageA(hwnd, WM_ACTIVATEAPP, TRUE, 0);
    PostMessageA(hwnd, WM_ACTIVATE, WA_ACTIVE, 0);
    return 0;
}

/* ---- the sound ---- */

#define AUDCLNT_BUFFERFLAGS_SILENT 2   /* audioclient.h */
#define VCALL(obj, slot, type) ((type)(*(void ***)(obj))[slot])
enum { RENDER_RELEASE_BUFFER = 4 };    /* IAudioRenderClient */

static const GUID CLSID_DeviceEnumerator = { 0xbcde0395, 0xe52f, 0x467c, { 0x8e, 0x3d, 0xc4, 0x57, 0x92, 0x91, 0x69, 0x2e } };
static const GUID IID_DeviceEnumerator = { 0xa95664d2, 0x9614, 0x4f35, { 0xa7, 0x46, 0xde, 0x8d, 0xb6, 0x36, 0x17, 0xe6 } };
static const GUID IID_AudioClient = { 0x1cb9ad4c, 0xdbfa, 0x4c32, { 0xb1, 0x78, 0xc2, 0xf5, 0x68, 0xa7, 0x03, 0xb2 } };
static const GUID IID_RenderClient = { 0xf294acfc, 0x3146, 0x4483, { 0xa7, 0xbf, 0xad, 0xdc, 0xa7, 0xc2, 0x60, 0xe2 } };

static HRESULT (WINAPI *real_ReleaseBuffer)(void *client, UINT32 frames, DWORD flags);

static HRESULT WINAPI my_ReleaseBuffer(void *client, UINT32 frames, DWORD flags)
{
    return real_ReleaseBuffer(client, frames, flags | AUDCLNT_BUFFERFLAGS_SILENT);
}

/* DirectSound plays through WASAPI: a render client of our own shows audioses.dll's vtable, which every render client
   of the process shares; its ReleaseBuffer marks every buffer silent. */
void test_silence_sound(void)
{
    static BOOL done;
    if (done) return;
    done = TRUE;
    CoInitializeEx(NULL, COINIT_MULTITHREADED);
    IUnknown *en = NULL, *dev = NULL, *ac = NULL, *rc = NULL;
    WAVEFORMATEX *fmt = NULL;
    HRESULT hr = CoCreateInstance(&CLSID_DeviceEnumerator, NULL, CLSCTX_ALL, &IID_DeviceEnumerator, (void **)&en);
    if (SUCCEEDED(hr))   /* IMMDeviceEnumerator::GetDefaultAudioEndpoint(eRender, eConsole) */
        hr = VCALL(en, 4, HRESULT (WINAPI *)(void *, int, int, void **))(en, 0, 0, (void **)&dev);
    if (SUCCEEDED(hr))   /* IMMDevice::Activate */
        hr = VCALL(dev, 3, HRESULT (WINAPI *)(void *, const GUID *, DWORD, void *, void **))(dev, &IID_AudioClient,
                                                                                         CLSCTX_ALL, NULL, (void **)&ac);
    if (SUCCEEDED(hr))   /* IAudioClient::GetMixFormat */
        hr = VCALL(ac, 8, HRESULT (WINAPI *)(void *, WAVEFORMATEX **))(ac, &fmt);
    if (SUCCEEDED(hr))   /* IAudioClient::Initialize (shared, 1 s) */
        hr = VCALL(ac, 3, HRESULT (WINAPI *)(void *, int, DWORD, LONGLONG, LONGLONG, const WAVEFORMATEX *,
                                              const GUID *))(ac, 0, 0, 10000000, 0, fmt, NULL);
    if (SUCCEEDED(hr))   /* IAudioClient::GetService */
        hr = VCALL(ac, 14, HRESULT (WINAPI *)(void *, const GUID *, void **))(ac, &IID_RenderClient, (void **)&rc);
    if (SUCCEEDED(hr)) {
        void **vtbl = *(void ***)rc;
        DWORD old;
        if (vtbl[RENDER_RELEASE_BUFFER] != my_ReleaseBuffer &&
            VirtualProtect(&vtbl[RENDER_RELEASE_BUFFER], sizeof *vtbl, PAGE_READWRITE, &old)) {
            real_ReleaseBuffer = vtbl[RENDER_RELEASE_BUFFER];
            vtbl[RENDER_RELEASE_BUFFER] = my_ReleaseBuffer;
            VirtualProtect(&vtbl[RENDER_RELEASE_BUFFER], sizeof *vtbl, old, &old);
        }
    }
    if (fmt) CoTaskMemFree(fmt);
    if (rc) rc->lpVtbl->Release(rc);
    if (ac) ac->lpVtbl->Release(ac);
    if (dev) dev->lpVtbl->Release(dev);
    if (en) en->lpVtbl->Release(en);
    log_line("test: the process's sound output is silenced (%08lx)", hr);
}

/* PLS_SAMPLE=<seconds>: where the game's main thread is, every so often (a game that hangs or spins). */
static DWORD WINAPI sample_thread(void *arg)
{
    HANDLE t = arg;
    char v[16];
    int every = GetEnvironmentVariableA("PLS_SAMPLE", v, sizeof v) ? atoi(v) : 0;
    while (every > 0) {
        Sleep(every * 1000);
        if (SuspendThread(t) == (DWORD)-1) break;
        CONTEXT c = { .ContextFlags = CONTEXT_CONTROL | CONTEXT_INTEGER };
        if (GetThreadContext(t, &c)) {
            char at[MAX_PATH];
            code_where(at, sizeof at, c.Eip);
            log_line("test: main thread at %s (eax %08lx ecx %08lx esi %08lx)", at, c.Eax, c.Ecx, c.Esi);
            log_stack(c.Esp, 8);
        }
        ResumeThread(t);
    }
    CloseHandle(t);
    return 0;
}

static DWORD WINAPI silence_thread(void *arg)
{
    test_silence_sound();
    return 0;
}

/* ---- start-up ---- */

void test_init(HMODULE exe)
{
    if (!g_test) return;
    g_start = GetTickCount();
    static char list[32768];   /* the longest an environment variable can be */
    GetEnvironmentVariableA("PLS_INPUT", list, sizeof list);
    log_line("test run: window behind the others, no sound, input '%s'", list);
    hook_iat(exe, "USER32.dll", "ShowWindow", my_ShowWindow, (void **)&real_ShowWindow);
    hook_iat(exe, "USER32.dll", "SetForegroundWindow", my_SetForegroundWindow, NULL);
    hook_iat(exe, "USER32.dll", "SetFocus", my_SetFocus, NULL);
    hook_iat(exe, "USER32.dll", "MessageBoxA", my_MessageBoxA, NULL);
    HANDLE self;
    DuplicateHandle(GetCurrentProcess(), GetCurrentThread(), GetCurrentProcess(), &self, 0, FALSE, DUPLICATE_SAME_ACCESS);
    CloseHandle(CreateThread(NULL, 0, sample_thread, self, 0, NULL));
    CloseHandle(CreateThread(NULL, 0, silence_thread, NULL, 0, NULL));   /* FMOD's DirectSound and the movies' sound */
    CloseHandle(CreateThread(NULL, 0, window_thread, NULL, 0, NULL));
    CloseHandle(CreateThread(NULL, 0, input_thread, list, 0, NULL));
}
