/* Archipelago fork: the window's Archipelago > Connect... window (Windows).
 *
 * A small dialog with the server, slot name and password, filled from
 * archipelago.txt in the engine's data folder. Connect writes the file and
 * asks the game thread to (re)connect (rando_ap_request); the file is read
 * again at the next start, so the details are kept. The dialog is built in
 * memory (no resource file) and runs on the window's thread, which pauses the
 * game while it is open, as the window's other menus do.
 *
 * The engine has no Common Controls 6 manifest, so its windows get the old
 * square controls. This window turns on Windows' visual styles for itself
 * only: it activates the Common Controls 6 manifest Windows keeps in
 * shell32.dll (resource 124) while it is open, so its buttons and text boxes
 * look like any other Windows 10/11 app's (rounded, themed, hover effects),
 * and the text boxes show a grey hint while empty. If that fails it still
 * works, with the old look. */
#ifdef _WIN32
#include <windows.h>
#include <commctrl.h>
#include <stdio.h>
#include <string.h>
#include "rando/rando.h"
#include "rando/rando_win_ui.h"

enum { ID_SERVER = 1001, ID_SLOT, ID_PASSWORD, ID_STATUS, ID_DISCONNECT };
#define hint rando_winui_hint
#define set_text rando_winui_set_text
#define get_text rando_winui_get_text
#define put_string rando_winui_put_string
#define put_item rando_winui_put_item

static void file_path(char *out, size_t n)
{
    char dir[512];
    rando_data_dir(dir, sizeof dir);
    snprintf(out, n, "%s\\archipelago.txt", dir);
}

/* key=value from archipelago.txt (UTF-8), or "" */
void rando_winui_read_config(char *server, char *slot, char *password, size_t n)
{
    char path[600], line[512];
    FILE *f;
    server[0] = slot[0] = password[0] = 0;
    file_path(path, sizeof path);
    f = fopen(path, "rb");
    if (!f) return;
    while (fgets(line, sizeof line, f)) {
        char *eq = strchr(line, '='), *v, *e;
        size_t l = strlen(line);
        while (l && (line[l - 1] == '\n' || line[l - 1] == '\r' || line[l - 1] == ' ')) line[--l] = 0;
        if (line[0] == '#' || !eq) continue;
        *eq = 0;
        for (e = eq; e > line && e[-1] == ' '; e--) e[-1] = 0;
        for (v = eq + 1; *v == ' '; v++) { }
        if (!strcmp(line, "server")) snprintf(server, n, "%s", v);
        else if (!strcmp(line, "slot")) snprintf(slot, n, "%s", v);
        else if (!strcmp(line, "password")) snprintf(password, n, "%s", v);
    }
    fclose(f);
}

/* offline: Play Offline's seed (played instead of connecting), NULL or "" for none (Connect) */
int rando_winui_write_config(const char *server, const char *slot, const char *password, const char *offline)
{
    char path[600];
    FILE *f;
    file_path(path, sizeof path);
    f = fopen(path, "wb");
    if (!f) return 0;
    fprintf(f, "# Archipelago connection for JSRF Unleashed (Archipelago fork).\r\n"
               "# Written by Archipelago > Connect... and Play Offline...; read when the game starts.\r\n"
               "server=%s\r\nslot=%s\r\npassword=%s\r\n", server, slot, password);
    if (offline && offline[0])
        fprintf(f, "# Play Offline: this seed (in the offline folder) is played instead of connecting.\r\n"
                   "offline=%s\r\n", offline);
    fclose(f);
    return 1;
}
#define read_config rando_winui_read_config
static int write_config(const char *server, const char *slot, const char *password)
{
    return rando_winui_write_config(server, slot, password, NULL);
}

void rando_winui_set_text(HWND dlg, int id, const char *utf8)
{
    wchar_t w[512];
    if (!MultiByteToWideChar(CP_UTF8, 0, utf8, -1, w, 512)) w[0] = 0;
    SetDlgItemTextW(dlg, id, w);
}

void rando_winui_get_text(HWND dlg, int id, char *utf8, size_t n)
{
    wchar_t w[512];
    char *a, *b;
    GetDlgItemTextW(dlg, id, w, 512);
    if (!WideCharToMultiByte(CP_UTF8, 0, w, -1, utf8, (int)n, NULL, NULL)) utf8[0] = 0;
    for (a = utf8; *a == ' '; a++) { }                 /* no spaces around it */
    memmove(utf8, a, strlen(a) + 1);
    for (b = utf8 + strlen(utf8); b > utf8 && b[-1] == ' '; b--) b[-1] = 0;
}

