/* La Pallastrike Revived: the port's DLL.

   LaPallastrike.exe is a Blitz3D program (the runtime, with FMOD linked in; the game's own code in the RCDATA
   resource 1111). It imports DDRAW.dll, so this DLL takes that name and is loaded from the game folder before any of
   the game's code runs. The DLL
   - is the game's DirectDraw 7 / Direct3D 7, drawn with Direct3D 9 (dd7_*.c, gpu9.c);
   - is the game's DirectInput 7 (input.c): Windows' DirectInput writes every program that uses it in the registry;
   - keeps the Extra page's copies in the game folder and Windows' settings untouched (files.c);
   - plays the movies (movie.c);
   - shows all five resolutions on the start page (startpage.c);
   - handles the window (game.c) and the background test runs (test.c).
   Nothing outside the game folder is written. */
#include "port.h"
#include "log.h"
#include "dd7.h"
#include <objbase.h>
#include <stdio.h>
#include <stdlib.h>

#define KNOWN_BUILD 0x46a7a44c   /* LaPallastrike.exe's PE time stamp (2007-07-25) */

char g_game[MAX_PATH];
char g_ini[MAX_PATH];
BOOL g_test;
static HMODULE g_self;

int ini_int(const char *section, const char *key, int def)
{
    return GetPrivateProfileIntA(section, key, def, g_ini);
}

void ini_str(const char *section, const char *key, const char *def, char *out, DWORD size)
{
    GetPrivateProfileStringA(section, key, def, out, size, g_ini);
    char *sc = strchr(out, ';');   /* a comment after the value */
    if (sc) *sc = 0;
    for (int n = lstrlenA(out); n > 0 && (out[n - 1] == ' ' || out[n - 1] == '\t'); ) out[--n] = 0;
}

BOOL hook_iat(HMODULE mod, const char *dll, const char *fn, void *repl, void **orig)
{
    BYTE *base = (BYTE *)mod;
    IMAGE_NT_HEADERS *nt = (IMAGE_NT_HEADERS *)(base + ((IMAGE_DOS_HEADER *)base)->e_lfanew);
    IMAGE_DATA_DIRECTORY dir = nt->OptionalHeader.DataDirectory[IMAGE_DIRECTORY_ENTRY_IMPORT];
    if (!dir.VirtualAddress) return FALSE;
    BOOL done = FALSE;
    for (IMAGE_IMPORT_DESCRIPTOR *d = (IMAGE_IMPORT_DESCRIPTOR *)(base + dir.VirtualAddress); d->Name; d++) {
        if (lstrcmpiA((char *)base + d->Name, dll)) continue;
        IMAGE_THUNK_DATA *names = (IMAGE_THUNK_DATA *)(base + (d->OriginalFirstThunk ? d->OriginalFirstThunk : d->FirstThunk));
        IMAGE_THUNK_DATA *addrs = (IMAGE_THUNK_DATA *)(base + d->FirstThunk);
        for (; names->u1.AddressOfData; names++, addrs++) {
            if (IMAGE_SNAP_BY_ORDINAL(names->u1.Ordinal)) continue;
            IMAGE_IMPORT_BY_NAME *ibn = (IMAGE_IMPORT_BY_NAME *)(base + names->u1.AddressOfData);
            if (lstrcmpA((char *)ibn->Name, fn)) continue;
            DWORD old;
            VirtualProtect(&addrs->u1.Function, sizeof(void *), PAGE_READWRITE, &old);
            if (orig && !done) *orig = (void *)addrs->u1.Function;
            addrs->u1.Function = (ULONG_PTR)repl;
            VirtualProtect(&addrs->u1.Function, sizeof(void *), old, &old);
            done = TRUE;
        }
    }
    if (!done) log_line("hook: %s!%s is not imported", dll, fn);
    return done;
}

/* ---- DirectDraw: the exe's imports ---- */

HRESULT WINAPI DirectDrawEnumerateExA(LPDDENUMCALLBACKEXA cb, void *ctx, DWORD flags)
{
    cb(NULL, "Primary Display Driver", "display", ctx, NULL);
    return DD_OK;
}

HRESULT WINAPI DirectDrawEnumerateA(LPDDENUMCALLBACKA cb, void *ctx)
{
    cb(NULL, "Primary Display Driver", "display", ctx);
    return DD_OK;
}

HRESULT WINAPI DirectDrawCreateEx(GUID *guid, void **out, const GUID *iid, IUnknown *outer)
{
    return dd7_DirectDrawCreateEx(guid, out, iid, outer);
}

/* FMOD looks for DirectDrawCreateEx only to learn the DirectX version (when DirectSoundCreate8 is missing). */
HRESULT WINAPI DirectDrawCreate(GUID *guid, LPDIRECTDRAW *out, IUnknown *outer)
{
    log_line("DirectDrawCreate: not supported");
    return DDERR_UNSUPPORTED;
}

/* ---- DirectInput ---- */

static HRESULT WINAPI my_DirectInputCreateEx(HINSTANCE inst, DWORD version, REFIID riid, void **out, IUnknown *outer)
{
    log_line("DirectInputCreateEx version %04lx", version);
    return input_create(riid, out);
}

/* ---- tests: where a crash happens ---- */

