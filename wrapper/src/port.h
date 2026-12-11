#pragma once
#include <windows.h>

/* Folders, without a trailing backslash. */
extern char g_game[MAX_PATH];       /* the game folder (where LaPallastrike.exe is) */
extern char g_ini[MAX_PATH];        /* <game>\PallastrikeRevived.ini: the port's settings */
extern BOOL g_test;                 /* PLS_TEST=1: a background test run (test.c) */

/* Replaces mod's import of dll!fn; FALSE if mod does not import it. */
BOOL hook_iat(HMODULE mod, const char *dll, const char *fn, void *repl, void **orig);
int ini_int(const char *section, const char *key, int def);
void ini_str(const char *section, const char *key, const char *def, char *out, DWORD size);

void code_where(char *out, int size, DWORD_PTR a);   /* main.c: "module+offset" of an address */
void log_stack(DWORD esp, int n);   /* main.c: the return addresses on a stack */

void game_init(HMODULE exe);        /* game.c: the window, the display modes, the cursor */
HWND game_window(void);
BOOL game_scaled_window(void);            /* the start page shown larger than the game sees it */
float game_render_scale(void);      /* how many times bigger than the game's pictures the GPU draws them */
/* game.c: the game's mouse position (its own pixels) for a point of the screen */
void game_screen_to_game(POINT *p);
void game_to_screen(POINT *p);           /* the inverse */
void game_clip_cursor(void);              /* full screen: the cursor kept on the picture */
void files_init(HMODULE exe);       /* files.c: the Extra menu's copies and programs, Windows' settings */
void movie_init(HMODULE exe);       /* movie.c: the game's movies (OpenMovie) */
void startpage_init(HMODULE exe);   /* startpage.c: the start page's five resolutions */
/* DirectInput 7 (input.c): the port's keyboard and mouse, from raw input */
void input_init(void);
HRESULT input_create(REFIID riid, void **out);
void input_watch_window(HWND hwnd);
void input_test_key(BYTE dik, BOOL down);   /* tests: DirectInput's events, made by test.c */
void input_test_button(int i, BOOL down);
void input_test_motion(LONG dx, LONG dy, LONG dz);
/* tests (test.c) */
void test_init(HMODULE exe);
void test_silence_sound(void);
BOOL test_cursor(POINT *screen);
BOOL test_cursor_game(POINT *game);  /* the test's cursor in the game's pixels; FALSE if not a test */
BOOL test_move_cursor(POINT game);   /* the game moved the mouse: the test's cursor follows; FALSE if not a test */    /* the test's cursor, in screen coordinates; FALSE if not a test */

HRESULT WINAPI dd7_DirectDrawCreateEx(GUID *guid, void **out, const GUID *iid, void *outer);   /* dd7_ddraw.c */
