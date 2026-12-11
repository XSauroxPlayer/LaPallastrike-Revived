/* The game's keyboard, mouse and joysticks: DirectInput 7, the port's own.

   Blitz3D's runtime (in LaPallastrike.exe) makes DirectInput with DirectInputCreateEx, a keyboard and a mouse
   (non-exclusive foreground) and a joystick for each EnumDevices(DIDEVTYPE_JOYSTICK) answer (FUN_10051fd0:
   c_dfDIJoystick, the axes' DIPROP_RANGE). In full screen it reads the keys and the mouse from its window's
   messages (WM_KEYDOWN scan codes, WM_MOUSEMOVE then GetCursorPos) and DirectInput only for the joysticks
   (GetDeviceState); its keyboard and mouse devices are kept for other builds and games.

   Windows' DirectInput writes every program that uses it in the registry
   (HKCU\System\CurrentControlSet\Control\MediaProperties\PrivateProperties\DirectInput): the port answers with
   devices of its own. Like DirectInput they read the devices, not the game window's messages: a thread of ours
   gets the keyboard's and the mouse's raw input (scan codes, which are DIK codes, and mouse motion in mickeys) on a
   hidden window, and turns it into events while the game's window is the foreground window, as a foreground
   device does. Joysticks: the XInput pads (Xbox and compatible
   controllers), each a DirectInput joystick: left stick and pad X/Y, triggers Z, right stick Rx/Ry, the pad also as
   the point of view, buttons A B X Y LB RB Back Start LS RS as 1..10, as Windows' own driver numbered them.

   Background tests (test.c) give their keys, buttons and moves through input_test_*; the real devices are ignored. */
#define DIRECTINPUT_VERSION 0x0700
#include "port.h"
#include "log.h"
#include <dinput.h>
#include <xinput.h>
#include <stdlib.h>

#define QUEUE 128

typedef struct {
    IDirectInputDevice7A iface;
    LONG ref;
    BOOL mouse;
    int pad;                              /* a joystick: its XInput user index + 1; 0 = the keyboard or the mouse */
    LONG lo, hi;                          /* a joystick: its axes' range (DIPROP_RANGE) */
    BOOL acquired;
    DWORD buffer;                         /* DIPROP_BUFFERSIZE: 0 = unbuffered */
    DIDEVICEOBJECTDATA queue[QUEUE];      /* events not read yet */
    int head, count;
} Device;

static CRITICAL_SECTION g_lock;

/* ---- the XInput pads ---- */

typedef DWORD(WINAPI *XInputGetStateFn)(DWORD, XINPUT_STATE *);
static XInputGetStateFn g_xinput;

static BOOL pad_state(int i, XINPUT_STATE *st)
{
    static BOOL tried;
    if (!tried) {
        tried = TRUE;
        HMODULE dll = LoadLibraryA("xinput1_4.dll");
        if (!dll) dll = LoadLibraryA("xinput9_1_0.dll");
        if (dll) g_xinput = (XInputGetStateFn)GetProcAddress(dll, "XInputGetState");
        if (!g_xinput) log_line("input: no XInput: no joysticks");
    }
    ZeroMemory(st, sizeof *st);
    return g_xinput && g_xinput(i, st) == ERROR_SUCCESS;
}

/* A pad's DirectInput identity: {5ca7e000-0000-0000-0000-00000000000n}, n = the user index + 1. */
static GUID pad_guid(int i)
{
    GUID g = { 0x5ca7e000, 0, 0, { 0, 0, 0, 0, 0, 0, 0, (BYTE)(i + 1) } };
    return g;
}

static int pad_of_guid(REFGUID g)
{
    for (int i = 0; i < XUSER_MAX_COUNT; i++) {
        GUID p = pad_guid(i);
        if (IsEqualGUID(g, &p)) return i + 1;
    }
    return 0;
}

#define PAD_DEVTYPE (DIDEVTYPE_JOYSTICK | (DIDEVTYPEJOYSTICK_TRADITIONAL << 8) | DIDEVTYPE_HID)

static void pad_name(int i, char *out) { wsprintfA(out, "Controller %d (XInput)", i + 1); }

/* An axis from -32768..32767 to the device's range. */
static LONG pad_axis(const Device *d, int v)
{
    return d->lo + (LONG)(((LONGLONG)v + 32768) * ((LONGLONG)d->hi - d->lo) / 65535);
}

