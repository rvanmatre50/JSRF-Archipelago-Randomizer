/* Archipelago fork: the tracker window (Windows), Archipelago > Tracker... or F4.
 *
 * A window of its own, on a thread of its own, so it stays open and up to date while the game runs (the Connect window
 * is modal and pauses the game). Its contents come from rando_tracker_view.c as a list of shapes and texts, drawn here
 * with GDI into an off-screen bitmap and copied in one go (no flicker). The game thread publishes a snapshot of the slot
 * a few times a second while the window is open (rando_track.h); a timer here picks up the newest one.
 *
 * It follows the screen's scaling (the engine is per-monitor DPI aware) and remembers its place, size and choices in
 * tracker.txt in the data folder. It is not owned by the game window (an owned window on another thread would share
 * the game window's input queue), so it can sit on a second screen; "Always on top" keeps it over the game. */
#ifdef _WIN32
#include <windows.h>
#include <windowsx.h>
#include <stdio.h>
#include <string.h>
#include "rando/rando.h"
#include "rando/rando_track.h"
#include "rando/rando_tracker_view.h"

#define MAX_ITEMS   4000
#define WM_TR_FRONT (WM_APP + 1)
#define TIMER_MS    200

static HWND g_hwnd;                 /* the tracker window, NULL when closed (written by its thread) */
static int g_running;               /* its thread is running */
static HICON g_icon;
static RandoTrack g_t;
static unsigned g_serial, g_open_serial;   /* the snapshot taken when the window opened may be an old one */
static DWORD g_fresh_at;
static int g_had_fresh;
static RtView g_view;
static RandoHints g_hints;          /* the server's hints, read here every tick (live while the game is paused) */
static RtItem g_items[MAX_ITEMS];
static int g_nitems;
static HFONT g_font[RT_FONTS];
static RECT g_place;                /* the window's last normal place (screen) */
static int g_have_place;
static char g_title_slot[64];

/* ---- tracker.txt: "x y w h on_top only_get hide_done area [fold_kinds fold_areas fold_hints]" (area -2: the Hints
 * page; the folded sections in hex, missing in an older file) ---- */
static void prefs_path(char *out, size_t n)
{
    char dir[512];
    rando_data_dir(dir, sizeof dir);
    snprintf(out, n, "%s\\tracker.txt", dir);
}
static void prefs_load(void)
{
    char path[600];
    int x, y, w, h, top, get, hide, area;
    unsigned fk, fa, fh;
    FILE *f;
    prefs_path(path, sizeof path);
    g_view.area = -1;
    if (!(f = fopen(path, "rb"))) return;
    if (fscanf(f, "%d %d %d %d %d %d %d %d", &x, &y, &w, &h, &top, &get, &hide, &area) == 8 && w > 100 && h > 100) {
        RECT r = { x, y, x + w, y + h };
        if (MonitorFromRect(&r, MONITOR_DEFAULTTONULL)) { g_place = r; g_have_place = 1; }   /* still on a screen */
        g_view.on_top = top != 0; g_view.only_get = get != 0; g_view.hide_done = hide != 0;
        g_view.area = area >= -1 && area < RANDO_AREA_COUNT ? area : -1;
        g_view.page = area == -2;
        if (fscanf(f, "%x %x %x", &fk, &fa, &fh) == 3) { g_view.fold_kinds = fk; g_view.fold_areas = fa; g_view.fold_hints = fh; }
    }
    fclose(f);
}
static void prefs_save(void)
{
    char path[600];
    FILE *f;
    if (!g_have_place) return;
    prefs_path(path, sizeof path);
    if (!(f = fopen(path, "wb"))) return;
    fprintf(f, "%ld %ld %ld %ld %d %d %d %d %x %x %x\n", (long)g_place.left, (long)g_place.top,
            (long)(g_place.right - g_place.left), (long)(g_place.bottom - g_place.top), g_view.on_top, g_view.only_get,
            g_view.hide_done, g_view.page ? -2 : g_view.area, g_view.fold_kinds, g_view.fold_areas, g_view.fold_hints);
    fclose(f);
}
static void remember_place(HWND h)
{
    RECT r;
    if (IsIconic(h) || IsZoomed(h) || !GetWindowRect(h, &r)) return;
    g_place = r;
    g_have_place = 1;
}

