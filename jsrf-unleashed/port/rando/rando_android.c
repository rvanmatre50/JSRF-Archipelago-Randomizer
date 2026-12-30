/* Archipelago fork: the client's windows on Android.
 *
 * On Windows the Connect window, the tracker and Custom Graffiti are windows of their own (rando_win_ui.c,
 * rando_tracker_win.c, rando_graffiti_win.c). On Android they are panels over the game, in Java
 * (port/rando/android/java/.../Archipelago.java and ApPanelView.java). The tracker and Custom Graffiti come from the
 * same portable layouts as on Windows (rando_tracker_view.c, rando_graffiti_view.c): Java asks for the layout at its
 * size, draws the shapes, texts and pictures it gets back, and hands taps and drags to the functions here. Every call
 * comes on Android's UI thread; the game thread publishes the tracker's snapshots (rando_track.h), and the hints come
 * straight from the connection (rando_ap.cpp), as for the Windows window. Play offline's screen is Java too, its
 * options and seeds from rando_gen.c (as Windows' rando_offline_win.c has them).
 *
 * Their choices are kept in tracker.txt and graffiti.txt in the data folder (the app's files folder), in a shorter
 * form than Windows' (no window place). */
#if defined(__ANDROID__) && defined(RANDO_AP)
#include <jni.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include "rando/rando.h"
#include "rando/rando_track.h"
#include "rando/rando_tracker_view.h"
#include "rando/rando_graffiti_view.h"
#include "rando/rando_tables.h"
#include "rando/rando_gen.h"

#define JFN(name) Java_com_jumatt_jsrfunleashed_Archipelago_##name
#define TR_MAX    4000
#define GV_MAX    600
#define FIELDS    11          /* per item: op font align x y w h radius color id key */
#define CHECK     12          /* the pictures' checkerboard squares, in the design's own pixels */

/* ---- strings: UTF-8 <-> Java (JNI's own "modified UTF-8" breaks on letters outside the BMP) ---- */
static jstring jstr(JNIEnv *env, const char *s)
{
    size_t n = strlen(s), k = 0, i = 0;
    jchar *u = (jchar *)malloc((n + 1) * 2 * sizeof(jchar));
    jstring r;
    if (!u) return (*env)->NewStringUTF(env, "");
    while (i < n) {
        unsigned c = (unsigned char)s[i], cp, need, j;
        if (c < 0x80) { cp = c; need = 0; }
        else if ((c & 0xE0) == 0xC0) { cp = c & 0x1F; need = 1; }
        else if ((c & 0xF0) == 0xE0) { cp = c & 0x0F; need = 2; }
        else if ((c & 0xF8) == 0xF0) { cp = c & 0x07; need = 3; }
        else { u[k++] = 0xFFFD; i++; continue; }
        if (need && i + need >= n) { u[k++] = 0xFFFD; break; }   /* cut short */
        for (j = 1; j <= need; j++) {
            unsigned d = (unsigned char)s[i + j];
            if ((d & 0xC0) != 0x80) break;
            cp = (cp << 6) | (d & 0x3F);
        }
        if (j <= need) { u[k++] = 0xFFFD; i += j; continue; }
        i += need + 1;
        if (cp >= 0x10000) { cp -= 0x10000; u[k++] = (jchar)(0xD800 + (cp >> 10)); u[k++] = (jchar)(0xDC00 + (cp & 0x3FF)); }
        else u[k++] = (jchar)cp;
    }
    r = (*env)->NewString(env, u, (jsize)k);
    free(u);
    return r;
}
static void cstr(JNIEnv *env, jstring js, char *out, size_t size)
{
    const jchar *u;
    jsize n, i;
    size_t k = 0;
    out[0] = 0;
    if (!js || size < 5) return;
    n = (*env)->GetStringLength(env, js);
    u = (*env)->GetStringChars(env, js, NULL);
    if (!u) return;
    for (i = 0; i < n && k + 4 < size; i++) {
        unsigned cp = u[i];
        if (cp >= 0xD800 && cp < 0xDC00 && i + 1 < n && u[i + 1] >= 0xDC00 && u[i + 1] < 0xE000) {
            cp = 0x10000 + ((cp - 0xD800) << 10) + (u[i + 1] - 0xDC00);
            i++;
        }
        if (cp < 0x80) out[k++] = (char)cp;
        else if (cp < 0x800) { out[k++] = (char)(0xC0 | cp >> 6); out[k++] = (char)(0x80 | (cp & 0x3F)); }
        else if (cp < 0x10000) { out[k++] = (char)(0xE0 | cp >> 12); out[k++] = (char)(0x80 | (cp >> 6 & 0x3F)); out[k++] = (char)(0x80 | (cp & 0x3F)); }
        else { out[k++] = (char)(0xF0 | cp >> 18); out[k++] = (char)(0x80 | (cp >> 12 & 0x3F)); out[k++] = (char)(0x80 | (cp >> 6 & 0x3F)); out[k++] = (char)(0x80 | (cp & 0x3F)); }
    }
    out[k] = 0;
    (*env)->ReleaseStringChars(env, js, u);
}

