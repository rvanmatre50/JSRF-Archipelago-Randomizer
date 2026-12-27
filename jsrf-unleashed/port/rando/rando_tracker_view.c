/*
 * rando_tracker_view.c -- Archipelago fork: the tracker window's layout (rando_tracker_view.h).
 *
 *   +--------------------------------------------------------------+
 *   | JSRF Tracker                                 JSRF, connected |  header: the goal's progress as chips
 *   | [Gouji's Tower Unlock] [Graffiti Souls 12 / 150] [Tags ...]  |
 *   +----------------+---------------------------------------------+
 *   | All areas      | [All] [Can get now]  [Hide done]  [On top]  |  toolbar
 *   | Dogenzaka Hill | GRAFFITI SOULS                2 to get      |
 *   |  3 to get ...  |  o Rooftop after the first two tags         |  the selected area's checks, by kind,
 *   | Shibuya Term.. |  o Ledge past the statue   needs the ... |  |  coloured by what your items allow
 *   +----------------+---------------------------------------------+
 *   | o can get now  o not yet  o found, waits  o done   12 to get |  legend
 *   +--------------------------------------------------------------+
 */
#include <stdio.h>
#include <string.h>
#include "rando/rando_tracker_view.h"

/* colours */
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
#define C_AMBER    0xFFB347u
#define C_DONE     0x5A5A6Au
#define C_CHIP     0x262631u
#define C_CHIP_OK  0x1E3A2Au

static const char *const k_kind_names[] = { "Graffiti Souls", "Street Challenges", "Mystery Tape", "Rival battle",
                                            "Jet ranks", "Characters", "Tag spots" };
static const char *const k_kind_short[] = { "Soul: ", "Challenge: ", "", "", "Jet rank: ", "", "" };
#define KINDS 7

typedef struct {
    RtItem *out;
    int n, max;
    const RtView *v;
    float sc;
} Ctx;

static int S(const Ctx *c, int px) { return (int)(px * c->sc + 0.5f); }

static RtItem *add(Ctx *c, int op, int x, int y, int w, int h, uint32_t color)
{
    RtItem *it;
    if (c->n >= c->max || w <= 0 || h <= 0) return NULL;
    it = &c->out[c->n++];
    memset(it, 0, sizeof *it);
    it->op = (uint8_t)op; it->x = (int16_t)x; it->y = (int16_t)y; it->w = (int16_t)w; it->h = (int16_t)h;
    it->color = color;
    return it;
}
static void fill(Ctx *c, int x, int y, int w, int h, uint32_t color) { add(c, RT_FILL, x, y, w, h, color); }
static void round_(Ctx *c, int x, int y, int w, int h, int r, uint32_t color)
{
    RtItem *it = add(c, RT_ROUND, x, y, w, h, color);
    if (it) it->radius = (int16_t)r;
}
static void dot(Ctx *c, int cx, int cy, int d, uint32_t color) { add(c, RT_DOT, cx - d / 2, cy - d / 2, d, d, color); }
static void text(Ctx *c, int x, int y, int w, int h, int font, int align, uint32_t color, const char *s)
{
    RtItem *it = add(c, RT_TEXT, x, y, w, h, color);
    if (!it) return;
    it->font = (uint8_t)font; it->align = (uint8_t)align;
    snprintf(it->text, sizeof it->text, "%s", s);
}
static void hit(Ctx *c, int x, int y, int w, int h, int id)
{
    RtItem *it = add(c, RT_HIT, x, y, w, h, 0);
    if (it) it->id = id;
}
static int measure(const Ctx *c, int font, const char *s)
{
    if (c->v->measure) return c->v->measure(c->v->measure_ctx, font, s);
    return S(c, (int)strlen(s) * (font == RT_SMALL ? 6 : font == RT_TITLE ? 9 : 7) + 1);
}