static void pad_read(const Device *d, DIJOYSTATE *js)
{
    XINPUT_STATE st;
    BOOL on = pad_state(d->pad - 1, &st);
    const XINPUT_GAMEPAD *g = &st.Gamepad;
    WORD b = on ? g->wButtons : 0;
    int x = g->sThumbLX, y = -(g->sThumbLY + 1);   /* DirectInput: down is positive */
    /* the stick's rest, which XInput reports as it is */
    if (abs(x) < XINPUT_GAMEPAD_LEFT_THUMB_DEADZONE && abs(y) < XINPUT_GAMEPAD_LEFT_THUMB_DEADZONE) x = y = 0;
    if (b & XINPUT_GAMEPAD_DPAD_LEFT) x = -32768;
    if (b & XINPUT_GAMEPAD_DPAD_RIGHT) x = 32767;
    if (b & XINPUT_GAMEPAD_DPAD_UP) y = -32768;
    if (b & XINPUT_GAMEPAD_DPAD_DOWN) y = 32767;
    ZeroMemory(js, sizeof *js);
    js->lX = pad_axis(d, x);
    js->lY = pad_axis(d, y);
    js->lZ = pad_axis(d, (g->bRightTrigger - g->bLeftTrigger) * 32767 / 255);
    js->lRx = pad_axis(d, g->sThumbRX);
    js->lRy = pad_axis(d, -(g->sThumbRY + 1));
    js->lRz = js->rglSlider[0] = js->rglSlider[1] = pad_axis(d, 0);
    static const WORD dirs[8] = { XINPUT_GAMEPAD_DPAD_UP, XINPUT_GAMEPAD_DPAD_UP | XINPUT_GAMEPAD_DPAD_RIGHT,
                                  XINPUT_GAMEPAD_DPAD_RIGHT, XINPUT_GAMEPAD_DPAD_RIGHT | XINPUT_GAMEPAD_DPAD_DOWN,
                                  XINPUT_GAMEPAD_DPAD_DOWN, XINPUT_GAMEPAD_DPAD_DOWN | XINPUT_GAMEPAD_DPAD_LEFT,
                                  XINPUT_GAMEPAD_DPAD_LEFT, XINPUT_GAMEPAD_DPAD_LEFT | XINPUT_GAMEPAD_DPAD_UP };
    WORD dpad = b & 0x000f;
    js->rgdwPOV[0] = js->rgdwPOV[1] = js->rgdwPOV[2] = js->rgdwPOV[3] = (DWORD)-1;
    for (int i = 0; i < 8; i++)
        if (dpad == dirs[i]) js->rgdwPOV[0] = i * 4500;
    static const WORD buttons[10] = { XINPUT_GAMEPAD_A, XINPUT_GAMEPAD_B, XINPUT_GAMEPAD_X, XINPUT_GAMEPAD_Y,
                                      XINPUT_GAMEPAD_LEFT_SHOULDER, XINPUT_GAMEPAD_RIGHT_SHOULDER,
                                      XINPUT_GAMEPAD_BACK, XINPUT_GAMEPAD_START, XINPUT_GAMEPAD_LEFT_THUMB,
                                      XINPUT_GAMEPAD_RIGHT_THUMB };
    for (int i = 0; i < 10; i++) js->rgbButtons[i] = b & buttons[i] ? 0x80 : 0;
}
static Device *g_keyboard, *g_mouse;      /* the devices made, which get the events */
static BYTE g_keys[256];                  /* 0x80 = down */
static BYTE g_buttons[3];
static LONG g_dx, g_dy, g_dz;             /* the mouse's moves since GetDeviceState */
static DWORD g_seq;
static HWND g_hwnd;                       /* the game's window */
static BOOL g_was_active;

static BOOL active(void)
{
    return g_test || (g_hwnd && GetForegroundWindow() == g_hwnd);
}

static void push(Device *d, DWORD ofs, DWORD data, DWORD time)
{
    if (!d || !d->acquired || !d->buffer) return;
    if (d->count == QUEUE) {   /* full: the oldest is lost, as DI_BUFFEROVERFLOW would say */
        d->head = (d->head + 1) % QUEUE;
        d->count--;
    }
    DIDEVICEOBJECTDATA *e = &d->queue[(d->head + d->count) % QUEUE];
    e->dwOfs = ofs;
    e->dwData = data;
    e->dwTimeStamp = time;
    e->dwSequence = ++g_seq;
    d->count++;
}