/* text widths, from Java's Paint (Archipelago.measure), during a layout on the UI thread */
static jclass g_cls;
static jmethodID g_measure;
static int measure(void *ctx, int font, const char *utf8)
{
    JNIEnv *env = (JNIEnv *)ctx;
    jstring s = jstr(env, utf8);
    jint w = (*env)->CallStaticIntMethod(env, g_cls, g_measure, (jint)font, s);
    (*env)->DeleteLocalRef(env, s);
    if ((*env)->ExceptionCheck(env)) { (*env)->ExceptionClear(env); return (int)strlen(utf8) * 8; }
    return w;
}
static int java_ready(JNIEnv *env)
{
    if (g_measure) return 1;
    {
        jclass c = (*env)->FindClass(env, "com/jumatt/jsrfunleashed/Archipelago");
        if (!c) { (*env)->ExceptionClear(env); return 0; }
        g_cls = (jclass)(*env)->NewGlobalRef(env, c);
        g_measure = (*env)->GetStaticMethodID(env, g_cls, "measure", "(ILjava/lang/String;)I");
        if (!g_measure) { (*env)->ExceptionClear(env); return 0; }
    }
    return 1;
}

static uint32_t now_ms(void)
{
    struct timespec t;
    clock_gettime(CLOCK_MONOTONIC, &t);
    return (uint32_t)(t.tv_sec * 1000u + t.tv_nsec / 1000000u);
}

/* a layout as {int[] fields, String[] texts} for Java */
static jobjectArray pack(JNIEnv *env, int n, const int *fields, const char *const *texts)
{
    jclass obj = (*env)->FindClass(env, "java/lang/Object"), str = (*env)->FindClass(env, "java/lang/String");
    jobjectArray out = (*env)->NewObjectArray(env, 2, obj, NULL);
    jintArray f = (*env)->NewIntArray(env, n * FIELDS);
    jobjectArray t = (*env)->NewObjectArray(env, n, str, NULL);
    int i;
    if (n) (*env)->SetIntArrayRegion(env, f, 0, n * FIELDS, fields);
    for (i = 0; i < n; i++)
        if (texts[i]) {
            jstring s = jstr(env, texts[i]);
            (*env)->SetObjectArrayElement(env, t, i, s);
            (*env)->DeleteLocalRef(env, s);
        }
    (*env)->SetObjectArrayElement(env, out, 0, f);
    (*env)->SetObjectArrayElement(env, out, 1, t);
    return out;
}
static int g_fields[TR_MAX * FIELDS];
static const char *g_texts[TR_MAX];

/* ================================ the connection ================================ */
JNIEXPORT jstring JNICALL JFN(nativeStatus)(JNIEnv *env, jclass cls)
{
    char s[300];
    (void)cls;
    rando_ap_status_text(s, sizeof s);
    return jstr(env, s);
}
JNIEXPORT void JNICALL JFN(nativeRequest)(JNIEnv *env, jclass cls, jint what)
{
    (void)env; (void)cls;
    rando_ap_request(what);
}

/* ================================ the tracker ================================ */
static RandoTrack g_t;
static unsigned g_serial, g_open_serial;
static uint32_t g_fresh_at;
static int g_had_fresh, g_tr_open, g_was_waiting = -1;
static RtView g_view;
static RandoHints g_hints;
static RtItem g_items[TR_MAX];
static int g_nitems;
static unsigned g_hs = ~0u;
static int g_hp = -2, g_hc = -2, g_hon = -1;

