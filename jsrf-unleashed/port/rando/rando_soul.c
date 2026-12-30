/* Archipelago fork: the Graffiti Soul as an Archipelago item (user, 2026-12-27: "remake the 3d soul render in game to
 * show a 3d archipelago item instead ... we can just alter the game to full change the games files instead of drawing
 * over the og model").
 *
 * The soul in a level (default.xbe: the object with vtable 0x1CA748, made by sub_00044250) draws two models of the
 * shared bank 0xb, which the game loads from Media\Misc\Misc.dat: model 4 (its body) and model 5 (its glow, the halo
 * and the light rays), with motion 3 of Misc.bin spinning both. Misc.dat is the game's usual container: a MULT of
 * eight NORM blocks; NORM 3 holds the bank's 18 models (MDLB) and NORM 2 their texture lists. Model 4's list starts
 * with 0x3300DB46, the HUD sheet of Media\Disp\SprNorm*.dat, which is always loaded.
 *
 * rando_soul_misc() makes Misc.dat with model 4 swapped for the Archipelago logo: six balls in a ring in the logo's
 * colours (made more saturated: the soul's own translucent material washes colours out), leaned back 35 degrees
 * (user: "more diagonal rather than perpendicular") and as translucent as the game's soul ("just make it similar
 * translucency to the normal soul": the soul's own material mode 0x200000). Each ball has a lit side and a shadow side
 * (a darker copy of its material), so it reads as a ball in the game's cel style; the game adds its black outline.
 * The model keeps the soul's layout: four bone parts (cubes), then the visible part, every vertex on bone 0 as in the
 * game's soul, so the soul's own motion spins it. Its texture coordinates all point at a white texel of the HUD
 * sheet (the speech bubble), so the material colours show as they are.
 *
 * The Mystery Tape lying in a level (vtable 0x1CA6C8) draws model 17 of the same bank: a gold cassette with a raised
 * red question mark on each face (part 0's first triangle group: the mark at z = +-0.699 and its dark copy, the drop
 * shadow, at +-0.659 a little down and left). The user asked for the actual Archipelago logo there ("can you just use
 * the actual archipelago logo instead of one you made?"): rando_aplogo.h is the logo as a 128 x 128 DXT3 texture
 * (tools/archipelago/aplogo.py, from Archipelago's data/icon.png), added to Misc.dat's textures (NORM 1) and to model
 * 17's texture list (NORM 2 item 17). The question mark's group gives way to a square with the logo on each face, at
 * the mark's height, centred across the tape, leaned like it (-22.4 degrees), sized to stay below its raised label strip, the
 * front's logo turned round on the back (u runs right to left on the front, left to right on the back). It has no drop
 * shadow: the mark's dark copy made the logo's lower edge look thicker than its other lines (user: "the borders on the
 * bottom of the circles look thicker"). The logo's see-through parts are cut out (the tape's own opaque material mode,
 * 0x0), and its black outline is one thickness throughout (aplogo.py). The rest of the tape is the game's own, rebuilt
 * from your copy.
 *
 * Nothing on disk changes: rando_talk.c hands the game this version when it reads its cache copy of Misc.dat.
 *
 * The MDLB layout (offsets count from the model start + 16; blocks start 32-aligned in that frame; checked by
 * rebuilding the game's own soul models byte for byte):
 *   +0     "MDLB", part count, material count, 0
 *   +16    part headers, 128 bytes each: vertex block, material list, part number, type (0 shown, 1 bone),
 *          bounding centre and radius, ..., child and parent (part offsets), material count, triangle groups, count
 *          then the triangle groups (32 bytes: triangles, first index, 0, texture slot, material, -1, -1, -1) and the
 *          materials (20 bytes: BGRA, mode, 0xFFFFFF, 0, 50.0)
 *   each part: a 32-byte header (vertices, count, format, size, indices, count, 0, 0), vertices, 16-bit indices.
 * The game's soul body: format 0x1118, 40 bytes a vertex (position, weight 1.0, bone indices, normal, uv). */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdint.h>
#include <math.h>
#include "rando/rando.h"
#include "rando/rando_aplogo.h"

typedef struct { uint8_t *d; uint32_t n, cap; int bad; } Buf;