static void release_all(DWORD time)
{
    for (int i = 0; i < 256; i++)
        if (g_keys[i]) {
            g_keys[i] = 0;
            push(g_keyboard, i, 0, time);
        }
    for (int i = 0; i < 3; i++)
        if (g_buttons[i]) {
            g_buttons[i] = 0;
            push(g_mouse, DIMOFS_BUTTON0 + i, 0, time);
        }
}

static void key(BYTE dik, BOOL down, DWORD time)
{
    if (!dik || (g_keys[dik] != 0) == down) return;   /* the keyboard's auto-repeat: DirectInput reports none */
    g_keys[dik] = down ? 0x80 : 0;
    push(g_keyboard, dik, g_keys[dik], time);
    log_trace("input: key %02x %s", dik, down ? "down" : "up");
}

static void button(int i, BOOL down, DWORD time)
{
    if ((g_buttons[i] != 0) == down) return;
    g_buttons[i] = down ? 0x80 : 0;
    push(g_mouse, DIMOFS_BUTTON0 + i, g_buttons[i], time);
    log_trace("input: button %d %s", i, down ? "down" : "up");
}

static void motion(LONG dx, LONG dy, LONG dz, DWORD time)
{
    if (dx) { g_dx += dx; push(g_mouse, DIMOFS_X, (DWORD)dx, time); }
    if (dy) { g_dy += dy; push(g_mouse, DIMOFS_Y, (DWORD)dy, time); }
    if (dz) { g_dz += dz; push(g_mouse, DIMOFS_Z, (DWORD)dz, time); }
}

/* ---- the real devices: raw input ---- */

static void raw_input(HRAWINPUT h)
{
    RAWINPUT ri;
    UINT size = sizeof ri;
    if (GetRawInputData(h, RID_INPUT, &ri, &size, sizeof ri.header) == (UINT)-1) return;
    DWORD time = GetTickCount();
    EnterCriticalSection(&g_lock);
    BOOL on = active();
    if (g_was_active && !on) release_all(time);
    g_was_active = on;
    if (on && ri.header.dwType == RIM_TYPEKEYBOARD) {
        RAWKEYBOARD *k = &ri.data.keyboard;
        BYTE dik = (BYTE)k->MakeCode;
        if (k->Flags & RI_KEY_E0) dik |= 0x80;
        if (k->VKey == VK_PAUSE) dik = DIK_PAUSE;           /* sent as E1 1D 45 */
        else if (k->Flags & RI_KEY_E1) dik = 0;
        else if (k->VKey == VK_NUMLOCK) dik = DIK_NUMLOCK;  /* sent as E0 45 */
        if ((k->Flags & RI_KEY_E0) && (k->MakeCode == 0x2a || k->MakeCode == 0x36)) dik = 0;   /* a fake Shift */
        if (k->MakeCode && k->MakeCode < 0x80) key(dik, !(k->Flags & RI_KEY_BREAK), time);
    } else if (on && ri.header.dwType == RIM_TYPEMOUSE) {
        RAWMOUSE *m = &ri.data.mouse;
        static LONG last_x, last_y;
        static BOOL have_last;
        LONG dx = m->lLastX, dy = m->lLastY;
        if (m->usFlags & MOUSE_MOVE_ABSOLUTE) {   /* remote desktop, tablets: positions, made relative */
            dx = have_last ? m->lLastX - last_x : 0;
            dy = have_last ? m->lLastY - last_y : 0;
            last_x = m->lLastX;
            last_y = m->lLastY;
            have_last = TRUE;
            dx = dx * GetSystemMetrics(SM_CXSCREEN) / 65536;
            dy = dy * GetSystemMetrics(SM_CYSCREEN) / 65536;
        }
        USHORT f = m->usButtonFlags;
        BOOL swap = GetSystemMetrics(SM_SWAPBUTTON);
        motion(dx, dy, f & RI_MOUSE_WHEEL ? (SHORT)m->usButtonData : 0, time);
        if (f & RI_MOUSE_BUTTON_1_DOWN) button(swap ? 1 : 0, TRUE, time);
        if (f & RI_MOUSE_BUTTON_1_UP) button(swap ? 1 : 0, FALSE, time);
        if (f & RI_MOUSE_BUTTON_2_DOWN) button(swap ? 0 : 1, TRUE, time);
        if (f & RI_MOUSE_BUTTON_2_UP) button(swap ? 0 : 1, FALSE, time);
        if (f & RI_MOUSE_BUTTON_3_DOWN) button(2, TRUE, time);
        if (f & RI_MOUSE_BUTTON_3_UP) button(2, FALSE, time);
    }
    LeaveCriticalSection(&g_lock);
}

