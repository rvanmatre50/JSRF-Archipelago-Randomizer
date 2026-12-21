/*
 * rando_font.c -- Archipelago fork: the notices' lettering, JSRF's own (the old client's jetfont.py, in C).
 *
 * Read at run time from the player's own Media\Font\jetfont.dat: nothing of the game is in the fork.
 *
 * The file holds the game's font textures one after another, each behind a 0x30-byte header whose second dword is
 * the file offset of the next header and whose third is the data size + 0x20 ("NORM" first). The last two are the
 * Latin sheets: 256x256 DXT3, white glyphs on a 12-column grid with rows 256/7.5 pixels apart (no backslash):
 *
 *     sheet 1:  ! " # $ % & ' ( ) * + ,  /  - . / 0 ... 8  /  9 : ; < = > ? @ A B C D  /  E ... P  /  Q ... Z [ ]
 *               ^ _ ` a ... i  /  j ... u
 *     sheet 2:  v w x y z ¡ §  /  (signs, unused)  /  accented letters, four rows (k_latin2 below)
 *
 * Only the alpha is used (the glyphs are pure white). Each glyph is cut to its own ink and set on its row's baseline,
 * exactly as jetfont.py does, so the notices look the way the old client's did.
 *
 * Bytes 0x01-0x06 in the text pick a colour (rando.h, RANDO_COLOR_*) for the letters after them, 0x0F goes back to
 * 0 (white); they take no room. The caller gets the colour of each pixel beside the alpha.
 */
#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "rando/rando.h"

#define FONT_FILE   "Media\\Font\\jetfont.dat"
#define SHEET       256
#define SHEET_DATA  (SHEET * SHEET)        /* DXT3: one byte a pixel */
#define COLUMNS     12
#define ROW_PITCH   (SHEET / 7.5)
#define TRACKING    2                      /* pixels between letters (sheet scale) */
#define SPACE       12                     /* a space (sheet scale) */
#define INK         24                     /* alpha that counts as ink when measuring a glyph */
#define MAX_GLYPHS  160
#define LOAD_TRIES  10

static const char *const k_latin1[7] = {
    "!\"#$%&'()*+,", "-./012345678", "9:;<=>?@ABCD", "EFGHIJKLMNOP", "QRSTUVWXYZ[]", "^_`abcdefghi", "jklmnopqrstu",
};
static const uint16_t k_latin2[6][12] = {
    { 'v', 'w', 'x', 'y', 'z', 0xA1, 0xA7 },
    { 0 },
    { 0xBD, 0xBE, 0xBF, 0xC0, 0xC2, 0xC4, 0xC6, 0xC7, 0xC8, 0xC9, 0xCB, 0xCC },
    { 0xCD, 0xCE, 0xCF, 0xD1, 0xD2, 0xD3, 0xD4, 0xD6, 0xD7, 0xD8, 0xD9, 0xDA },
    { 0xDB, 0xDC, 0xDF, 0xE0, 0xE2, 0xE4, 0xE6, 0xE7, 0xE8, 0xE9, 0xEA, 0xEB },
    { 0xEE, 0xEF, 0xF1, 0xF2, 0xF3, 0xF4, 0xF6, 0xF8, 0xF9, 0xFA, 0xFB, 0xFC },
};
/* U+00C0..U+017F without their accents (Unicode NFKD, '?' = none), for letters the sheets lack */
static const char k_fold[] =
    "AAAAAA?CEEEEIIII?NOOOOO??UUUUY??aaaaaa?ceeeeiiii?nooooo??uuuuy?yAaAaAaCcCcCcCcDd??EeEeEeEeEeGgGgGgGgHh??IiIiIiIiI?"
    "IiJjKk?LlLlLlLl??NnNnNnn??OoOoOo??RrRrRrSsSsSsSsTtTt??UuUuUuUuUuUuWwYyYZzZzZzs";