static void put(Buf *b, const void *p, uint32_t n)
{
    if (b->bad) return;
    if (b->n + n > b->cap) {
        uint32_t cap = b->cap ? b->cap : 4096;
        uint8_t *d;
        while (cap < b->n + n) cap *= 2;
        d = (uint8_t *)realloc(b->d, cap);
        if (!d) { b->bad = 1; return; }
        b->d = d; b->cap = cap;
    }
    if (p) memcpy(b->d + b->n, p, n); else memset(b->d + b->n, 0, n);
    b->n += n;
}
static void put32(Buf *b, uint32_t v) { uint8_t x[4] = { (uint8_t)v, (uint8_t)(v >> 8), (uint8_t)(v >> 16), (uint8_t)(v >> 24) }; put(b, x, 4); }
static void putf(Buf *b, float f) { uint32_t v; memcpy(&v, &f, 4); put32(b, v); }
static void pad_to(Buf *b, uint32_t at) { if (b->n < at) put(b, NULL, at - b->n); }
static uint32_t rd32(const uint8_t *p) { return (uint32_t)p[0] | (uint32_t)p[1] << 8 | (uint32_t)p[2] << 16 | (uint32_t)p[3] << 24; }
static void wr32(uint8_t *p, uint32_t v) { p[0] = (uint8_t)v; p[1] = (uint8_t)(v >> 8); p[2] = (uint8_t)(v >> 16); p[3] = (uint8_t)(v >> 24); }

/* ---- the model ---------------------------------------------------------------------------------------------------- */
#define PI          3.14159265358979323846
#ifndef RING_R
#define RING_R      5.3          /* ring radius: 0.7 of the first model's 7.5, so the soul is the size of the game's
                                    soul without its antennas (15.2 x 15.9): about 15.7 x 15 */
#endif
#ifndef BALL_R
#define BALL_R      3.25         /* ball radius: 0.7 of 4.6, the balls as close together as before */
#endif
#define RING_Y      (-1.2)       /* ring centre height (the game's soul body: its bounding centre) */
#define SEG         12
#define RINGS       8
#define TILT        35.0         /* the ring leans back (degrees about the X axis) */
#define SHADE       0.70         /* the shadow side's colour */
#define LIT_MIN     (-0.15)      /* a triangle is lit when its normal . light is above this */
#define BALL_MODE   0x200000u    /* the soul's own translucent material mode */
#define BONE_MODE   0x144400u
#define BALL_U      0.5f         /* the HUD sheet's speech bubble: white */
#define BALL_V      0.07f
#define BALLS       6
#define BALL_VERTS  (SEG * (RINGS - 1) + 2)
#define BALL_TRIS   (SEG * 2 + SEG * (RINGS - 2) * 2)
#define VSIZE       40

/* the logo's colours (data/icon.png of Archipelago: top, upper right, lower right, bottom, lower left, upper left),
 * saturation x1.6 */
static const uint8_t k_rgb[BALLS][3] = { { 201, 68, 87 }, { 71, 194, 71 }, { 202, 116, 189 }, { 217, 126, 70 },
                                         { 75, 88, 189 }, { 238, 220, 89 } };
static const double k_angle[BALLS] = { 90, 30, -30, -90, -150, 150 };

typedef struct { float p[3], n[3]; } Vtx;

/* one ball's vertices (ring-centred, before the lean) and triangles: a pole, RINGS - 1 rings of SEG, a pole */
static void ball(Vtx *v, uint16_t *ix, double cx, double cy)
{
    int i, j, k = 0, t = 0;
    const double r = BALL_R;
#define V(x, y, z, nx, ny, nz) (v[k].p[0] = (float)(cx + (x)), v[k].p[1] = (float)(cy + (y)), v[k].p[2] = (float)(0.0 + (z)), \
                                v[k].n[0] = (float)(nx), v[k].n[1] = (float)(ny), v[k].n[2] = (float)(nz), k++)
    V(0.0, r, 0.0, 0.0, 1.0, 0.0);
    for (i = 1; i < RINGS; i++) {
        double th = PI * i / RINGS;
        for (j = 0; j < SEG; j++) {
            double ph = 2 * PI * j / SEG;
            double nx = sin(th) * cos(ph), ny = cos(th), nz = sin(th) * sin(ph);
            V(r * nx, r * ny, r * nz, nx, ny, nz);
        }
    }
    V(0.0, -r, 0.0, 0.0, -1.0, 0.0);
#undef V
    for (j = 0; j < SEG; j++) { ix[t++] = 0; ix[t++] = (uint16_t)(1 + (j + 1) % SEG); ix[t++] = (uint16_t)(1 + j); }
    for (i = 0; i < RINGS - 2; i++) {
        int a = 1 + i * SEG, b = a + SEG;
        for (j = 0; j < SEG; j++) {
            int j2 = (j + 1) % SEG;
            ix[t++] = (uint16_t)(a + j); ix[t++] = (uint16_t)(a + j2); ix[t++] = (uint16_t)(b + j);
            ix[t++] = (uint16_t)(a + j2); ix[t++] = (uint16_t)(b + j2); ix[t++] = (uint16_t)(b + j);
        }
    }
    {
        int a = 1 + (RINGS - 2) * SEG, last = k - 1;
        for (j = 0; j < SEG; j++) { ix[t++] = (uint16_t)last; ix[t++] = (uint16_t)(a + j); ix[t++] = (uint16_t)(a + (j + 1) % SEG); }
    }
}