static LRESULT CALLBACK raw_proc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp)
{
    if (msg == WM_INPUT) {
        raw_input((HRAWINPUT)lp);
        return DefWindowProcA(hwnd, msg, wp, lp);   /* frees the input */
    }
    return DefWindowProcA(hwnd, msg, wp, lp);
}

static DWORD WINAPI raw_thread(void *arg)
{
    WNDCLASSA wc = { 0, raw_proc, 0, 0, GetModuleHandleA(NULL), NULL, NULL, NULL, NULL, "PallastrikeRevivedInput" };
    RegisterClassA(&wc);
    HWND hwnd = CreateWindowExA(0, wc.lpszClassName, "", WS_POPUP, 0, 0, 0, 0, NULL, NULL, wc.hInstance, NULL);
    RAWINPUTDEVICE dev[2] = {
        { 1, 6, RIDEV_INPUTSINK, hwnd },   /* keyboard */
        { 1, 2, RIDEV_INPUTSINK, hwnd },   /* mouse */
    };
    if (!hwnd || !RegisterRawInputDevices(dev, 2, sizeof dev[0])) {
        log_line("input: raw input not available (%lu): no keyboard and mouse", GetLastError());
        return 0;
    }
    SetTimer(hwnd, 1, 100, NULL);
    MSG m;
    while (GetMessageA(&m, NULL, 0, 0) > 0) {
        if (m.message == WM_TIMER) game_clip_cursor();
        else DispatchMessageA(&m);
    }
    return 0;
}

void input_watch_window(HWND hwnd) { if (hwnd) g_hwnd = hwnd; }

/* ---- tests (test.c) ---- */

void input_test_key(BYTE dik, BOOL down)
{
    EnterCriticalSection(&g_lock);
    key(dik, down, GetTickCount());
    LeaveCriticalSection(&g_lock);
}

void input_test_button(int i, BOOL down)
{
    EnterCriticalSection(&g_lock);
    button(i, down, GetTickCount());
    LeaveCriticalSection(&g_lock);
}

void input_test_motion(LONG dx, LONG dy, LONG dz)
{
    EnterCriticalSection(&g_lock);
    motion(dx, dy, dz, GetTickCount());
    LeaveCriticalSection(&g_lock);
}

/* ---- IDirectInputDevice7A (also given as IDirectInputDevice2A and IDirectInputDeviceA) ---- */

#define DEV(p) ((Device *)(p))

static HRESULT WINAPI dev_QueryInterface(IDirectInputDevice7A *This, REFIID riid, void **out)
{
    if (IsEqualIID(riid, &IID_IUnknown) || IsEqualIID(riid, &IID_IDirectInputDeviceA) ||
        IsEqualIID(riid, &IID_IDirectInputDevice2A) || IsEqualIID(riid, &IID_IDirectInputDevice7A)) {
        *out = This;
        This->lpVtbl->AddRef(This);
        return S_OK;
    }
    log_line("input: device QueryInterface %s: not supported", fmt_guid(riid));
    *out = NULL;
    return E_NOINTERFACE;
}

static ULONG WINAPI dev_AddRef(IDirectInputDevice7A *This) { return InterlockedIncrement(&DEV(This)->ref); }

static ULONG WINAPI dev_Release(IDirectInputDevice7A *This)
{
    Device *d = DEV(This);
    LONG r = InterlockedDecrement(&d->ref);
    if (!r) {
        EnterCriticalSection(&g_lock);
        if (g_keyboard == d) g_keyboard = NULL;
        if (g_mouse == d) g_mouse = NULL;
        LeaveCriticalSection(&g_lock);
        free(d);
    }
    return r;
}

static DWORD dev_type(Device *d)
{
    if (d->pad) return PAD_DEVTYPE;
    return d->mouse ? DIDEVTYPE_MOUSE | (DIDEVTYPEMOUSE_UNKNOWN << 8)
                    : DIDEVTYPE_KEYBOARD | (DIDEVTYPEKEYBOARD_PCENH << 8);
}