/* ---- the screen's scaling ---- */
static UINT window_dpi(HWND h)
{
    typedef UINT (WINAPI *GetDpiForWindowFn)(HWND);
    static GetDpiForWindowFn fn;
    static int looked;
    UINT dpi = 0;
    if (!looked) { looked = 1; fn = (GetDpiForWindowFn)(void *)GetProcAddress(GetModuleHandleW(L"user32.dll"), "GetDpiForWindow"); }
    if (fn && h) dpi = fn(h);
    if (!dpi) { HDC dc = GetDC(NULL); dpi = (UINT)GetDeviceCaps(dc, LOGPIXELSX); ReleaseDC(NULL, dc); }
    return dpi ? dpi : 96;
}
static void make_fonts(UINT dpi)
{
    static const int px[RT_FONTS] = { 12, 14, 14, 17 };
    static const int weight[RT_FONTS] = { FW_NORMAL, FW_NORMAL, FW_SEMIBOLD, FW_BOLD };
    int i;
    g_view.scale = dpi / 96.0f;
    for (i = 0; i < RT_FONTS; i++) {
        if (g_font[i]) DeleteObject(g_font[i]);
        g_font[i] = CreateFontW(-(int)(px[i] * g_view.scale + 0.5f), 0, 0, 0, weight[i], FALSE, FALSE, FALSE,
                                DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY,
                                DEFAULT_PITCH | FF_SWISS, L"Segoe UI");
    }
}
static void dark_title(HWND h)
{
    typedef HRESULT (WINAPI *SetAttrFn)(HWND, DWORD, LPCVOID, DWORD);
    HMODULE dwm = LoadLibraryW(L"dwmapi.dll");
    BOOL on = TRUE;
    if (!dwm) return;
    {
        SetAttrFn fn = (SetAttrFn)(void *)GetProcAddress(dwm, "DwmSetWindowAttribute");
        if (fn && fn(h, 20, &on, sizeof on) != S_OK) fn(h, 19, &on, sizeof on);   /* immersive dark mode (19 before 20H1) */
    }
}

/* ---- drawing ---- */
static int to_wide(const char *utf8, wchar_t *out, int n)
{
    int k = MultiByteToWideChar(CP_UTF8, 0, utf8, -1, out, n);
    if (k <= 0) { out[0] = 0; k = 1; }
    return k - 1;
}
static int measure(void *ctx, int font, const char *utf8)
{
    HDC dc = (HDC)ctx;
    wchar_t w[200];
    SIZE sz = { 0, 0 };
    int n = to_wide(utf8, w, 200);
    HGDIOBJ old = SelectObject(dc, g_font[font]);
    GetTextExtentPoint32W(dc, w, n, &sz);
    SelectObject(dc, old);
    return sz.cx;
}
static COLORREF rgb(uint32_t c) { return RGB((c >> 16) & 255, (c >> 8) & 255, c & 255); }