/* lean it back by TILT about X, then raise it by RING_Y */
static void lean(Vtx *v)
{
    const double c = cos(TILT * (PI / 180.0)), s = sin(TILT * (PI / 180.0));
    double y = v->p[1], z = v->p[2], ny = v->n[1], nz = v->n[2];
    v->p[1] = (float)((y * c - z * s) + RING_Y);
    v->p[2] = (float)(y * s + z * c);
    v->n[1] = (float)(ny * c - nz * s);
    v->n[2] = (float)(ny * s + nz * c);
}

typedef struct { uint32_t tris, first, tex, mat; } Group;
typedef struct {
    uint32_t type; float f4[4]; uint32_t child, parent;
    Group groups[BALLS * 2]; int ngroups;
    Buf verts; uint32_t nverts, vfmt, vsize;
    uint16_t *idx; uint32_t nidx;
} Part;

static void cube(Part *p, uint32_t child, uint32_t parent, uint32_t mat)
{
    static const signed char c[8][3] = { {-1,-1,-1}, {-1,-1,1}, {-1,1,-1}, {-1,1,1}, {1,-1,1}, {1,1,1}, {1,-1,-1}, {1,1,-1} };
    static const uint8_t q[6][4] = { {0,1,3,2}, {4,6,7,5}, {0,6,4,1}, {2,3,5,7}, {0,2,7,6}, {1,4,5,3} };
    const double s = 2.5, l = sqrt(3.0) * s;
    int i, k = 0;
    memset(p, 0, sizeof *p);
    p->type = 1; p->f4[3] = 4.33f; p->child = child; p->parent = parent;
    p->groups[0].tris = 12; p->groups[0].tex = 1; p->groups[0].mat = mat; p->ngroups = 1;
    p->vfmt = 0x112; p->vsize = 32; p->nverts = 8;
    for (i = 0; i < 8; i++) {
        double x = c[i][0] * s, y = c[i][1] * s, z = c[i][2] * s;
        putf(&p->verts, (float)x); putf(&p->verts, (float)y); putf(&p->verts, (float)z);
        putf(&p->verts, (float)(x / l)); putf(&p->verts, (float)(y / l)); putf(&p->verts, (float)(z / l));
        putf(&p->verts, 0.0f); putf(&p->verts, 1.0f);
    }
    p->idx = (uint16_t *)malloc(36 * sizeof(uint16_t));
    if (!p->idx) { p->verts.bad = 1; return; }
    for (i = 0; i < 6; i++) {
        p->idx[k++] = q[i][0]; p->idx[k++] = q[i][1]; p->idx[k++] = q[i][2];
        p->idx[k++] = q[i][0]; p->idx[k++] = q[i][2]; p->idx[k++] = q[i][3];
    }
    p->nidx = 36;
}