static HRESULT WINAPI dev_GetCapabilities(IDirectInputDevice7A *This, LPDIDEVCAPS c)
{
    if (!c) return E_POINTER;
    DWORD size = c->dwSize;
    ZeroMemory(c, size);
    c->dwSize = size;
    c->dwFlags = DIDC_ATTACHED;
    c->dwDevType = dev_type(DEV(This));
    if (DEV(This)->pad) {
        c->dwAxes = 6;
        c->dwButtons = 10;
        c->dwPOVs = 1;
    } else if (DEV(This)->mouse) {
        c->dwAxes = 3;
        c->dwButtons = 3;
    } else c->dwButtons = 128;
    return DI_OK;
}

static HRESULT WINAPI dev_GetDeviceInfo(IDirectInputDevice7A *This, LPDIDEVICEINSTANCEA i)
{
    if (!i || i->dwSize < sizeof(DIDEVICEINSTANCE_DX3A)) return DIERR_INVALIDPARAM;
    DWORD size = i->dwSize;
    ZeroMemory(i, size);
    i->dwSize = size;
    i->guidInstance = i->guidProduct = DEV(This)->mouse ? GUID_SysMouse : GUID_SysKeyboard;
    i->dwDevType = dev_type(DEV(This));
    if (DEV(This)->pad) {
        i->guidInstance = i->guidProduct = pad_guid(DEV(This)->pad - 1);
        pad_name(DEV(This)->pad - 1, i->tszInstanceName);
        pad_name(DEV(This)->pad - 1, i->tszProductName);
        return DI_OK;
    }
    lstrcpyA(i->tszInstanceName, DEV(This)->mouse ? "Mouse" : "Keyboard");
    lstrcpyA(i->tszProductName, DEV(This)->mouse ? "Mouse" : "Keyboard");
    return DI_OK;
}

static HRESULT WINAPI dev_Acquire(IDirectInputDevice7A *This)
{
    Device *d = DEV(This);
    log_trace("input: %s Acquire (active %d)", d->pad ? "joystick" : d->mouse ? "mouse" : "keyboard", active());
    if (!active()) return DIERR_OTHERAPPHASPRIO;
    HRESULT r = d->acquired ? S_FALSE : DI_OK;
    d->acquired = TRUE;
    return r;
}

static HRESULT WINAPI dev_Unacquire(IDirectInputDevice7A *This)
{
    Device *d = DEV(This);
    HRESULT r = d->acquired ? DI_OK : DI_NOEFFECT;
    EnterCriticalSection(&g_lock);
    d->acquired = FALSE;
    d->count = 0;
    LeaveCriticalSection(&g_lock);
    return r;
}

/* A foreground device loses the input when the window is no longer active. */
static BOOL lost(Device *d)
{
    if (!d->acquired) return TRUE;
    if (active()) return FALSE;
    d->acquired = FALSE;
    d->count = 0;
    return TRUE;
}

static HRESULT WINAPI dev_GetDeviceState(IDirectInputDevice7A *This, DWORD size, void *data)
{
    Device *d = DEV(This);
    if (!data) return E_POINTER;
    EnterCriticalSection(&g_lock);
    HRESULT r = DI_OK;
    if (lost(d)) r = d->acquired ? DIERR_INPUTLOST : DIERR_NOTACQUIRED;
    else if (d->pad) {
        DIJOYSTATE2 js = { 0 };
        if (g_test) {   /* tests: the real pads are not the test's */
            js.lX = js.lY = js.lZ = js.lRx = js.lRy = js.lRz = (d->lo + d->hi) / 2;
            js.rgdwPOV[0] = js.rgdwPOV[1] = js.rgdwPOV[2] = js.rgdwPOV[3] = (DWORD)-1;
        } else pad_read(d, (DIJOYSTATE *)&js);
        memcpy(data, &js, min(size, sizeof js));
    } else if (d->mouse) {
        log_once("input: mouse read with GetDeviceState (%lu bytes)", size);
        DIMOUSESTATE2 s = { g_dx, g_dy, g_dz, { g_buttons[0], g_buttons[1], g_buttons[2] } };
        g_dx = g_dy = g_dz = 0;
        memcpy(data, &s, min(size, sizeof s));
        if (size > sizeof s) ZeroMemory((BYTE *)data + sizeof s, size - sizeof s);
    } else {
        memcpy(data, g_keys, min(size, 256));
    }
    LeaveCriticalSection(&g_lock);
    return r;
}