/* tracker.txt: "only_get hide_done area fold_kinds fold_areas fold_hints" (area -2: the Hints page) */
static void tr_path(char *out, size_t n) { char d[512]; rando_data_dir(d, sizeof d); snprintf(out, n, "%s/tracker.txt", d); }
static void tr_load(void)
{
    char p[600];
    int get, hide, area;
    unsigned fk, fa, fh;
    FILE *f;
    tr_path(p, sizeof p);
    g_view.area = -1;
    if (!(f = fopen(p, "rb"))) return;
    if (fscanf(f, "%d %d %d %x %x %x", &get, &hide, &area, &fk, &fa, &fh) == 6) {
        g_view.only_get = get != 0; g_view.hide_done = hide != 0;
        g_view.area = area >= -1 && area < RANDO_AREA_COUNT ? area : -1;
        g_view.page = area == -2;
        g_view.fold_kinds = fk; g_view.fold_areas = fa; g_view.fold_hints = fh;
    }
    fclose(f);
}
static void tr_save(void)
{
    char p[600];
    FILE *f;
    tr_path(p, sizeof p);
    if (!(f = fopen(p, "wb"))) return;
    fprintf(f, "%d %d %d %x %x %x\n", g_view.only_get, g_view.hide_done, g_view.page ? -2 : g_view.area,
            g_view.fold_kinds, g_view.fold_areas, g_view.fold_hints);
    fclose(f);
}

