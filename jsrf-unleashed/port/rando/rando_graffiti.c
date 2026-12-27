/* Archipelago fork: the player's own pictures for the game's graffiti (Archipelago > Custom Graffiti..., user
 * 2026-12-22: "lets just replace the default tag art with whatever the player wants").
 *
 * The game's designs are 5 sizes x 28 in Media\Mark\TEX (the size names are the game's own, Media\Mark\DEFAULT):
 *   SS 128 x 128, S 128 x 128, M 384 x 256, L 512 x 256, XL 1024 x 256    (table at 0x1EE4C0 of default.xbe)
 * each twice: grf_<size>_<nn>.grf, a 32-bit TGA (bottom-up, 8 alpha bits, the TGA 2.0 footer), and grf_<size>_<nn>.prs,
 * the same picture as DXT3 (top-down, 16 bytes a 4 x 4 block), read by the graffiti loader sub_0002DBE0 (name table
 * 0x1EE218; the .grf table 0x1EF988 is read by sub_00038DB8 / sub_00038DF0).
 *
 * A picture the player picks (PNG, JPEG, BMP, GIF, TGA; stb_image) is fitted into the design's size (Fit: the whole
 * picture, transparent around it; Fill: cropped to cover it), then written as both files, of exactly the game's sizes,
 * into the data folder's graffiti\ folder. When the game opens one of the two files, the reads are served from ours
 * (the kernel bridge's file hooks, through rando_talk.c). Nothing of the game's own is changed or copied.
 *
 * When: the game puts the chosen designs into one 1024 x 1024 DXT3 sheet (its PRESS\JSRF_TEXS_*.JTX packs plus the
 * chosen .prs files; sub_0002DBE0's states) and keeps it as Z:\Media\Mark\DEFAULT\JSRF_TEXS0/1.JTX (sub_0002D8D0,
 * sub_0002D9D0 write it), so a new picture is taken in when that sheet is made again: choosing graffiti in the Garage.
 * The log says each time the game reads a design ("[GRAFFITI] the game reads ..."), to see when that is. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdint.h>
#include <ctype.h>
#include <math.h>
#ifdef _WIN32
#include <direct.h>
#include <windows.h>
#else
#include <sys/stat.h>
#include <unistd.h>
#endif
#include "rando/rando.h"

#define STB_IMAGE_IMPLEMENTATION
#define STBI_ONLY_PNG
#define STBI_ONLY_JPEG
#define STBI_ONLY_BMP
#define STBI_ONLY_GIF
#define STBI_ONLY_TGA
#define STBI_NO_STDIO
#define STBI_NO_LINEAR
#define STBI_NO_HDR
#define STBI_MAX_DIMENSIONS 16384
#if defined(__GNUC__) || defined(__clang__)
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wunused-function"
#pragma GCC diagnostic ignored "-Wsign-compare"
#pragma GCC diagnostic ignored "-Wunused-parameter"
#pragma GCC diagnostic ignored "-Wmissing-field-initializers"
#pragma GCC diagnostic ignored "-Wimplicit-fallthrough"
#endif
#include "rando/stb_image.h"
#if defined(__GNUC__) || defined(__clang__)
#pragma GCC diagnostic pop
#endif

static const int k_w[RANDO_GRF_SIZES] = { 128, 128, 384, 512, 1024 };
static const int k_h[RANDO_GRF_SIZES] = { 128, 128, 256, 256, 256 };
static const char *const k_name[RANDO_GRF_SIZES] = { "SS", "S", "M", "L", "XL" };
static const uint8_t k_tga_footer[26] = { 0, 0, 0, 0, 0, 0, 0, 0, 'T', 'R', 'U', 'E', 'V', 'I', 'S', 'I', 'O', 'N', '-',
                                          'X', 'F', 'I', 'L', 'E', '.', 0 };
#define TGA_HEAD 18

void rando_graffiti_size(int size, int *w, int *h)
{
    if (size < 0 || size >= RANDO_GRF_SIZES) size = 0;
    if (w) *w = k_w[size];
    if (h) *h = k_h[size];
}
const char *rando_graffiti_size_name(int size) { return size >= 0 && size < RANDO_GRF_SIZES ? k_name[size] : "?"; }

static uint32_t grf_len(int size) { return TGA_HEAD + (uint32_t)(k_w[size] * k_h[size]) * 4u + sizeof k_tga_footer; }
static uint32_t prs_len(int size) { return (uint32_t)(k_w[size] * k_h[size]); }   /* DXT3: 1 byte a pixel */

