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
#define C_OTHERS   0x7DB7FFu   /* a hinted item in this world that is another player's */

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
/* a section's fold mark at x, centred on cy: a small triangle pointing down (open) or right (folded), drawn with
   fills (no glyph to go missing from the font) */
static void chevron(Ctx *c, int x, int cy, int folded, uint32_t color)
{
    int n = S(c, 5), k;
    if (n < 3) n = 3;
    for (k = 0; k < n; k++) {
        int len = 2 * (n - k) - 1;
        if (folded) fill(c, x + k, cy - len / 2, 1, len, color);
        else fill(c, x + k, cy - n / 2 + k, len, 1, color);
    }
}
static int measure(const Ctx *c, int font, const char *s);
/* a left-pane entry's hint counts, right-aligned at `right` on the line at y: this slot's own hinted items in this
   world (yellow) and other players' (blue); returns the width used */
static int hint_counts(Ctx *c, int right, int y, int yours, int others)
{
    char a[32], b[32];
    int wa = 0, wb = 0, gap = S(c, 8);
    a[0] = b[0] = 0;
    if (yours) { snprintf(a, sizeof a, "%d for you", yours); wa = measure(c, RT_SMALL, a) + S(c, 2); }
    if (others) { snprintf(b, sizeof b, "%d for others", others); wb = measure(c, RT_SMALL, b) + S(c, 2); }
    if (wb) text(c, right - wb, y, wb, S(c, 20), RT_SMALL, RT_RIGHT, C_OTHERS, b);
    if (wa) text(c, right - wb - (wb ? gap : 0) - wa, y, wa, S(c, 20), RT_SMALL, RT_RIGHT, C_ACCENT, a);
    return wa + wb + (wa && wb ? gap : 0) + (wa || wb ? S(c, 6) : 0);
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
    else snprintf(status, sizeof status, t->offline ? "%s, offline" : "%s, connected", t->slot);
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
    if (t->health_ups_total) {                          /* the upgrades: how many, and what they come to */
        snprintf(s, sizeof s, "Health %d (%d / %d)", t->max_health, t->health_ups, t->health_ups_total);
        chip(c, &x, &y, x0, right, t->health_ups >= t->health_ups_total, s);
    }
    if (t->can_ups_total) {
        snprintf(s, sizeof s, "Spray cans %d (%d / %d)", t->max_cans, t->can_ups, t->can_ups_total);
        chip(c, &x, &y, x0, right, t->can_ups >= t->can_ups_total, s);
    }
    return y + S(c, 24) + S(c, 12);
}

static void pill(Ctx *c, int x, int y, int w, int h, int on, int id, const char *s)
{
    round_(c, x, y, w, h, h / 2, on ? C_ACCENT : C_CHIP);
    text(c, x, y, w, h, RT_SMALL, RT_CENTER, on ? C_ON_ACC : C_DIM, s);
    hit(c, x, y, w, h, id);
}

/* the rows on the right: group headers, then checks */
typedef struct { int is_header; int index; int hint; Counts k; char title[96]; int sect, folded; } Row;

static int build_rows(const RandoTrack *t, const RtView *v, const int16_t *hint_at, Row *rows, int max)
{
    int n = 0, g, groups = v->area < 0 ? RANDO_AREA_COUNT : KINDS;
    for (g = 0; g < groups; g++) {
        int i, head = n, any = 0;
        Counts k;
        memset(&k, 0, sizeof k);
        int kind, folded = v->area < 0 ? (int)(v->fold_areas >> g & 1u) : (int)(v->fold_kinds >> g & 1u);
        if (n >= max) break;
        rows[n].is_header = 1;
        rows[n].hint = -1;
        rows[n].sect = (v->area < 0 ? RT_ID_SECT_AREA0 : RT_ID_SECT_KIND0) + g;
        rows[n].folded = folded;
        n++;
        for (kind = 0; kind < KINDS; kind++) {      /* all areas: each area's checks, kind by kind */
            if (v->area >= 0 && kind != g) continue;
            for (i = 0; i < (int)RANDO_TRACK_LOCATIONS; i++) {
                const RandoLogic *l = &k_rando_logic[i];
                int st = t->state[i];
                if (st == RANDO_TR_NONE || l->kind != kind || l->region != (v->area < 0 ? g : v->area)) continue;
                count_add(&k, st);
                if (v->only_get && st != RANDO_TR_GET) continue;
                if (v->hide_done && st == RANDO_TR_DONE) continue;
                any = 1;
                if (folded) continue;                /* the header stays, with its counts */
                if (n < max) { rows[n].is_header = 0; rows[n].index = i; rows[n].hint = hint_at[i]; n++; }
            }
        }
        if (!any) { n = head; continue; }   /* nothing to list under this header */
        rows[head].k = k;
        snprintf(rows[head].title, sizeof rows[head].title, "%s", v->area < 0 ? k_rando_area_names[g] : k_kind_names[g]);
    }
    return n;
}