/* ---- counts ------------------------------------------------------------------------------------------------------- */
typedef struct { int total, get, not_yet, held, done; } Counts;
static void count_add(Counts *k, int state)
{
    if (state == RANDO_TR_NONE) return;
    k->total++;
    if (state == RANDO_TR_GET) k->get++;
    else if (state == RANDO_TR_NOT_YET) k->not_yet++;
    else if (state == RANDO_TR_HELD) k->held++;
    else k->done++;
}
static int left_of(const Counts *k) { return k->get + k->not_yet + k->held; }
static void counts_text(char *out, size_t n, const Counts *k)
{
    int left = left_of(k);
    if (!k->total) snprintf(out, n, "No checks in this seed");
    else if (!left) snprintf(out, n, "All done (%d)", k->total);
    else if (k->get) snprintf(out, n, "%d to get, %d left", k->get, left);
    else snprintf(out, n, "Nothing to get yet, %d left", left);
}
static uint32_t state_color(int state)
{
    return state == RANDO_TR_GET ? C_GREEN : state == RANDO_TR_NOT_YET ? C_RED : state == RANDO_TR_HELD ? C_AMBER : C_DONE;
}
static void why_text(char *out, size_t n, int state, int why)
{
    int kind = why >> 4, a = why & 15;
    const char *area = a < RANDO_AREA_COUNT ? k_rando_area_names[a] : "?";
    out[0] = 0;
    if (state == RANDO_TR_HELD) snprintf(out, n, "found, waits for the %s Unlock", area);
    else if (state != RANDO_TR_NOT_YET) return;
    else if (kind == RANDO_WHY_UNLOCK) snprintf(out, n, "needs the %s Unlock", area);
    else if (kind == RANDO_WHY_PATH) snprintf(out, n, "no way into %s yet", area);
    else if (kind == RANDO_WHY_TAPE) snprintf(out, n, "needs the %s Mystery Tape", area);
}

/* ---- the parts ---------------------------------------------------------------------------------------------------- */
static void chip(Ctx *c, int *x, int *y, int x0, int right, int ok, const char *s)
{
    int w = measure(c, RT_SMALL, s) + S(c, 20), h = S(c, 24);
    if (*x > x0 && *x + w > right) { *x = x0; *y += h + S(c, 6); }
    round_(c, *x, *y, w, h, S(c, 12), ok ? C_CHIP_OK : C_CHIP);
    text(c, *x, *y, w, h, RT_SMALL, RT_CENTER, ok ? C_GREEN : C_TEXT, s);
    *x += w + S(c, 6);
}

static int header(Ctx *c, const RandoTrack *t, int w)
{
    char s[96], status[96];
    int x0 = S(c, 14), x = x0, y = S(c, 44), right = w - S(c, 14);
    if (c->v->waiting == RT_WAIT_NONE_YET) snprintf(status, sizeof status, "Waiting for the game");
    else if (c->v->waiting == RT_WAIT_STALE && t->connected)
        snprintf(status, sizeof status, "%s: waiting for the game", t->slot);
    else if (!t->connected) snprintf(status, sizeof status, "Not connected");
    else if (!t->ready) snprintf(status, sizeof status, "%s: waiting for the server", t->slot);
    else snprintf(status, sizeof status, "%s, connected", t->slot);
    text(c, x0, S(c, 10), w / 2, S(c, 26), RT_TITLE, RT_LEFT, C_ACCENT, "JSRF Tracker");
    text(c, w / 2, S(c, 10), right - w / 2, S(c, 26), RT_SMALL, RT_RIGHT, t->ready ? C_DIM : C_FAINT, status);
    if (!t->ready) return S(c, 44);
    if (t->goal_jets) {
        snprintf(s, sizeof s, "Jet ranks %d / %d", t->jets < 0 ? 0 : t->jets, t->jets_needed);
        chip(c, &x, &y, x0, right, t->jets >= t->jets_needed, s);
    } else {
        chip(c, &x, &y, x0, right, t->tower_unlock, t->tower_unlock ? "Tower Unlock: yes" : "Tower Unlock: no");
        if (t->souls_needed) {
            snprintf(s, sizeof s, "Graffiti Souls %d / %d", t->souls, t->souls_needed);
            chip(c, &x, &y, x0, right, t->souls >= t->souls_needed, s);
        }
        if (t->tags_needed) {
            if (t->tags < 0) snprintf(s, sizeof s, "Tag spots - / %d", t->tags_needed);
            else snprintf(s, sizeof s, "Tag spots %d / %d", t->tags, t->tags_needed);
            chip(c, &x, &y, x0, right, t->tags >= t->tags_needed, s);
        }
        if (t->challenges_needed) {
            if (t->challenges < 0) snprintf(s, sizeof s, "Street Challenges - / %d", t->challenges_needed);
            else snprintf(s, sizeof s, "Street Challenges %d / %d", t->challenges, t->challenges_needed);
            chip(c, &x, &y, x0, right, t->challenges >= t->challenges_needed, s);
        }
    }
    chip(c, &x, &y, x0, right, t->goal_done || (!t->goal_jets && t->tower_open),
         t->goal_done ? "Goal complete!" : t->goal_jets ? "Goal: Jet ranks" :
         t->tower_open ? "Gouji's Tower: open" : "Gouji's Tower: not yet");
    return y + S(c, 24) + S(c, 12);
}