JNIEXPORT void JNICALL JFN(nativeTrackerOpen)(JNIEnv *env, jclass cls)
{
    RandoTrack old;
    unsigned s0 = 0;
    (void)env; (void)cls;
    if (g_tr_open) return;
    g_tr_open = 1;
    memset(&g_view, 0, sizeof g_view);
    g_view.touch = 1;
    tr_load();
    memset(&g_t, 0, sizeof g_t);
    g_serial = 0;
    g_had_fresh = 0;
    g_was_waiting = -1;
    g_view.waiting = RT_WAIT_NONE_YET;
    if (rando_track_take(&old, &s0) && old.serial) { g_t = old; g_serial = s0; }   /* an old one: shown, not fresh */
    g_open_serial = g_serial;
    g_fresh_at = now_ms();
    g_hs = ~0u; g_hp = g_hc = -2; g_hon = -1;
    rando_track_want(1);
}
JNIEXPORT void JNICALL JFN(nativeTrackerClose)(JNIEnv *env, jclass cls)
{
    (void)env; (void)cls;
    if (!g_tr_open) return;
    g_tr_open = 0;
    tr_save();
    rando_track_want(0);
}
/* every 200 ms while it is open: 1 when it needs drawing again */
JNIEXPORT jint JNICALL JFN(nativeTrackerTick)(JNIEnv *env, jclass cls)
{
    int redraw = 0;
    uint32_t t = now_ms();
    unsigned s;
    (void)env; (void)cls;
    if (rando_track_take(&g_t, &g_serial)) {
        g_fresh_at = t;
        g_view.waiting = RT_WAIT_NO;
        redraw = 1;
    } else {
        g_view.waiting = !g_had_fresh ? RT_WAIT_NONE_YET : t - g_fresh_at > RT_STALE_MS ? RT_WAIT_STALE : RT_WAIT_NO;
    }
    if (g_serial != g_open_serial) g_had_fresh = 1;
    if (g_view.waiting != g_was_waiting) { g_was_waiting = g_view.waiting; redraw = 1; }
    s = rando_ap_hints(&g_hints);
    if (s != g_hs || g_hints.points != g_hp || g_hints.cost != g_hc || g_hints.on != g_hon) {
        g_hs = s; g_hp = g_hints.points; g_hc = g_hints.cost; g_hon = g_hints.on;
        redraw = 1;
    }
    return redraw;
}
JNIEXPORT jobjectArray JNICALL JFN(nativeTrackerLayout)(JNIEnv *env, jclass cls, jint w, jint h, jfloat scale)
{
    int i;
    (void)cls;
    if (!java_ready(env)) return NULL;
    g_view.scale = scale > 0.5f ? scale : 1.0f;
    g_view.touch = 1;
    g_view.measure = measure;
    g_view.measure_ctx = env;
    g_view.hints = &g_hints;
    g_nitems = rt_layout(&g_t, &g_view, w, h, g_items, TR_MAX);
    for (i = 0; i < g_nitems; i++) {
        const RtItem *it = &g_items[i];
        int *f = &g_fields[i * FIELDS];
        f[0] = it->op; f[1] = it->font; f[2] = it->align; f[3] = it->x; f[4] = it->y; f[5] = it->w; f[6] = it->h;
        f[7] = it->radius; f[8] = (int)it->color; f[9] = it->id; f[10] = 0;
        g_texts[i] = it->op == RT_TEXT ? it->text : NULL;
    }
    return pack(env, g_nitems, g_fields, g_texts);
}
/* a tap: 1 when it needs drawing again */
JNIEXPORT jint JNICALL JFN(nativeTrackerTap)(JNIEnv *env, jclass cls, jint x, jint y)
{
    int id = rt_hit(g_items, g_nitems, x, y);
    const char *item = rt_hint_item(id);
    (void)env; (void)cls;
    if (item) {                            /* a Hint button: Archipelago's !hint, sent from here */
        if (strcmp(g_hints.asking, item) && rando_ap_hint(item)) { rando_ap_hints(&g_hints); return 1; }
        return 0;
    }
    if (rt_click(&g_view, id)) { tr_save(); return 1; }
    return 0;
}
/* a drag of dy pixels (positive: the finger went up, so the list moves on) over the pane at (x, y) */
JNIEXPORT jint JNICALL JFN(nativeTrackerScroll)(JNIEnv *env, jclass cls, jint x, jint y, jint dy)
{
    int i, pane = 0;
    (void)env; (void)cls;
    for (i = g_nitems - 1; i >= 0 && !pane; i--) {
        const RtItem *it = &g_items[i];
        if (it->op == RT_HIT && (it->id == RT_ID_LEFT_PANE || it->id == RT_ID_RIGHT_PANE)
            && x >= it->x && x < it->x + it->w && y >= it->y && y < it->y + it->h)
            pane = it->id;
    }
    if (pane == RT_ID_LEFT_PANE) { int o = g_view.scroll_left; g_view.scroll_left += dy; if (g_view.scroll_left < 0) g_view.scroll_left = 0; return o != g_view.scroll_left; }
    if (pane == RT_ID_RIGHT_PANE) { int o = g_view.scroll_right; g_view.scroll_right += dy; if (g_view.scroll_right < 0) g_view.scroll_right = 0; return o != g_view.scroll_right; }
    return 0;
}
JNIEXPORT jstring JNICALL JFN(nativeTrackerTitle)(JNIEnv *env, jclass cls)
{
    char s[128];
    (void)cls;
    if (g_t.slot[0]) snprintf(s, sizeof s, "Tracker - %s", g_t.slot);
    else snprintf(s, sizeof s, "Tracker");
    return jstr(env, s);
}

/* ================================ Custom Graffiti ================================ */
static GvView g_gv;
static GvItem g_gitems[GV_MAX];
static int g_ngitems, g_gv_open;
static unsigned g_pic_gen[RANDO_GRF_SIZES][RANDO_GRF_DESIGNS];   /* goes up when a design's picture changes */

static void gv_custom_refresh(void)
{
    int s, d;
    for (s = 0; s < RANDO_GRF_SIZES; s++) {
        g_gv.custom[s] = 0;
        for (d = 0; d < RANDO_GRF_DESIGNS; d++)
            if (rando_graffiti_is_custom(s, d)) g_gv.custom[s] |= 1u << d;
    }
}
/* graffiti.txt: "size design fill" */
static void gv_path(char *out, size_t n) { char d[512]; rando_data_dir(d, sizeof d); snprintf(out, n, "%s/graffiti.txt", d); }
static void gv_load(void)
{
    char p[600];
    int s, d, fill;
    FILE *f;
    gv_path(p, sizeof p);
    if (!(f = fopen(p, "rb"))) return;
    if (fscanf(f, "%d %d %d", &s, &d, &fill) == 3) {
        if (s >= 0 && s < RANDO_GRF_SIZES) g_gv.size = s;
        if (d >= 0 && d < RANDO_GRF_DESIGNS) g_gv.design = d;
        g_gv.fill = fill != 0;
    }
    fclose(f);
}
static void gv_save(void)
{
    char p[600];
    FILE *f;
    gv_path(p, sizeof p);
    if (!(f = fopen(p, "wb"))) return;
    fprintf(f, "%d %d %d\n", g_gv.size, g_gv.design, g_gv.fill);
    fclose(f);
}
static void gv_say(const char *msg, int bad)
{
    snprintf(g_gv.message, sizeof g_gv.message, "%s", msg);
    g_gv.message_bad = bad;
}

