/*
 * rando_win_ui.h -- Archipelago fork (Windows): what the Connect window (rando_win_ui.c) shares with the Play Offline
 * window (rando_offline_win.c): archipelago.txt, the visual styles, and dialogs built in memory.
 */
#ifndef JSRF_RANDO_WIN_UI_H
#define JSRF_RANDO_WIN_UI_H
#ifdef _WIN32
#include <windows.h>
#include <stddef.h>
void rando_winui_read_config(char *server, char *slot, char *password, size_t n);
int  rando_winui_write_config(const char *server, const char *slot, const char *password, const char *offline);
int  rando_winui_theme_begin(ULONG_PTR *cookie);
void rando_winui_theme_end(int themed, ULONG_PTR cookie);
void rando_winui_set_text(HWND dlg, int id, const char *utf8);
void rando_winui_get_text(HWND dlg, int id, char *utf8, size_t n);
void rando_winui_hint(HWND dlg, int id, const wchar_t *text);
WORD *rando_winui_put_string(WORD *p, const wchar_t *s);
/* one control: cls 0x80 button, 0x81 edit, 0x82 static, 0x85 combo box */
WORD *rando_winui_put_item(WORD *p, DWORD style, short x, short y, short cx, short cy, WORD id, WORD cls,
                           const wchar_t *text);
#endif
#endif
