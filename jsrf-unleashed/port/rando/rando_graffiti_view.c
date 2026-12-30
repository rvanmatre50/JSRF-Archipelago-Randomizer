/*
 * rando_graffiti_view.c -- Archipelago fork: the Custom Graffiti window's layout (rando_graffiti_view.h).
 *
 *   +--------------------------------------------------------------------+
 *   | Custom Graffiti                                                    |  header
 *   | Your own pictures for the game's graffiti. Only your game ...      |
 *   | [SS 128x128] [S 128x128] [M 384x256] [L 512x256] [XL 1024x256]     |  sizes
 *   +--------------------------------------------------------------------+
 *   | [pic] [pic] [pic] [pic] [pic] [pic] [pic]                          |  the size's 28 designs (scrolls)
 *   |  01    02 Yours  03 ...                                            |
 *   +--------------------------------------------------------------------+
 *   | [ big picture ]  M 05, 384 x 256: your picture                     |  the design picked
 *   |                  [Choose picture...] [Use the game's own]          |
 *   |                  New pictures: [Fit] [Fill]        [Open folder]   |
 *   |                  Shows the next time the game loads graffiti ...   |
 *   +--------------------------------------------------------------------+
 */
#include <stdio.h>
#include <string.h>
#include "rando/rando_graffiti_view.h"

#define C_BG       0x15151Bu
#define C_PANEL    0x1C1C24u
#define C_BAR      0x202029u
#define C_SEL      0x2C2C3Au
#define C_LINE     0x30303Cu
#define C_TEXT     0xEEEEF3u
#define C_DIM      0x9A9AAAu
#define C_FAINT    0x66667Au
#define C_ACCENT   0xFFD23Fu   /* JSRF yellow */
#define C_ON_ACC   0x15151Bu
#define C_GREEN    0x46D37Eu
#define C_RED      0xFF5F6Du
#define C_CHIP     0x262631u
#define C_BUTTON   0x2E2E3Bu

static const char *const k_size_name[5] = { "SS", "S", "M", "L", "XL" };
static const int k_w[5] = { 128, 128, 384, 512, 1024 }, k_h[5] = { 128, 128, 256, 256, 256 };
static const int k_cols[5] = { 7, 7, 5, 4, 3 };                    /* designs a row, by how wide they are */

typedef struct {
    GvItem *out;
    int n, max;
    const GvView *v;
    float sc;
} Ctx;

static int S(const Ctx *c, int px) { return (int)(px * c->sc + 0.5f); }

static GvItem *add(Ctx *c, int op, int x, int y, int w, int h, uint32_t color)
{
    GvItem *it;
    if (c->n >= c->max || w <= 0 || h <= 0) return NULL;
    it = &c->out[c->n++];
    memset(it, 0, sizeof *it);
    it->op = (uint8_t)op; it->x = (int16_t)x; it->y = (int16_t)y; it->w = (int16_t)w; it->h = (int16_t)h;
    it->color = color;
    return it;
}
static void text(Ctx *c, int x, int y, int w, int h, int font, int align, uint32_t color, const char *s)
{
    GvItem *it = add(c, GV_TEXT, x, y, w, h, color);
    if (!it) return;
    it->font = (uint8_t)font; it->align = (uint8_t)align;
    snprintf(it->text, sizeof it->text, "%s", s);
}
static void hit(Ctx *c, int x, int y, int w, int h, int id)
{
    GvItem *it = add(c, GV_HIT, x, y, w, h, 0);
    if (it) it->id = id;
}
static int width(const Ctx *c, int font, const char *s)
{
    return c->v->measure ? c->v->measure(c->v->measure_ctx, font, s) : (int)strlen(s) * S(c, 7);
}
/* a pill button; returns its width */
static int pill(Ctx *c, int x, int y, int h, const char *label, int on, int enabled, int id)
{
    int w = width(c, GV_BOLD, label) + S(c, 24);
    GvItem *it = add(c, GV_ROUND, x, y, w, h, on ? C_ACCENT : C_BUTTON);
    if (it) it->radius = (int16_t)(h / 2);
    text(c, x, y, w, h, GV_BOLD, GV_CENTER, on ? C_ON_ACC : enabled ? C_TEXT : C_FAINT, label);
    if (enabled) hit(c, x, y, w, h, id);
    return w;
}
static void picture(Ctx *c, int x, int y, int w, int h, int design)
{
    GvItem *it = add(c, GV_PICTURE, x, y, w, h, C_PANEL);
    if (it) it->id = GV_ID_DESIGN0 + design;
}
/* the largest box of the design's shape inside w x h, centred */
static void fit_box(int size, int *x, int *y, int *w, int *h)
{
    int bw = *w, bh = *w * k_h[size] / k_w[size];
    if (bh > *h) { bh = *h; bw = *h * k_w[size] / k_h[size]; }
    *x += (*w - bw) / 2; *y += (*h - bh) / 2; *w = bw; *h = bh;
}