static INT_PTR CALLBACK connect_proc(HWND dlg, UINT msg, WPARAM wp, LPARAM lp)
{
    char server[256], slot[256], password[256], status[200];
    (void)lp;
    switch (msg) {
    case WM_INITDIALOG:
        read_config(server, slot, password, sizeof server);
        set_text(dlg, ID_SERVER, server[0] ? server : "archipelago.gg:38281");
        set_text(dlg, ID_SLOT, slot);
        set_text(dlg, ID_PASSWORD, password);
        rando_ap_status_text(status, sizeof status);
        set_text(dlg, ID_STATUS, status);
        SendDlgItemMessageW(dlg, ID_SERVER, EM_LIMITTEXT, 200, 0);
        SendDlgItemMessageW(dlg, ID_SLOT, EM_LIMITTEXT, 16, 0);     /* Archipelago slot names: 16 characters */
        SendDlgItemMessageW(dlg, ID_PASSWORD, EM_LIMITTEXT, 200, 0);
        hint(dlg, ID_SERVER, L"archipelago.gg:38281");
        hint(dlg, ID_SLOT, L"Your slot name");
        hint(dlg, ID_PASSWORD, L"Leave empty if there is none");
        SetFocus(GetDlgItem(dlg, slot[0] ? IDOK : ID_SLOT));
        return FALSE;                                   /* focus set here */
    case WM_COMMAND:
        switch (LOWORD(wp)) {
        case IDOK:
            get_text(dlg, ID_SERVER, server, sizeof server);
            get_text(dlg, ID_SLOT, slot, sizeof slot);
            get_text(dlg, ID_PASSWORD, password, sizeof password);
            if (!server[0] || !slot[0]) {
                MessageBoxW(dlg, L"Type the server's address (like archipelago.gg:38281) and your slot name.",
                            L"Archipelago", MB_OK | MB_ICONINFORMATION);
                SetFocus(GetDlgItem(dlg, server[0] ? ID_SLOT : ID_SERVER));
                return TRUE;
            }
            if (!write_config(server, slot, password)) {
                MessageBoxW(dlg, L"Could not save archipelago.txt in the JSRF Unleashed folder.",
                            L"Archipelago", MB_OK | MB_ICONWARNING);
                return TRUE;
            }
            fprintf(stderr, "[RANDO] Connect window: %s as %s\n", server, slot);
            rando_ap_request(RANDO_REQ_CONNECT);
            EndDialog(dlg, 1);
            return TRUE;
        case ID_DISCONNECT:
            rando_ap_request(RANDO_REQ_DISCONNECT);
            EndDialog(dlg, 2);
            return TRUE;
        case IDCANCEL:
            EndDialog(dlg, 0);
            return TRUE;
        }
        break;
    }
    return FALSE;
}

/* ---- visual styles for this window only ------------------------------------- */
static HANDLE themed_context(void)
{
    static HANDLE ctx = INVALID_HANDLE_VALUE;
    static int tried;
    if (!tried) {
        ACTCTXW ac;
        wchar_t dir[MAX_PATH];
        tried = 1;
        if (!GetSystemDirectoryW(dir, MAX_PATH)) return ctx;
        memset(&ac, 0, sizeof ac);
        ac.cbSize = sizeof ac;
        ac.dwFlags = ACTCTX_FLAG_RESOURCE_NAME_VALID | ACTCTX_FLAG_ASSEMBLY_DIRECTORY_VALID;
        ac.lpSource = L"shell32.dll";
        ac.lpResourceName = MAKEINTRESOURCEW(124);       /* shell32's Common Controls 6 manifest */
        ac.lpAssemblyDirectory = dir;
        ctx = CreateActCtxW(&ac);
        if (ctx == INVALID_HANDLE_VALUE)
            fprintf(stderr, "[RANDO] Connect window: no visual styles (CreateActCtx error %lu)\n", GetLastError());
    }
    return ctx;
}

/* Loads Common Controls 6 inside the active context and registers its classes,
 * so the dialog's BUTTON / EDIT / STATIC are the themed ones. */
static void themed_controls(void)
{
    typedef BOOL (WINAPI *InitFn)(const INITCOMMONCONTROLSEX *);
    HMODULE cc = LoadLibraryW(L"comctl32.dll");
    InitFn init = cc ? (InitFn)(void *)GetProcAddress(cc, "InitCommonControlsEx") : NULL;
    if (init) {
        INITCOMMONCONTROLSEX icc;
        icc.dwSize = sizeof icc;
        icc.dwICC = ICC_STANDARD_CLASSES;
        init(&icc);
    }
}