JNIEXPORT void JNICALL JFN(nativeGrfOpen)(JNIEnv *env, jclass cls)
{
    (void)env; (void)cls;
    if (!g_gv_open) {
        memset(&g_gv, 0, sizeof g_gv);
        gv_load();
        g_gv_open = 1;
    }
    g_gv.touch = 1;
    gv_custom_refresh();
}
JNIEXPORT void JNICALL JFN(nativeGrfClose)(JNIEnv *env, jclass cls)
{
    (void)env; (void)cls;
    if (g_gv_open) gv_save();
    g_gv_open = 0;
}
JNIEXPORT jobjectArray JNICALL JFN(nativeGrfLayout)(JNIEnv *env, jclass cls, jint w, jint h, jfloat scale)
{
    int i;
    (void)cls;
    if (!java_ready(env)) return NULL;
    g_gv.scale = scale > 0.5f ? scale : 1.0f;
    g_gv.touch = 1;
    g_gv.measure = measure;
    g_gv.measure_ctx = env;
    g_ngitems = gv_layout(&g_gv, w, h, g_gitems, GV_MAX);
    for (i = 0; i < g_ngitems; i++) {
        const GvItem *it = &g_gitems[i];
        int *f = &g_fields[i * FIELDS];
        int d = it->id - GV_ID_DESIGN0;
        f[0] = it->op; f[1] = it->font; f[2] = it->align; f[3] = it->x; f[4] = it->y; f[5] = it->w; f[6] = it->h;
        f[7] = it->radius; f[8] = (int)it->color; f[9] = it->id;
        /* a picture's cache key for Java: size, design and how often it has changed */
        f[10] = it->op == GV_PICTURE && d >= 0 && d < RANDO_GRF_DESIGNS
              ? (int)(((unsigned)g_gv.size << 28) | ((g_pic_gen[g_gv.size][d] & 0xFFFFFu) << 8) | (unsigned)d) : 0;
        g_texts[i] = it->op == GV_TEXT ? it->text : NULL;
    }
    return pack(env, g_ngitems, g_fields, g_texts);
}
/* a tap: 0 nothing, 1 draw again, 2 choose a picture for the design picked (Java opens the picker) */
JNIEXPORT jint JNICALL JFN(nativeGrfTap)(JNIEnv *env, jclass cls, jint x, jint y, jboolean twice)
{
    int id = gv_hit(g_gitems, g_ngitems, x, y);
    (void)env; (void)cls;
    if (id >= GV_ID_SIZE0 && id < GV_ID_SIZE0 + RANDO_GRF_SIZES) {
        int s = id - GV_ID_SIZE0, d;
        if (s != g_gv.size) {
            g_gv.size = s;
            g_gv.scroll = 0;
            g_gv.design = 0;
            for (d = 0; d < RANDO_GRF_DESIGNS; d++)             /* start on a picture of yours, if there is one */
                if (g_gv.custom[s] >> d & 1u) { g_gv.design = d; break; }
            g_gv.message[0] = 0;
        }
    } else if (id >= GV_ID_DESIGN0 && id < GV_ID_DESIGN0 + RANDO_GRF_DESIGNS) {
        g_gv.design = id - GV_ID_DESIGN0;
        g_gv.message[0] = 0;
        gv_save();
        return twice ? 2 : 1;                                  /* a second tap on it: choose a picture */
    } else if (id == GV_ID_CHOOSE || id == GV_ID_PREVIEW) {
        return 2;
    } else if (id == GV_ID_ORIGINAL) {
        char msg[160];
        rando_graffiti_clear(g_gv.size, g_gv.design);
        gv_custom_refresh();
        g_pic_gen[g_gv.size][g_gv.design]++;
        snprintf(msg, sizeof msg, "%s %02d is the game's own again (choose it in the Garage's graffiti menu).",
                 rando_graffiti_size_name(g_gv.size), g_gv.design + 1);
        gv_say(msg, 0);
    } else if (id == GV_ID_FIT || id == GV_ID_FILL) {
        g_gv.fill = id == GV_ID_FILL;
    } else return 0;
    gv_save();
    return 1;
}
JNIEXPORT jint JNICALL JFN(nativeGrfScroll)(JNIEnv *env, jclass cls, jint x, jint y, jint dy)
{
    int i, over = 0, o = g_gv.scroll;
    (void)env; (void)cls;
    for (i = g_ngitems - 1; i >= 0 && !over; i--) {
        const GvItem *it = &g_gitems[i];
        if (it->op == GV_HIT && it->id == GV_ID_GRID && x >= it->x && x < it->x + it->w && y >= it->y && y < it->y + it->h)
            over = 1;
    }
    if (!over) return 0;
    g_gv.scroll += dy;
    if (g_gv.scroll < 0) g_gv.scroll = 0;
    return o != g_gv.scroll;
}
/* design d of the size shown, over a checkerboard: {w, h, then w*h ARGB pixels}, NULL when it can't be read */
JNIEXPORT jintArray JNICALL JFN(nativeGrfPicture)(JNIEnv *env, jclass cls, jint design)
{
    uint8_t *rgba = NULL;
    int w = 0, h = 0, x, y;
    jint *px;
    jintArray out;
    (void)cls;
    if (design < 0 || design >= RANDO_GRF_DESIGNS) return NULL;
    if (!rando_graffiti_picture(g_gv.size, design, 0, &rgba, &w, &h) || w <= 0 || h <= 0) { free(rgba); return NULL; }
    px = (jint *)malloc(((size_t)w * h + 2) * sizeof(jint));
    if (!px) { free(rgba); return NULL; }
    px[0] = w; px[1] = h;
    for (y = 0; y < h; y++)
        for (x = 0; x < w; x++) {
            const uint8_t *s = rgba + ((size_t)y * w + x) * 4;
            int bg = ((x / CHECK + y / CHECK) & 1) ? 0x40 : 0x30, a = s[3];
            unsigned r = (unsigned)((s[0] * a + bg * (255 - a)) / 255), g = (unsigned)((s[1] * a + bg * (255 - a)) / 255),
                     b = (unsigned)((s[2] * a + (bg + 8) * (255 - a)) / 255);
            px[2 + (size_t)y * w + x] = (jint)(0xFF000000u | r << 16 | g << 8 | b);
        }
    free(rgba);
    out = (*env)->NewIntArray(env, (jsize)((size_t)w * h + 2));
    if (out) (*env)->SetIntArrayRegion(env, out, 0, (jsize)((size_t)w * h + 2), px);
    free(px);
    return out;
}
/* the picked file's bytes, into the design picked */
JNIEXPORT void JNICALL JFN(nativeGrfPut)(JNIEnv *env, jclass cls, jbyteArray data)
{
    char why[200], msg[200];
    jsize n = data ? (*env)->GetArrayLength(env, data) : 0;
    jbyte *b;
    int size = g_gv.size, design = g_gv.design;
    (void)cls;
    if (n <= 0 || !(b = (*env)->GetByteArrayElements(env, data, NULL))) { gv_say("That file could not be read", 1); return; }
    why[0] = 0;
    if (rando_graffiti_set(size, design, (const uint8_t *)b, (size_t)n, g_gv.fill, why, sizeof why)) {
        snprintf(msg, sizeof msg, "%s %02d is your picture now. Choose it in the Garage's graffiti menu to use it.",
                 rando_graffiti_size_name(size), design + 1);
        gv_say(msg, 0);
    } else gv_say(why[0] ? why : "That picture could not be used", 1);
    (*env)->ReleaseByteArrayElements(env, data, b, JNI_ABORT);
    gv_custom_refresh();
    g_pic_gen[size][design]++;
}
JNIEXPORT void JNICALL JFN(nativeGrfSay)(JNIEnv *env, jclass cls, jstring text)
{
    char s[160];
    (void)cls;
    cstr(env, text, s, sizeof s);
    gv_say(s, 1);
}