static void paint(HWND h)
{
    PAINTSTRUCT ps;
    RECT rc;
    HDC dc = BeginPaint(h, &ps), mem;
    HBITMAP bmp;
    HGDIOBJ old_bmp, old_brush, old_pen, old_font;
    int i, w, hh;
    GetClientRect(h, &rc);
    w = rc.right; hh = rc.bottom;
    if (w <= 0 || hh <= 0) { EndPaint(h, &ps); return; }
    mem = CreateCompatibleDC(dc);
    bmp = CreateCompatibleBitmap(dc, w, hh);
    old_bmp = SelectObject(mem, bmp);
    old_brush = SelectObject(mem, GetStockObject(DC_BRUSH));
    old_pen = SelectObject(mem, GetStockObject(DC_PEN));
    old_font = SelectObject(mem, g_font[RT_BODY]);
    SetBkMode(mem, TRANSPARENT);
    g_view.measure = measure;
    g_view.hints = &g_hints;
    g_view.measure_ctx = mem;
    g_nitems = rt_layout(&g_t, &g_view, w, hh, g_items, MAX_ITEMS);
    for (i = 0; i < g_nitems; i++) {
        const RtItem *it = &g_items[i];
        RECT r = { it->x, it->y, it->x + it->w, it->y + it->h };
        switch (it->op) {
        case RT_FILL:
            SetDCBrushColor(mem, rgb(it->color));
            FillRect(mem, &r, (HBRUSH)GetStockObject(DC_BRUSH));
            break;
        case RT_ROUND:
            SetDCBrushColor(mem, rgb(it->color));
            SetDCPenColor(mem, rgb(it->color));
            RoundRect(mem, r.left, r.top, r.right, r.bottom, 2 * it->radius, 2 * it->radius);
            break;
        case RT_DOT:
            SetDCBrushColor(mem, rgb(it->color));
            SetDCPenColor(mem, rgb(it->color));
            Ellipse(mem, r.left, r.top, r.right, r.bottom);
            break;
        case RT_TEXT: {
            wchar_t wt[200];
            UINT fmt = DT_SINGLELINE | DT_VCENTER | DT_END_ELLIPSIS | DT_NOPREFIX
                     | (it->align == RT_CENTER ? DT_CENTER : it->align == RT_RIGHT ? DT_RIGHT : DT_LEFT);
            to_wide(it->text, wt, 200);
            SelectObject(mem, g_font[it->font < RT_FONTS ? it->font : RT_BODY]);
            SetTextColor(mem, rgb(it->color));
            DrawTextW(mem, wt, -1, &r, fmt);
            break;
        }
        default: break;
        }
    }
    BitBlt(dc, 0, 0, w, hh, mem, 0, 0, SRCCOPY);
    SelectObject(mem, old_font);
    SelectObject(mem, old_pen);
    SelectObject(mem, old_brush);
    SelectObject(mem, old_bmp);
    DeleteObject(bmp);
    DeleteDC(mem);
    EndPaint(h, &ps);
}

static void set_on_top(HWND h)
{
    SetWindowPos(h, g_view.on_top ? HWND_TOPMOST : HWND_NOTOPMOST, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE);
}
static void update_title(HWND h)
{
    wchar_t title[128], slot[64];
    if (!strcmp(g_title_slot, g_t.slot)) return;
    snprintf(g_title_slot, sizeof g_title_slot, "%s", g_t.slot);
    to_wide(g_t.slot, slot, 64);
    if (slot[0]) _snwprintf(title, 128, L"JSRF Tracker - %ls", slot);
    else _snwprintf(title, 128, L"JSRF Tracker");
    title[127] = 0;
    SetWindowTextW(h, title);
}