static HRESULT WINAPI dev_GetDeviceData(IDirectInputDevice7A *This, DWORD size, LPDIDEVICEOBJECTDATA out, LPDWORD n,
                                        DWORD flags)
{
    Device *d = DEV(This);
    if (!n) return E_POINTER;
    if (d->mouse) log_once("input: mouse read with GetDeviceData");
    EnterCriticalSection(&g_lock);
    HRESULT r = DI_OK;
    if (lost(d)) {
        *n = 0;
        r = DIERR_NOTACQUIRED;
    } else {
        DWORD want = *n, got = 0;
        if (!out) want = min(want, (DWORD)d->count);
        for (; got < want && got < (DWORD)d->count; got++)
            if (out) memcpy((BYTE *)out + got * size, &d->queue[(d->head + got) % QUEUE], min(size, sizeof *out));
        if (!(flags & DIGDD_PEEK)) {
            d->head = (d->head + got) % QUEUE;
            d->count -= got;
        }
        *n = got;
    }
    LeaveCriticalSection(&g_lock);
    return r;
}

static const char *dev_name(const Device *d) { return d->pad ? "joystick" : d->mouse ? "mouse" : "keyboard"; }

static HRESULT WINAPI dev_SetDataFormat(IDirectInputDevice7A *This, LPCDIDATAFORMAT f)
{
    log_debug("input: %s data format, %lu bytes", dev_name(DEV(This)), f ? f->dwDataSize : 0);
    return DI_OK;
}

static HRESULT WINAPI dev_SetCooperativeLevel(IDirectInputDevice7A *This, HWND hwnd, DWORD flags)
{
    log_debug("input: %s cooperative level %p %lx", dev_name(DEV(This)), hwnd, flags);
    input_watch_window(hwnd);
    return DI_OK;
}

static HRESULT WINAPI dev_SetProperty(IDirectInputDevice7A *This, REFGUID g, LPCDIPROPHEADER p)
{
    if ((ULONG_PTR)g == (ULONG_PTR)DIPROP_BUFFERSIZE) {
        DEV(This)->buffer = ((LPCDIPROPDWORD)p)->dwData;
        log_debug("input: %s buffer %lu events", dev_name(DEV(This)), DEV(This)->buffer);
    } else if ((ULONG_PTR)g == (ULONG_PTR)DIPROP_RANGE && DEV(This)->pad) {   /* one range for every axis */
        DEV(This)->lo = ((LPCDIPROPRANGE)p)->lMin;
        DEV(This)->hi = ((LPCDIPROPRANGE)p)->lMax;
    } else log_debug("input: SetProperty %p", g);
    return DI_OK;
}

static HRESULT WINAPI dev_GetProperty(IDirectInputDevice7A *This, REFGUID g, LPDIPROPHEADER p)
{
    if ((ULONG_PTR)g == (ULONG_PTR)DIPROP_BUFFERSIZE) {
        ((LPDIPROPDWORD)p)->dwData = DEV(This)->buffer;
        return DI_OK;
    }
    if ((ULONG_PTR)g == (ULONG_PTR)DIPROP_RANGE && DEV(This)->pad) {
        ((LPDIPROPRANGE)p)->lMin = DEV(This)->lo;
        ((LPDIPROPRANGE)p)->lMax = DEV(This)->hi;
        return DI_OK;
    }
    return DIERR_UNSUPPORTED;
}

static HRESULT WINAPI dev_Poll(IDirectInputDevice7A *This) { return DI_NOEFFECT; }
static HRESULT WINAPI dev_SetEventNotification(IDirectInputDevice7A *This, HANDLE e) { return DI_OK; }
static HRESULT WINAPI dev_Initialize(IDirectInputDevice7A *This, HINSTANCE i, DWORD v, REFGUID g) { return DI_OK; }

#define DEV_UNSUPPORTED(name, ...) \
    static HRESULT WINAPI dev_##name(IDirectInputDevice7A *This, __VA_ARGS__) { log_once("input: device " #name ": not supported"); return DIERR_UNSUPPORTED; }