static void logo(Part *p)
{
    static const double L0[3] = { -0.45, 0.65, 0.61 };
    double L[3], ll;
    Vtx v[BALL_VERTS];
    uint16_t ix[BALL_TRIS * 3];
    int k, t, q;
    memset(p, 0, sizeof *p);
    ll = sqrt(0.0 + L0[0] * L0[0] + L0[1] * L0[1] + L0[2] * L0[2]);
    for (q = 0; q < 3; q++) L[q] = L0[q] / ll;
    p->type = 0; p->f4[1] = (float)RING_Y; p->f4[3] = (float)(RING_R + BALL_R + 0.5);
    p->vfmt = 0x1118; p->vsize = VSIZE; p->nverts = BALLS * BALL_VERTS;
    p->idx = (uint16_t *)malloc(BALLS * BALL_TRIS * 3 * sizeof(uint16_t));
    if (!p->idx) { p->verts.bad = 1; return; }
    for (k = 0; k < BALLS; k++) {
        const double a = k_angle[k] * (PI / 180.0);
        const double x = RING_R * cos(a), y = RING_R * sin(a) + RING_Y;
        const uint16_t base = (uint16_t)(k * BALL_VERTS);
        uint16_t lit[BALL_TRIS * 3], dark[BALL_TRIS * 3];
        int nl = 0, nd = 0;
        ball(v, ix, x, y - RING_Y);
        for (t = 0; t < BALL_VERTS; t++) {
            lean(&v[t]);
            put(&p->verts, v[t].p, 12);
            put32(&p->verts, 0x3F800000u);                  /* weight 1.0 */
            put32(&p->verts, 0);                            /* bone 0 */
            put(&p->verts, v[t].n, 12);
            putf(&p->verts, BALL_U); putf(&p->verts, BALL_V);
        }
        for (t = 0; t < BALL_TRIS * 3; t += 3) {
            double n[3], dot;
            for (q = 0; q < 3; q++) n[q] = 0.0 + v[ix[t]].n[q] + v[ix[t + 1]].n[q] + v[ix[t + 2]].n[q];
            dot = 0.0 + n[0] * L[0] + n[1] * L[1] + n[2] * L[2];
            if (dot > LIT_MIN) { for (q = 0; q < 3; q++) lit[nl++] = (uint16_t)(base + ix[t + q]); }
            else { for (q = 0; q < 3; q++) dark[nd++] = (uint16_t)(base + ix[t + q]); }
        }
        if (nl) { Group *g = &p->groups[p->ngroups++]; g->tris = (uint32_t)nl / 3; g->first = p->nidx; g->mat = (uint32_t)k;
                  memcpy(p->idx + p->nidx, lit, (size_t)nl * 2); p->nidx += (uint32_t)nl; }
        if (nd) { Group *g = &p->groups[p->ngroups++]; g->tris = (uint32_t)nd / 3; g->first = p->nidx; g->mat = (uint32_t)(k + BALLS);
                  memcpy(p->idx + p->nidx, dark, (size_t)nd * 2); p->nidx += (uint32_t)nd; }
    }
}

/* the whole MDLB */
static int build_model(Buf *out)
{
    enum { NP = 5, NM = BALLS * 2 + 1 };
    Part parts[NP];
    Buf body = { 0, 0, 0, 0 };
    uint32_t tg_off[NP], vtx_off[NP], mat_off, rel, tg_bytes = 0;
    int i, g, k, bad = 0;
    cube(&parts[0], 0x80, 0x200, NM - 1);
    cube(&parts[1], 0, 0x100, NM - 1);
    cube(&parts[2], 0, 0x180, NM - 1);
    cube(&parts[3], 0, 0, NM - 1);
    logo(&parts[4]);
    for (i = 0; i < NP; i++) bad |= parts[i].verts.bad || !parts[i].idx;
    if (!bad) {
        for (i = 0; i < NP; i++) {                         /* the triangle groups */
            tg_off[i] = NP * 128 + tg_bytes;
            for (g = 0; g < parts[i].ngroups; g++) {
                const Group *G = &parts[i].groups[g];
                put32(&body, G->tris); put32(&body, G->first); put32(&body, 0); put32(&body, G->tex);
                put32(&body, G->mat); put32(&body, 0xFFFFFFFFu); put32(&body, 0xFFFFFFFFu); put32(&body, 0xFFFFFFFFu);
                tg_bytes += 32;
            }
        }
        mat_off = NP * 128 + tg_bytes;
        for (k = 0; k < NM; k++) {                         /* the materials: lit, shadow, the bones' */
            uint8_t bgra[4] = { 255, 255, 255, 255 };
            uint32_t mode = BONE_MODE;
            if (k < BALLS * 2) {
                const uint8_t *c = k_rgb[k % BALLS];
                const double f = k < BALLS ? 1.0 : SHADE;
                bgra[0] = (uint8_t)(c[2] * f); bgra[1] = (uint8_t)(c[1] * f); bgra[2] = (uint8_t)(c[0] * f);
                mode = BALL_MODE;
            }
            put(&body, bgra, 4); put32(&body, mode); put32(&body, 0xFFFFFFu); put32(&body, 0); putf(&body, 50.0f);
        }
        rel = mat_off + (uint32_t)NM * 20;
        for (i = 0; i < NP; i++) {                         /* each part's vertices and triangles */
            Part *p = &parts[i];
            uint32_t base = (rel + 31) & ~31u, verts_at, tris_at;
            pad_to(&body, base - NP * 128);
            vtx_off[i] = base;
            verts_at = base + 32;
            tris_at = (verts_at + p->verts.n + 31) & ~31u;
            put32(&body, verts_at); put32(&body, p->nverts); put32(&body, p->vfmt); put32(&body, p->vsize);
            put32(&body, tris_at); put32(&body, p->nidx); put32(&body, 0); put32(&body, 0);
            put(&body, p->verts.d, p->verts.n);
            pad_to(&body, tris_at - NP * 128);
            for (k = 0; k < (int)p->nidx; k++) { uint8_t x[2] = { (uint8_t)p->idx[k], (uint8_t)(p->idx[k] >> 8) }; put(&body, x, 2); }
            rel = tris_at + p->nidx * 2;
        }
        put(out, "MDLB", 4); put32(out, NP); put32(out, NM); put32(out, 0);
        for (i = 0; i < NP; i++) {
            const Part *p = &parts[i];
            put32(out, vtx_off[i]); put32(out, mat_off); put32(out, (uint32_t)i); put32(out, p->type);
            for (k = 0; k < 4; k++) putf(out, p->f4[k]);
            for (k = 0; k < 8; k++) put32(out, 0);
            putf(out, 1.0f); putf(out, 1.0f); putf(out, 1.0f); putf(out, 0.0f); putf(out, 1.0f); putf(out, 0.0f);
            put32(out, 0); put32(out, 0);
            put32(out, p->child); put32(out, p->parent); put32(out, 0); put32(out, NM);
            put32(out, tg_off[i]); put32(out, (uint32_t)p->ngroups); put32(out, 0); put32(out, 0);
        }
        put(out, body.d, body.n);
        pad_to(out, (out->n + 15) & ~15u);
        bad = out->bad || body.bad;
    }
    for (i = 0; i < NP; i++) { free(parts[i].verts.d); free(parts[i].idx); }
    free(body.d);
    return !bad;
}