static int valid(int size, int design) { return size >= 0 && size < RANDO_GRF_SIZES && design >= 0 && design < RANDO_GRF_DESIGNS; }

/* ---- where ours are kept: <data folder>\graffiti\grf_<size>_<nn>.grf / .prs ---- */
static void our_path(char *out, size_t n, int size, int design, const char *ext)
{
    char dir[512];
    rando_data_dir(dir, sizeof dir);
#ifdef _WIN32
    snprintf(out, n, "%s\\graffiti\\grf_%d_%02d.%s", dir, size, design + 1, ext);
#else
    snprintf(out, n, "%s/graffiti/grf_%d_%02d.%s", dir, size, design + 1, ext);
#endif
}
static void make_folder(void)
{
    char dir[512], p[600];
    rando_data_dir(dir, sizeof dir);
#ifdef _WIN32
    snprintf(p, sizeof p, "%s\\graffiti", dir);
    _mkdir(p);
#else
    snprintf(p, sizeof p, "%s/graffiti", dir);
    mkdir(p, 0755);
#endif
}
static uint8_t *read_all(const char *path, uint32_t *len)
{
    FILE *f = fopen(path, "rb");
    long n;
    uint8_t *d;
    if (!f) return NULL;
    fseek(f, 0, SEEK_END); n = ftell(f); fseek(f, 0, SEEK_SET);
    if (n <= 0 || n > (64l << 20) || !(d = (uint8_t *)malloc((size_t)n))) { fclose(f); return NULL; }
    if (fread(d, 1, (size_t)n, f) != (size_t)n) { fclose(f); free(d); return NULL; }
    fclose(f);
    *len = (uint32_t)n;
    return d;
}
static int file_len(const char *path, long *n)
{
    FILE *f = fopen(path, "rb");
    if (!f) return 0;
    fseek(f, 0, SEEK_END); *n = ftell(f);
    fclose(f);
    return 1;
}
/* written next to it first, then put in its place, so the game never reads half a file */
static int write_all(const char *path, const uint8_t *d, uint32_t n)
{
    char tmp[620];
    FILE *f;
    snprintf(tmp, sizeof tmp, "%s.new", path);
    if (!(f = fopen(tmp, "wb"))) return 0;
    if (fwrite(d, 1, n, f) != n) { fclose(f); remove(tmp); return 0; }
    if (fclose(f) != 0) { remove(tmp); return 0; }
#ifdef _WIN32
    if (!MoveFileExA(tmp, path, MOVEFILE_REPLACE_EXISTING)) { remove(tmp); return 0; }
#else
    if (rename(tmp, path) != 0) { remove(tmp); return 0; }
#endif
    return 1;
}

int rando_graffiti_is_custom(int size, int design)
{
    char p[600];
    long n;
    if (!valid(size, design)) return 0;
    our_path(p, sizeof p, size, design, "prs");
    if (!file_len(p, &n) || n != (long)prs_len(size)) return 0;
    our_path(p, sizeof p, size, design, "grf");
    return file_len(p, &n) && n == (long)grf_len(size);
}

/* ---- pictures as top-down RGBA ---- */
static uint8_t *tga_to_rgba(const uint8_t *d, uint32_t n, int *w, int *h)
{
    int x, y, ww, hh, top;
    uint8_t *out;
    if (n < TGA_HEAD || d[2] != 2 || d[16] != 32) return NULL;
    ww = d[12] | d[13] << 8; hh = d[14] | d[15] << 8;
    top = (d[17] & 0x20) != 0;
    if (ww <= 0 || hh <= 0 || n < TGA_HEAD + (uint32_t)d[0] + (uint32_t)(ww * hh * 4)) return NULL;
    if (!(out = (uint8_t *)malloc((size_t)ww * hh * 4))) return NULL;
    for (y = 0; y < hh; y++) {
        const uint8_t *row = d + TGA_HEAD + d[0] + (size_t)(top ? y : hh - 1 - y) * ww * 4;
        uint8_t *o = out + (size_t)y * ww * 4;
        for (x = 0; x < ww; x++) { o[0] = row[2]; o[1] = row[1]; o[2] = row[0]; o[3] = row[3]; o += 4; row += 4; }
    }
    *w = ww; *h = hh;
    return out;
}

