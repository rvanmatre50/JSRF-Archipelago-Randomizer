/* Archipelago fork: the window's Archipelago > Play Offline... window (Windows).
 *
 * Every option of the apworld (k_rando_options, made from its options.py by gen_tables.py), in its panels, each one
 * set to a value or to Random; a seed number (empty: a new one). Make Seed and Play makes the seed in the game
 * (rando_gen.c: the apworld's own pool and logic, checked beatable), writes it and its spoiler log to the offline folder
 * beside archipelago.txt, names it in archipelago.txt (offline=) and starts it (rando_local.c plays it in place of a
 * server). Continue plays the last seed again; Connect... goes back online. The options are kept for next time
 * (offline/options.txt). Built in memory like the Connect window (rando_win_ui.c), with its visual styles. */
#ifdef _WIN32
#include <windows.h>
#include <shellapi.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "rando/rando.h"
#include "rando/rando_tables.h"
#include "rando/rando_gen.h"
#include "rando/rando_win_ui.h"

enum { ID_DESC = 1101, ID_SEED, ID_CONTINUE, ID_SPOILER, ID_DEFAULTS, ID_OPT0 = 2000 };
#define RANDOM_TEXT "Random"

static int g_opt[RANDO_OPTIONS];
static char g_last[64];
static char g_dir[512];

/* the groups: the apworld's panels (by name, k_rando_option_panels), their column and the order down it. Game Options'
   Goal joins the Goal panel (Death Link, the panel's other option, needs other players); Multiworld is Hints here */
static const struct { const char *panel[2]; int col; const char *title; } k_groups[] = {
    { { "Game Options", "Goal" }, 0, "Goal" }, { { "Starting Out", NULL }, 0, "Starting Out" },
    { { "Upgrades", NULL }, 0, "Upgrades" }, { { "Checks", NULL }, 1, "Checks" }, { { "Traps", NULL }, 1, "Traps" },
    { { "Multiworld", NULL }, 1, "Hints" } };
#define NGROUPS ((int)(sizeof k_groups / sizeof k_groups[0]))
static int in_group(int g, const RandoOption *o)
{
    int k;
    for (k = 0; k < 2; k++)
        if (k_groups[g].panel[k] && o->panel < sizeof k_rando_option_panels / sizeof k_rando_option_panels[0]
            && !strcmp(k_groups[g].panel[k], k_rando_option_panels[o->panel])) return 1;
    return 0;
}

static int widen(const char *utf8, wchar_t *w, int n)
{
    if (!MultiByteToWideChar(CP_UTF8, 0, utf8, -1, w, n)) w[0] = 0;
    return (int)wcslen(w);
}

static int file_exists(const char *path)
{
    FILE *f = fopen(path, "rb");
    if (f) fclose(f);
    return f != NULL;
}

/* the text box wants \r\n */
static void set_desc(HWND dlg, size_t i)
{
    static char text[2400], crlf[4800];
    char *a, *b;
    rando_gen_option_help(i, text, sizeof text);
    for (a = text, b = crlf; *a && b < crlf + sizeof crlf - 3; a++) { if (*a == '\n') *b++ = '\r'; *b++ = *a; }
    *b = 0;
    rando_winui_set_text(dlg, ID_DESC, crlf);
}

static void fill_option(HWND dlg, size_t i)
{
    const RandoOption *o = &k_rando_options[i];
    HWND cb = GetDlgItem(dlg, ID_OPT0 + (int)i);
    wchar_t w[96];
    char t[32];
    int c, sel = 0;
    SendMessageW(cb, CB_RESETCONTENT, 0, 0);
    widen(RANDOM_TEXT, w, 96);
    SendMessageW(cb, CB_SETITEMDATA, (WPARAM)SendMessageW(cb, CB_ADDSTRING, 0, (LPARAM)w), (LPARAM)RANDO_GEN_RANDOM);
    if (o->kind == RANDO_OPT_RANGE) {
        int v[3] = { o->min, o->def, o->max };
        for (c = 0; c < 3; c++) {
            if ((c == 1 && v[1] == v[0]) || (c == 2 && (v[2] == v[1] || v[2] == v[0]))) continue;
            snprintf(t, sizeof t, "%d", v[c]);
            widen(t, w, 96);
            SendMessageW(cb, CB_ADDSTRING, 0, (LPARAM)w);
        }
        if (g_opt[i] == RANDO_GEN_RANDOM) snprintf(t, sizeof t, RANDOM_TEXT);
        else snprintf(t, sizeof t, "%d", g_opt[i]);
        rando_winui_set_text(dlg, ID_OPT0 + (int)i, t);
        return;
    }
    for (c = 0; c < o->nchoices; c++) {
        LRESULT at;
        widen(o->choices[c].name, w, 96);
        at = SendMessageW(cb, CB_ADDSTRING, 0, (LPARAM)w);
        SendMessageW(cb, CB_SETITEMDATA, (WPARAM)at, (LPARAM)o->choices[c].value);
        if (o->choices[c].value == g_opt[i]) sel = (int)at;
    }
    SendMessageW(cb, CB_SETCURSEL, (WPARAM)sel, 0);
}