/* ---- the container -------------------------------------------------------------------------------------------------- */
static int is_box(const uint8_t *d, uint32_t size) { return size >= 16 && (!memcmp(d, "MULT", 4) || !memcmp(d, "NORM", 4)); }

/* edits to the container: the item at path replaced (with), or (append) one more item added to the box at path */
typedef struct { int path[3]; int depth; const Buf *with; int append; } Edit;

static int match(const Edit *e, const int *at, int depth)
{
    int i;
    if (e->depth != depth) return 0;
    for (i = 0; i < depth; i++) if (e->path[i] != at[i]) return 0;
    return 1;
}

/* the block at d (size bytes), at path `at` (depth deep), rebuilt into out with the edits made */
static int rebuild(Buf *out, const uint8_t *d, uint32_t size, int *at, int depth, const Edit *edits, int nedits)
{
    uint32_t n, H, i, start = out->n, extra = 0;
    int e;
    if (!is_box(d, size)) { put(out, d, size); return !out->bad; }
    n = rd32(d + 4);
    for (e = 0; e < nedits; e++) if (edits[e].append && match(&edits[e], at, depth)) extra++;
    put(out, d, 4); put32(out, n + extra); put32(out, 0); put32(out, 0);
    for (i = 0, H = 0x10; i < n + extra; i++) {
        uint32_t doff = 0, nxt = 0, sz = 0, z = 0, hdr, data_at;
        const Buf *with = NULL;
        if (i < n) {
            if (H + 16 > size) return 0;
            doff = rd32(d + H); nxt = rd32(d + H + 4); sz = rd32(d + H + 8); z = rd32(d + H + 12);
            if (doff > size || sz > size - doff) return 0;
            if (depth < 3) {
                at[depth] = (int)i;
                for (e = 0; e < nedits; e++) if (!edits[e].append && match(&edits[e], at, depth + 1)) with = edits[e].with;
            }
        } else {                                                /* an added item, in the order the edits list them */
            uint32_t k = i - n;
            for (e = 0; e < nedits; e++)
                if (edits[e].append && match(&edits[e], at, depth) && k-- == 0) { with = edits[e].with; break; }
            if (!with) return 0;
        }
        hdr = out->n;
        put(out, NULL, 16);
        data_at = out->n;
        if (with) put(out, with->d, with->n);
        else if (depth < 3) { if (!rebuild(out, d + doff, sz, at, depth + 1, edits, nedits)) return 0; }
        else put(out, d + doff, sz);
        sz = out->n - data_at;
        pad_to(out, data_at + ((sz + 15) & ~15u));
        if (out->bad) return 0;
        wr32(out->d + hdr, data_at - start); wr32(out->d + hdr + 4, out->n - start); wr32(out->d + hdr + 8, sz);
        wr32(out->d + hdr + 12, z);
        H = nxt;
    }
    return !out->bad;
}

/* the item at path, or NULL */
static const uint8_t *item(const uint8_t *d, uint32_t size, const int *path, int depth, uint32_t *out_size)
{
    while (depth-- > 0) {
        uint32_t n, H = 0x10, i;
        if (!is_box(d, size)) return NULL;
        n = rd32(d + 4);
        if ((uint32_t)path[0] >= n) return NULL;
        for (i = 0; i < (uint32_t)path[0]; i++) { if (H + 16 > size) return NULL; H = rd32(d + H + 4); }
        if (H + 16 > size || rd32(d + H) > size || rd32(d + H + 8) > size - rd32(d + H)) return NULL;
        size = rd32(d + H + 8); d += rd32(d + H);
        path++;
    }
    *out_size = size;
    return d;
}