static void pill(Ctx *c, int x, int y, int w, int h, int on, int id, const char *s)
{
    round_(c, x, y, w, h, h / 2, on ? C_ACCENT : C_CHIP);
    text(c, x, y, w, h, RT_SMALL, RT_CENTER, on ? C_ON_ACC : C_DIM, s);
    hit(c, x, y, w, h, id);
}

/* the rows on the right: group headers, then checks */
typedef struct { int is_header; int index; Counts k; char title[96]; } Row;

static int build_rows(const RandoTrack *t, const RtView *v, Row *rows, int max)
{
    int n = 0, g, groups = v->area < 0 ? RANDO_AREA_COUNT : KINDS;
    for (g = 0; g < groups; g++) {
        int i, head = n, any = 0;
        Counts k;
        memset(&k, 0, sizeof k);
        if (n >= max) break;
        rows[n].is_header = 1;
        n++;
        int kind;
        for (kind = 0; kind < KINDS; kind++) {      /* all areas: each area's checks, kind by kind */
            if (v->area >= 0 && kind != g) continue;
            for (i = 0; i < (int)RANDO_TRACK_LOCATIONS; i++) {
                const RandoLogic *l = &k_rando_logic[i];
                int st = t->state[i];
                if (st == RANDO_TR_NONE || l->kind != kind || l->region != (v->area < 0 ? g : v->area)) continue;
                count_add(&k, st);
                if (v->only_get && st != RANDO_TR_GET) continue;
                if (v->hide_done && st == RANDO_TR_DONE) continue;
                if (n < max) { rows[n].is_header = 0; rows[n].index = i; n++; any = 1; }
            }
        }
        if (!any) { n = head; continue; }   /* nothing to list under this header */
        rows[head].k = k;
        snprintf(rows[head].title, sizeof rows[head].title, "%s", v->area < 0 ? k_rando_area_names[g] : k_kind_names[g]);
    }
    return n;
}