/* ---- Play offline (rando_gen.c): the options, a seed made, the last seed ---- */
/* one line an option the offline screen shows: index, name, kind (RANDO_OPT_*), min, max, default, value (-1 Random),
   choices (name=value;...), the apworld's panel, tab-separated; the values as options.txt keeps them */
JNIEXPORT jstring JNICALL JFN(nativeOfflineOptions)(JNIEnv *env, jclass cls)
{
    static char out[8000];
    char dir[512];
    int opt[RANDO_OPTIONS], c;
    size_t i, l = 0;
    (void)cls;
    rando_data_dir(dir, sizeof dir);
    rando_gen_options_load(dir, opt, NULL, 0);
    out[0] = 0;
    for (i = 0; i < RANDO_OPTIONS && l < sizeof out - 200; i++) {
        const RandoOption *o = &k_rando_options[i];
        if (!o->offline) continue;
        l += (size_t)snprintf(out + l, sizeof out - l, "%d\t%s\t%d\t%d\t%d\t%d\t%d\t", (int)i, o->name, o->kind, o->min,
                              o->max, o->def, opt[i]);
        for (c = 0; c < o->nchoices && l < sizeof out - 80; c++)
            l += (size_t)snprintf(out + l, sizeof out - l, "%s%s=%d", c ? ";" : "", o->choices[c].name, o->choices[c].value);
        l += (size_t)snprintf(out + l, sizeof out - l, "\t%s\n", k_rando_option_panels[o->panel]);
    }
    return jstr(env, out);
}
JNIEXPORT jstring JNICALL JFN(nativeOfflineHelp)(JNIEnv *env, jclass cls, jint i)
{
    static char text[2400];
    (void)cls;
    if (i < 0 || i >= (jint)RANDO_OPTIONS) return jstr(env, "");
    rando_gen_option_help((size_t)i, text, sizeof text);
    return jstr(env, text);
}
/* a seed from these options (k_rando_options order; -1 Random) and number (0: a new one): "OK\t<name>\t<locations>",
   or "ERR\t<why>". The seed file and spoiler log go to the offline folder, the options to options.txt. */