static LRESULT CALLBACK proc(HWND h, UINT msg, WPARAM wp, LPARAM lp)
{
    static int wheel_rest;
    switch (msg) {
    case WM_CREATE:
        make_fonts(window_dpi(h));
        rando_track_want(1);
        SetTimer(h, 1, TIMER_MS, NULL);
        return 0;
    case WM_TIMER: {
        static int was_waiting = -1;
        DWORD tick = GetTickCount();
        if (rando_track_take(&g_t, &g_serial)) {
            g_fresh_at = tick;
            g_view.waiting = RT_WAIT_NO;
            update_title(h);
            InvalidateRect(h, NULL, FALSE);
        } else {
            g_view.waiting = !g_had_fresh ? RT_WAIT_NONE_YET
                           : tick - g_fresh_at > RT_STALE_MS ? RT_WAIT_STALE : RT_WAIT_NO;
        }
        if (g_serial != g_open_serial) g_had_fresh = 1;
        if (g_view.waiting != was_waiting) { was_waiting = g_view.waiting; InvalidateRect(h, NULL, FALSE); }
        {   /* the hints: straight from the connection, so they change while the game is paused too */
            static unsigned hs = ~0u;
            static int hp = -2, hc = -2, hon = -1;
            unsigned s = rando_ap_hints(&g_hints);
            if (s != hs || g_hints.points != hp || g_hints.cost != hc || g_hints.on != hon) {
                hs = s; hp = g_hints.points; hc = g_hints.cost; hon = g_hints.on;
                InvalidateRect(h, NULL, FALSE);
            }
        }
        return 0;
    }
    case WM_ERASEBKGND:
        return 1;
    case WM_PAINT:
        paint(h);
        return 0;
    case WM_SIZE:
        InvalidateRect(h, NULL, FALSE);
        return 0;
    case WM_EXITSIZEMOVE:
        remember_place(h);
        prefs_save();
        return 0;
    case WM_GETMINMAXINFO: {
        MINMAXINFO *mm = (MINMAXINFO *)lp;
        float s = g_view.scale > 0.5f ? g_view.scale : 1.0f;
        mm->ptMinTrackSize.x = (LONG)(480 * s);
        mm->ptMinTrackSize.y = (LONG)(360 * s);
        return 0;
    }
    case WM_DPICHANGED: {
        const RECT *r = (const RECT *)lp;
        make_fonts(HIWORD(wp));
        SetWindowPos(h, NULL, r->left, r->top, r->right - r->left, r->bottom - r->top, SWP_NOZORDER | SWP_NOACTIVATE);
        InvalidateRect(h, NULL, FALSE);
        return 0;
    }
    case WM_LBUTTONDOWN: {
        int id = rt_hit(g_items, g_nitems, GET_X_LPARAM(lp), GET_Y_LPARAM(lp));
        const char *item = rt_hint_item(id);
        if (item) {                       /* a Hint button: Archipelago's !hint, sent from here */
            if (strcmp(g_hints.asking, item) && rando_ap_hint(item)) {
                rando_ap_hints(&g_hints);
                InvalidateRect(h, NULL, FALSE);
            }
            return 0;
        }
        if (rt_click(&g_view, id)) {
            if (id == RT_ID_ON_TOP) set_on_top(h);
            remember_place(h);
            prefs_save();
            InvalidateRect(h, NULL, FALSE);
        }
        return 0;
    }
    case WM_MOUSEWHEEL: {
        POINT pt = { GET_X_LPARAM(lp), GET_Y_LPARAM(lp) };
        int notches;
        ScreenToClient(h, &pt);
        wheel_rest += GET_WHEEL_DELTA_WPARAM(wp);
        notches = wheel_rest / WHEEL_DELTA;
        wheel_rest -= notches * WHEEL_DELTA;
        if (notches && rt_wheel(&g_view, g_items, g_nitems, pt.x, pt.y, notches)) InvalidateRect(h, NULL, FALSE);
        return 0;
    }
    case WM_SETCURSOR:
        if (LOWORD(lp) == HTCLIENT) {
            POINT pt;
            int id;
            GetCursorPos(&pt);
            ScreenToClient(h, &pt);
            id = rt_hit(g_items, g_nitems, pt.x, pt.y);
            SetCursor(LoadCursor(NULL, (id && (id < RT_ID_LEFT_PANE || id >= RT_ID_HINT0
                                               || (id >= RT_ID_SECT_KIND0 && id < RT_ID_SECT_END))) ? IDC_HAND : IDC_ARROW));
            return TRUE;
        }
        break;
    case WM_TR_FRONT:
        if (IsIconic(h)) ShowWindow(h, SW_RESTORE);
        SetWindowPos(h, HWND_TOP, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_SHOWWINDOW);
        SetForegroundWindow(h);
        return 0;
    case WM_DESTROY: {
        int i;
        KillTimer(h, 1);
        remember_place(h);
        prefs_save();
        rando_track_want(0);
        for (i = 0; i < RT_FONTS; i++) if (g_font[i]) { DeleteObject(g_font[i]); g_font[i] = NULL; }
        PostQuitMessage(0);
        return 0;
    }
    default:
        break;
    }
    return DefWindowProcW(h, msg, wp, lp);
}