/* the options as set: 1, or 0 after saying which one is wrong */
static int read_options(HWND dlg, int *opt)
{
    size_t i;
    for (i = 0; i < RANDO_OPTIONS; i++) {
        const RandoOption *o = &k_rando_options[i];
        opt[i] = g_opt[i];
        if (!o->offline) continue;
        if (o->kind == RANDO_OPT_RANGE) {
            char t[64], *end;
            long v;
            rando_winui_get_text(dlg, ID_OPT0 + (int)i, t, sizeof t);
            if (!_stricmp(t, RANDOM_TEXT)) { opt[i] = RANDO_GEN_RANDOM; continue; }
            v = strtol(t, &end, 10);
            if (!t[0] || *end || v < o->min || v > o->max) {
                wchar_t w[300];
                char msg[300];
                snprintf(msg, sizeof msg, "%s: type a number from %d to %d, or pick Random.", o->name, o->min, o->max);
                widen(msg, w, 300);
                MessageBoxW(dlg, w, L"Play Offline", MB_OK | MB_ICONINFORMATION);
                SetFocus(GetDlgItem(dlg, ID_OPT0 + (int)i));
                return 0;
            }
            opt[i] = (int)v;
        } else {
            HWND cb = GetDlgItem(dlg, ID_OPT0 + (int)i);
            LRESULT sel = SendMessageW(cb, CB_GETCURSEL, 0, 0);
            if (sel >= 0) opt[i] = (int)SendMessageW(cb, CB_GETITEMDATA, (WPARAM)sel, 0);
        }
    }
    return 1;
}

static void show_last(HWND dlg)
{
    char path[700], text[120];
    int have = 0, spoiler = 0;
    if (g_last[0]) {
        rando_gen_seed_path(g_dir, g_last, path, sizeof path);
        have = file_exists(path);
        rando_gen_spoiler_path(g_dir, g_last, path, sizeof path);
        spoiler = have && file_exists(path);
    }
    snprintf(text, sizeof text, have ? "Continue %s" : "Continue", g_last);
    rando_winui_set_text(dlg, ID_CONTINUE, text);
    EnableWindow(GetDlgItem(dlg, ID_CONTINUE), have);
    EnableWindow(GetDlgItem(dlg, ID_SPOILER), spoiler);
}

/* archipelago.txt: the same server, slot and password, and this seed played in place of them */
static int play(HWND dlg, const char *name)
{
    char server[256], slot[256], password[256];
    rando_winui_read_config(server, slot, password, sizeof server);
    if (!rando_winui_write_config(server, slot, password, name)) {
        MessageBoxW(dlg, L"Could not save archipelago.txt in the JSRF Unleashed folder.", L"Play Offline",
                    MB_OK | MB_ICONWARNING);
        return 0;
    }
    fprintf(stderr, "[RANDO] Play Offline window: %s\n", name);
    rando_ap_request(RANDO_REQ_CONNECT);
    return 1;
}