typedef struct { uint32_t cp; int w, h, top; uint8_t *alpha; } Glyph;
typedef struct { uint32_t cp; int xa, xb, ya, yb, row; } Ink;   /* row: sheet * 8 + grid row */

static Glyph g_glyphs[MAX_GLYPHS];
static int g_count, g_ascent, g_line_height, g_ready, g_tries;

static int descender(uint32_t c) { return (c < 128 && strchr("gjpqyQ,;_", (int)c) && c) || c == 0xC7 || c == 0xE7 || c == 0xBF; }
/* Python's str.isalnum() for the characters on the sheets */
static int alnum(uint32_t c)
{
    if (c < 128) return (c >= '0' && c <= '9') || (c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z');
    return c == 0xBD || c == 0xBE || (c >= 0xC0 && c <= 0xFF && c != 0xD7 && c != 0xF7);
}
static int in_set(uint32_t c, const char *set) { return c && c < 128 && strchr(set, (int)c); }
static uint32_t rd32(const uint8_t *p) { return p[0] | p[1] << 8 | p[2] << 16 | (uint32_t)p[3] << 24; }

/* The alpha channel (0-255, rows top to bottom) of a 256x256 DXT3 texture. */
static void dxt3_alpha(const uint8_t *blocks, uint8_t *out)
{
    int b, p, bw = SHEET / 4;
    memset(out, 0, SHEET_DATA);
    for (b = 0; b < bw * (SHEET / 4); b++) {
        const uint8_t *q = blocks + 16 * b;
        uint64_t bits = 0;
        int i, base = (b / bw) * 4 * SHEET + (b % bw) * 4;
        for (i = 7; i >= 0; i--) bits = bits << 8 | q[i];
        if (!bits) continue;
        for (p = 0; p < 16; p++) {
            int a = (int)(bits >> (4 * p) & 15);
            if (a) out[base + (p / 4) * SHEET + p % 4] = (uint8_t)(a * 17);
        }
    }
}

/* The x range of a cell's own glyph. The letters lean, so a cell can catch the tip of its neighbour: runs of inked
 * columns that touch the cell's edge and hold little ink are dropped. 0 when the cell has no ink. */
static int main_ink(const uint8_t *alpha, int x0, int x1, int y0, int y1, int *xa, int *xb)
{
    int weight[SHEET + 1], n = x1 - x0, i, y, start = -1, runs = 0, biggest = 0, first = -1, last = -1;
    int rs[SHEET], re[SHEET], rw[SHEET];
    for (i = 0; i < n; i++) {
        weight[i] = 0;
        for (y = y0; y < y1; y++) weight[i] += alpha[y * SHEET + x0 + i] >= INK;
    }
    weight[n] = 0;
    for (i = 0; i <= n; i++) {
        if (weight[i] && start < 0) start = i;
        else if (!weight[i] && start >= 0) {
            int k, sum = 0;
            for (k = start; k < i; k++) sum += weight[k];
            rs[runs] = start; re[runs] = i; rw[runs] = sum; runs++;
            if (sum > biggest) biggest = sum;
            start = -1;
        }
    }
    if (!runs) return 0;
    for (i = 0; i < runs; i++)
        if (rw[i] >= biggest * 0.35 || !(rs[i] == 0 || re[i] == n)) {
            if (first < 0) first = i;
            last = i;
        }
    *xa = x0 + rs[first];
    *xb = x0 + re[last];
    return 1;
}

static int load_font(const uint8_t *data, uint32_t size, char *why, size_t why_size)
{
    uint32_t heads[64], latin[64], at = 0x10;
    int nh = 0, nl = 0, i, sheet, r, c;
    static Ink ink[MAX_GLYPHS];
    int ninks = 0, base[16], has_base[16], row_alnum[16];
    uint8_t *alpha[2] = { NULL, NULL };
    if (size < 0x40 || memcmp(data, "NORM", 4)) { snprintf(why, why_size, "not a JSRF font file"); return 0; }
    while (at + 0x30 <= size && nh < 64) {
        uint32_t next;
        for (i = 0; i < nh; i++) if (heads[i] == at) break;
        if (i < nh) break;
        heads[nh++] = at;
        next = rd32(data + at + 4);
        if (next <= at) break;
        at = next;
    }
    for (i = 0; i < nh; i++) if (rd32(data + heads[i] + 8) == SHEET_DATA + 0x20) latin[nl++] = heads[i];
    if (nl < 2 || latin[nl - 1] + 0x30 + SHEET_DATA > size) { snprintf(why, why_size, "the Latin sheets were not found"); return 0; }
    for (sheet = 0; sheet < 2; sheet++) {
        double cell = SHEET / (double)COLUMNS;
        if (!(alpha[sheet] = (uint8_t *)malloc(SHEET_DATA))) { snprintf(why, why_size, "out of memory"); goto fail; }
        dxt3_alpha(data + latin[nl - 2 + sheet] + 0x30, alpha[sheet]);
        for (r = 0; r < (sheet ? 6 : 7); r++) {
            int y0 = (int)lround(r * ROW_PITCH), y1 = (int)lround((r + 1) * ROW_PITCH);
            if (y1 > SHEET) y1 = SHEET;
            for (c = 0; c < COLUMNS; c++) {
                uint32_t cp = sheet ? k_latin2[r][c] : (uint32_t)(c < (int)strlen(k_latin1[r]) ? (unsigned char)k_latin1[r][c] : 0);
                int x0 = (int)lround(c * cell), x1 = (int)lround((c + 1) * cell), xa, xb, y, ya = -1, yb = -1;
                if (!cp) break;
                if (!main_ink(alpha[sheet], x0, x1, y0, y1, &xa, &xb)) {
                    snprintf(why, why_size, "no ink for U+%04X", (unsigned)cp);
                    goto fail;
                }
                for (y = y0; y < y1; y++) {
                    int x, m = 0;
                    for (x = xa; x < xb; x++) if (alpha[sheet][y * SHEET + x] > m) m = alpha[sheet][y * SHEET + x];
                    if (m >= INK) { if (ya < 0) ya = y; yb = y + 1; }
                }
                ink[ninks].cp = cp; ink[ninks].xa = xa; ink[ninks].xb = xb; ink[ninks].ya = ya; ink[ninks].yb = yb;
                ink[ninks].row = sheet * 8 + r;
                ninks++;
            }
        }
    }
    /* each row's baseline: the lowest ink of its letters that do not hang below the line */
    memset(has_base, 0, sizeof has_base); memset(base, 0, sizeof base); memset(row_alnum, 0, sizeof row_alnum);
    for (i = 0; i < ninks; i++)
        if (alnum(ink[i].cp)) {
            row_alnum[ink[i].row] = 1;
            if (!descender(ink[i].cp)) {
                if (!has_base[ink[i].row] || ink[i].yb > base[ink[i].row]) base[ink[i].row] = ink[i].yb;
                has_base[ink[i].row] = 1;
            }
        }
    for (i = 0; i < ninks; i++) {                     /* a row of signs only: its tallest-reaching sign */
        int row = ink[i].row;
        if (!has_base[row] || (in_set(ink[i].cp, "!#$%&?") && !row_alnum[row]))
            if (!descender(ink[i].cp) && in_set(ink[i].cp, "!#$%&?@<>=+*()/[]")) {
                if (!has_base[row] || ink[i].yb > base[row]) base[row] = ink[i].yb;
                has_base[row] = 1;
            }
    }
    g_ascent = 0;
    {
        int descent = 0;
        for (i = 0; i < ninks; i++) {
            Glyph *g = &g_glyphs[i];
            int y, w = ink[i].xb - ink[i].xa, h = ink[i].yb - ink[i].ya;
            const uint8_t *src = alpha[ink[i].row / 8];
            if (!has_base[ink[i].row]) { snprintf(why, why_size, "no baseline for a row"); goto fail; }
            g->cp = ink[i].cp; g->w = w; g->h = h; g->top = base[ink[i].row] - ink[i].ya;
            if (!(g->alpha = (uint8_t *)malloc((size_t)w * h))) { snprintf(why, why_size, "out of memory"); goto fail; }
            for (y = 0; y < h; y++) memcpy(g->alpha + y * w, src + (ink[i].ya + y) * SHEET + ink[i].xa, (size_t)w);
            if (g->top > g_ascent) g_ascent = g->top;
            if (h - g->top > descent) descent = h - g->top;
            g_count = i + 1;
        }
        g_line_height = g_ascent + descent;
    }
    free(alpha[0]); free(alpha[1]);
    return 1;
fail:
    for (i = 0; i < g_count; i++) free(g_glyphs[i].alpha);
    g_count = 0;
    free(alpha[0]); free(alpha[1]);
    return 0;
}

static int font_ready(void)
{
    uint8_t *data = NULL;
    uint32_t size = 0;
    char why[80];
    if (g_ready) return 1;
    if (g_tries >= LOAD_TRIES) return 0;
    g_tries++;
    if (!rando_read_game_file(FONT_FILE, &data, &size)) snprintf(why, sizeof why, "%s was not found", FONT_FILE);
    else if (load_font(data, size, why, sizeof why)) g_ready = 1;
    free(data);
    if (g_ready) fprintf(stderr, "[RANDO] on-screen notices use the game's own font (%d letters)\n", g_count);
    else if (g_tries == 1 || g_tries == LOAD_TRIES)
        fprintf(stderr, "[RANDO] on-screen notices use the engine's small font: the game's font could not be read (%s)\n", why);
    return g_ready;
}

static const Glyph *find(uint32_t cp)
{
    int i;
    for (i = 0; i < g_count; i++) if (g_glyphs[i].cp == cp) return &g_glyphs[i];
    return NULL;
}
static uint32_t swap_case(uint32_t c, int upper)
{
    if (upper) { if ((c >= 'a' && c <= 'z') || (c >= 0xE0 && c <= 0xFE && c != 0xF7)) return c - 32; }
    else if ((c >= 'A' && c <= 'Z') || (c >= 0xC0 && c <= 0xDE && c != 0xD7)) return c + 32;
    return c;
}
/* The glyph for a character; letters the sheets lack (accents, other scripts) fall back to their plain form, then to
 * the other case. NULL means a space-sized gap. */
static const Glyph *glyph_for(uint32_t cp)
{
    const Glyph *g = find(cp);
    uint32_t plain = 0, alt[6];
    int i;
    if (g) return g;
    if (cp >= 0xC0 && cp < 0x180 && k_fold[cp - 0xC0] != '?') plain = (unsigned char)k_fold[cp - 0xC0];
    else if (cp == 0xAA) plain = 'a';
    else if (cp == 0xBA) plain = 'o';
    else if (cp == 0xB2 || cp == 0xB3) plain = '0' + cp - 0xB0;
    else if (cp == 0xB9) plain = '1';
    else if (cp == 0x2018 || cp == 0x2019 || cp == 0x2032) plain = '\'';
    else if (cp == 0x201C || cp == 0x201D) plain = '"';
    else if (cp == 0x2013 || cp == 0x2014 || cp == 0x2212) plain = '-';
    else if (cp == 0x2026) plain = '.';
    alt[0] = plain; alt[1] = swap_case(cp, 1); alt[2] = swap_case(cp, 0);
    alt[3] = plain ? swap_case(plain, 1) : 0; alt[4] = plain ? swap_case(plain, 0) : 0;
    alt[5] = cp == '\\' ? '/' : cp == '{' ? '(' : cp == '}' ? ')' : cp == '|' ? '!' : cp == '~' ? '-' : 0;
    for (i = 0; i < 6; i++)
        if (alt[i] && (g = find(alt[i])) != NULL) return g;
    return NULL;
}

static int is_space(uint32_t cp) { return cp == ' ' || cp == '\t' || cp == 0xA0 || cp == 0x3000 || cp == '\n' || cp == '\r'; }
static int is_mark(uint32_t cp) { return cp < 0x20 && !is_space(cp); }   /* a colour mark, or a stray control byte */

static uint32_t next_cp(const unsigned char **p)
{
    const unsigned char *s = *p;
    uint32_t c = *s++;
    int more = c >= 0xF0 ? 3 : c >= 0xE0 ? 2 : c >= 0xC0 ? 1 : 0;
    if (c >= 0x80 && c < 0xC0) { *p = s; return 0xFFFD; }
    if (more) c &= 0x3F >> more;
    while (more--) {
        if ((*s & 0xC0) != 0x80) { *p = s; return 0xFFFD; }
        c = c << 6 | (*s++ & 0x3F);
    }
    *p = s;
    return c;
}

/* Resize an alpha mask: area-weighted when shrinking, bilinear when growing (jetfont.scale_mask). The colour map
 * (when given) follows: each pixel takes the colour of the inkiest source pixel it covers. */
static uint8_t *scale_mask(int w, int h, const uint8_t *m, const uint8_t *col, uint8_t **col_out, double f,
                           int *nw_out, int *nh_out)
{
    int nw = (int)lround(w * f), nh = (int)lround(h * f), x, y;
    double sx, sy;
    uint8_t *out, *oc = NULL;
    if (nw < 1) nw = 1;
    if (nh < 1) nh = 1;
    if (!(out = (uint8_t *)malloc((size_t)nw * nh))) return NULL;
    if (col && !(oc = (uint8_t *)calloc((size_t)nw, (size_t)nh))) { free(out); return NULL; }
    sx = (double)w / nw; sy = (double)h / nh;
    if (f < 1.0) {
        for (y = 0; y < nh; y++) {
            double y0 = y * sy, y1 = (y + 1) * sy;
            for (x = 0; x < nw; x++) {
                double x0 = x * sx, x1 = (x + 1) * sx, total = 0.0;
                int yy, xx, ye = (int)ceil(y1), xe = (int)ceil(x1), best = -1;
                if (ye > h) ye = h;
                if (xe > w) xe = w;
                for (yy = (int)y0; yy < ye; yy++) {
                    double wy = fmin(y1, yy + 1) - fmax(y0, yy);
                    for (xx = (int)x0; xx < xe; xx++) {
                        total += m[yy * w + xx] * wy * (fmin(x1, xx + 1) - fmax(x0, xx));
                        if (oc && m[yy * w + xx] > best) { best = m[yy * w + xx]; oc[y * nw + x] = col[yy * w + xx]; }
                    }
                }
                total = total / (sx * sy) + 0.5;
                out[y * nw + x] = (uint8_t)(total > 255 ? 255 : (int)total);
            }
        }
    } else {
        for (y = 0; y < nh; y++) {
            double fy = fmin(h - 1.0, fmax(0.0, (y + 0.5) * sy - 0.5)), ty;
            int y0 = (int)fy, y1 = y0 + 1 < h ? y0 + 1 : h - 1;
            ty = fy - y0;
            for (x = 0; x < nw; x++) {
                double fx = fmin(w - 1.0, fmax(0.0, (x + 0.5) * sx - 0.5)), tx, a, b;
                int x0 = (int)fx, x1 = x0 + 1 < w ? x0 + 1 : w - 1;
                tx = fx - x0;
                a = m[y0 * w + x0] * (1 - tx) + m[y0 * w + x1] * tx;
                b = m[y1 * w + x0] * (1 - tx) + m[y1 * w + x1] * tx;
                out[y * nw + x] = (uint8_t)(a * (1 - ty) + b * ty + 0.5);
                if (oc) {
                    int k, best = -1, at[4] = { y0 * w + x0, y0 * w + x1, y1 * w + x0, y1 * w + x1 };
                    for (k = 0; k < 4; k++) if (m[at[k]] > best) { best = m[at[k]]; oc[y * nw + x] = col[at[k]]; }
                }
            }
        }
    }
    *nw_out = nw; *nh_out = nh;
    if (col_out) *col_out = oc;
    return out;
}

/* One line at the sheet's size (jetfont.JetFont.render): *w x g_line_height, malloc'd; *col (when asked for) the
 * colour of each pixel. */
static uint8_t *render(const char *utf8, int *w_out, uint8_t **col)
{
    const unsigned char *p = (const unsigned char *)utf8;
    int x = 0, parts = 0, width, i, colour = 0;
    uint8_t *out, *cm = NULL;
    while (*p) {
        uint32_t cp = next_cp(&p);
        const Glyph *g;
        if (is_mark(cp)) continue;
        g = is_space(cp) ? NULL : glyph_for(cp);
        if (!g) { x += SPACE; continue; }
        x += g->w + TRACKING;
        parts++;
    }
    width = parts ? x - TRACKING : x;
    if (width < 1) width = 1;
    if (!(out = (uint8_t *)calloc((size_t)width, (size_t)g_line_height))) return NULL;
    if (col && !(cm = (uint8_t *)calloc((size_t)width, (size_t)g_line_height))) { free(out); return NULL; }
    p = (const unsigned char *)utf8;
    x = 0;
    while (*p) {
        uint32_t cp = next_cp(&p);
        const Glyph *g;
        int y, oy;
        if (is_mark(cp)) { colour = cp == 0x0F ? 0 : cp <= 6 ? (int)cp : colour; continue; }
        g = is_space(cp) ? NULL : glyph_for(cp);
        if (!g) { x += SPACE; continue; }
        oy = g_ascent - g->top;
        if (cm)                                       /* the letter's whole column span, so its edges keep its colour */
            for (y = 0; y < g_line_height; y++) memset(cm + y * width + x, colour, (size_t)(x + g->w <= width ? g->w : width - x));
        for (y = 0; y < g->h; y++) {
            uint8_t *dst = out + (oy + y) * width + x;
            const uint8_t *src = g->alpha + y * g->w;
            for (i = 0; i < g->w && x + i < width; i++) if (src[i] > dst[i]) dst[i] = src[i];
        }
        x += g->w + TRACKING;
    }
    *w_out = width;
    if (col) *col = cm;
    return out;
}

static int g_lock;   /* the two present paths (src/nv2a_gl/nv2a_gl.c) may both draw notices */

int rando_font_line(const char *utf8, int line_px, int max_w, int *w, int *h, uint8_t **mask, uint8_t **colors)
{
    int rw, nw, nh, ready;
    double f;
    uint8_t *raw, *out, *rc = NULL;
    if (!utf8 || line_px < 1) return 0;
    while (__atomic_exchange_n(&g_lock, 1, __ATOMIC_ACQUIRE)) { }
    ready = font_ready();
    __atomic_store_n(&g_lock, 0, __ATOMIC_RELEASE);
    if (!ready) return 0;
    if (!(raw = render(utf8, &rw, colors ? &rc : NULL))) return 0;
    f = (double)line_px / g_line_height;
    if (max_w > 0 && rw * f > max_w) f = (double)max_w / rw;
    if (fabs(f - 1.0) < 0.01) {
        *w = rw; *h = g_line_height; *mask = raw;
        if (colors) *colors = rc;
        return 1;
    }
    out = scale_mask(rw, g_line_height, raw, rc, colors, f, &nw, &nh);
    free(raw);
    free(rc);
    if (!out) return 0;
    *w = nw; *h = nh; *mask = out;
    return 1;
}

#ifdef RANDO_FONT_TEST
/* tests: the unscaled mask, to compare with jetfont.py byte for byte */
int rando_font_raw(const char *utf8, int *w, int *h, uint8_t **mask)
{
    if (!font_ready()) return 0;
    *mask = render(utf8, w, NULL);
    *h = g_line_height;
    return *mask != NULL;
}
#endif