static DWORD WINAPI tracker_thread(LPVOID unused)
{
    WNDCLASSEXW wc;
    MSG m;
    HWND h;
    int x = CW_USEDEFAULT, y = CW_USEDEFAULT, w, hh;
    UINT dpi;
    (void)unused;
    memset(&wc, 0, sizeof wc);
    wc.cbSize = sizeof wc;
    wc.lpfnWndProc = proc;
    wc.hInstance = GetModuleHandleW(NULL);
    wc.hCursor = LoadCursor(NULL, IDC_ARROW);
    wc.hIcon = wc.hIconSm = g_icon;
    wc.lpszClassName = L"JSRFUnleashedTracker";
    RegisterClassExW(&wc);                         /* fails harmlessly when already registered */
    prefs_load();
    memset(&g_t, 0, sizeof g_t);
    g_serial = 0;
    g_had_fresh = 0;
    g_view.waiting = RT_WAIT_NONE_YET;
    { RandoTrack old; unsigned s0 = 0;              /* an old snapshot from an earlier window: shown, but not fresh */
      if (rando_track_take(&old, &s0) && old.serial) { g_t = old; g_serial = s0; } }
    g_open_serial = g_serial;
    g_fresh_at = GetTickCount();
    g_title_slot[0] = 1;                           /* the first snapshot sets the title */
    { HDC dc = GetDC(NULL); dpi = (UINT)GetDeviceCaps(dc, LOGPIXELSX); ReleaseDC(NULL, dc); }
    w = MulDiv(780, (int)dpi, 96); hh = MulDiv(600, (int)dpi, 96);
    if (g_have_place) { x = g_place.left; y = g_place.top; w = g_place.right - g_place.left; hh = g_place.bottom - g_place.top; }
    h = CreateWindowExW(g_view.on_top ? WS_EX_TOPMOST : 0, wc.lpszClassName, L"JSRF Tracker", WS_OVERLAPPEDWINDOW,
                        x, y, w, hh, NULL, NULL, wc.hInstance, NULL);
    if (h) {
        dark_title(h);
        __atomic_store_n(&g_hwnd, h, __ATOMIC_RELEASE);
        ShowWindow(h, SW_SHOWNORMAL);
        SetForegroundWindow(h);
        UpdateWindow(h);
        while (GetMessageW(&m, NULL, 0, 0) > 0) {
            TranslateMessage(&m);
            DispatchMessageW(&m);
        }
        __atomic_store_n(&g_hwnd, (HWND)NULL, __ATOMIC_RELEASE);
    } else {
        fprintf(stderr, "[RANDO] the tracker window could not be made (%lu)\n", (unsigned long)GetLastError());
    }
    __atomic_store_n(&g_running, 0, __ATOMIC_RELEASE);
    return 0;
}

/* From the game window's thread (the menu, F4). F4 also closes it when it is open. */
void rando_tracker_open(void *game_hwnd)
{
    HWND h = __atomic_load_n(&g_hwnd, __ATOMIC_ACQUIRE);
    HANDLE th;
    if (h) { PostMessageW(h, WM_TR_FRONT, 0, 0); return; }
    if (__atomic_exchange_n(&g_running, 1, __ATOMIC_ACQ_REL)) return;   /* it is still opening */
    if (game_hwnd && !g_icon) {
        g_icon = (HICON)SendMessageW((HWND)game_hwnd, WM_GETICON, ICON_BIG, 0);
        if (!g_icon) g_icon = (HICON)GetClassLongPtrW((HWND)game_hwnd, GCLP_HICON);
    }
    th = CreateThread(NULL, 0, tracker_thread, NULL, 0, NULL);
    if (th) CloseHandle(th);
    else __atomic_store_n(&g_running, 0, __ATOMIC_RELEASE);
}

void rando_tracker_toggle(void *game_hwnd)
{
    HWND h = __atomic_load_n(&g_hwnd, __ATOMIC_ACQUIRE);
    if (h) PostMessageW(h, WM_CLOSE, 0, 0);
    else rando_tracker_open(game_hwnd);
}
#endif