void rando_winui_hint(HWND dlg, int id, const wchar_t *text)
{
    SendDlgItemMessageW(dlg, id, 0x1501 /* EM_SETCUEBANNER */, TRUE, (LPARAM)text);
}

/* ---- the dialog template, built in memory ---------------------------------- */
WORD *rando_winui_put_string(WORD *p, const wchar_t *s)
{
    do { *p++ = (WORD)*s; } while (*s++);
    return p;
}

WORD *rando_winui_put_item(WORD *p, DWORD style, short x, short y, short cx, short cy, WORD id, WORD cls,
                           const wchar_t *text)
{
    DLGITEMTEMPLATE *it;
    p = (WORD *)(((ULONG_PTR)p + 3) & ~(ULONG_PTR)3);   /* each item starts on a DWORD */
    it = (DLGITEMTEMPLATE *)p;
    it->style = style | WS_CHILD | WS_VISIBLE;
    it->dwExtendedStyle = cls == 0x81 ? WS_EX_CLIENTEDGE : 0;   /* text boxes: the themed edge */
    it->x = x; it->y = y; it->cx = cx; it->cy = cy; it->id = id;
    p = (WORD *)(it + 1);
    *p++ = 0xFFFF; *p++ = cls;                           /* 0x80 button, 0x81 edit, 0x82 static */
    p = put_string(p, text);
    *p++ = 0;                                            /* no creation data */
    return p;
}

/* the visual styles, for one of these windows while it is open */
int rando_winui_theme_begin(ULONG_PTR *cookie)
{
    HANDLE ctx = themed_context();
    int themed = ctx != INVALID_HANDLE_VALUE && ActivateActCtx(ctx, cookie);
    if (themed) themed_controls();
    return themed;
}
void rando_winui_theme_end(int themed, ULONG_PTR cookie) { if (themed) DeactivateActCtx(0, cookie); }

void rando_ap_dialog(void *hwnd)
{
    static DWORD buf[1024];
    DLGTEMPLATE *dt = (DLGTEMPLATE *)buf;
    WORD *p;
    const DWORD edit = ES_AUTOHSCROLL | WS_TABSTOP;
    ULONG_PTR cookie = 0;
    int themed = rando_winui_theme_begin(&cookie);
    memset(buf, 0, sizeof buf);
    dt->style = DS_MODALFRAME | DS_CENTER | DS_SETFONT | WS_POPUP | WS_CAPTION | WS_SYSMENU;
    dt->cdit = 10;
    dt->cx = 240; dt->cy = 156;
    p = (WORD *)(dt + 1);
    *p++ = 0;                                            /* no menu */
    *p++ = 0;                                            /* the standard dialog class */
    p = put_string(p, L"Archipelago");
    *p++ = 9;                                            /* font size */
    p = put_string(p, L"Segoe UI");
    p = put_item(p, SS_LEFT, 10, 8, 220, 9, 0xFFFF, 0x82, L"Server (address:port)");
    p = put_item(p, edit, 10, 18, 220, 14, ID_SERVER, 0x81, L"");
    p = put_item(p, SS_LEFT, 10, 38, 220, 9, 0xFFFF, 0x82, L"Slot name");
    p = put_item(p, edit, 10, 48, 220, 14, ID_SLOT, 0x81, L"");
    p = put_item(p, SS_LEFT, 10, 68, 220, 9, 0xFFFF, 0x82, L"Password (only if the room has one)");
    p = put_item(p, edit | ES_PASSWORD, 10, 78, 220, 14, ID_PASSWORD, 0x81, L"");
    p = put_item(p, SS_LEFT, 10, 100, 220, 20, ID_STATUS, 0x82, L"");
    p = put_item(p, BS_DEFPUSHBUTTON | WS_TABSTOP, 66, 130, 52, 16, IDOK, 0x80, L"Connect");
    p = put_item(p, BS_PUSHBUTTON | WS_TABSTOP, 122, 130, 54, 16, ID_DISCONNECT, 0x80, L"Disconnect");
    p = put_item(p, BS_PUSHBUTTON | WS_TABSTOP, 180, 130, 50, 16, IDCANCEL, 0x80, L"Cancel");
    DialogBoxIndirectParamW(GetModuleHandleW(NULL), dt, (HWND)hwnd, connect_proc, 0);
    rando_winui_theme_end(themed, cookie);
}
#endif
