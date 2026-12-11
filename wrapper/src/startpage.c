/* The start page's five resolutions.

   The game's first screen (Graphics 400,300 in a window, FUN at 0x100097cb of the linked code) picks the resolution
   and the effects, saved in dati\inizio.mnz. The game knows five resolutions (sceltareso 0..4: 640x480, 800x600,
   1024x768, 1280x960, 1600x1200, with their fonts in font_new\font_<width> and their pictures), but the page's
   button loop stops at 1024x768 (`cmp dword ptr [ebp-0x38], 2` at 0x1000a2ba), and script\interfaccia_inizio.mnz
   gives the two last buttons places over the others.

   With [display] all_resolutions=1 (the default) the port shows them: the loop goes to 4 in a copy of the program's
   code (the RCDATA resource 1111, handed to the runtime by LockResource), and the page's layout is read from
   Revived\interfaccia_inizio.mnz (tools\build.py: the original, the two buttons right of "Risoluzione"). */
#include "port.h"
#include "log.h"

#define CODE_LOOP 0xa2ba   /* the loop's cmp in the linked code (the resource holds it 4 bytes further on) */
static const BYTE loop_cmp[] = { 0x81, 0x7d, 0xc8, 0x02, 0x00, 0x00, 0x00 };   /* cmp dword ptr [ebp-0x38], 2 */

static const void *g_code;   /* the resource as Windows maps it */
static BYTE *g_patched;      /* the copy handed to the runtime */

static LPVOID (WINAPI *real_LockResource)(HGLOBAL);

static LPVOID WINAPI my_LockResource(HGLOBAL res)
{
    LPVOID p = real_LockResource(res);
    return p && p == g_code && g_patched ? g_patched : p;
}

static char g_layout[MAX_PATH];   /* Revived\interfaccia_inizio.mnz */

static HANDLE (WINAPI *real_CreateFileA)(LPCSTR, DWORD, DWORD, LPSECURITY_ATTRIBUTES, DWORD, DWORD, HANDLE);

static HANDLE WINAPI my_CreateFileA(LPCSTR name, DWORD access, DWORD share, LPSECURITY_ATTRIBUTES sa, DWORD disp,
                                    DWORD flags, HANDLE tmpl)
{
    static const char want[] = "script\\interfaccia_inizio.mnz";
    int n = name ? lstrlenA(name) : 0, k = sizeof want - 1;
    if (n >= k && !lstrcmpiA(name + n - k, want) && !(access & GENERIC_WRITE)) {
        log_debug("startpage: %s read from %s", name, g_layout);
        name = g_layout;
    }
    return real_CreateFileA(name, access, share, sa, disp, flags, tmpl);
}

void startpage_init(HMODULE exe)
{
    if (!ini_int("display", "all_resolutions", 1)) return;
    wsprintfA(g_layout, "%s\\Revived\\interfaccia_inizio.mnz", g_game);
    if (GetFileAttributesA(g_layout) == INVALID_FILE_ATTRIBUTES) {
        log_line("startpage: %s missing: the start page keeps its three resolutions", g_layout);
        return;
    }
    HRSRC r = FindResourceA(exe, MAKEINTRESOURCEA(1111), (LPCSTR)RT_RCDATA);
    HGLOBAL h = r ? LoadResource(exe, r) : NULL;
    DWORD size = r ? SizeofResource(exe, r) : 0;
    g_code = h ? LockResource(h) : NULL;
    if (!g_code || size < 4 + CODE_LOOP + sizeof loop_cmp ||
        memcmp((const BYTE *)g_code + 4 + CODE_LOOP, loop_cmp, sizeof loop_cmp)) {
        log_line("startpage: not the known program: the start page keeps its three resolutions");
        return;
    }
    g_patched = HeapAlloc(GetProcessHeap(), 0, size);
    if (!g_patched) return;
    memcpy(g_patched, g_code, size);
    g_patched[4 + CODE_LOOP + 3] = 4;
    hook_iat(exe, "KERNEL32.dll", "LockResource", my_LockResource, (void **)&real_LockResource);
    hook_iat(exe, "KERNEL32.dll", "CreateFileA", my_CreateFileA, (void **)&real_CreateFileA);
    log_line("startpage: five resolutions");
}