DEV_UNSUPPORTED(EnumObjects, LPDIENUMDEVICEOBJECTSCALLBACKA cb, void *ctx, DWORD f)
DEV_UNSUPPORTED(GetObjectInfo, LPDIDEVICEOBJECTINSTANCEA o, DWORD obj, DWORD how)
DEV_UNSUPPORTED(RunControlPanel, HWND h, DWORD f)
DEV_UNSUPPORTED(CreateEffect, REFGUID g, LPCDIEFFECT e, LPDIRECTINPUTEFFECT *out, LPUNKNOWN o)
DEV_UNSUPPORTED(EnumEffects, LPDIENUMEFFECTSCALLBACKA cb, void *ctx, DWORD t)
DEV_UNSUPPORTED(GetEffectInfo, LPDIEFFECTINFOA e, REFGUID g)
DEV_UNSUPPORTED(GetForceFeedbackState, LPDWORD s)
DEV_UNSUPPORTED(SendForceFeedbackCommand, DWORD f)
DEV_UNSUPPORTED(EnumCreatedEffectObjects, LPDIENUMCREATEDEFFECTOBJECTSCALLBACK cb, void *ctx, DWORD f)
DEV_UNSUPPORTED(Escape, LPDIEFFESCAPE e)
DEV_UNSUPPORTED(SendDeviceData, DWORD size, LPCDIDEVICEOBJECTDATA d, LPDWORD n, DWORD f)
DEV_UNSUPPORTED(EnumEffectsInFile, LPCSTR file, LPDIENUMEFFECTSINFILECALLBACK cb, void *ctx, DWORD f)
DEV_UNSUPPORTED(WriteEffectToFile, LPCSTR file, DWORD n, LPDIFILEEFFECT e, DWORD f)

static const IDirectInputDevice7AVtbl dev_vtbl = {
    dev_QueryInterface, dev_AddRef, dev_Release, dev_GetCapabilities, dev_EnumObjects, dev_GetProperty,
    dev_SetProperty, dev_Acquire, dev_Unacquire, dev_GetDeviceState, dev_GetDeviceData, dev_SetDataFormat,
    dev_SetEventNotification, dev_SetCooperativeLevel, dev_GetObjectInfo, dev_GetDeviceInfo, dev_RunControlPanel,
    dev_Initialize, dev_CreateEffect, dev_EnumEffects, dev_GetEffectInfo, dev_GetForceFeedbackState,
    dev_SendForceFeedbackCommand, dev_EnumCreatedEffectObjects, dev_Escape, dev_Poll, dev_SendDeviceData,
    dev_EnumEffectsInFile, dev_WriteEffectToFile,
};

/* ---- IDirectInput7A ---- */

typedef struct { IDirectInput7A iface; LONG ref; } DInput;

static HRESULT WINAPI di_QueryInterface(IDirectInput7A *This, REFIID riid, void **out)
{
    if (IsEqualIID(riid, &IID_IUnknown) || IsEqualIID(riid, &IID_IDirectInputA) ||
        IsEqualIID(riid, &IID_IDirectInput2A) || IsEqualIID(riid, &IID_IDirectInput7A)) {
        *out = This;
        This->lpVtbl->AddRef(This);
        return S_OK;
    }
    *out = NULL;
    return E_NOINTERFACE;
}

static ULONG WINAPI di_AddRef(IDirectInput7A *This) { return InterlockedIncrement(&((DInput *)This)->ref); }

static ULONG WINAPI di_Release(IDirectInput7A *This)
{
    LONG r = InterlockedDecrement(&((DInput *)This)->ref);
    if (!r) free(This);
    return r;
}

static HRESULT WINAPI di_CreateDevice(IDirectInput7A *This, REFGUID g, LPDIRECTINPUTDEVICEA *out, LPUNKNOWN outer)
{
    if (!out) return E_POINTER;
    *out = NULL;
    BOOL mouse = IsEqualGUID(g, &GUID_SysMouse);
    int pad = pad_of_guid(g);
    if (!mouse && !pad && !IsEqualGUID(g, &GUID_SysKeyboard)) {
        log_line("input: CreateDevice %s: only the keyboard, the mouse and the XInput pads", fmt_guid(g));
        return DIERR_DEVICENOTREG;
    }
    Device *d = calloc(1, sizeof *d);
    d->iface.lpVtbl = (IDirectInputDevice7AVtbl *)&dev_vtbl;
    d->ref = 1;
    d->mouse = mouse;
    d->pad = pad;
    d->hi = 65535;
    if (pad) {
        *out = (LPDIRECTINPUTDEVICEA)&d->iface;
        log_line("input: joystick %d created (XInput pad)", pad);
        return DI_OK;
    }
    EnterCriticalSection(&g_lock);
    if (mouse) g_mouse = d; else g_keyboard = d;
    LeaveCriticalSection(&g_lock);
    *out = (LPDIRECTINPUTDEVICEA)&d->iface;
    log_line("input: %s created", mouse ? "mouse" : "keyboard");
    return DI_OK;
}