/* ---- hints -------------------------------------------------------------------------------------------------------- */
#define RT_ITEMS ((int)(sizeof k_rando_items / sizeof k_rando_items[0]))
/* in the order the Hints page lists them (user, 2026-12-27 18:42: Gouji's Tower first); sect: the fold bit */
static const struct { int kind; const char *title; int sect; } k_hint_groups[] = {
    { RANDO_ITEM_TOWER, "Gouji's Tower", RT_HINT_SECT_TOWER }, { RANDO_ITEM_AREA, "Area Unlocks", RT_HINT_SECT_UNLOCKS },
    { RANDO_ITEM_TAPE, "Mystery Tapes", RT_HINT_SECT_TAPES }, { RANDO_ITEM_CHAR, "Characters", RT_HINT_SECT_CHARS } };
#define HINT_GROUPS ((int)(sizeof k_hint_groups / sizeof k_hint_groups[0]))

static const RandoHints *hints_of(const RtView *v) { return v->hints && v->hints->on ? v->hints : NULL; }

/* the items the Hints page asks about: this seed's Unlocks, Mystery Tapes and Gouji's Tower Unlock, and the characters
   (not the starting area's Unlock or the starting characters: those are given, not placed) */
static int hintable(const RandoTrack *t, int i, int kind)
{
    const RandoItem *it = &k_rando_items[i];
    if (it->kind != kind) return 0;
    if (kind == RANDO_ITEM_AREA) return it->arg != t->start_area;
    if (kind == RANDO_ITEM_TAPE) return t->tape_items;
    if (kind == RANDO_ITEM_CHAR) return it->arg < 32 && !(t->start_chars >> it->arg & 1u);
    return kind == RANDO_ITEM_TOWER;
}
static int listed_item(const RandoTrack *t, int i)
{
    int g;
    if (i < 0 || i >= RT_ITEMS) return 0;
    for (g = 0; g < HINT_GROUPS; g++) if (hintable(t, i, k_hint_groups[g].kind)) return 1;
    return 0;
}
static int have_item(const RandoTrack *t, int i)
{
    const RandoItem *it = &k_rando_items[i];
    switch (it->kind) {
    case RANDO_ITEM_AREA: return t->unlocked >> it->arg & 1u;
    case RANDO_ITEM_TAPE: return t->tapes >> it->arg & 1u;
    case RANDO_ITEM_CHAR: return it->arg < 32 && (t->chars >> it->arg & 1u);
    case RANDO_ITEM_TOWER: return t->tower_unlock != 0;
    }
    return 0;
}
/* this slot's item i: its hint (one not found yet first), -1 for none */
static int hint_for_item(const RandoHints *hs, int i)
{
    int k, best = -1;
    if (!hs) return -1;
    for (k = 0; k < hs->count; k++)
        if (hs->hint[k].for_me && hs->hint[k].item_index == i && (best < 0 || (hs->hint[best].found && !hs->hint[k].found)))
            best = k;
    return best;
}
/* a hinted place in this world is done: found, or checked here and not told to the server yet */
static int place_done(const RandoTrack *t, const RandoHint *h)
{
    return h->found || (h->loc_index >= 0 && h->loc_index < (int)RANDO_TRACK_LOCATIONS
                        && t->state[h->loc_index] == RANDO_TR_DONE);
}
static int state_rank(int st) { return st == RANDO_TR_GET ? 0 : st == RANDO_TR_NOT_YET ? 1 : st == RANDO_TR_HELD ? 2 : 3; }
/* "Alice's Rokkaku-dai Heights Unlock", "Your Chuo Street Unlock" */
static void hint_item_text(char *out, size_t n, const RandoHint *h, const char *your)
{
    if (h->for_me) snprintf(out, n, "%s %s", your, h->item_name);
    else if (h->player[0]) snprintf(out, n, "%s's %s", h->player, h->item_name);
    else snprintf(out, n, "%s", h->item_name);
}
static void hint_world_text(char *out, size_t n, const RandoHint *h)
{
    if (h->found) snprintf(out, n, "found");
    else if (h->in_my_world) snprintf(out, n, "in your world");
    else snprintf(out, n, "in %s's world", h->player[0] ? h->player : "another player");
}
static void hint_place_text(char *out, size_t n, const RandoHint *h)
{
    snprintf(out, n, "%s%s%s%s", h->location_name, h->entrance[0] ? " (" : "", h->entrance, h->entrance[0] ? ")" : "");
    if (h->status == RANDO_HINT_AVOID) { size_t l = strlen(out); snprintf(out + l, n - l, ", marked: avoid"); }
    else if (h->status == RANDO_HINT_NO_PRIORITY) { size_t l = strlen(out); snprintf(out + l, n - l, ", marked: not needed"); }
}
/* the server's answer, a sentence a line (at most 3) */
static int answer_lines(const char *s, char out[3][240])
{
    int n = 0;
    while (*s && n < 3) {
        const char *e = n < 2 ? strstr(s, ". ") : NULL;
        size_t len = e ? (size_t)(e - s) + 1 : strlen(s);
        snprintf(out[n++], 240, "%.*s", (int)len, s);
        s += len;
        while (*s == ' ') s++;
    }
    return n;
}
static void answer_text(const RandoHints *hs, char *out, size_t n)
{
    if (!hs) out[0] = 0;
    else if (hs->asking[0]) snprintf(out, n, "Asking the server for a hint: %s ...", hs->asking);
    else snprintf(out, n, "%s", hs->answer);
}

