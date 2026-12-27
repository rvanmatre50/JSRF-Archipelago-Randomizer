/* Archipelago fork: the Custom Graffiti window (Windows), Archipelago > Custom Graffiti...
 *
 * Shows the game's graffiti designs by size, with the player's own pictures where they have put one, and puts a picture
 * in (Choose picture..., or a file dropped onto a design) or takes it out again (rando_graffiti.c does the work). Like the
 * tracker it has a thread and a window of its own, its layout comes from rando_graffiti_view.c, and it is drawn with GDI
 * into an off-screen bitmap. It remembers its place, the size shown and Fit / Fill in graffiti.txt in the data folder. */
#ifdef _WIN32
#include <windows.h>
#include <windowsx.h>
#include <shellapi.h>
#include <commdlg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "rando/rando.h"
#include "rando/rando_graffiti_view.h"

#define MAX_ITEMS  600
#define WM_GV_FRONT (WM_APP + 1)
#define CHECK      12               /* checkerboard squares, in the design's own pixels */

static HWND g_hwnd;
static int g_running;
static HICON g_icon;
static GvView g_view;
static GvItem g_items[MAX_ITEMS];
static int g_nitems;
static HFONT g_font[GV_FONTS];
static RECT g_place;
static int g_have_place;

/* the pictures shown, for the size shown: the design over a checkerboard, as a DIB at the design's own size */
typedef struct { HBITMAP bmp; int w, h, tried; } Pic;
static Pic g_pic[RANDO_GRF_DESIGNS];
static int g_pic_size = -1;

static void pics_drop(void)
{
    int i;
    for (i = 0; i < RANDO_GRF_DESIGNS; i++) {
        if (g_pic[i].bmp) DeleteObject(g_pic[i].bmp);
        memset(&g_pic[i], 0, sizeof g_pic[i]);
    }
}
static void pic_forget(int design)
{
    if (design < 0 || design >= RANDO_GRF_DESIGNS) return;
    if (g_pic[design].bmp) DeleteObject(g_pic[design].bmp);
    memset(&g_pic[design], 0, sizeof g_pic[design]);
}
static Pic *pic_get(int design)
{
    Pic *p;
    uint8_t *rgba = NULL;
    int w = 0, h = 0, x, y;
    BITMAPINFO bi;
    uint8_t *bits = NULL;
    if (g_pic_size != g_view.size) { pics_drop(); g_pic_size = g_view.size; }
    if (design < 0 || design >= RANDO_GRF_DESIGNS) return NULL;
    p = &g_pic[design];
    if (p->bmp || p->tried) return p->bmp ? p : NULL;
    p->tried = 1;
    if (!rando_graffiti_picture(g_view.size, design, 0, &rgba, &w, &h)) return NULL;
    memset(&bi, 0, sizeof bi);
    bi.bmiHeader.biSize = sizeof bi.bmiHeader;
    bi.bmiHeader.biWidth = w;
    bi.bmiHeader.biHeight = -h;                    /* top-down */
    bi.bmiHeader.biPlanes = 1;
    bi.bmiHeader.biBitCount = 32;
    bi.bmiHeader.biCompression = BI_RGB;
    p->bmp = CreateDIBSection(NULL, &bi, DIB_RGB_COLORS, (void **)&bits, NULL, 0);
    if (!p->bmp || !bits) { free(rgba); if (p->bmp) DeleteObject(p->bmp); p->bmp = NULL; return NULL; }
    for (y = 0; y < h; y++)
        for (x = 0; x < w; x++) {
            const uint8_t *s = rgba + ((size_t)y * w + x) * 4;
            uint8_t *d = bits + ((size_t)y * w + x) * 4;
            int bg = ((x / CHECK + y / CHECK) & 1) ? 0x40 : 0x30, a = s[3];
            d[0] = (uint8_t)((s[2] * a + bg * (255 - a)) / 255);
            d[1] = (uint8_t)((s[1] * a + bg * (255 - a)) / 255);
            d[2] = (uint8_t)((s[0] * a + (bg + 8) * (255 - a)) / 255);
            d[3] = 255;
        }
    free(rgba);
    p->w = w; p->h = h;
    return p;
}