/* The runtime turns every exception into its "Memory access violation" box: with the full log (level 2) the first
   ones are logged where they happen, as module + offset, with the registers and the return addresses on the stack. */
void code_where(char *out, int size, DWORD_PTR a)
{
    HMODULE m = NULL;
    char name[MAX_PATH] = "?";
    if (GetModuleHandleExA(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                           (LPCSTR)a, &m) && m) {
        GetModuleFileNameA(m, name, MAX_PATH);
        const char *base = strrchr(name, '\\');
        _snprintf_s(out, size, _TRUNCATE, "%s+%Ix", base ? base + 1 : name, a - (DWORD_PTR)m);
    } else _snprintf_s(out, size, _TRUNCATE, "%08Ix", a);
}

/* The return addresses on a stack (values that point into code), up to n of them. */
void log_stack(DWORD esp, int n)
{
    DWORD *sp = (DWORD *)(ULONG_PTR)esp;
    char at[MAX_PATH];
    for (int i = 0; i < 512 && n > 0; i++) {
        MEMORY_BASIC_INFORMATION mi;
        if (!VirtualQuery(sp + i, &mi, sizeof mi) || mi.State != MEM_COMMIT) break;
        DWORD v = sp[i];
        if (VirtualQuery((void *)(ULONG_PTR)v, &mi, sizeof mi) && mi.State == MEM_COMMIT &&
            (mi.Protect & (PAGE_EXECUTE_READ | PAGE_EXECUTE_READWRITE | PAGE_EXECUTE))) {
            code_where(at, sizeof at, v);
            log_line("  stack +%03x: %s", i * 4, at);
            n--;
        }
    }
}

static LONG CALLBACK on_exception(EXCEPTION_POINTERS *e)
{
    static LONG logged;
    DWORD code = e->ExceptionRecord->ExceptionCode;
    if (code != EXCEPTION_ACCESS_VIOLATION && code != EXCEPTION_ILLEGAL_INSTRUCTION && code != EXCEPTION_INT_DIVIDE_BY_ZERO)
        return EXCEPTION_CONTINUE_SEARCH;
    if (InterlockedIncrement(&logged) > 8) return EXCEPTION_CONTINUE_SEARCH;
    CONTEXT *c = e->ContextRecord;
    char at[MAX_PATH];
    code_where(at, sizeof at, c->Eip);
    log_line("exception %08lx at %s (%s %08Ix) eax %08lx ebx %08lx ecx %08lx edx %08lx esi %08lx edi %08lx ebp %08lx esp %08lx",
             code, at, e->ExceptionRecord->ExceptionInformation[0] ? "writing" : "reading",
             e->ExceptionRecord->ExceptionInformation[1], c->Eax, c->Ebx, c->Ecx, c->Edx, c->Esi, c->Edi, c->Ebp, c->Esp);
    log_stack(c->Esp, 10);
    return EXCEPTION_CONTINUE_SEARCH;
}

/* ---- start-up ---- */

static void init(void)
{
    GetModuleFileNameA(NULL, g_game, MAX_PATH);
    char *name = strrchr(g_game, '\\');
    *name++ = 0;
    if (lstrcmpiA(name, "LaPallastrike.exe")) return;   /* another program loaded this DLL as its DirectDraw */
    wsprintfA(g_ini, "%s\\PallastrikeRevived.ini", g_game);
    /* The game opens its files by relative paths (grafica_3d\..., script\..., dati\salva.mnz). */
    SetCurrentDirectoryA(g_game);

    char env[16];
    g_test = GetEnvironmentVariableA("PLS_TEST", env, sizeof env) && env[0] == '1';
    g_log_level = ini_int("port", "log", 1);
    if (GetEnvironmentVariableA("PLS_LOG_LEVEL", env, sizeof env)) g_log_level = atoi(env);
    if (g_log_level > 0) {
        char path[MAX_PATH];
        wsprintfA(path, "%s\\PallastrikeRevived.log", g_game);
        log_open(path);
    }
    HMODULE exe = GetModuleHandleA(NULL);
    IMAGE_NT_HEADERS *nt = (IMAGE_NT_HEADERS *)((BYTE *)exe + ((IMAGE_DOS_HEADER *)exe)->e_lfanew);
    log_line("La Pallastrike Revived: game %s, exe time stamp %08lx%s", g_game, nt->FileHeader.TimeDateStamp,
             nt->FileHeader.TimeDateStamp == KNOWN_BUILD ? "" : " (not the known build)");

    if (g_log_level >= 2) AddVectoredExceptionHandler(1, on_exception);
    dd7_init();
    input_init();
    hook_iat(exe, "DINPUT.dll", "DirectInputCreateEx", my_DirectInputCreateEx, NULL);
    files_init(exe);
    movie_init(exe);
    startpage_init(exe);
    game_init(exe);
    test_init(exe);
}

BOOL WINAPI DllMain(HINSTANCE inst, DWORD reason, LPVOID reserved)
{
    if (reason == DLL_PROCESS_ATTACH) {
        g_self = inst;
        DisableThreadLibraryCalls(inst);
        init();
    } else if (reason == DLL_PROCESS_DETACH) {
        log_line("exit");
        log_close();
    }
    return TRUE;
}