/* ---- the whole window ---------------------------------------------------------------------------------------------- */
int rt_layout(const RandoTrack *t, RtView *v, int w, int h, RtItem *out, int max)
{
    static Row rows[RANDO_TRACK_LOCATIONS + RANDO_AREA_COUNT + 8];
    Ctx c;
    Counts area_k[RANDO_AREA_COUNT], all;
    char s[160], why[96];
    int top, lw, foot, i, a, y, nrows, content, list_top, list_bottom, row_h, head_h;
    c.out = out; c.n = 0; c.max = max; c.v = v; c.sc = v->scale > 0.5f ? v->scale : 1.0f;

    fill(&c, 0, 0, w, h, C_BG);
    top = header(&c, t, w);
    if (!t->ready) {
        const char *msg = t->connected ? "Waiting for the server..." : "Not connected to Archipelago";
        const char *sub = t->connected ? "The checks show here once the slot's details are in."
                                       : "Connect with Archipelago > Connect... in the game window.";
        if (v->waiting == RT_WAIT_NONE_YET || (v->waiting == RT_WAIT_STALE && t->connected)) {
            msg = "Waiting for the game...";
            sub = "The tracker fills in while the game runs: not while it is paused, loading or on the title screen.";
        }
        fill(&c, 0, top, w, 1, C_LINE);
        text(&c, 0, top + (h - top) / 2 - S(&c, 24), w, S(&c, 24), RT_BOLD, RT_CENTER, C_TEXT, msg);
        text(&c, 0, top + (h - top) / 2, w, S(&c, 20), RT_SMALL, RT_CENTER, C_DIM, sub);
        return c.n;
    }

    memset(area_k, 0, sizeof area_k);
    memset(&all, 0, sizeof all);
    for (i = 0; i < (int)RANDO_TRACK_LOCATIONS; i++) {
        count_add(&area_k[k_rando_logic[i].region], t->state[i]);
        count_add(&all, t->state[i]);
    }
    if (v->area >= RANDO_AREA_COUNT) v->area = -1;

    lw = w * 32 / 100;
    if (lw < S(&c, 200)) lw = S(&c, 200);
    if (lw > S(&c, 290)) lw = S(&c, 290);
    foot = S(&c, 30);

    /* ---- left: the areas (drawn first: the header and footer cover what scrolls past them) ---- */
    {
        int row = S(&c, 48), pane_h = h - top - foot, total = row * (RANDO_AREA_COUNT + 1);
        int maxs = total > pane_h ? total - pane_h : 0;
        if (v->scroll_left > maxs) v->scroll_left = maxs;
        if (v->scroll_left < 0) v->scroll_left = 0;
        fill(&c, 0, top, lw, pane_h, C_PANEL);
        for (a = -1; a < RANDO_AREA_COUNT; a++) {
            const Counts *k = a < 0 ? &all : &area_k[a];
            int ry = top + (a + 1) * row - v->scroll_left, sel = v->area == a;
            uint32_t bar = 0, sub_c = C_DIM;
            if (ry + row <= top || ry >= h - foot) continue;
            if (sel) fill(&c, 0, ry, lw, row, C_SEL);
            if (k->get) bar = C_GREEN;
            else if (left_of(k)) bar = C_RED;
            else if (k->total) bar = C_DONE;
            if (bar) round_(&c, S(&c, 6), ry + S(&c, 9), S(&c, 4), row - S(&c, 18), S(&c, 2), bar);
            text(&c, S(&c, 18), ry + S(&c, 6), lw - S(&c, 26), S(&c, 20), sel ? RT_BOLD : RT_BODY, RT_LEFT,
                 C_TEXT, a < 0 ? "All areas" : k_rando_area_names[a]);
            if (a >= 0 && k->total && !(t->reachable >> a & 1u)) {
                snprintf(s, sizeof s, (t->unlocked >> a & 1u) ? "No way in yet, %d left" : "Locked, %d left", left_of(k));
                sub_c = C_RED;
            } else {
                counts_text(s, sizeof s, k);
                sub_c = k->get ? C_GREEN : left_of(k) ? C_DIM : C_FAINT;
            }
            if (a >= 0 && t->tape_items && k->total) {
                size_t l = strlen(s);
                snprintf(s + l, sizeof s - l, "%s", (t->tapes >> a & 1u) ? ", has tape" : ", no tape");
            }
            text(&c, S(&c, 18), ry + S(&c, 25), lw - S(&c, 26), S(&c, 18), RT_SMALL, RT_LEFT, sub_c, s);
        }
    }

    /* ---- right: the checks ---- */
    head_h = S(&c, 30); row_h = S(&c, 26);
    list_top = top + S(&c, 46);
    list_bottom = h - foot;
    nrows = build_rows(t, v, rows, (int)(sizeof rows / sizeof rows[0]));
    content = 0;
    for (i = 0; i < nrows; i++) content += rows[i].is_header ? head_h : row_h;
    content += S(&c, 8);
    {
        int pane_h = list_bottom - list_top, maxs = content > pane_h ? content - pane_h : 0;
        if (v->scroll_right > maxs) v->scroll_right = maxs;
        if (v->scroll_right < 0) v->scroll_right = 0;
    }
    fill(&c, lw, top, w - lw, h - top, C_BG);
    y = list_top - v->scroll_right;
    for (i = 0; i < nrows; i++) {
        int rh = rows[i].is_header ? head_h : row_h, x0 = lw + S(&c, 16), right = w - S(&c, 16);
        if (y + rh > list_top - rh && y < list_bottom) {
            if (rows[i].is_header) {
                char cnt[64];
                const Counts *k = &rows[i].k;
                counts_text(cnt, sizeof cnt, k);
                text(&c, x0, y + S(&c, 8), (right - x0) * 6 / 10, S(&c, 18), RT_BOLD, RT_LEFT, C_ACCENT, rows[i].title);
                text(&c, x0 + (right - x0) * 6 / 10, y + S(&c, 8), (right - x0) * 4 / 10, S(&c, 18), RT_SMALL, RT_RIGHT,
                     k->get ? C_GREEN : C_FAINT, cnt);
                fill(&c, x0, y + rh - S(&c, 3), right - x0, 1, C_LINE);
            } else {
                int ix = rows[i].index, st = t->state[ix], ww, lab_w;
                const RandoLogic *l = &k_rando_logic[ix];
                dot(&c, x0 + S(&c, 6), y + rh / 2, S(&c, 9), state_color(st));
                if (l->soul && v->area < 0)              /* "Soul #5: Rooftop ...", "Challenge #55: Rail, ..." */
                    snprintf(s, sizeof s, "%.*s #%d: %s", (int)strlen(k_kind_short[l->kind]) - 2, k_kind_short[l->kind],
                             l->soul, l->label);
                else if (l->soul) snprintf(s, sizeof s, "%s", l->label);   /* the number gets its own column */
                else if (v->area < 0) snprintf(s, sizeof s, "%s%s", k_kind_short[l->kind], l->label);
                else snprintf(s, sizeof s, "%s", l->label);
                why_text(why, sizeof why, st, t->why[ix]);
                if (st == RANDO_TR_DONE) snprintf(why, sizeof why, "done");
                ww = why[0] ? measure(&c, RT_SMALL, why) + S(&c, 4) : 0;
                if (ww > (right - x0) / 2) ww = (right - x0) / 2;
                {
                    int lx = x0 + S(&c, 20);
                    if (l->soul && v->area >= 0) {       /* the wiki's soul number, in a column of its own */
                        char num[8];
                        int nw = measure(&c, RT_BODY, "#000") + S(&c, 12);
                        snprintf(num, sizeof num, "#%d", l->soul);
                        text(&c, lx, y, nw, rh, RT_BODY, RT_LEFT, st == RANDO_TR_DONE ? C_FAINT : C_DIM, num);
                        lx += nw;
                    }
                    lab_w = right - lx - ww - (ww ? S(&c, 10) : 0);
                    text(&c, lx, y, lab_w, rh, RT_BODY, RT_LEFT, st == RANDO_TR_DONE ? C_FAINT : C_TEXT, s);
                }
                if (ww) text(&c, right - ww, y, ww, rh, RT_SMALL, RT_RIGHT,
                             st == RANDO_TR_HELD ? C_AMBER : st == RANDO_TR_DONE ? C_FAINT : 0xD98A93u, why);
            }
        }
        y += rh;
    }
    if (!nrows) {
        const char *msg = !all.total ? "No checks in this seed" :
                          v->only_get ? "Nothing to get here right now" : "Nothing left here";
        text(&c, lw, list_top + S(&c, 40), w - lw, S(&c, 24), RT_BODY, RT_CENTER, C_DIM, msg);
    }

    /* ---- the chrome, over anything that scrolled under it ---- */
    fill(&c, 0, 0, w, top, C_BG);
    header(&c, t, w);
    fill(&c, 0, top - 1, w, 1, C_LINE);
    fill(&c, lw, top, w - lw, list_top - top, C_BG);
    {
        int x = lw + S(&c, 16), y0 = top + S(&c, 9), ph = S(&c, 28), w1, w2, w3, w4;
        w1 = measure(&c, RT_SMALL, "All") + S(&c, 28);
        w2 = measure(&c, RT_SMALL, "Can get now") + S(&c, 28);
        w3 = measure(&c, RT_SMALL, "Hide done") + S(&c, 28);
        w4 = measure(&c, RT_SMALL, "Always on top") + S(&c, 28);
        pill(&c, x, y0, w1, ph, !v->only_get, RT_ID_FILTER_ALL, "All");
        pill(&c, x + w1 + S(&c, 6), y0, w2, ph, v->only_get, RT_ID_FILTER_GET, "Can get now");
        x += w1 + w2 + S(&c, 18);
        pill(&c, x, y0, w3, ph, v->hide_done, RT_ID_HIDE_DONE, "Hide done");
        if (x + w3 + S(&c, 12) + w4 <= w - S(&c, 16))
            pill(&c, w - S(&c, 16) - w4, y0, w4, ph, v->on_top, RT_ID_ON_TOP, "Always on top");
    }
    fill(&c, lw, top, 1, h - top, C_LINE);
    fill(&c, 0, h - foot, w, foot, C_BAR);
    fill(&c, 0, h - foot, w, 1, C_LINE);
    {
        static const char *const legend[] = { "can get now", "not yet", "found, waits", "done" };
        static const uint32_t col[] = { C_GREEN, C_RED, C_AMBER, C_DONE };
        int x = S(&c, 14), k;
        for (k = 0; k < 4; k++) {
            int tw = measure(&c, RT_SMALL, legend[k]);
            if (x + S(&c, 14) + tw > w * 6 / 10) break;
            dot(&c, x + S(&c, 4), h - foot / 2, S(&c, 8), col[k]);
            text(&c, x + S(&c, 13), h - foot, tw + S(&c, 2), foot, RT_SMALL, RT_LEFT, C_DIM, legend[k]);
            x += S(&c, 13) + tw + S(&c, 14);
        }
        snprintf(s, sizeof s, "%d to get, %d left of %d", all.get, left_of(&all), all.total);
        text(&c, w * 6 / 10, h - foot, w * 4 / 10 - S(&c, 14), foot, RT_SMALL, RT_RIGHT, C_DIM, s);
    }

    /* ---- what clicks and the wheel hit (the last one listed wins) ---- */
    hit(&c, 0, top, lw, h - top - foot, RT_ID_LEFT_PANE);
    hit(&c, lw, list_top, w - lw, list_bottom - list_top, RT_ID_RIGHT_PANE);
    {
        int row = S(&c, 48);
        for (a = -1; a < RANDO_AREA_COUNT; a++) {
            int ry = top + (a + 1) * row - v->scroll_left, y0 = ry < top ? top : ry, y1 = ry + row;
            if (y1 > h - foot) y1 = h - foot;
            if (y1 > y0) hit(&c, 0, y0, lw, y1 - y0, a < 0 ? RT_ID_ALL_AREAS : RT_ID_AREA0 + a);
        }
    }
    /* the toolbar's pills come after the panes, so they win (they were added above, add them again on top) */
    {
        int k, n = c.n;
        for (k = 0; k < n; k++)
            if (out[k].op == RT_HIT && out[k].id >= RT_ID_FILTER_ALL && out[k].id <= RT_ID_ON_TOP)
                hit(&c, out[k].x, out[k].y, out[k].w, out[k].h, out[k].id);
    }
    return c.n;
}

