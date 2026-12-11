/* What the game would change outside its folder.

   - The Extra page (the game's pagina_extra / copia_file) copies the wallpapers (WallPaper_1024, WallPaper_800), the
     screen saver's installers (ScreenSaver) and the icons (Icone La Pallastrike) into folders it makes on the
     Desktop (GetEnv("userprofile") + "\Desktop\"). The port makes those folders and copies inside the game folder,
     in Extra\. The game runs no program (no ExecFile), but should anything ask ShellExecute, nothing runs; and a
     copy into the Windows folder would be left out.
   - The runtime turns Windows' font smoothing off while it makes its fonts (SystemParametersInfo
     SPI_SETFONTSMOOTHING, for every program until it turns it back on): the port leaves Windows' setting alone and
     asks for unsmoothed fonts instead (CreateFontA, NONANTIALIASED_QUALITY), which is what the runtime wanted. */
#include "port.h"
#include "log.h"
#include <shellapi.h>
#include <stdio.h>

static char g_desktop[MAX_PATH];   /* %USERPROFILE%\Desktop\, as the game makes it */
static char g_windows[MAX_PATH];   /* the Windows folder, with a trailing backslash */

/* path with '/' as '\' in out; TRUE if it starts with prefix (case ignored), *rest after it */
static BOOL under(const char *path, const char *prefix, char *out, int size, const char **rest)
{
    lstrcpynA(out, path, size);
    for (char *c = out; *c; c++)
        if (*c == '/') *c = '\\';
    int n = lstrlenA(prefix);
    if (!n || CompareStringA(LOCALE_INVARIANT, NORM_IGNORECASE, out, min(n, lstrlenA(out)), prefix, n) != CSTR_EQUAL)
        return FALSE;
    *rest = out + n;
    return TRUE;
}

/* The game folder's Extra\ for a path on the Desktop; NULL for the Windows folder (left out); else the path. */
static const char *redirect(const char *path, char *out, int size)
{
    char norm[MAX_PATH];
    const char *rest;
    if (!path) return path;
    if (under(path, g_desktop, norm, sizeof norm, &rest)) {
        _snprintf_s(out, size, _TRUNCATE, "%s\\Extra\\%s", g_game, rest);
        return out;
    }
    if (under(path, g_windows, norm, sizeof norm, &rest)) return NULL;
    return path;
}

static BOOL (WINAPI *real_CreateDirectoryA)(LPCSTR, LPSECURITY_ATTRIBUTES);
static BOOL (WINAPI *real_CopyFileA)(LPCSTR, LPCSTR, BOOL);

static BOOL WINAPI my_CreateDirectoryA(LPCSTR path, LPSECURITY_ATTRIBUTES sa)
{
    char buf[MAX_PATH];
    const char *to = redirect(path, buf, sizeof buf);
    if (to != path) {
        log_line("files: CreateDirectory %s -> %s", path, to ? to : "(left out)");
        if (!to) return TRUE;
        char extra[MAX_PATH];
        wsprintfA(extra, "%s\\Extra", g_game);
        real_CreateDirectoryA(extra, NULL);
    }
    return real_CreateDirectoryA(to, sa);
}

static BOOL WINAPI my_CopyFileA(LPCSTR from, LPCSTR to, BOOL fail_if_exists)
{
    char buf[MAX_PATH];
    const char *dst = redirect(to, buf, sizeof buf);
    if (dst != to) {
        log_line("files: CopyFile %s -> %s", from, dst ? dst : "(left out)");
        if (!dst) return TRUE;
    }
    return real_CopyFileA(from, dst, fail_if_exists);
}

/* ExecFile: the game has none (see above). */
static HINSTANCE (WINAPI *real_ShellExecuteA)(HWND, LPCSTR, LPCSTR, LPCSTR, LPCSTR, INT);

static HINSTANCE WINAPI my_ShellExecuteA(HWND hwnd, LPCSTR op, LPCSTR file, LPCSTR params, LPCSTR dir, INT show)
{
    log_line("files: ExecFile %s %s: not run", file ? file : "", params ? params : "");
    return (HINSTANCE)33;   /* > 32: success */
}

/* ---- Windows' font smoothing ---- */

static BOOL (WINAPI *real_SystemParametersInfoA)(UINT, UINT, PVOID, UINT);

static BOOL WINAPI my_SystemParametersInfoA(UINT action, UINT ui, PVOID pv, UINT win_ini)
{
    if (action == SPI_SETFONTSMOOTHING) {
        log_debug("files: SPI_SETFONTSMOOTHING %u left out", ui);
        return TRUE;
    }
    return real_SystemParametersInfoA(action, ui, pv, win_ini);
}

static HFONT (WINAPI *real_CreateFontA)(int, int, int, int, int, DWORD, DWORD, DWORD, DWORD, DWORD, DWORD, DWORD, DWORD, LPCSTR);

static HFONT WINAPI my_CreateFontA(int h, int w, int esc, int orient, int weight, DWORD italic, DWORD underline,
                                   DWORD strike, DWORD charset, DWORD out_prec, DWORD clip_prec, DWORD quality,
                                   DWORD pitch, LPCSTR face)
{
    return real_CreateFontA(h, w, esc, orient, weight, italic, underline, strike, charset, out_prec, clip_prec,
                            NONANTIALIASED_QUALITY, pitch, face);
}

void files_init(HMODULE exe)
{
    char profile[MAX_PATH];
    if (GetEnvironmentVariableA("USERPROFILE", profile, sizeof profile))
        _snprintf_s(g_desktop, sizeof g_desktop, _TRUNCATE, "%s\\Desktop\\", profile);
    UINT n = GetWindowsDirectoryA(g_windows, MAX_PATH - 1);
    if (n && g_windows[n - 1] != '\\') lstrcatA(g_windows, "\\");
    hook_iat(exe, "KERNEL32.dll", "CreateDirectoryA", my_CreateDirectoryA, (void **)&real_CreateDirectoryA);
    hook_iat(exe, "KERNEL32.dll", "CopyFileA", my_CopyFileA, (void **)&real_CopyFileA);
    hook_iat(exe, "SHELL32.dll", "ShellExecuteA", my_ShellExecuteA, (void **)&real_ShellExecuteA);
    hook_iat(exe, "USER32.dll", "SystemParametersInfoA", my_SystemParametersInfoA, (void **)&real_SystemParametersInfoA);
    hook_iat(exe, "GDI32.dll", "CreateFontA", my_CreateFontA, (void **)&real_CreateFontA);
}