/* the Hints page's rows */
enum { HR_HEAD, HR_SUB, HR_NOTE, HR_PLACE, HR_ASK, HR_MINE };
typedef struct { uint8_t type; int a, b, h; const char *title, *note; char right[64]; uint32_t right_c; int sect, folded; } HRow;

static HRow *hadd(HRow *r, int *n, int max, int type, int a, int h)
{
    if (*n >= max) return NULL;
    memset(&r[*n], 0, sizeof r[*n]);
    r[*n].type = (uint8_t)type; r[*n].a = a; r[*n].b = -1; r[*n].h = h;
    return &r[(*n)++];
}

static int hint_rows(const Ctx *c, const RandoTrack *t, const RtView *v, HRow *r, int max)
{
    const RandoHints *hs = hints_of(v);
    int n = 0, k, g, i, m = 0, open = 0, one = S(c, 28), two = S(c, 44), head = S(c, 30);
    static int order[RANDO_HINTS_MAX];
    HRow *x;
    if (!hs) {
        if ((x = hadd(r, &n, max, HR_NOTE, 0, two))) {
            x->title = "The hint list has not come in from the server yet.";
            x->note = "It comes in a moment after connecting.";
        }
        return n;
    }
    /* the items to ask a hint for, in their sections: the Unlocks, the Mystery Tapes, Gouji's Tower Unlock, the
       characters (what hints cost and the points there are: the Hints entry on the left) */
    for (g = 0; g < HINT_GROUPS; g++) {
        int at = n, any = 0, left = 0, folded = (int)(v->fold_hints >> k_hint_groups[g].sect & 1u);
        HRow *h0 = hadd(r, &n, max, HR_HEAD, g, head);
        if (!h0) break;
        h0->title = k_hint_groups[g].title;
        h0->sect = RT_ID_SECT_HINT0 + k_hint_groups[g].sect;
        h0->folded = folded;
        for (i = 0; i < RT_ITEMS; i++) {
            int have, hk;
            if (!hintable(t, i, k_hint_groups[g].kind)) continue;
            have = have_item(t, i);
            hk = hint_for_item(hs, i);
            left += !have;
            if (v->hide_done && (have || (hk >= 0 && hs->hint[hk].found))) continue;
            any = 1;
            if (!folded && (x = hadd(r, &n, max, HR_ASK, i, hk >= 0 && !have ? two : one))) x->b = hk;
        }
        if (!any) { n = at; continue; }
        if (left) snprintf(h0->right, sizeof h0->right, "%d to get", left);
        else snprintf(h0->right, sizeof h0->right, "all here");
        h0->right_c = C_FAINT;
    }
    /* hinted items in this world, the ones to go and get first */
    for (k = 0; k < hs->count; k++) {
        const RandoHint *h = &hs->hint[k];
        if (!h->in_my_world) continue;
        open += !place_done(t, h);
        if (!(v->hide_done && place_done(t, h))) order[m++] = k;
    }
    for (i = 1; i < m; i++) {      /* to find first; the ones you can get now first; then the tracker's order */
        int key = order[i], j = i - 1;
        const RandoHint *a = &hs->hint[key];
        for (; j >= 0; j--) {
            const RandoHint *b = &hs->hint[order[j]];
            int da = place_done(t, a), db = place_done(t, b);
            int sa = a->loc_index >= 0 ? state_rank(t->state[a->loc_index]) : 3;
            int sb = b->loc_index >= 0 ? state_rank(t->state[b->loc_index]) : 3;
            if (db < da || (db == da && (sb < sa || (sb == sa && b->loc_index <= a->loc_index)))) break;
            order[j + 1] = order[j];
        }
        order[j + 1] = key;
    }
    if ((x = hadd(r, &n, max, HR_HEAD, 1, head))) {
        x->title = "Hinted items in your world";
        if (open) snprintf(x->right, sizeof x->right, "%d to find", open);
        x->right_c = C_ACCENT;
        x->sect = RT_ID_SECT_HINT0 + RT_HINT_SECT_HERE;
        x->folded = (int)(v->fold_hints >> RT_HINT_SECT_HERE & 1u);
    }
    if (!(v->fold_hints >> RT_HINT_SECT_HERE & 1u)) {
        if (!m && (x = hadd(r, &n, max, HR_NOTE, 0, two))) {
            x->title = open || v->hide_done ? "All found." : "None yet.";
            x->note = hs->offline ? "Ask for a hint above: the item's place shows here, in its area's list and on the map."
                                  : "When anyone hints an item that is in your world, the place shows here and in its area's list.";
        }
        for (i = 0; i < m; i++) hadd(r, &n, max, HR_PLACE, order[i], two);
    }
    /* the rest of this slot's hinted items (asked for with the Text Client, say) */
    for (m = 0, k = 0; k < hs->count; k++) {
        const RandoHint *h = &hs->hint[k];
        if (!h->for_me || listed_item(t, h->item_index) || (v->hide_done && h->found)) continue;
        if (!m++ && (x = hadd(r, &n, max, HR_HEAD, 2, head))) {
            x->title = "Other hints for your items";
            x->sect = RT_ID_SECT_HINT0 + RT_HINT_SECT_MINE;
            x->folded = (int)(v->fold_hints >> RT_HINT_SECT_MINE & 1u);
        }
        if (!(v->fold_hints >> RT_HINT_SECT_MINE & 1u)) hadd(r, &n, max, HR_MINE, k, two);
    }
    return n;
}