int rando_graffiti_picture(int size, int design, int original, uint8_t **rgba, int *w, int *h)
{
    char p[600], rel[64];
    uint8_t *d = NULL;
    uint32_t n = 0;
    if (!valid(size, design)) return 0;
    if (!original && rando_graffiti_is_custom(size, design)) {
        our_path(p, sizeof p, size, design, "grf");
        d = read_all(p, &n);
    }
    if (!d) {
        snprintf(rel, sizeof rel, "Media\\Mark\\TEX\\grf_%d_%02d.grf", size, design + 1);
        if (!rando_read_game_file(rel, &d, &n)) return 0;
    }
    *rgba = tga_to_rgba(d, n, w, h);
    free(d);
    return *rgba != NULL;
}

/* the picture into w x h: Fit (whole, centred, transparent around it) or Fill (centred, cropped); each output pixel
 * averages the source pixels under it (or blends the nearest four when it is made larger), with the alpha weighting
 * the colours so transparent pixels don't darken the edges */
static void place(const uint8_t *src, int sw, int sh, uint8_t *dst, int w, int h, int fill)
{
    double sx = (double)w / sw, sy = (double)h / sh, s = fill ? (sx > sy ? sx : sy) : (sx < sy ? sx : sy);
    double ox = (w - sw * s) / 2, oy = (h - sh * s) / 2;
    int x, y;
    memset(dst, 0, (size_t)w * h * 4);
    for (y = 0; y < h; y++) {
        for (x = 0; x < w; x++) {
            /* the output pixel's footprint in the picture, and how much of it the picture covers (Fit's edges) */
            double u0 = (x - ox) / s, u1 = (x + 1 - ox) / s, v0 = (y - oy) / s, v1 = (y + 1 - oy) / s;
            double cu0 = u0 > 0 ? u0 : 0, cu1 = u1 < sw ? u1 : sw, cv0 = v0 > 0 ? v0 : 0, cv1 = v1 < sh ? v1 : sh;
            double cover, acc[4] = { 0, 0, 0, 0 }, wsum = 0, alpha;
            uint8_t *o = dst + ((size_t)y * w + x) * 4;
            if (cu1 <= cu0 || cv1 <= cv0) continue;
            cover = (cu1 - cu0) * (cv1 - cv0) / ((u1 - u0) * (v1 - v0));
            if (s >= 1.0) {                                   /* made larger: blend the nearest four */
                double fu = (cu0 + cu1) / 2 - 0.5, fv = (cv0 + cv1) / 2 - 0.5;
                int iu = (int)floor(fu), iv = (int)floor(fv), k;
                double au = fu - iu, av = fv - iv;
                for (k = 0; k < 4; k++) {
                    int pu = iu + (k & 1), pv = iv + (k >> 1);
                    double wt = ((k & 1) ? au : 1 - au) * ((k >> 1) ? av : 1 - av);
                    const uint8_t *p;
                    pu = pu < 0 ? 0 : pu >= sw ? sw - 1 : pu;
                    pv = pv < 0 ? 0 : pv >= sh ? sh - 1 : pv;
                    p = src + ((size_t)pv * sw + pu) * 4;
                    acc[0] += wt * p[0] * p[3]; acc[1] += wt * p[1] * p[3]; acc[2] += wt * p[2] * p[3]; acc[3] += wt * p[3];
                    wsum += wt;
                }
            } else {                                          /* made smaller: the average of what lies under it */
                int a0 = (int)floor(cu0), a1 = (int)ceil(cu1), b0 = (int)floor(cv0), b1 = (int)ceil(cv1), a, b;
                for (b = b0; b < b1; b++) {
                    double wy = (b + 1 < cv1 ? b + 1 : cv1) - (b > cv0 ? b : cv0);
                    if (wy <= 0) continue;
                    for (a = a0; a < a1; a++) {
                        double wx = (a + 1 < cu1 ? a + 1 : cu1) - (a > cu0 ? a : cu0), wt;
                        const uint8_t *p = src + ((size_t)b * sw + a) * 4;
                        if (wx <= 0) continue;
                        wt = wx * wy;
                        acc[0] += wt * p[0] * p[3]; acc[1] += wt * p[1] * p[3]; acc[2] += wt * p[2] * p[3]; acc[3] += wt * p[3];
                        wsum += wt;
                    }
                }
            }
            if (wsum <= 0) continue;
            if (acc[3] > 0) {
                o[0] = (uint8_t)(acc[0] / acc[3] + 0.5); o[1] = (uint8_t)(acc[1] / acc[3] + 0.5); o[2] = (uint8_t)(acc[2] / acc[3] + 0.5);
            }
            alpha = acc[3] / wsum * cover;
            o[3] = (uint8_t)(alpha > 255 ? 255 : alpha + 0.5);
        }
    }
}