static INT_PTR CALLBACK offline_proc(HWND dlg, UINT msg, WPARAM wp, LPARAM lp)
{
    size_t i;
    (void)lp;
    switch (msg) {
    case WM_INITDIALOG:
        rando_data_dir(g_dir, sizeof g_dir);
        rando_gen_options_load(g_dir, g_opt, g_last, sizeof g_last);
        for (i = 0; i < RANDO_OPTIONS; i++) if (k_rando_options[i].offline) fill_option(dlg, i);
        SendDlgItemMessageW(dlg, ID_SEED, EM_LIMITTEXT, 10, 0);
        rando_winui_hint(dlg, ID_SEED, L"Empty: a new seed");
        rando_winui_set_text(dlg, ID_DESC, "The apworld's options, with its defaults. Click an option to read what it does."
                             "\r\n\r\nThe seed is made here, for JSRF alone (no server, no other players), the way "
                             "Archipelago makes one. Its spoiler log goes in the offline folder beside archipelago.txt.");
        show_last(dlg);
        SetFocus(GetDlgItem(dlg, IDOK));
        return FALSE;
    case WM_COMMAND: {
        int id = LOWORD(wp), code = HIWORD(wp);
        if (id >= ID_OPT0 && id < ID_OPT0 + (int)RANDO_OPTIONS) {
            if (code == CBN_SETFOCUS) set_desc(dlg, (size_t)(id - ID_OPT0));
            return TRUE;
        }
        switch (id) {
        case IDOK: {
            static RandoGenSeed seed;
            int opt[RANDO_OPTIONS];
            char t[32], why[200], msg[600];
            wchar_t w[600];
            unsigned long long number = 0;
            HCURSOR was;
            int ok;
            if (!read_options(dlg, opt)) return TRUE;
            rando_winui_get_text(dlg, ID_SEED, t, sizeof t);
            if (t[0]) {
                number = strtoull(t, NULL, 10);
                if (!number || number > 9999999999ull) {
                    MessageBoxW(dlg, L"The seed number is a whole number from 1 to 9999999999 (or leave it empty for a new seed).",
                                L"Play Offline", MB_OK | MB_ICONINFORMATION);
                    SetFocus(GetDlgItem(dlg, ID_SEED));
                    return TRUE;
                }
            }
            was = SetCursor(LoadCursorW(NULL, (LPCWSTR)IDC_WAIT));
            ok = rando_gen_make(opt, number, &seed, why, sizeof why) && rando_gen_save(&seed, g_dir, why, sizeof why);
            SetCursor(was);
            if (!ok) {
                snprintf(msg, sizeof msg, "No seed was made: %s", why);
                widen(msg, w, 600);
                MessageBoxW(dlg, w, L"Play Offline", MB_OK | MB_ICONWARNING);
                return TRUE;
            }
            memcpy(g_opt, opt, sizeof g_opt);
            snprintf(g_last, sizeof g_last, "%s", seed.name);
            rando_gen_options_save(g_dir, g_opt, g_last);
            if (!play(dlg, seed.name)) return TRUE;
            EndDialog(dlg, 1);
            snprintf(msg, sizeof msg, "%s is ready (%d locations).\n\nStart a New Game, or load a save that isn't tied to "
                     "another seed, to play it. The tracker (F4) shows what's in logic and has the hints; the spoiler log "
                     "is in the offline folder beside archipelago.txt.", seed.name, seed.nlocations);
            widen(msg, w, 600);
            MessageBoxW(GetParent(dlg), w, L"Play Offline", MB_OK | MB_ICONINFORMATION);
            return TRUE;
        }
        case ID_CONTINUE:
            if (g_last[0] && play(dlg, g_last)) EndDialog(dlg, 2);
            return TRUE;
        case ID_SPOILER: {
            char path[700], *c;
            wchar_t w[700];
            rando_gen_spoiler_path(g_dir, g_last, path, sizeof path);
            for (c = path; *c; c++) if (*c == '/') *c = '\\';
            widen(path, w, 700);
            ShellExecuteW(dlg, L"open", w, NULL, NULL, SW_SHOWNORMAL);
            return TRUE;
        }
        case ID_DEFAULTS:
            for (i = 0; i < RANDO_OPTIONS; i++) {
                g_opt[i] = k_rando_options[i].def;
                if (k_rando_options[i].offline) fill_option(dlg, i);
            }
            return TRUE;
        case IDCANCEL:
            EndDialog(dlg, 0);
            return TRUE;
        }
        break;
    }
    }
    return FALSE;
}