JNIEXPORT jstring JNICALL JFN(nativeOfflineMake)(JNIEnv *env, jclass cls, jintArray values, jlong number)
{
    static RandoGenSeed seed;
    char dir[512], why[200], out[300];
    int opt[RANDO_OPTIONS];
    jint *v;
    jsize n;
    size_t i;
    (void)cls;
    rando_data_dir(dir, sizeof dir);
    rando_gen_options_load(dir, opt, NULL, 0);
    n = values ? (*env)->GetArrayLength(env, values) : 0;
    if (n > 0 && (v = (*env)->GetIntArrayElements(env, values, NULL)) != NULL) {
        for (i = 0; i < RANDO_OPTIONS && (jsize)i < n; i++) opt[i] = v[i];
        (*env)->ReleaseIntArrayElements(env, values, v, JNI_ABORT);
    }
    if (number < 0 || number > 9999999999LL) return jstr(env, "ERR\tThe seed number is a whole number from 1 to 9999999999.");
    if (!rando_gen_make(opt, (uint64_t)number, &seed, why, sizeof why) || !rando_gen_save(&seed, dir, why, sizeof why)) {
        snprintf(out, sizeof out, "ERR\t%s", why);
        return jstr(env, out);
    }
    rando_gen_options_save(dir, opt, seed.name);
    snprintf(out, sizeof out, "OK\t%s\t%d", seed.name, seed.nlocations);
    return jstr(env, out);
}
/* the seed played last, when its file is still there ("" otherwise) */
JNIEXPORT jstring JNICALL JFN(nativeOfflineLast)(JNIEnv *env, jclass cls)
{
    char dir[512], last[64], path[700];
    int opt[RANDO_OPTIONS];
    FILE *f;
    (void)cls;
    rando_data_dir(dir, sizeof dir);
    rando_gen_options_load(dir, opt, last, sizeof last);
    if (!last[0]) return jstr(env, "");
    rando_gen_seed_path(dir, last, path, sizeof path);
    if (!(f = fopen(path, "rb"))) return jstr(env, "");
    fclose(f);
    return jstr(env, last);
}
#endif