/* ---- the Mystery Tape (model 17) ------------------------------------------------------------------------------------- */
#define LOGO_ID      0x4150AF01u   /* the logo's texture id (no game file uses it) */
#define TAPE_LOGO_Z  0.699         /* the question mark's raised face (the tape's own face is at 0.593) */
#define TAPE_TILT    (-22.4)       /* the tape's long axis, degrees */
#define TAPE_SIDE    4.7           /* the logo's square: it fills 0.94 of it, its top 2.2 above the centre, under the strip */
/* the logo's centre, the same on both faces: across the tape, its middle (midway between the hubs, and between its
 * left and right edges; user: "lets shift the logo to be in the center of the tape, it looks shifted left"); up and
 * down, the question mark's height on the face. The tape's raised label strip along its top (z +-0.79, from the line
 * (-2.87, 3.53)-(4.52, 0.49) up) stands above the logo, 2.36 above this centre, so the logo is sized to stay below it
 * (TAPE_SIDE) */
static const double k_tape_centre[2] = { -0.0746, -0.1760 };

/* the logo as one of the game's textures: id, 0 x 4, size, DXT3 (6), 5 (as the game's DXT3 textures), not swizzled,
 * the number of levels */
static int logo_texture(Buf *b)
{
    uint8_t f[4] = { 6, 5, 0, 0 };
    put32(b, LOGO_ID); put32(b, 0); put32(b, 0); put32(b, 0); put32(b, 0); put32(b, RANDO_APLOGO_SIZE);
    put(b, f, 4);
    put(b, (const uint8_t[]){ (uint8_t)RANDO_APLOGO_LEVELS, 0, 0, 0 }, 4);
    put(b, k_rando_aplogo, sizeof k_rando_aplogo);
    return !b->bad;
}

/* model 17's texture list with the logo added (its slot: the old count) */
static int tape_textures(const uint8_t *t, uint32_t tsz, Buf *b, uint32_t *slot)
{
    uint32_t n = rd32(t);
    if (4 + 4 * n > tsz) return 0;
    put32(b, n + 1); put(b, t + 4, 4 * n); put32(b, LOGO_ID);
    *slot = n;
    return !b->bad;
}

/* model 17 rebuilt from the game's: part 0's first group (the question mark) becomes the logo; every
 * part header is the game's, with its offsets and counts set again */