/* up to `max_lines` lines of `s` in `font`, broken at spaces to fit w; returns how many */
static int wrapped(Ctx *c, int x, int y, int w, int line_h, int font, uint32_t color, const char *s, int max_lines)
{
    char line[160];
    int n = 0;
    while (*s && n < max_lines) {
        int len = 0, fit = 0, k;
        while (s[len] && len < 159) {
            len++;
            if (s[len] == ' ' || !s[len]) {
                snprintf(line, sizeof line, "%.*s", len, s);
                if (width(c, font, line) > w && fit) break;
                fit = len;
            }
        }
        if (!fit) fit = len;
        if (n == max_lines - 1) fit = (int)strlen(s) < 159 ? (int)strlen(s) : 159;   /* the last line takes the rest */
        snprintf(line, sizeof line, "%.*s", fit, s);
        text(c, x, y + n * line_h, w, line_h, font, GV_LEFT, color, line);
        n++;
        for (k = fit; s[k] == ' '; k++) { }
        s += k;
    }
    return n;
}

int gv_layout(GvView *v, int W, int H, GvItem *out, int max)
{
    Ctx c = { out, 0, max, v, v->scale > 0.5f ? v->scale : 1.0f };
    int pad = S(&c, 16), y, x, i, size = v->size < 0 || v->size > 4 ? 0 : v->size, design;
    int head_h = S(&c, 104), foot_h = S(&c, 168), grid_y, grid_h, cols, gap = S(&c, 10), cell_w, pic_h, cell_h, rows,
        content_h, label_h = S(&c, 22);
    /* a wide, short touch screen (a phone on its side): the grid on the left under the sizes, the picked design on the
       right, and no title (the panel's bar has it) */
    int side = v->touch && W * 10 >= H * 17, grid_w = W, panel_w = 0;
    char line[160];
    v->size = size;
    design = v->design < 0 || v->design >= 28 ? 0 : v->design;
    v->design = design;
    add(&c, GV_FILL, 0, 0, W, H, C_BG);
    if (side) {
        panel_w = W * 36 / 100;
        if (panel_w < S(&c, 300)) panel_w = S(&c, 300);
        grid_w = W - panel_w;
        head_h = S(&c, 54);
        foot_h = 0;
    }

    /* the grid of the size's designs */
    grid_y = head_h;
    grid_h = H - head_h - foot_h;
    if (grid_h < S(&c, 40)) grid_h = S(&c, 40);
    cols = k_cols[size];
    if (side) {                                     /* fewer, bigger designs a row in the narrower grid */
        cols = (k_cols[size] * grid_w + S(&c, 434)) / S(&c, 868);
        if (cols < 2) cols = 2;
    }
    cell_w = (grid_w - 2 * pad - gap * (cols - 1)) / cols;
    if (cell_w < S(&c, 40)) cell_w = S(&c, 40);
    pic_h = cell_w * k_h[size] / k_w[size];
    cell_h = pic_h + label_h;
    rows = (28 + cols - 1) / cols;
    content_h = pad + rows * cell_h + (rows - 1) * gap + pad;
    if (v->scroll > content_h - grid_h) v->scroll = content_h - grid_h;
    if (v->scroll < 0) v->scroll = 0;
    /* the grid's own hit (for the mouse wheel) goes first: gv_hit lets the last item win, so the designs' hits below
       answer clicks and this one only answers between them */
    hit(&c, 0, grid_y, grid_w, grid_h, GV_ID_GRID);
    for (i = 0; i < 28; i++) {
        int cx = pad + (i % cols) * (cell_w + gap), cy = grid_y + pad + (i / cols) * (cell_h + gap) - v->scroll;
        int sel = i == design, mine = (v->custom[size] >> i & 1u) != 0, top, bottom;
        if (cy + cell_h <= grid_y || cy >= grid_y + grid_h) continue;
        if (sel) {
            GvItem *r = add(&c, GV_ROUND, cx - S(&c, 4), cy - S(&c, 4), cell_w + S(&c, 8), cell_h + S(&c, 6), C_ACCENT);
            if (r) r->radius = (int16_t)S(&c, 6);
        }
        picture(&c, cx, cy, cell_w, pic_h, i);
        snprintf(line, sizeof line, "%02d", i + 1);
        text(&c, cx + S(&c, 2), cy + pic_h, cell_w / 2, label_h, sel ? GV_BOLD : GV_SMALL, GV_LEFT, sel ? C_ON_ACC : C_DIM, line);
        if (mine) text(&c, cx + cell_w / 2, cy + pic_h, cell_w / 2 - S(&c, 2), label_h, GV_BOLD, GV_RIGHT,
                       sel ? C_ON_ACC : C_GREEN, "Yours");
        /* only the part of the cell in the grid: a cell scrolled half under the header or the panel is hidden there */
        top = cy > grid_y ? cy : grid_y;
        bottom = cy + cell_h < grid_y + grid_h ? cy + cell_h : grid_y + grid_h;
        hit(&c, cx, top, cell_w, bottom - top, GV_ID_DESIGN0 + i);
    }
    /* the header and the panel, over the grid (it scrolls under them) */
    if (side) {
        add(&c, GV_FILL, 0, 0, grid_w, head_h - 1, C_BAR);
        x = pad;
        for (i = 0; i < 5; i++) {                   /* the sizes, by name (the panel gives the picked one's pixels) */
            x += pill(&c, x, S(&c, 12), S(&c, 30), k_size_name[i], i == size, 1, GV_ID_SIZE0 + i) + S(&c, 8);
            if (v->custom[i]) {
                GvItem *dot = add(&c, GV_ROUND, x - S(&c, 15), S(&c, 13), S(&c, 7), S(&c, 7), i == size ? C_ON_ACC : C_GREEN);
                if (dot) dot->radius = (int16_t)S(&c, 4);
            }
        }
        add(&c, GV_FILL, 0, head_h - 1, grid_w, 1, C_LINE);
        add(&c, GV_FILL, grid_w, 0, panel_w, H, C_PANEL);
        add(&c, GV_FILL, grid_w, 0, 1, H, C_LINE);
        {
            int px0 = grid_w + pad, pw = panel_w - 2 * pad, bx = px0, by = pad, bw = pw, bh = H * 32 / 100, ty, w1, w2;
            int mine = (v->custom[size] >> design & 1u) != 0;
            ty = by + bh + S(&c, 8);
            fit_box(size, &bx, &by, &bw, &bh);
            picture(&c, bx, by, bw, bh, design);
            hit(&c, bx, by, bw, bh, GV_ID_PREVIEW);
            snprintf(line, sizeof line, "%s %02d  (%d x %d)", k_size_name[size], design + 1, k_w[size], k_h[size]);
            text(&c, px0, ty, pw, S(&c, 22), GV_TITLE, GV_LEFT, C_TEXT, line);
            text(&c, px0, ty + S(&c, 22), pw, S(&c, 18), GV_BODY, GV_LEFT, mine ? C_GREEN : C_DIM,
                 mine ? "Your picture" : "The game's own design");
            ty += S(&c, 46);
            w1 = width(&c, GV_BOLD, "Choose picture...") + S(&c, 24);
            w2 = width(&c, GV_BOLD, "Use the game's own") + S(&c, 24);
            pill(&c, px0, ty, S(&c, 32), "Choose picture...", 0, 1, GV_ID_CHOOSE);
            if (w1 + S(&c, 8) + w2 <= pw) pill(&c, px0 + w1 + S(&c, 8), ty, S(&c, 32), "Use the game's own", 0, mine, GV_ID_ORIGINAL);
            else { ty += S(&c, 38); pill(&c, px0, ty, S(&c, 32), "Use the game's own", 0, mine, GV_ID_ORIGINAL); }
            ty += S(&c, 40);
            text(&c, px0, ty, width(&c, GV_SMALL, "New pictures:") + S(&c, 8), S(&c, 28), GV_SMALL, GV_LEFT, C_DIM, "New pictures:");
            x = px0 + width(&c, GV_SMALL, "New pictures:") + S(&c, 10);
            x += pill(&c, x, ty, S(&c, 28), "Fit", !v->fill, 1, GV_ID_FIT) + S(&c, 6);
            pill(&c, x, ty, S(&c, 28), "Fill", v->fill, 1, GV_ID_FILL);
            ty += S(&c, 34);
            if (v->message[0])
                wrapped(&c, px0, ty, pw, S(&c, 16), GV_SMALL, v->message_bad ? C_RED : C_GREEN, v->message, 3);
            else
                wrapped(&c, px0, ty, pw, S(&c, 16), GV_SMALL, C_FAINT, "The game takes a picture in when you choose its "
                        "design in the Garage's graffiti menu. Tap the big picture to choose one too.", 3);
        }
        return c.n;
    }
    add(&c, GV_FILL, 0, 0, W, head_h - 1, C_BAR);
    text(&c, pad, S(&c, 10), W - 2 * pad, S(&c, 24), GV_TITLE, GV_LEFT, C_TEXT, "Custom Graffiti");
    text(&c, pad, S(&c, 34), W - 2 * pad, S(&c, 18), GV_SMALL, GV_LEFT, C_DIM,
         "Your own pictures for the game's graffiti designs. Only your game shows them.");
    x = pad;
    for (i = 0; i < 5; i++) {
        snprintf(line, sizeof line, "%s   %d x %d", k_size_name[i], k_w[i], k_h[i]);
        x += pill(&c, x, S(&c, 62), S(&c, 30), line, i == size, 1, GV_ID_SIZE0 + i) + S(&c, 8);
        if (v->custom[i]) {
            GvItem *dot = add(&c, GV_ROUND, x - S(&c, 15), S(&c, 63), S(&c, 7), S(&c, 7), i == size ? C_ON_ACC : C_GREEN);
            if (dot) dot->radius = (int16_t)S(&c, 4);
        }
    }
    add(&c, GV_FILL, 0, head_h - 1, W, 1, C_LINE);

    /* the panel: the picked design, big, and what to do with it */
    y = H - foot_h;
    add(&c, GV_FILL, 0, y, W, foot_h, C_PANEL);
    add(&c, GV_FILL, 0, y, W, 1, C_LINE);
    {
        int bx = pad, by = y + pad, bw = (W - 2 * pad) * 2 / 5, bh = foot_h - 2 * pad, tx, tw, ty = y + pad;
        int mine = (v->custom[size] >> design & 1u) != 0;
        fit_box(size, &bx, &by, &bw, &bh);
        bx = pad;
        picture(&c, bx, by, bw, bh, design);
        hit(&c, bx, by, bw, bh, GV_ID_PREVIEW);
        tx = bx + bw + S(&c, 18);
        tw = W - tx - pad;
        snprintf(line, sizeof line, "%s %02d  (%d x %d)", k_size_name[size], design + 1, k_w[size], k_h[size]);
        text(&c, tx, ty, tw, S(&c, 22), GV_TITLE, GV_LEFT, C_TEXT, line);
        text(&c, tx, ty + S(&c, 22), tw, S(&c, 18), GV_BODY, GV_LEFT, mine ? C_GREEN : C_DIM,
             mine ? "Your picture" : "The game's own design");
        x = tx;
        ty += S(&c, 48);
        x += pill(&c, x, ty, S(&c, 30), "Choose picture...", 0, 1, GV_ID_CHOOSE) + S(&c, 8);
        pill(&c, x, ty, S(&c, 30), "Use the game's own", 0, mine, GV_ID_ORIGINAL);
        ty += S(&c, 38);
        text(&c, tx, ty, width(&c, GV_SMALL, "New pictures:") + S(&c, 8), S(&c, 26), GV_SMALL, GV_LEFT, C_DIM, "New pictures:");
        x = tx + width(&c, GV_SMALL, "New pictures:") + S(&c, 10);
        x += pill(&c, x, ty + S(&c, 1), S(&c, 24), "Fit", !v->fill, 1, GV_ID_FIT) + S(&c, 6);
        x += pill(&c, x, ty + S(&c, 1), S(&c, 24), "Fill", v->fill, 1, GV_ID_FILL) + S(&c, 12);
        if (!v->touch) pill(&c, x, ty + S(&c, 1), S(&c, 24), "Open folder", 0, 1, GV_ID_FOLDER);
        ty += S(&c, 30);
        if (v->message[0])
            text(&c, tx, ty, tw, S(&c, 18), GV_SMALL, GV_LEFT, v->message_bad ? C_RED : C_GREEN, v->message);
        else
            text(&c, tx, ty, tw, S(&c, 18), GV_SMALL, GV_LEFT, C_FAINT,
                 "The game takes it in when you choose this design in the Garage's graffiti menu.");
        text(&c, tx, ty + S(&c, 16), tw, S(&c, 18), GV_SMALL, GV_LEFT, C_FAINT,
             v->touch ? "Tap the big picture to choose one too." : "You can also drop a picture onto a design.");
    }
    return c.n;
}

int gv_hit(const GvItem *items, int n, int x, int y)
{
    int i;
    for (i = n - 1; i >= 0; i--) {
        const GvItem *it = &items[i];
        if (it->op != GV_HIT || !it->id) continue;
        if (x >= it->x && x < it->x + it->w && y >= it->y && y < it->y + it->h) return it->id;
    }
    return 0;
}

int gv_wheel(GvView *v, const GvItem *items, int n, int x, int y, int notches)
{
    int before = v->scroll;
    int i, in_grid = 0;
    for (i = 0; i < n; i++)
        if (items[i].op == GV_HIT && items[i].id == GV_ID_GRID && x >= items[i].x && x < items[i].x + items[i].w
            && y >= items[i].y && y < items[i].y + items[i].h) in_grid = 1;
    if (!in_grid) return 0;
    v->scroll -= notches * (int)(60 * (v->scale > 0.5f ? v->scale : 1.0f));
    if (v->scroll < 0) v->scroll = 0;                          /* the top end; gv_layout keeps the bottom end */
    return v->scroll != before;
}