/* one Hints page row at y */
static void hint_row(Ctx *c, const RandoTrack *t, const HRow *r, int x0, int right, int y)
{
    const RandoHints *hs = hints_of(c->v);
    char s[200], s2[200];
    int rh = r->h, lx = x0 + S(c, 20);
    if (r->type == HR_HEAD) {
        int cx = r->sect ? S(c, 16) : 0;
        if (r->sect) chevron(c, x0 + S(c, 1), y + S(c, 8) + S(c, 9), r->folded, C_ACCENT);
        text(c, x0 + cx, y + S(c, 8), (right - x0) * 5 / 10 - cx, S(c, 18), RT_BOLD, RT_LEFT, C_ACCENT, r->title);
        text(c, x0 + (right - x0) * 5 / 10, y + S(c, 8), (right - x0) * 5 / 10, S(c, 18), RT_SMALL, RT_RIGHT,
             r->right_c ? r->right_c : C_FAINT, r->right);
        fill(c, x0, y + rh - S(c, 3), right - x0, 1, C_LINE);
        if (r->sect) hit(c, x0, y, right - x0, rh, r->sect);
    } else if (r->type == HR_SUB) {
        text(c, x0 + S(c, 4), y + S(c, 6), (right - x0) * 6 / 10, S(c, 18), RT_BOLD, RT_LEFT, C_TEXT, r->title);
        text(c, x0 + (right - x0) * 6 / 10, y + S(c, 6), (right - x0) * 4 / 10, S(c, 18), RT_SMALL, RT_RIGHT, C_FAINT,
             r->right);
    } else if (r->type == HR_NOTE) {
        text(c, lx, y + S(c, 4), right - lx, S(c, 18), RT_BODY, RT_LEFT, C_DIM, r->title);
        text(c, lx, y + S(c, 23), right - lx, S(c, 16), RT_SMALL, RT_LEFT, C_FAINT, r->note ? r->note : "");
    } else if (r->type == HR_PLACE && hs) {
        const RandoHint *h = &hs->hint[r->a];
        int st = h->loc_index >= 0 ? t->state[h->loc_index] : RANDO_TR_NONE, done = place_done(t, h), ww;
        uint32_t wc = C_FAINT;
        char why[96];
        why[0] = 0;
        if (h->found) snprintf(why, sizeof why, "found");
        else if (st == RANDO_TR_DONE) snprintf(why, sizeof why, "done");
        else if (st == RANDO_TR_GET) { snprintf(why, sizeof why, "can get now"); wc = C_GREEN; }
        else if (h->loc_index >= 0) { why_text(why, sizeof why, st, t->why[h->loc_index]); wc = st == RANDO_TR_HELD ? C_AMBER : 0xD98A93u; }
        dot(c, x0 + S(c, 6), y + S(c, 14), S(c, 9), done ? C_DONE : state_color(st));
        hint_item_text(s, sizeof s, h, "Your");
        ww = why[0] ? measure(c, RT_SMALL, why) + S(c, 4) : 0;
        if (ww > (right - lx) / 2) ww = (right - lx) / 2;
        text(c, lx, y + S(c, 4), right - lx - ww - (ww ? S(c, 10) : 0), S(c, 20), RT_BODY, RT_LEFT, done ? C_FAINT : C_TEXT, s);
        if (ww) text(c, right - ww, y + S(c, 4), ww, S(c, 20), RT_SMALL, RT_RIGHT, wc, why);
        hint_place_text(s2, sizeof s2, h);
        text(c, lx, y + S(c, 24), right - lx, S(c, 16), RT_SMALL, RT_LEFT, done ? C_FAINT : h->for_me ? C_ACCENT : C_OTHERS,
             s2);
    } else if ((r->type == HR_ASK || r->type == HR_MINE) && hs) {
        int i = r->type == HR_ASK ? r->a : -1, have = i >= 0 && have_item(t, i), ww;
        const RandoHint *h = r->type == HR_MINE ? &hs->hint[r->a] : r->b >= 0 ? &hs->hint[r->b] : NULL;
        const char *name = i >= 0 ? k_rando_items[i].name : h->item_name;
        if (have) snprintf(s, sizeof s, "have it");
        else if (h) hint_world_text(s, sizeof s, h);
        else s[0] = 0;
        if (s[0]) {
            ww = measure(c, RT_SMALL, s) + S(c, 4);
            if (ww > (right - lx) / 2) ww = (right - lx) / 2;
            text(c, right - ww, y + S(c, 4), ww, S(c, 20), RT_SMALL, RT_RIGHT,
                 have || (h && h->found) ? C_FAINT : C_ACCENT, s);
        } else {                                         /* the Hint button */
            int asking = !strcmp(hs->asking, name), can = hs->cost == 0 || hs->points >= hs->cost;
            const char *label = asking ? "Asking..." : "Hint";
            int bw = measure(c, RT_SMALL, "Asking...") + S(c, 20), bh = S(c, 22);
            round_(c, right - bw, y + S(c, 3), bw, bh, bh / 2, can && !asking ? C_ACCENT : C_CHIP);
            text(c, right - bw, y + S(c, 3), bw, bh, RT_SMALL, RT_CENTER, can && !asking ? C_ON_ACC : C_DIM, label);
            hit(c, right - bw, y + S(c, 3), bw, bh, RT_ID_HINT0 + i);
            ww = bw;
        }
        text(c, lx, y + S(c, 4), right - lx - ww - S(c, 10), S(c, 20), RT_BODY, RT_LEFT, have ? C_FAINT : C_TEXT, name);
        if (h && !have) {
            hint_place_text(s2, sizeof s2, h);
            text(c, lx, y + S(c, 24), right - lx, S(c, 16), RT_SMALL, RT_LEFT, h->found ? C_FAINT : C_ACCENT, s2);
        }
    }
}