/* transparent pixels take the colour of their nearest visible neighbours, so the game's filtering doesn't bring a dark
 * rim in from them */
static void bleed(uint8_t *px, int w, int h)
{
    uint8_t *known = (uint8_t *)malloc((size_t)w * h), *next;
    int pass, x, y, any = 1;
    long sum[3] = { 0, 0, 0 }, cnt = 0;
    if (!known) return;
    for (y = 0; y < h * w; y++) {
        known[y] = px[y * 4 + 3] != 0;
        if (known[y]) { sum[0] += px[y * 4]; sum[1] += px[y * 4 + 1]; sum[2] += px[y * 4 + 2]; cnt++; }
    }
    next = (uint8_t *)malloc((size_t)w * h);
    for (pass = 0; pass < 8 && any && next; pass++) {
        any = 0;
        memcpy(next, known, (size_t)w * h);
        for (y = 0; y < h; y++)
            for (x = 0; x < w; x++) {
                int i = y * w + x, k, n = 0, c[3] = { 0, 0, 0 };
                static const int dx[4] = { -1, 1, 0, 0 }, dy[4] = { 0, 0, -1, 1 };
                if (known[i]) continue;
                for (k = 0; k < 4; k++) {
                    int nx = x + dx[k], ny = y + dy[k], j;
                    if (nx < 0 || ny < 0 || nx >= w || ny >= h) continue;
                    j = ny * w + nx;
                    if (!known[j]) continue;
                    c[0] += px[j * 4]; c[1] += px[j * 4 + 1]; c[2] += px[j * 4 + 2]; n++;
                }
                if (n) { px[i * 4] = (uint8_t)(c[0] / n); px[i * 4 + 1] = (uint8_t)(c[1] / n); px[i * 4 + 2] = (uint8_t)(c[2] / n); next[i] = 1; any = 1; }
            }
        memcpy(known, next, (size_t)w * h);
    }
    for (y = 0; y < h * w; y++)
        if (!known[y] && cnt) { px[y * 4] = (uint8_t)(sum[0] / cnt); px[y * 4 + 1] = (uint8_t)(sum[1] / cnt); px[y * 4 + 2] = (uint8_t)(sum[2] / cnt); }
    free(next);
    free(known);
}

/* ---- the two files ---- */
static void make_tga(const uint8_t *px, int w, int h, uint8_t *out)
{
    int x, y;
    memset(out, 0, TGA_HEAD);
    out[2] = 2;                                               /* uncompressed true colour */
    out[12] = (uint8_t)w; out[13] = (uint8_t)(w >> 8); out[14] = (uint8_t)h; out[15] = (uint8_t)(h >> 8);
    out[16] = 32; out[17] = 0x08;                             /* 8 alpha bits, rows from the bottom (as the game's) */
    for (y = 0; y < h; y++) {
        const uint8_t *s = px + (size_t)(h - 1 - y) * w * 4;
        uint8_t *o = out + TGA_HEAD + (size_t)y * w * 4;
        for (x = 0; x < w; x++) { o[0] = s[2]; o[1] = s[1]; o[2] = s[0]; o[3] = s[3]; o += 4; s += 4; }
    }
    memcpy(out + TGA_HEAD + (size_t)w * h * 4, k_tga_footer, sizeof k_tga_footer);
}