void rando_offline_dialog(void *hwnd)
{
    static DWORD buf[8192];
    DLGTEMPLATE *dt = (DLGTEMPLATE *)buf;
    WORD *p;
    wchar_t w[128];
    int g, col_y[2] = { 6, 6 }, y, items = 0;
    const short colx[2] = { 8, 240 }, colw = 222;
    ULONG_PTR cookie = 0;
    int themed = rando_winui_theme_begin(&cookie);
    size_t i;
    memset(buf, 0, sizeof buf);
    dt->style = DS_MODALFRAME | DS_CENTER | DS_SETFONT | WS_POPUP | WS_CAPTION | WS_SYSMENU;
    dt->cx = 470;
    p = (WORD *)(dt + 1);
    *p++ = 0;                                            /* no menu */
    *p++ = 0;                                            /* the standard dialog class */
    p = rando_winui_put_string(p, L"Play Offline");
    *p++ = 9;                                            /* font size */
    p = rando_winui_put_string(p, L"Segoe UI");
    for (g = 0; g < NGROUPS; g++) {
        int c = k_groups[g].col, rows = 0, top = col_y[c], r = 0;
        for (i = 0; i < RANDO_OPTIONS; i++) rows += k_rando_options[i].offline && in_group(g, &k_rando_options[i]);
        if (!rows) continue;
        widen(k_groups[g].title, w, 128);
        p = rando_winui_put_item(p, BS_GROUPBOX, colx[c], (short)top, colw, (short)(14 + rows * 16), 0xFFFF, 0x80, w);
        items++;
        for (i = 0; i < RANDO_OPTIONS; i++) {
            const RandoOption *o = &k_rando_options[i];
            short ry;
            if (!o->offline || !in_group(g, o)) continue;
            ry = (short)(top + 11 + r * 16);
            widen(o->name, w, 128);
            p = rando_winui_put_item(p, SS_LEFT | SS_CENTERIMAGE, (short)(colx[c] + 7), ry, 124, 14, 0xFFFF, 0x82, w);
            p = rando_winui_put_item(p, (o->kind == RANDO_OPT_RANGE ? CBS_DROPDOWN | CBS_AUTOHSCROLL : CBS_DROPDOWNLIST)
                                     | WS_VSCROLL | WS_TABSTOP, (short)(colx[c] + 134), ry, (short)(colw - 141), 160,
                                     (WORD)(ID_OPT0 + i), 0x85, L"");
            items += 2;
            r++;
        }
        col_y[c] = top + 14 + rows * 16 + 5;
    }
    y = col_y[0] > col_y[1] ? col_y[0] : col_y[1];
    p = rando_winui_put_item(p, ES_MULTILINE | ES_READONLY | ES_AUTOVSCROLL | WS_VSCROLL, 8, (short)y, 454, 62, ID_DESC,
                             0x81, L"");
    y += 68;
    p = rando_winui_put_item(p, SS_LEFT | SS_CENTERIMAGE, 8, (short)y, 48, 14, 0xFFFF, 0x82, L"Seed number");
    p = rando_winui_put_item(p, ES_AUTOHSCROLL | ES_NUMBER | WS_TABSTOP, 58, (short)y, 84, 14, ID_SEED, 0x81, L"");
    p = rando_winui_put_item(p, BS_PUSHBUTTON | WS_TABSTOP, 392, (short)y, 70, 14, ID_DEFAULTS, 0x80, L"Defaults");
    items += 4;
    y += 22;
    p = rando_winui_put_item(p, BS_DEFPUSHBUTTON | WS_TABSTOP, 8, (short)y, 92, 16, IDOK, 0x80, L"Make Seed and Play");
    p = rando_winui_put_item(p, BS_PUSHBUTTON | WS_TABSTOP, 104, (short)y, 150, 16, ID_CONTINUE, 0x80, L"Continue");
    p = rando_winui_put_item(p, BS_PUSHBUTTON | WS_TABSTOP, 258, (short)y, 70, 16, ID_SPOILER, 0x80, L"Spoiler Log");
    p = rando_winui_put_item(p, BS_PUSHBUTTON | WS_TABSTOP, 412, (short)y, 50, 16, IDCANCEL, 0x80, L"Cancel");
    items += 4;
    dt->cdit = (WORD)items;
    dt->cy = (short)(y + 24);
    DialogBoxIndirectParamW(GetModuleHandleW(NULL), dt, (HWND)hwnd, offline_proc, 0);
    rando_winui_theme_end(themed, cookie);
}
#endif