static void custom_refresh(void)
{
    int s, d;
    for (s = 0; s < RANDO_GRF_SIZES; s++) {
        g_view.custom[s] = 0;
        for (d = 0; d < RANDO_GRF_DESIGNS; d++)
            if (rando_graffiti_is_custom(s, d)) g_view.custom[s] |= 1u << d;
    }
}

/* ---- graffiti.txt: "x y w h size design fill" ---- */
static void prefs_path(char *out, size_t n)
{
    char dir[512];
    rando_data_dir(dir, sizeof dir);
    snprintf(out, n, "%s\\graffiti.txt", dir);
}
static void prefs_load(void)
{
    char path[600];
    int x, y, w, h, size, design, fill;
    FILE *f;
    prefs_path(path, sizeof path);
    if (!(f = fopen(path, "rb"))) return;
    if (fscanf(f, "%d %d %d %d %d %d %d", &x, &y, &w, &h, &size, &design, &fill) == 7 && w > 100 && h > 100) {
        RECT r = { x, y, x + w, y + h };
        if (MonitorFromRect(&r, MONITOR_DEFAULTTONULL)) { g_place = r; g_have_place = 1; }
        g_view.size = size >= 0 && size < RANDO_GRF_SIZES ? size : 0;
        g_view.design = design >= 0 && design < RANDO_GRF_DESIGNS ? design : 0;
        g_view.fill = fill != 0;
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
    fprintf(f, "%ld %ld %ld %ld %d %d %d\n", (long)g_place.left, (long)g_place.top, (long)(g_place.right - g_place.left),
            (long)(g_place.bottom - g_place.top), g_view.size, g_view.design, g_view.fill);
    fclose(f);
}
static void remember_place(HWND h)
{
    RECT r;
    if (IsIconic(h) || IsZoomed(h) || !GetWindowRect(h, &r)) return;
    g_place = r;
    g_have_place = 1;
}

/* ---- the screen's scaling, fonts, title bar (as the tracker) ---- */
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
    static const int px[GV_FONTS] = { 12, 14, 14, 17 };
    static const int weight[GV_FONTS] = { FW_NORMAL, FW_NORMAL, FW_SEMIBOLD, FW_BOLD };
    int i;
    g_view.scale = dpi / 96.0f;
    for (i = 0; i < GV_FONTS; i++) {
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
        if (fn && fn(h, 20, &on, sizeof on) != S_OK) fn(h, 19, &on, sizeof on);
    }
}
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
    HDC dc = BeginPaint(h, &ps), mem, src;
    HBITMAP bmp;
    HGDIOBJ old_bmp, old_brush, old_pen, old_font;
    int i, w, hh;
    GetClientRect(h, &rc);
    w = rc.right; hh = rc.bottom;
    if (w <= 0 || hh <= 0) { EndPaint(h, &ps); return; }
    mem = CreateCompatibleDC(dc);
    src = CreateCompatibleDC(dc);
    bmp = CreateCompatibleBitmap(dc, w, hh);
    old_bmp = SelectObject(mem, bmp);
    old_brush = SelectObject(mem, GetStockObject(DC_BRUSH));
    old_pen = SelectObject(mem, GetStockObject(DC_PEN));
    old_font = SelectObject(mem, g_font[GV_BODY]);
    SetBkMode(mem, TRANSPARENT);
    SetStretchBltMode(mem, HALFTONE);
    SetBrushOrgEx(mem, 0, 0, NULL);
    g_view.measure = measure;
    g_view.measure_ctx = mem;
    g_nitems = gv_layout(&g_view, w, hh, g_items, MAX_ITEMS);
    for (i = 0; i < g_nitems; i++) {
        const GvItem *it = &g_items[i];
        RECT r = { it->x, it->y, it->x + it->w, it->y + it->h };
        switch (it->op) {
        case GV_FILL:
            SetDCBrushColor(mem, rgb(it->color));
            FillRect(mem, &r, (HBRUSH)GetStockObject(DC_BRUSH));
            break;
        case GV_ROUND:
            SetDCBrushColor(mem, rgb(it->color));
            SetDCPenColor(mem, rgb(it->color));
            RoundRect(mem, r.left, r.top, r.right, r.bottom, 2 * it->radius, 2 * it->radius);
            break;
        case GV_PICTURE: {
            Pic *p = pic_get(it->id - GV_ID_DESIGN0);
            if (p) {
                HGDIOBJ o = SelectObject(src, p->bmp);
                StretchBlt(mem, r.left, r.top, it->w, it->h, src, 0, 0, p->w, p->h, SRCCOPY);
                SelectObject(src, o);
            } else {
                SetDCBrushColor(mem, rgb(it->color));
                FillRect(mem, &r, (HBRUSH)GetStockObject(DC_BRUSH));
            }
            break;
        }
        case GV_TEXT: {
            wchar_t wt[200];
            UINT fmt = DT_SINGLELINE | DT_VCENTER | DT_END_ELLIPSIS | DT_NOPREFIX
                     | (it->align == GV_CENTER ? DT_CENTER : it->align == GV_RIGHT ? DT_RIGHT : DT_LEFT);
            to_wide(it->text, wt, 200);
            SelectObject(mem, g_font[it->font < GV_FONTS ? it->font : GV_BODY]);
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
    DeleteDC(src);
    DeleteDC(mem);
    EndPaint(h, &ps);
}

static void say(const char *msg, int bad)
{
    snprintf(g_view.message, sizeof g_view.message, "%s", msg);
    g_view.message_bad = bad;
}

/* a picture file (wide path) into the design picked */
static void put_picture(const wchar_t *path)
{
    FILE *f = _wfopen(path, L"rb");
    long n;
    uint8_t *d = NULL;
    char why[200], msg[200];
    int size = g_view.size, design = g_view.design;
    if (!f) { say("That file could not be opened", 1); return; }
    fseek(f, 0, SEEK_END); n = ftell(f); fseek(f, 0, SEEK_SET);
    if (n <= 0 || n > (200l << 20) || !(d = (uint8_t *)malloc((size_t)n)) || fread(d, 1, (size_t)n, f) != (size_t)n) {
        fclose(f); free(d);
        say(n > (200l << 20) ? "That file is too big" : "That file could not be read", 1);
        return;
    }
    fclose(f);
    if (rando_graffiti_set(size, design, d, (size_t)n, g_view.fill, why, sizeof why)) {
        snprintf(msg, sizeof msg, "%s %02d is your picture now. Choose it in the Garage's graffiti menu to use it.",
                 rando_graffiti_size_name(size), design + 1);
        say(msg, 0);
    } else say(why[0] ? why : "That picture could not be used", 1);
    free(d);
    custom_refresh();
    pic_forget(design);
}

static void choose_picture(HWND h)
{
    OPENFILENAMEW ofn;
    wchar_t file[1024] = L"";
    memset(&ofn, 0, sizeof ofn);
    ofn.lStructSize = sizeof ofn;
    ofn.hwndOwner = h;
    ofn.lpstrFilter = L"Pictures (PNG, JPEG, BMP, GIF, TGA)\0*.png;*.jpg;*.jpeg;*.bmp;*.gif;*.tga\0All files\0*.*\0";
    ofn.lpstrFile = file;
    ofn.nMaxFile = 1024;
    ofn.lpstrTitle = L"A picture for this graffiti design";
    ofn.Flags = OFN_FILEMUSTEXIST | OFN_PATHMUSTEXIST | OFN_NOCHANGEDIR | OFN_EXPLORER;
    if (GetOpenFileNameW(&ofn)) put_picture(file);
}

static void open_folder(void)
{
    char dir[512], p[600];
    wchar_t wp[600];
    rando_data_dir(dir, sizeof dir);
    snprintf(p, sizeof p, "%s\\graffiti", dir);
    CreateDirectoryA(p, NULL);
    MultiByteToWideChar(CP_ACP, 0, p, -1, wp, 600);
    ShellExecuteW(NULL, L"open", wp, NULL, NULL, SW_SHOWNORMAL);
}

static void click(HWND h, int id)
{
    if (id >= GV_ID_SIZE0 && id < GV_ID_SIZE0 + RANDO_GRF_SIZES) {
        int s = id - GV_ID_SIZE0, d;
        if (s != g_view.size) {
            g_view.size = s;
            g_view.scroll = 0;
            g_view.design = 0;
            for (d = 0; d < RANDO_GRF_DESIGNS; d++)               /* start on a picture of yours, if there is one */
                if (g_view.custom[s] >> d & 1u) { g_view.design = d; break; }
            g_view.message[0] = 0;
        }
    } else if (id >= GV_ID_DESIGN0 && id < GV_ID_DESIGN0 + RANDO_GRF_DESIGNS) {
        g_view.design = id - GV_ID_DESIGN0;
        g_view.message[0] = 0;
    } else if (id == GV_ID_CHOOSE || id == GV_ID_PREVIEW) {
        choose_picture(h);
    } else if (id == GV_ID_ORIGINAL) {
        char msg[160];
        rando_graffiti_clear(g_view.size, g_view.design);
        custom_refresh();
        pic_forget(g_view.design);
        snprintf(msg, sizeof msg, "%s %02d is the game's own again (choose it in the Garage's graffiti menu).",
                 rando_graffiti_size_name(g_view.size), g_view.design + 1);
        say(msg, 0);
    } else if (id == GV_ID_FIT || id == GV_ID_FILL) {
        g_view.fill = id == GV_ID_FILL;
    } else if (id == GV_ID_FOLDER) {
        open_folder();
    } else return;
    remember_place(h);
    prefs_save();
    InvalidateRect(h, NULL, FALSE);
}

static LRESULT CALLBACK proc(HWND h, UINT msg, WPARAM wp, LPARAM lp)
{
    static int wheel_rest;
    switch (msg) {
    case WM_CREATE:
        make_fonts(window_dpi(h));
        DragAcceptFiles(h, TRUE);
        return 0;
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
        mm->ptMinTrackSize.x = (LONG)(720 * s);
        mm->ptMinTrackSize.y = (LONG)(480 * s);
        return 0;
    }
    case WM_DPICHANGED: {
        const RECT *r = (const RECT *)lp;
        make_fonts(HIWORD(wp));
        SetWindowPos(h, NULL, r->left, r->top, r->right - r->left, r->bottom - r->top, SWP_NOZORDER | SWP_NOACTIVATE);
        InvalidateRect(h, NULL, FALSE);
        return 0;
    }
    case WM_LBUTTONDOWN:
        click(h, gv_hit(g_items, g_nitems, GET_X_LPARAM(lp), GET_Y_LPARAM(lp)));
        return 0;
    case WM_LBUTTONDBLCLK: {
        int id = gv_hit(g_items, g_nitems, GET_X_LPARAM(lp), GET_Y_LPARAM(lp));
        if (id >= GV_ID_DESIGN0 && id < GV_ID_DESIGN0 + RANDO_GRF_DESIGNS) { click(h, id); choose_picture(h); InvalidateRect(h, NULL, FALSE); }
        return 0;
    }
    case WM_DROPFILES: {
        HDROP drop = (HDROP)wp;
        POINT pt;
        wchar_t file[1024];
        int id;
        DragQueryPoint(drop, &pt);
        id = gv_hit(g_items, g_nitems, pt.x, pt.y);
        if (id >= GV_ID_DESIGN0 && id < GV_ID_DESIGN0 + RANDO_GRF_DESIGNS) g_view.design = id - GV_ID_DESIGN0;
        if (DragQueryFileW(drop, 0, file, 1024)) put_picture(file);
        DragFinish(drop);
        remember_place(h);
        prefs_save();
        InvalidateRect(h, NULL, FALSE);
        return 0;
    }
    case WM_MOUSEWHEEL: {
        POINT pt = { GET_X_LPARAM(lp), GET_Y_LPARAM(lp) };
        int notches;
        ScreenToClient(h, &pt);
        wheel_rest += GET_WHEEL_DELTA_WPARAM(wp);
        notches = wheel_rest / WHEEL_DELTA;
        wheel_rest -= notches * WHEEL_DELTA;
        if (notches && gv_wheel(&g_view, g_items, g_nitems, pt.x, pt.y, notches)) InvalidateRect(h, NULL, FALSE);
        return 0;
    }
    case WM_SETCURSOR:
        if (LOWORD(lp) == HTCLIENT) {
            POINT pt;
            int id;
            GetCursorPos(&pt);
            ScreenToClient(h, &pt);
            id = gv_hit(g_items, g_nitems, pt.x, pt.y);
            SetCursor(LoadCursor(NULL, (id && id != GV_ID_GRID) ? IDC_HAND : IDC_ARROW));
            return TRUE;
        }
        break;
    case WM_GV_FRONT:
        if (IsIconic(h)) ShowWindow(h, SW_RESTORE);
        SetWindowPos(h, HWND_TOP, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_SHOWWINDOW);
        SetForegroundWindow(h);
        return 0;
    case WM_DESTROY: {
        int i;
        remember_place(h);
        prefs_save();
        pics_drop();
        g_pic_size = -1;
        for (i = 0; i < GV_FONTS; i++) if (g_font[i]) { DeleteObject(g_font[i]); g_font[i] = NULL; }
        PostQuitMessage(0);
        return 0;
    }
    default:
        break;
    }
    return DefWindowProcW(h, msg, wp, lp);
}

static DWORD WINAPI graffiti_thread(LPVOID unused)
{
    WNDCLASSEXW wc;
    MSG m;
    HWND h;
    int x = CW_USEDEFAULT, y = CW_USEDEFAULT, w, hh;
    UINT dpi;
    (void)unused;
    memset(&wc, 0, sizeof wc);
    wc.cbSize = sizeof wc;
    wc.style = CS_DBLCLKS;
    wc.lpfnWndProc = proc;
    wc.hInstance = GetModuleHandleW(NULL);
    wc.hCursor = LoadCursor(NULL, IDC_ARROW);
    wc.hIcon = wc.hIconSm = g_icon;
    wc.lpszClassName = L"JSRFUnleashedGraffiti";
    RegisterClassExW(&wc);
    memset(&g_view, 0, sizeof g_view);
    g_view.size = 0;
    prefs_load();
    custom_refresh();
    { HDC dc = GetDC(NULL); dpi = (UINT)GetDeviceCaps(dc, LOGPIXELSX); ReleaseDC(NULL, dc); }
    w = MulDiv(900, (int)dpi, 96); hh = MulDiv(680, (int)dpi, 96);
    if (g_have_place) { x = g_place.left; y = g_place.top; w = g_place.right - g_place.left; hh = g_place.bottom - g_place.top; }
    h = CreateWindowExW(0, wc.lpszClassName, L"JSRF Custom Graffiti", WS_OVERLAPPEDWINDOW,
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
        fprintf(stderr, "[GRAFFITI] the Custom Graffiti window could not be made (%lu)\n", (unsigned long)GetLastError());
    }
    __atomic_store_n(&g_running, 0, __ATOMIC_RELEASE);
    return 0;
}

/* From the game window's thread (the menu). */
void rando_graffiti_window(void *game_hwnd)
{
    HWND h = __atomic_load_n(&g_hwnd, __ATOMIC_ACQUIRE);
    HANDLE th;
    if (h) { PostMessageW(h, WM_GV_FRONT, 0, 0); return; }
    if (__atomic_exchange_n(&g_running, 1, __ATOMIC_ACQ_REL)) return;
    if (game_hwnd && !g_icon) {
        g_icon = (HICON)SendMessageW((HWND)game_hwnd, WM_GETICON, ICON_BIG, 0);
        if (!g_icon) g_icon = (HICON)GetClassLongPtrW((HWND)game_hwnd, GCLP_HICON);
    }
    th = CreateThread(NULL, 0, graffiti_thread, NULL, 0, NULL);
    if (th) CloseHandle(th);
    else __atomic_store_n(&g_running, 0, __ATOMIC_RELEASE);
}
#endif