static uint16_t to565(const double c[3])
{
    int r = (int)(c[0] * 31 / 255 + 0.5), g = (int)(c[1] * 63 / 255 + 0.5), b = (int)(c[2] * 31 / 255 + 0.5);
    r = r < 0 ? 0 : r > 31 ? 31 : r; g = g < 0 ? 0 : g > 63 ? 63 : g; b = b < 0 ? 0 : b > 31 ? 31 : b;
    return (uint16_t)(r << 11 | g << 5 | b);
}
static void from565(uint16_t v, int c[3])
{
    c[0] = ((v >> 11) & 31) * 255 / 31; c[1] = ((v >> 5) & 63) * 255 / 63; c[2] = (v & 31) * 255 / 31;
}
/* one 4 x 4 block: 4-bit alpha, and the colours on the line through them that spreads them most (their main axis) */
static void dxt3_block(const uint8_t *blk /* 16 RGBA */, uint8_t *out)
{
    double mean[3] = { 0, 0, 0 }, cov[6] = { 0, 0, 0, 0, 0, 0 }, axis[3] = { 1, 1, 1 }, lo = 1e9, hi = -1e9, e0[3], e1[3];
    double wsum = 0;
    uint16_t c0, c1;
    int pal[4][3], i, k, it;
    uint32_t bits = 0;
    uint64_t alpha = 0;
    for (i = 0; i < 16; i++) alpha |= (uint64_t)((blk[i * 4 + 3] * 15 + 127) / 255) << (4 * i);
    for (i = 0; i < 8; i++) out[i] = (uint8_t)(alpha >> (8 * i));
    for (i = 0; i < 16; i++) {                               /* colours where you can see them count, the rest barely */
        double wt = blk[i * 4 + 3] ? 1.0 : 0.01;
        for (k = 0; k < 3; k++) mean[k] += wt * blk[i * 4 + k];
        wsum += wt;
    }
    for (k = 0; k < 3; k++) mean[k] /= wsum;
    for (i = 0; i < 16; i++) {
        double wt = blk[i * 4 + 3] ? 1.0 : 0.01, d[3];
        for (k = 0; k < 3; k++) d[k] = blk[i * 4 + k] - mean[k];
        cov[0] += wt * d[0] * d[0]; cov[1] += wt * d[0] * d[1]; cov[2] += wt * d[0] * d[2];
        cov[3] += wt * d[1] * d[1]; cov[4] += wt * d[1] * d[2]; cov[5] += wt * d[2] * d[2];
    }
    for (it = 0; it < 8; it++) {                              /* power iteration for the main axis */
        double n[3] = { cov[0] * axis[0] + cov[1] * axis[1] + cov[2] * axis[2],
                        cov[1] * axis[0] + cov[3] * axis[1] + cov[4] * axis[2],
                        cov[2] * axis[0] + cov[4] * axis[1] + cov[5] * axis[2] };
        double len = sqrt(n[0] * n[0] + n[1] * n[1] + n[2] * n[2]);
        if (len < 1e-9) break;
        for (k = 0; k < 3; k++) axis[k] = n[k] / len;
    }
    for (i = 0; i < 16; i++) {
        double t;
        if (!blk[i * 4 + 3] && wsum > 0.5) continue;
        t = (blk[i * 4] - mean[0]) * axis[0] + (blk[i * 4 + 1] - mean[1]) * axis[1] + (blk[i * 4 + 2] - mean[2]) * axis[2];
        if (t < lo) lo = t;
        if (t > hi) hi = t;
    }
    if (lo > hi) lo = hi = 0;
    for (k = 0; k < 3; k++) { e0[k] = mean[k] + axis[k] * hi; e1[k] = mean[k] + axis[k] * lo; }
    c0 = to565(e0); c1 = to565(e1);
    if (c0 < c1) { uint16_t t = c0; c0 = c1; c1 = t; }         /* c0 > c1: the four-colour form */
    from565(c0, pal[0]); from565(c1, pal[1]);
    for (k = 0; k < 3; k++) { pal[2][k] = (2 * pal[0][k] + pal[1][k]) / 3; pal[3][k] = (pal[0][k] + 2 * pal[1][k]) / 3; }
    for (i = 0; i < 16; i++) {
        int best = 0, j;
        long bd = -1;
        for (j = 0; j < 4; j++) {
            long d = 0;
            for (k = 0; k < 3; k++) { long q = blk[i * 4 + k] - pal[j][k]; d += q * q; }
            if (bd < 0 || d < bd) { bd = d; best = j; }
        }
        if (c0 == c1) best = 0;
        bits |= (uint32_t)best << (2 * i);
    }
    out[8] = (uint8_t)c0; out[9] = (uint8_t)(c0 >> 8); out[10] = (uint8_t)c1; out[11] = (uint8_t)(c1 >> 8);
    for (i = 0; i < 4; i++) out[12 + i] = (uint8_t)(bits >> (8 * i));
}
static void make_dxt3(const uint8_t *px, int w, int h, uint8_t *out)
{
    int bx, by, x, y;
    uint8_t blk[64];
    for (by = 0; by < h; by += 4)
        for (bx = 0; bx < w; bx += 4) {
            for (y = 0; y < 4; y++)
                for (x = 0; x < 4; x++) memcpy(blk + (y * 4 + x) * 4, px + ((size_t)(by + y) * w + bx + x) * 4, 4);
            dxt3_block(blk, out);
            out += 16;
        }
}