static HRESULT WINAPI di_CreateDeviceEx(IDirectInput7A *This, REFGUID g, REFIID riid, LPVOID *out, LPUNKNOWN outer)
{
    LPDIRECTINPUTDEVICEA d;
    HRESULT r = di_CreateDevice(This, g, &d, outer);
    if (FAILED(r)) return r;
    r = IDirectInputDevice_QueryInterface(d, riid, out);
    IDirectInputDevice_Release(d);
    return r;
}

static HRESULT WINAPI di_EnumDevices(IDirectInput7A *This, DWORD type, LPDIENUMDEVICESCALLBACKA cb, void *ctx, DWORD f)
{
    log_debug("input: EnumDevices type %lu", type);
    static const struct { DWORD type; const GUID *guid; const char *name; DWORD devtype; } DEVS[] = {
        { DIDEVTYPE_KEYBOARD, &GUID_SysKeyboard, "Keyboard", DIDEVTYPE_KEYBOARD | (DIDEVTYPEKEYBOARD_PCENH << 8) },
        { DIDEVTYPE_MOUSE, &GUID_SysMouse, "Mouse", DIDEVTYPE_MOUSE | (DIDEVTYPEMOUSE_UNKNOWN << 8) },
    };
    for (int i = 0; i < ARRAYSIZE(DEVS); i++) {
        if (type && type != DEVS[i].type) continue;
        DIDEVICEINSTANCEA d = { sizeof d };
        d.guidInstance = d.guidProduct = *DEVS[i].guid;
        d.dwDevType = DEVS[i].devtype;
        lstrcpyA(d.tszInstanceName, DEVS[i].name);
        lstrcpyA(d.tszProductName, DEVS[i].name);
        if (cb(&d, ctx) == DIENUM_STOP) return DI_OK;
    }
    if (type && type != DIDEVTYPE_JOYSTICK) return DI_OK;
    for (int i = 0; i < XUSER_MAX_COUNT; i++) {
        XINPUT_STATE st;
        if (!pad_state(i, &st) && !(g_test && i == 0 && GetEnvironmentVariableA("PLS_TEST_PAD", NULL, 0))) continue;
        DIDEVICEINSTANCEA d = { sizeof d };
        d.guidInstance = d.guidProduct = pad_guid(i);
        d.dwDevType = PAD_DEVTYPE;
        pad_name(i, d.tszInstanceName);
        pad_name(i, d.tszProductName);
        log_debug("input: joystick %d: %s", i + 1, d.tszProductName);
        if (cb(&d, ctx) == DIENUM_STOP) break;
    }
    return DI_OK;
}

static HRESULT WINAPI di_GetDeviceStatus(IDirectInput7A *This, REFGUID g)
{
    return IsEqualGUID(g, &GUID_SysKeyboard) || IsEqualGUID(g, &GUID_SysMouse) ? DI_OK : DI_NOTATTACHED;
}

static HRESULT WINAPI di_RunControlPanel(IDirectInput7A *This, HWND h, DWORD f) { return DIERR_UNSUPPORTED; }
static HRESULT WINAPI di_Initialize(IDirectInput7A *This, HINSTANCE i, DWORD v) { return DI_OK; }
static HRESULT WINAPI di_FindDevice(IDirectInput7A *This, REFGUID g, LPCSTR name, LPGUID out) { return DIERR_DEVICENOTREG; }

static const IDirectInput7AVtbl di_vtbl = {
    di_QueryInterface, di_AddRef, di_Release, di_CreateDevice, di_EnumDevices, di_GetDeviceStatus, di_RunControlPanel,
    di_Initialize, di_FindDevice, di_CreateDeviceEx,
};

void input_init(void)
{
    InitializeCriticalSection(&g_lock);
    if (!g_test) CloseHandle(CreateThread(NULL, 0, raw_thread, NULL, 0, NULL));
}

HRESULT input_create(REFIID riid, void **out)
{
    if (!out) return E_POINTER;
    *out = NULL;
    DInput *d = calloc(1, sizeof *d);
    d->iface.lpVtbl = (IDirectInput7AVtbl *)&di_vtbl;
    d->ref = 1;
    HRESULT r = di_QueryInterface(&d->iface, riid, out);
    di_Release(&d->iface);
    log_line("input: DirectInput %s: the port's keyboard and mouse (%08lx)", fmt_guid(riid), r);
    return r;
}