/* ---- the whole window ---------------------------------------------------------------------------------------------- */
int rt_layout(const RandoTrack *t, RtView *v, int w, int h, RtItem *out, int max)
{
    static Row rows[RANDO_TRACK_LOCATIONS + RANDO_AREA_COUNT + 8];
    static HRow hrows[RANDO_HINTS_MAX + 96];
    static int16_t hint_at[RANDO_TRACK_LOCATIONS];
    const RandoHints *hs = hints_of(v);
    Ctx c;
    Counts area_k[RANDO_AREA_COUNT], all;
    char s[260], why[96], ans[3][240];
    int top, lw, foot, i, a, y, nrows, content, list_top, list_bottom, row_h, head_h, hint_h, band = 0, nans = 0;
    int area_hints[RANDO_AREA_COUNT], area_yours[RANDO_AREA_COUNT], hints_here = 0, hints_mine = 0, here_yours = 0, mine_away = 0;
    c.out = out; c.n = 0; c.max = max; c.v = v; c.sc = v->scale > 0.5f ? v->scale : 1.0f;

    fill(&c, 0, 0, w, h, C_BG);
    top = header(&c, t, w);
    if (!t->ready) {
        const char *msg = t->connected ? "Waiting for the server..." : "Not connected to Archipelago";
        const char *sub = t->connected ? "The checks show here once the slot's details are in."
                                       : v->touch ? "The settings button (top left) > Archipelago: Connect, or Play offline."
                                       : "Archipelago > Connect... or Play Offline... in the game window.";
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
    v->page = v->page ? 1 : 0;

    /* where the hinted items in this world are (a place's hint not found yet first), and how many each area has */
    memset(area_hints, 0, sizeof area_hints);
    memset(area_yours, 0, sizeof area_yours);
    for (i = 0; i < (int)RANDO_TRACK_LOCATIONS; i++) hint_at[i] = -1;
    for (i = 0; hs && i < hs->count; i++) {
        const RandoHint *ht = &hs->hint[i];
        int li = ht->loc_index;
        if (ht->for_me && !ht->found) { hints_mine++; if (!ht->in_my_world) mine_away++; }
        if (!ht->in_my_world || li < 0 || li >= (int)RANDO_TRACK_LOCATIONS) continue;
        if (hint_at[li] < 0 || (hs->hint[hint_at[li]].found && !ht->found)) hint_at[li] = (int16_t)i;
        if (!place_done(t, ht)) {
            area_hints[k_rando_logic[li].region]++; hints_here++;
            if (ht->for_me) { area_yours[k_rando_logic[li].region]++; here_yours++; }
        }
    }

    lw = w * 32 / 100;
    if (lw < S(&c, 200)) lw = S(&c, 200);
    if (lw > S(&c, 290)) lw = S(&c, 290);
    foot = S(&c, 30);

    /* ---- left: the Hints page, then the areas (drawn first: the header and footer cover what scrolls past them) ---- */
    {
        int row = S(&c, 48), pane_h = h - top - foot, nrow = RANDO_AREA_COUNT + 2, total = row * nrow, r;
        int maxs = total > pane_h ? total - pane_h : 0;
        if (v->scroll_left > maxs) v->scroll_left = maxs;
        if (v->scroll_left < 0) v->scroll_left = 0;
        fill(&c, 0, top, lw, pane_h, C_PANEL);
        for (r = 0; r < nrow; r++) {
            int ry = top + r * row - v->scroll_left, sel, cw = 0;
            uint32_t bar = 0, sub_c = C_DIM;
            a = r - 2;
            if (ry + row <= top || ry >= h - foot) continue;
            if (r == 0) {                                   /* the Hints page */
                sel = v->page == 1;
                if (sel) fill(&c, 0, ry, lw, row, C_SEL);
                if (hints_here + hints_mine) round_(&c, S(&c, 6), ry + S(&c, 9), S(&c, 4), row - S(&c, 18), S(&c, 2), C_ACCENT);
                if (!hs) { snprintf(s, sizeof s, "Not in yet"); sub_c = C_FAINT; }
                else if (hs->cost == 0) { snprintf(s, sizeof s, "Hints are free here"); sub_c = C_GREEN; }
                else if (hs->points < 0) snprintf(s, sizeof s, "A hint costs %d points", hs->cost);
                else {
                    snprintf(s, sizeof s, "%d points, a hint costs %d", hs->points, hs->cost);
                    sub_c = hs->points >= hs->cost ? C_GREEN : C_DIM;
                }
                cw = hint_counts(&c, lw - S(&c, 8), ry + S(&c, 6), here_yours, hints_here - here_yours);
                text(&c, S(&c, 18), ry + S(&c, 6), lw - S(&c, 26) - cw, S(&c, 20), sel ? RT_BOLD : RT_BODY, RT_LEFT, C_TEXT, "Hints");
                text(&c, S(&c, 18), ry + S(&c, 25), lw - S(&c, 26), S(&c, 18), RT_SMALL, RT_LEFT, sub_c, s);
                fill(&c, 0, ry + row - 1, lw, 1, C_LINE);
                continue;
            }
            {
                const Counts *k = a < 0 ? &all : &area_k[a];
                sel = !v->page && v->area == a;
                if (sel) fill(&c, 0, ry, lw, row, C_SEL);
                if (k->get) bar = C_GREEN;
                else if (left_of(k)) bar = C_RED;
                else if (k->total) bar = C_DONE;
                if (bar) round_(&c, S(&c, 6), ry + S(&c, 9), S(&c, 4), row - S(&c, 18), S(&c, 2), bar);
                if (a >= 0 && area_hints[a])
                    cw = hint_counts(&c, lw - S(&c, 8), ry + S(&c, 6), area_yours[a], area_hints[a] - area_yours[a]);
                text(&c, S(&c, 18), ry + S(&c, 6), lw - S(&c, 26) - cw, S(&c, 20), sel ? RT_BOLD : RT_BODY, RT_LEFT,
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
    }

    /* ---- right: the checks, or the Hints page ---- */
    head_h = S(&c, 30); row_h = S(&c, 26); hint_h = S(&c, 16);
    list_top = top + S(&c, 46);
    list_bottom = h - foot;
    if (v->page) {                                          /* the server's answer stays in view, under the toolbar */
        answer_text(hs, s, sizeof s);
        if (s[0]) {
            nans = answer_lines(s, ans);
            band = S(&c, 12) + nans * S(&c, 18) + S(&c, 8);
            list_top += band;
        }
        nrows = hint_rows(&c, t, v, hrows, (int)(sizeof hrows / sizeof hrows[0]));
        content = 0;
        for (i = 0; i < nrows; i++) content += hrows[i].h;
    } else {
        nrows = build_rows(t, v, hint_at, rows, (int)(sizeof rows / sizeof rows[0]));
        content = 0;
        for (i = 0; i < nrows; i++) {
            int hi = rows[i].hint;
            content += rows[i].is_header ? head_h : row_h;
            if (!rows[i].is_header && hi >= 0 && !place_done(t, &hs->hint[hi])) content += hint_h;
        }
    }
    content += S(&c, 8);
    {
        int pane_h = list_bottom - list_top, maxs = content > pane_h ? content - pane_h : 0;
        if (v->scroll_right > maxs) v->scroll_right = maxs;
        if (v->scroll_right < 0) v->scroll_right = 0;
    }
    fill(&c, lw, top, w - lw, h - top, C_BG);
    y = list_top - v->scroll_right;
    if (v->page) {
        int x0 = lw + S(&c, 16), right = w - S(&c, 16);
        for (i = 0; i < nrows; i++) {
            if (y + hrows[i].h > list_top - hrows[i].h && y < list_bottom) hint_row(&c, t, &hrows[i], x0, right, y);
            y += hrows[i].h;
        }
    } else for (i = 0; i < nrows; i++) {
        int hi = rows[i].is_header ? -1 : rows[i].hint, x0 = lw + S(&c, 16), right = w - S(&c, 16), rh;
        if (hi >= 0 && place_done(t, &hs->hint[hi])) hi = -1;
        rh = rows[i].is_header ? head_h : row_h + (hi >= 0 ? hint_h : 0);
        if (y + rh > list_top - rh && y < list_bottom) {
            if (rows[i].is_header) {
                char cnt[64];
                const Counts *k = &rows[i].k;
                counts_text(cnt, sizeof cnt, k);
                chevron(&c, x0 + S(&c, 1), y + S(&c, 8) + S(&c, 9), rows[i].folded, C_ACCENT);
                text(&c, x0 + S(&c, 16), y + S(&c, 8), (right - x0) * 6 / 10 - S(&c, 16), S(&c, 18), RT_BOLD, RT_LEFT,
                     C_ACCENT, rows[i].title);
                text(&c, x0 + (right - x0) * 6 / 10, y + S(&c, 8), (right - x0) * 4 / 10, S(&c, 18), RT_SMALL, RT_RIGHT,
                     k->get ? C_GREEN : C_FAINT, cnt);
                fill(&c, x0, y + rh - S(&c, 3), right - x0, 1, C_LINE);
                hit(&c, x0, y, right - x0, rh, rows[i].sect);
            } else {
                int ix = rows[i].index, st = t->state[ix], ww, lab_w;
                const RandoLogic *l = &k_rando_logic[ix];
                dot(&c, x0 + S(&c, 6), y + row_h / 2, S(&c, 9), state_color(st));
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
                        text(&c, lx, y, nw, row_h, RT_BODY, RT_LEFT, st == RANDO_TR_DONE ? C_FAINT : C_DIM, num);
                        lx += nw;
                    }
                    lab_w = right - lx - ww - (ww ? S(&c, 10) : 0);
                    text(&c, lx, y, lab_w, row_h, RT_BODY, RT_LEFT, st == RANDO_TR_DONE ? C_FAINT : C_TEXT, s);
                    if (hi >= 0) {                       /* a hinted item is here: whose, and what */
                        char what[160];
                        hint_item_text(what, sizeof what, &hs->hint[hi], "your");
                        snprintf(s, sizeof s, "Hint: %s", what);
                        text(&c, lx, y + row_h - S(&c, 5), right - lx, hint_h, RT_SMALL, RT_LEFT,
                             hs->hint[hi].for_me ? C_ACCENT : C_OTHERS, s);
                    }
                }
                if (ww) text(&c, right - ww, y, ww, row_h, RT_SMALL, RT_RIGHT,
                             st == RANDO_TR_HELD ? C_AMBER : st == RANDO_TR_DONE ? C_FAINT : 0xD98A93u, why);
            }
        }
        y += rh;
    }
    if (!nrows && !v->page) {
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
        if (!v->page) {
            pill(&c, x, y0, w1, ph, !v->only_get, RT_ID_FILTER_ALL, "All");
            pill(&c, x + w1 + S(&c, 6), y0, w2, ph, v->only_get, RT_ID_FILTER_GET, "Can get now");
            x += w1 + w2 + S(&c, 18);
        }
        pill(&c, x, y0, w3, ph, v->hide_done, RT_ID_HIDE_DONE, "Hide done");
        if (!v->touch && x + w3 + S(&c, 12) + w4 <= w - S(&c, 16))
            pill(&c, w - S(&c, 16) - w4, y0, w4, ph, v->on_top, RT_ID_ON_TOP, "Always on top");
    }
    if (band) {                                             /* the server's answer */
        int bx = lw + S(&c, 16), bw = w - lw - S(&c, 32), by = top + S(&c, 46), k;
        int asking = hs && hs->asking[0];
        round_(&c, bx, by, bw, band - S(&c, 8), S(&c, 8), C_CHIP);
        for (k = 0; k < nans; k++)
            text(&c, bx + S(&c, 12), by + S(&c, 6) + k * S(&c, 18), bw - S(&c, 24), S(&c, 18), RT_SMALL, RT_LEFT,
                 asking ? C_DIM : k == 0 ? C_TEXT : C_DIM, ans[k]);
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
        if (v->page) snprintf(s, sizeof s, "In your world: %d for you, %d for others; %d of yours elsewhere", here_yours,
                              hints_here - here_yours, mine_away);
        else snprintf(s, sizeof s, "%d to get, %d left of %d", all.get, left_of(&all), all.total);
        text(&c, w * 6 / 10, h - foot, w * 4 / 10 - S(&c, 14), foot, RT_SMALL, RT_RIGHT, C_DIM, s);
    }

    /* ---- what clicks and the wheel hit (the last one listed wins) ---- */
    hit(&c, 0, top, lw, h - top - foot, RT_ID_LEFT_PANE);
    hit(&c, lw, list_top, w - lw, list_bottom - list_top, RT_ID_RIGHT_PANE);
    {
        int row = S(&c, 48), r;
        for (r = 0; r < RANDO_AREA_COUNT + 2; r++) {
            int ry = top + r * row - v->scroll_left, y0 = ry < top ? top : ry, y1 = ry + row;
            if (y1 > h - foot) y1 = h - foot;
            if (y1 > y0) hit(&c, 0, y0, lw, y1 - y0, r == 0 ? RT_ID_HINTS : r == 1 ? RT_ID_ALL_AREAS : RT_ID_AREA0 + r - 2);
        }
    }
    /* the toolbar's pills and the Hint buttons come after the panes, so they win (they were added above, add them
       again on top; a button only where the list shows it) */
    {
        int k, n = c.n;
        for (k = 0; k < n; k++) {
            RtItem *it = &out[k];
            if (it->op != RT_HIT) continue;
            if (it->id >= RT_ID_FILTER_ALL && it->id <= RT_ID_ON_TOP) hit(&c, it->x, it->y, it->w, it->h, it->id);
            else if (it->id >= RT_ID_HINT0 || (it->id >= RT_ID_SECT_KIND0 && it->id < RT_ID_SECT_END)) {
                int y0 = it->y < list_top ? list_top : it->y, y1 = it->y + it->h > list_bottom ? list_bottom : it->y + it->h;
                if (y1 > y0) hit(&c, it->x, y0, it->w, y1 - y0, it->id);
                it->w = 0;                       /* the first one, unclipped, hits nothing */
            }
        }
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
    if (id == RT_ID_HINTS) {
        if (v->page == 1) return 0;
        v->page = 1;
        v->scroll_right = 0;
        return 1;
    }
    if (id == RT_ID_ALL_AREAS || (id >= RT_ID_AREA0 && id < RT_ID_AREA0 + RANDO_AREA_COUNT)) {
        int a = id == RT_ID_ALL_AREAS ? -1 : id - RT_ID_AREA0;
        if (v->area == a && !v->page) return 0;
        v->area = a;
        v->page = 0;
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
    if (id >= RT_ID_SECT_KIND0 && id < RT_ID_SECT_AREA0) { v->fold_kinds ^= 1u << (id - RT_ID_SECT_KIND0); return 1; }
    if (id >= RT_ID_SECT_AREA0 && id < RT_ID_SECT_HINT0) { v->fold_areas ^= 1u << ((id - RT_ID_SECT_AREA0) & 31); return 1; }
    if (id >= RT_ID_SECT_HINT0 && id < RT_ID_SECT_END) { v->fold_hints ^= 1u << ((id - RT_ID_SECT_HINT0) & 31); return 1; }
    if (id == RT_ID_HIDE_DONE) { v->hide_done = !v->hide_done; v->scroll_right = 0; return 1; }
    if (id == RT_ID_ON_TOP) { v->on_top = !v->on_top; return 1; }
    return 0;
}

const char *rt_hint_item(int id)
{
    return id >= RT_ID_HINT0 && id < RT_ID_HINT0 + RT_ITEMS ? k_rando_items[id - RT_ID_HINT0].name : NULL;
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