int rando_graffiti_set(int size, int design, const uint8_t *file, size_t len, int fill, char *why, size_t whyn)
{
    int iw = 0, ih = 0, n = 0, w, h, ok;
    uint8_t *src, *px, *tga, *dxt;
    char p[600];
    if (why && whyn) why[0] = 0;
    if (!valid(size, design) || !file || !len || len > (size_t)0x7FFFFFFF) {
        if (why) snprintf(why, whyn, "No picture");
        return 0;
    }
    src = stbi_load_from_memory(file, (int)len, &iw, &ih, &n, 4);
    if (!src) {
        if (why) snprintf(why, whyn, "That file isn't a picture this can read (PNG, JPEG, BMP, GIF or TGA)");
        return 0;
    }
    w = k_w[size]; h = k_h[size];
    px = (uint8_t *)malloc((size_t)w * h * 4);
    tga = (uint8_t *)malloc(grf_len(size));
    dxt = (uint8_t *)malloc(prs_len(size));
    if (!px || !tga || !dxt) {
        stbi_image_free(src); free(px); free(tga); free(dxt);
        if (why) snprintf(why, whyn, "Out of memory");
        return 0;
    }
    place(src, iw, ih, px, w, h, fill);
    stbi_image_free(src);
    bleed(px, w, h);
    make_tga(px, w, h, tga);
    make_dxt3(px, w, h, dxt);
    make_folder();
    our_path(p, sizeof p, size, design, "prs");
    ok = write_all(p, dxt, prs_len(size));
    our_path(p, sizeof p, size, design, "grf");
    ok = ok && write_all(p, tga, grf_len(size));
    if (!ok) {
        rando_graffiti_clear(size, design);
        if (why) snprintf(why, whyn, "It could not be saved in the graffiti folder");
    }
    fprintf(stderr, "[GRAFFITI] %s %02d: %s (%dx%d picture, %s)\n", k_name[size], design + 1, ok ? "your picture" : "not saved",
            iw, ih, fill ? "fill" : "fit");
    free(px); free(tga); free(dxt);
    return ok;
}

int rando_graffiti_clear(int size, int design)
{
    char p[600];
    if (!valid(size, design)) return 0;
    our_path(p, sizeof p, size, design, "grf");
    remove(p);
    our_path(p, sizeof p, size, design, "prs");
    remove(p);
    fprintf(stderr, "[GRAFFITI] %s %02d: the game's own again\n", k_name[size], design + 1);
    return 1;
}