static int tape_model(const uint8_t *m, uint32_t msz, uint32_t slot, Buf *out)
{
    enum { MAXP = 4, MAXG = 16 };
    uint32_t np, nm, unk, i, g, k, tg_off[MAXP], vtx_off[MAXP], mat_off, rel, m0;
    uint32_t vb[MAXP][8], ng[MAXP], tgs[MAXP][MAXG][8];
    Buf verts[MAXP], idx[MAXP], body = { 0, 0, 0, 0 };
    int ok = 0, face;
    if (msz < 16 || memcmp(m, "MDLB", 4)) return 0;
    np = rd32(m + 4); nm = rd32(m + 8); unk = rd32(m + 12);
    if (np < 1 || np > MAXP || msz < 16 + 128 * np) return 0;
    memset(verts, 0, sizeof verts); memset(idx, 0, sizeof idx);
    for (i = 0; i < np; i++) {                                    /* the game's parts */
        const uint8_t *h = m + 16 + 128 * i;
        uint32_t vo = rd32(h) + 16, to = rd32(h + 112) + 16;
        ng[i] = rd32(h + 116);
        if (ng[i] > MAXG - 2 || vo + 32 > msz || to + 32 * ng[i] > msz) goto done;
        for (k = 0; k < 8; k++) vb[i][k] = rd32(m + vo + 4 * k);
        if (vb[i][0] + 16 + vb[i][1] * vb[i][3] > msz || vb[i][4] + 16 + 2 * vb[i][5] > msz) goto done;
        put(&verts[i], m + vb[i][0] + 16, vb[i][1] * vb[i][3]);
        for (g = 0; g < ng[i]; g++) for (k = 0; k < 8; k++) tgs[i][g][k] = rd32(m + to + 32 * g + 4 * k);
    }
    m0 = rd32(m + 16 + 4) + 16;
    if (m0 + 20 * nm > msz || vb[0][2] != 0x112 || vb[0][3] != 32 || ng[0] < 1) goto done;
    {   /* part 0: the logo in place of the first group, then the rest as they were */
        const double c = cos(TAPE_TILT * (PI / 180.0)), sn = sin(TAPE_TILT * (PI / 180.0));
        /* face corners (x right, y up) and their uv. Both faces have the same square, leaned like the tape: the back
         * of the tape is its front mirrored through its middle (z = 0), label strip, hubs and all. The game shows x
         * the other way round, so on the front u runs right to left (else the logo is mirrored); on the back it runs
         * left to right, which makes it the front's logo turned round to face the other way (user: "use the same logo,
         * but rotate it 180 degrees along the y axis"), and its triangles are turned round too */
        static const signed char corner[4][4] = { { -1, 1, 1, 0 }, { 1, 1, 0, 0 }, { 1, -1, 0, 1 }, { -1, -1, 1, 1 } };
        static const int tri[6] = { 0, 3, 2, 0, 2, 1 };    /* counter-clockwise seen from the face's side */
        uint32_t base = vb[0][1], list[12], nl = 0, first = 0;
        uint32_t ngn = 0, gn[MAXG][8];
        const uint8_t *oi = m + vb[0][4] + 16;
        for (face = 0; face < 2; face++) {
            const double sign = face ? -1.0 : 1.0, cx = k_tape_centre[0], cy = k_tape_centre[1];
            uint32_t q[4];
            for (k = 0; k < 4; k++) {
                const double fx = corner[k][0] * (TAPE_SIDE / 2), fy = corner[k][1] * (TAPE_SIDE / 2);
                const double rx = fx * c - fy * sn, ry = fx * sn + fy * c;
                putf(&verts[0], (float)(cx + rx)); putf(&verts[0], (float)(cy + ry)); putf(&verts[0], (float)(sign * TAPE_LOGO_Z));
                putf(&verts[0], 0.0f); putf(&verts[0], 0.0f); putf(&verts[0], (float)sign);
                putf(&verts[0], (float)(face ? 1 - corner[k][2] : corner[k][2])); putf(&verts[0], (float)corner[k][3]);
                q[k] = base++;
            }
            for (k = 0; k < 6; k++) list[nl++] = q[face ? tri[5 - k] : tri[k]];   /* the back: turned round */
        }
        {   /* the logo's group, in place of the question mark's */
            uint32_t *G = gn[ngn++];
            G[0] = nl / 3; G[1] = first; G[2] = 0; G[3] = slot; G[4] = nm;
            G[5] = G[6] = G[7] = 0xFFFFFFFFu;
            for (k = 0; k < nl; k++) { uint8_t x[2] = { (uint8_t)list[k], (uint8_t)(list[k] >> 8) }; put(&idx[0], x, 2); }
            first += nl;
        }
        for (g = 1; g < ng[0]; g++) {                           /* the rest of part 0, as it was */
            uint32_t *G = gn[ngn++];
            if (tgs[0][g][1] + 3 * tgs[0][g][0] > vb[0][5]) goto done;
            for (k = 0; k < 8; k++) G[k] = tgs[0][g][k];
            G[1] = first;
            put(&idx[0], oi + 2 * tgs[0][g][1], 6 * tgs[0][g][0]);
            first += 3 * tgs[0][g][0];
        }
        ng[0] = ngn;
        for (g = 0; g < ngn; g++) for (k = 0; k < 8; k++) tgs[0][g][k] = gn[g][k];
        vb[0][1] = base;
        vb[0][5] = first;
    }
    for (i = 1; i < np; i++) put(&idx[i], m + vb[i][4] + 16, 2 * vb[i][5]);
    for (i = 0, rel = 0; i < np; i++) {                           /* the triangle groups */
        tg_off[i] = np * 128 + rel;
        for (g = 0; g < ng[i]; g++) for (k = 0; k < 8; k++) put32(&body, tgs[i][g][k]);
        rel += 32 * ng[i];
    }
    mat_off = np * 128 + rel;
    put(&body, m + m0, 20 * nm);                                  /* the game's materials, then the logo's */
    put(&body, (const uint8_t[]){ 255, 255, 255, 255 }, 4); put32(&body, 0); put32(&body, 0xFFFFFFu); put32(&body, 0); putf(&body, 50.0f);
    rel = mat_off + 20 * (nm + 1);
    for (i = 0; i < np; i++) {
        uint32_t b0 = (rel + 31) & ~31u, va, ta;
        pad_to(&body, b0 - np * 128);
        vtx_off[i] = b0; va = b0 + 32; ta = (va + verts[i].n + 31) & ~31u;
        put32(&body, va); put32(&body, vb[i][1]); put32(&body, vb[i][2]); put32(&body, vb[i][3]);
        put32(&body, ta); put32(&body, vb[i][5]); put32(&body, vb[i][6]); put32(&body, vb[i][7]);
        put(&body, verts[i].d, verts[i].n);
        pad_to(&body, ta - np * 128);
        put(&body, idx[i].d, idx[i].n);
        rel = ta + idx[i].n;
    }
    put(out, "MDLB", 4); put32(out, np); put32(out, nm + 1); put32(out, unk);
    for (i = 0; i < np; i++) {
        uint8_t h[128];
        memcpy(h, m + 16 + 128 * i, 128);
        wr32(h, vtx_off[i]); wr32(h + 4, mat_off); wr32(h + 108, nm + 1); wr32(h + 112, tg_off[i]); wr32(h + 116, ng[i]);
        put(out, h, 128);
    }
    put(out, body.d, body.n);
    pad_to(out, (out->n + 15) & ~15u);
    ok = !out->bad && !body.bad;
    for (i = 0; i < np; i++) ok = ok && !verts[i].bad && !idx[i].bad;
done:
    for (i = 0; i < MAXP; i++) { free(verts[i].d); free(idx[i].d); }
    free(body.d);
    return ok;
}