int rt_hit(const RtItem *items, int n, int x, int y)
{
    int i;
    for (i = n - 1; i >= 0; i--)
        if (items[i].op == RT_HIT && x >= items[i].x && x < items[i].x + items[i].w && y >= items[i].y
            && y < items[i].y + items[i].h)
            return items[i].id;
    return RT_ID_NONE;
}

int rt_click(RtView *v, int id)
{
    if (id == RT_ID_ALL_AREAS || (id >= RT_ID_AREA0 && id < RT_ID_AREA0 + RANDO_AREA_COUNT)) {
        int a = id == RT_ID_ALL_AREAS ? -1 : id - RT_ID_AREA0;
        if (v->area == a) return 0;
        v->area = a;
        v->scroll_right = 0;
        return 1;
    }
    if (id == RT_ID_FILTER_ALL || id == RT_ID_FILTER_GET) {
        int on = id == RT_ID_FILTER_GET;
        if (v->only_get == on) return 0;
        v->only_get = on;
        v->scroll_right = 0;
        return 1;
    }
    if (id == RT_ID_HIDE_DONE) { v->hide_done = !v->hide_done; v->scroll_right = 0; return 1; }
    if (id == RT_ID_ON_TOP) { v->on_top = !v->on_top; return 1; }
    return 0;
}

int rt_wheel(RtView *v, const RtItem *items, int n, int x, int y, int notches)
{
    int i, pane = 0, step = (int)(26 * 3 * (v->scale > 0.5f ? v->scale : 1.0f) + 0.5f);
    for (i = n - 1; i >= 0 && !pane; i--)
        if (items[i].op == RT_HIT && (items[i].id == RT_ID_LEFT_PANE || items[i].id == RT_ID_RIGHT_PANE)
            && x >= items[i].x && x < items[i].x + items[i].w && y >= items[i].y && y < items[i].y + items[i].h)
            pane = items[i].id;
    if (pane == RT_ID_LEFT_PANE) { int o = v->scroll_left; v->scroll_left -= notches * step; if (v->scroll_left < 0) v->scroll_left = 0; return o != v->scroll_left; }
    if (pane == RT_ID_RIGHT_PANE) { int o = v->scroll_right; v->scroll_right -= notches * step; if (v->scroll_right < 0) v->scroll_right = 0; return o != v->scroll_right; }
    return 0;
}