/* ---- serving the game's reads (game thread; the file hooks in rando_talk.c) ---- */
#define OPEN_MAX 8
typedef struct { uint32_t token; uint8_t *data; uint32_t len; int64_t pos; } Served;
static Served g_served[OPEN_MAX];
static int g_lock;
static void lock(void) { while (__atomic_exchange_n(&g_lock, 1, __ATOMIC_ACQUIRE)) { } }
static void unlock(void) { __atomic_store_n(&g_lock, 0, __ATOMIC_RELEASE); }

/* "...\Mark\TEX\grf_2_05.prs" (any drive, any case) -> size 2, design 4, prs 1 */
static int parse(const char *path, uint32_t len, int *size, int *design, int *prs)
{
    static const char tail[] = "\\mark\\tex\\grf_";
    char low[64];
    const char *p;
    size_t tl = sizeof tail - 1, n = tl + 8, i;
    if (!path || len < n) return 0;
    for (i = 0; i < n; i++) {
        char c = path[len - n + i];
        low[i] = c == '/' ? '\\' : (char)tolower((unsigned char)c);
    }
    low[n] = 0;
    if (memcmp(low, tail, tl)) return 0;
    p = low + tl;                                              /* "2_05.prs" */
    if (!isdigit((unsigned char)p[0]) || p[1] != '_' || !isdigit((unsigned char)p[2]) || !isdigit((unsigned char)p[3])
        || p[4] != '.') return 0;
    if (!strcmp(p + 5, "prs")) *prs = 1;
    else if (!strcmp(p + 5, "grf")) *prs = 0;
    else return 0;
    *size = p[0] - '0';
    *design = (p[2] - '0') * 10 + (p[3] - '0') - 1;
    return valid(*size, *design);
}

int rando_graffiti_open(uint32_t token, const char *path, uint32_t len)
{
    int size, design, prs, i;
    char p[600];
    uint8_t *d;
    uint32_t n = 0;
    if (!token || !parse(path, len, &size, &design, &prs)) return 0;
    fprintf(stderr, "[GRAFFITI] the game reads %s %02d (.%s)%s\n", k_name[size], design + 1, prs ? "prs" : "grf",
            rando_graffiti_is_custom(size, design) ? ": your picture" : "");
    if (!rando_graffiti_is_custom(size, design)) return 1;
    our_path(p, sizeof p, size, design, prs ? "prs" : "grf");
    if (!(d = read_all(p, &n)) || n != (prs ? prs_len(size) : grf_len(size))) { free(d); return 1; }
    lock();
    for (i = 0; i < OPEN_MAX; i++)
        if (g_served[i].token == token) { free(g_served[i].data); g_served[i].token = 0; g_served[i].data = NULL; }
    for (i = 0; i < OPEN_MAX; i++)
        if (!g_served[i].token) { g_served[i].token = token; g_served[i].data = d; g_served[i].len = n; g_served[i].pos = 0; d = NULL; break; }
    unlock();
    free(d);                                                   /* no free slot: the game's own */
    return 1;
}

int rando_graffiti_read(uint32_t token, int64_t pos, void *buf, uint32_t got)
{
    int i;
    if (!token || !buf || !got) return 0;
    lock();
    for (i = 0; i < OPEN_MAX; i++)
        if (g_served[i].token == token) {
            Served *s = &g_served[i];
            int64_t at = pos >= 0 ? pos : s->pos;
            uint32_t k = at >= 0 && at < (int64_t)s->len ? (uint32_t)((int64_t)s->len - at) : 0;
            if (k > got) k = got;
            if (k) memcpy(buf, s->data + at, k);            /* the same length as the game's: the read got all of it */
            s->pos = at + got;
            unlock();
            return 1;
        }
    unlock();
    return 0;
}

int rando_graffiti_close(uint32_t token)
{
    int i, hit = 0;
    if (!token) return 0;
    lock();
    for (i = 0; i < OPEN_MAX; i++)
        if (g_served[i].token == token) { free(g_served[i].data); g_served[i].data = NULL; g_served[i].token = 0; hit = 1; }
    unlock();
    return hit;
}