int rando_soul_misc(const uint8_t *misc, uint32_t size, uint8_t **out, uint32_t *out_size)
{
    static const int body[2] = { 3, 4 }, texlist[2] = { 2, 4 }, tape[2] = { 3, 17 }, tapelist[2] = { 2, 17 };
    const uint8_t *m, *t, *tm, *tl;
    uint32_t msz = 0, tsz = 0, tmsz = 0, tlsz = 0, slot = 0;
    Buf mdl = { 0, 0, 0, 0 }, tex = { 0, 0, 0, 0 }, tmdl = { 0, 0, 0, 0 }, tlist = { 0, 0, 0, 0 }, file = { 0, 0, 0, 0 };
    Edit e[4];
    int n = 0, at[3] = { 0, 0, 0 }, ok;
    *out = NULL; *out_size = 0;
    /* the game's Misc.dat as expected: model 4 an MDLB of five parts, its first texture the HUD sheet */
    m = item(misc, size, body, 2, &msz);
    t = item(misc, size, texlist, 2, &tsz);
    if (!m || msz < 16 || memcmp(m, "MDLB", 4) || rd32(m + 4) != 5) { fprintf(stderr, "[RANDO] Misc.dat: model 4 is not the soul expected\n"); return 0; }
    if (!t || tsz < 8 || rd32(t) < 1 || rd32(t + 4) != 0x3300DB46u) { fprintf(stderr, "[RANDO] Misc.dat: model 4's texture is not the one expected\n"); return 0; }
    if (!build_model(&mdl)) { free(mdl.d); return 0; }
    e[n].path[0] = 3; e[n].path[1] = 4; e[n].depth = 2; e[n].with = &mdl; e[n].append = 0; n++;
    /* the Mystery Tape, when it is the one expected: two parts, the question mark first in part 0 (52 triangles of the
     * first texture and material), one texture */
    tm = item(misc, size, tape, 2, &tmsz);
    tl = item(misc, size, tapelist, 2, &tlsz);
    if (tm && tl && tmsz >= 16 + 256 && !memcmp(tm, "MDLB", 4) && rd32(tm + 4) == 2 && tlsz >= 8 && rd32(tl) == 1
        && rd32(tl + 4) == 0x320874DCu && rd32(tm + 16 + 116) >= 1 && rd32(tm + 16 + 112) + 16 + 32 <= tmsz
        && rd32(tm + rd32(tm + 16 + 112) + 16) == 52 && rd32(tm + rd32(tm + 16 + 112) + 16 + 12) == 0
        && tape_textures(tl, tlsz, &tlist, &slot) && tape_model(tm, tmsz, slot, &tmdl) && logo_texture(&tex)) {
        e[n].path[0] = 3; e[n].path[1] = 17; e[n].depth = 2; e[n].with = &tmdl; e[n].append = 0; n++;
        e[n].path[0] = 2; e[n].path[1] = 17; e[n].depth = 2; e[n].with = &tlist; e[n].append = 0; n++;
        e[n].path[0] = 1; e[n].depth = 1; e[n].with = &tex; e[n].append = 1; n++;
    } else fprintf(stderr, "[RANDO] Misc.dat: the Mystery Tape is not the one expected: it keeps its question mark\n");
    ok = rebuild(&file, misc, size, at, 0, e, n);
    free(mdl.d); free(tex.d); free(tmdl.d); free(tlist.d);
    if (!ok) { free(file.d); return 0; }
    *out = file.d;
    *out_size = file.n;
    return 1;
}
