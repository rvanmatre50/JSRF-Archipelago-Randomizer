/* Archipelago fork: Corn's words and Corn in the free-skate Garage, changed as the game reads them.
 *
 * The old client (jsrf.apworld talk.py, garage.py) wrote its own versions of a few game files into the engine's cache
 * folder. Here the files on disk stay the game's own: the engine's file bridge (src/kernel/kernel_bridge.c) tells this
 * file when the game opens, reads and closes a file, and a read of one of these files from the cache drive (Z:) gets
 * this file's version in the game's buffer:
 *   Media\Event\TalkEvent\TE001.bin   Corn's text box in mission 1:1: the New Game words, the "you can't go there yet"
 *                                     words, or his Gouji's Tower question (rando_flow.c picks which)
 *   Media\Event\TalkEvent\TE005.bin   his Tower question in the free-skate Garage (a Gum tutorial talk the randomizer
 *                                     never lets run, like the client)
 *   Media\Event\TalkEvent\TE006.bin   what he says there while the Tower is still shut (a Roboy tutorial talk)
 *   Media\Mission\mssn0900.bin        the free-skate Garage, with Corn standing at his New Game spot (garage.build_garage)
 *   Media\Mission\mssn09NN.bin        with Mystery Tape items, the free-skate area missions number their tape 13 + N
 *                                     (garage.build_tape_mission; the same size, changed in the read buffer)
 *   Media\Misc\Misc.dat               the Graffiti Soul as an Archipelago item and the logo on the Mystery Tape
 *                                     (rando_soul.c); made before
 *                                     the game reads it at start-up (at the first file it opens), whether or not
 *                                     Archipelago is connected
 *
 * Talk files (talk.py): 29 header dwords (page counts, display times), the Japanese text, then the English text; each
 * text ends with "$r$e$r", pages are split by "$r" and a page's two lines by "$n". A question (TE124's layout) has
 * "question$r$s<a><b>$rYes line$r$e$r" then a second English block, the No line.
 *
 * The game reads a file from its cache copy when there is one (and no "<file>~" marker), else from the disc, and then
 * writes the cache copy from that buffer: the original padded with zeros to a multiple of 512 bytes. Only cache reads
 * are changed, so the game never copies this file's version anywhere. Before that, rando_talk_init makes sure each
 * cache copy is there and big enough: a missing copy is written the way the game writes it, and the Garage's copy is
 * padded with more zeros to the size of Corn's version (it is longer: his talk point and records are appended; the game
 * reads the whole file into a buffer of the file's size). Nothing else on disk changes.
 *
 * Reads happen on the game's loader threads, so the versions and the table of open files sit behind a spinlock. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdint.h>
#include <stddef.h>
#include "rando/rando.h"

#define END        "$r$e$r"
#define END_LEN    6
#define PAGES      4
#define MAX_LINE   37
#define HEADER     (29 * 4)
#define SECTOR     512u

static int g_lock;
static void lock(void)   { while (__atomic_exchange_n(&g_lock, 1, __ATOMIC_ACQUIRE)) { } }
static void unlock(void) { __atomic_store_n(&g_lock, 0, __ATOMIC_RELEASE); }

static uint32_t rd32(const uint8_t *p) { return (uint32_t)p[0] | (uint32_t)p[1] << 8 | (uint32_t)p[2] << 16 | (uint32_t)p[3] << 24; }
static void wr32(uint8_t *p, uint32_t v) { p[0] = (uint8_t)v; p[1] = (uint8_t)(v >> 8); p[2] = (uint8_t)(v >> 16); p[3] = (uint8_t)(v >> 24); }

/* ---- the game's own files (from the disc) ------------------------------------------------- */
typedef struct { uint8_t *data; uint32_t size; } Blob;
static Blob g_te001, g_te124, g_garage_disc, g_corn_disc;

static const uint8_t *find_end(const uint8_t *p, const uint8_t *stop)
{
    for (; p + END_LEN <= stop; p++)
        if (!memcmp(p, END, END_LEN)) return p;
    return NULL;
}

/* talk.check_template: TE001's shape (four English pages, nothing but zeros after). Returns the end of its Japanese
 * text (where the English starts), 0 when it is not that shape. */
static uint32_t te001_head(const Blob *t)
{
    const uint8_t *a, *b, *p, *stop;
    uint32_t r = 0;
    if (!t->data || t->size < HEADER + 2 * END_LEN || rd32(t->data + 40) != PAGES + 1) return 0;
    stop = t->data + t->size;
    a = find_end(t->data + HEADER, stop);
    if (!a) return 0;
    a += END_LEN;
    b = find_end(a, stop);
    if (!b) return 0;
    for (p = a; p + 1 < b + END_LEN; p++)
        if (p[0] == '$' && p[1] == 'r') r++;
    if (r != PAGES + 1) return 0;
    for (p = b + END_LEN; p < stop; p++)
        if (*p) return 0;
    return (uint32_t)(a - t->data);
}

static void clean_line(char *out, const char *in)
{
    size_t i, n = 0;
    for (i = 0; in && in[i] && n < MAX_LINE; i++) {
        unsigned char c = (unsigned char)in[i];
        out[n++] = c == '$' ? 'S' : (c >= 32 && c < 127) ? (char)c : '?';
    }
    if (!n) out[n++] = '.';                                  /* the game wants no empty line */
    out[n] = 0;
}

/* "line1$nline2" */
static size_t page_text(char *out, const char *a, const char *b)
{
    char l1[MAX_LINE + 1], l2[MAX_LINE + 1];
    clean_line(l1, a);
    clean_line(l2, b);
    return (size_t)sprintf(out, "%s$n%s", l1, l2);
}

/* talk.build: TE001 with four pages of its own as the English text (not padded). 0 when it cannot be built. */
static uint32_t build_pages(uint8_t *out, uint32_t cap, const char *const lines[8])
{
    char en[PAGES * (2 * MAX_LINE + 4) + 16];
    size_t n = 0;
    uint32_t head = te001_head(&g_te001);
    int i;
    if (!head) return 0;
    for (i = 0; i < PAGES; i++) {
        n += page_text(en + n, lines[2 * i], lines[2 * i + 1]);
        n += (size_t)sprintf(en + n, "%s", i == PAGES - 1 ? END : "$r");
    }
    if (head + n > cap) return 0;
    memcpy(out, g_te001.data, head);
    memcpy(out + head, en, n);
    return head + (uint32_t)n;
}

/* talk.build_choice: a Yes / No question in TE124's layout (its header, Japanese blocks and page jumps), with TE001's
 * speaker (header dwords 11 and 12: Corn's face and voice). lines: question, Yes line, No line (two each). */
static uint32_t build_question(uint8_t *out, uint32_t cap, const char *const lines[6])
{
    const uint8_t *e[4], *p, *stop;
    uint32_t head, n;
    char en[3 * (2 * MAX_LINE + 4) + 32];
    size_t k = 0;
    int i;
    if (!g_te124.data || !g_te001.data || g_te124.size < HEADER || g_te001.size < HEADER) return 0;
    stop = g_te124.data + g_te124.size;
    p = g_te124.data;
    for (i = 0; i < 4; i++) {                                  /* four texts: JP question, JP No, EN question, EN No */
        e[i] = find_end(p, stop);
        if (!e[i]) return 0;
        p = e[i] + END_LEN;
    }
    for (; p < stop; p++)
        if (*p) return 0;
    {   /* the English question: "question$r$s\x02\x04$ryes line" */
        const uint8_t *q = e[1] + END_LEN, *qe = e[2], *s;
        int dollar_s = 0;
        for (s = q; s + 1 < qe; s++)
            if (s[0] == '$' && s[1] == 's') dollar_s++;
        if (dollar_s != 1) return 0;
        for (s = q; s + 9 <= qe; s++)
            if (!memcmp(s, "$r$s\x02\x04$r", 8)) break;
        if (s + 9 > qe) return 0;
        for (s = e[2] + END_LEN; s + 1 < e[3]; s++)            /* the No line: one page */
            if (s[0] == '$' && s[1] == 'r') return 0;
    }
    head = (uint32_t)(e[1] + END_LEN - g_te124.data);
    k += page_text(en + k, lines[0], lines[1]);
    memcpy(en + k, "$r$s\x02\x04$r", 8); k += 8;
    k += page_text(en + k, lines[2], lines[3]);
    k += (size_t)sprintf(en + k, END);
    k += page_text(en + k, lines[4], lines[5]);
    k += (size_t)sprintf(en + k, END);
    n = head + (uint32_t)k;
    if (n > cap) return 0;
    memcpy(out, g_te124.data, head);
    memcpy(out + 44, g_te001.data + 44, 8);                    /* dwords 11, 12 */
    memcpy(out + head, en, k);
    return n;
}

/* ---- garage.build_garage ------------------------------------------------------------------- */
#define H_LOADS   0x34u
#define H_TALKS   0xA4u
#define H_CREW    0x11Cu
#define H_START   0x174u
#define H_TESTS   0x17Cu
#define H_LOADING 0x184u
#define H_EVENTS  0x18Cu
#define TALK_SIZE 0x170u
#define PERSON_SIZE 72u
#define RECORD_SIZE 0x54u
#define LOAD_SIZE 0x20u
#define CREW_SIZE 0x20u
#define CORN_TALK_POINT 8u
#define OP_PLACE 0x64u
#define OP_TALKED 0x04u
#define OP_LOAD_TALK 0x31u
#define OP_TALK 0xE7u
#define QUESTION_TALK 5u
#define STATUS_TALK 6u
#define F_QUESTION_LOADED 140u
#define F_STATUS_LOADED 141u
#define F_TALKED 142u
#define F_TOWER_OPEN 143u
#define F_ASKED 144u
static uint32_t flagw(uint32_t n, uint32_t v) { return n << 3 | v << 19; }

typedef struct { uint8_t *d; uint32_t n, cap; int bad; } Build;
static uint32_t b_add(Build *b, const void *blob, uint32_t len)
{
    uint32_t at, need;
    at = (b->n + 15u) & ~15u;
    need = at + len;
    if (need > b->cap) {
        uint32_t cap = b->cap ? b->cap : 1u << 18;
        uint8_t *p;
        while (cap < need) cap *= 2;
        p = (uint8_t *)realloc(b->d, cap);
        if (!p) { b->bad = 1; return 0; }
        b->d = p; b->cap = cap;
    }
    memset(b->d + b->n, 0, at - b->n);
    if (blob) memcpy(b->d + at, blob, len); else memset(b->d + at, 0, len);
    b->n = need;
    return at;
}
static uint32_t b_flags(Build *b, const uint32_t *w, uint32_t count)
{
    uint8_t tmp[16 * 4];
    uint32_t i, n = count ? count : 1;
    for (i = 0; i < n; i++) wr32(tmp + 4 * i, count ? w[i] : 0);
    return b_add(b, tmp, 4 * n);
}
/* one script record: condition list, set list, op, 16 arguments (the lists are appended first, conditions then sets) */
static void b_record(Build *b, uint8_t *rec, uint32_t op, const uint32_t *args, uint32_t nargs,
                     const uint32_t *conds, uint32_t nc, const uint32_t *sets, uint32_t ns)
{
    uint32_t i, c = b_flags(b, conds, nc), s = b_flags(b, sets, ns);
    memset(rec, 0, RECORD_SIZE);
    wr32(rec, c); wr32(rec + 4, nc); wr32(rec + 8, s); wr32(rec + 12, ns); wr32(rec + 16, op);
    for (i = 0; i < nargs; i++) wr32(rec + 20 + 4 * i, args[i]);
}
/* moves the table at `header` to the end with `extra` entries after it; returns the index of the first new one */
static uint32_t b_grow(Build *b, uint32_t header, const uint8_t *extra, uint32_t nextra, uint32_t size)
{
    uint32_t at = rd32(b->d + header), n = rd32(b->d + header + 4), dst;
    uint8_t *tmp;
    if (n && (!at || at + n * size > b->n)) { b->bad = 1; return 0; }
    tmp = (uint8_t *)malloc((size_t)(n + nextra) * size);
    if (!tmp) { b->bad = 1; return 0; }
    if (n) memcpy(tmp, b->d + at, (size_t)n * size);
    memcpy(tmp + (size_t)n * size, extra, (size_t)nextra * size);
    dst = b_add(b, tmp, (n + nextra) * size);
    free(tmp);
    if (b->bad) return 0;
    wr32(b->d + header, dst);
    wr32(b->d + header + 4, n + nextra);
    return n;
}

static const char *build_garage(Build *b)
{
    const uint8_t *g = g_garage_disc.data, *c = g_corn_disc.data;
    uint32_t gn = g_garage_disc.size, cn = g_corn_disc.size, table, count, people, i, loads, nl, lists, nlists, k;
    uint8_t point[TALK_SIZE], person[PERSON_SIZE], rec[2 * RECORD_SIZE];
    if (!g || !c || gn < 0x1A0 || cn < 0x1A0) return "the Garage or Corn's mission file could not be read";
    table = rd32(c + H_TALKS); count = rd32(c + H_TALKS + 4);
    if (count <= CORN_TALK_POINT || table + count * TALK_SIZE > cn) return "mssn0101.bin has no talk point 8";
    memcpy(point, c + table + CORN_TALK_POINT * TALK_SIZE, TALK_SIZE);
    people = rd32(point + 0x168);
    if (rd32(point + 0x16C) != 1 || people + PERSON_SIZE > cn) return "talk point 8 of mssn0101.bin is not one person";
    memcpy(person, c + people, PERSON_SIZE);
    if (rd32(person) != 1 || rd32(point + 4) != 0) return "talk point 8 of mssn0101.bin is not Corn's script talk";
    b->n = 0;
    b_add(b, g, gn);
    if (b->bad) return "out of memory";
    loads = rd32(g + H_LOADS); nl = rd32(g + H_LOADS + 4);
    for (i = 0; i < nl; i++) {                                 /* Corn's character always, not only in the crew */
        uint32_t at = loads + i * LOAD_SIZE;
        if (at + LOAD_SIZE > gn) { i = nl; break; }
        if (rd32(g + at) == 2 && (rd32(g + at + 4) == 0x80000101u || rd32(g + at + 4) == 0x101u)) {
            wr32(b->d + at + 4, 0x101u);
            break;
        }
    }
    if (i >= nl) return "mssn0900.bin does not load Corn's character";
    lists = rd32(g + H_CREW); nlists = rd32(g + H_CREW + 4);
    if (lists && nlists <= 8 && lists + 8 * nlists <= gn)     /* his crew spot skipped: one Corn, the Tower's */
        for (k = 0; k < nlists; k++) {
            uint32_t at = rd32(g + lists + 8 * k), n = rd32(g + lists + 8 * k + 4);
            if (!at || n > 64 || at + n * CREW_SIZE > gn) continue;
            for (i = 0; i < n; i++)
                if (rd32(g + at + i * CREW_SIZE) == 1 && rd32(g + at + i * CREW_SIZE + 4) == 0)
                    wr32(b->d + at + i * CREW_SIZE + 4, 2);
        }
    if (!rd32(g + H_TALKS + 4)) return "mssn0900.bin has no talk points";
    wr32(point + 0x168, b_add(b, person, PERSON_SIZE));
    wr32(point + 0x16C, 1);
    k = b_grow(b, H_TALKS, point, 1, TALK_SIZE);
    { uint32_t a[2] = { k, 0 };
      b_record(b, rec, OP_PLACE, a, 2, NULL, 0, NULL, 0);
      b_grow(b, H_START, rec, 1, RECORD_SIZE); }
    { uint32_t a[2] = { 0, k }, cs[2] = { flagw(F_QUESTION_LOADED, 1), flagw(F_STATUS_LOADED, 1) }, ss[1] = { flagw(F_TALKED, 1) };
      b_record(b, rec, OP_TALKED, a, 2, cs, 2, ss, 1);
      b_grow(b, H_TESTS, rec, 1, RECORD_SIZE); }
    { uint32_t a1[1] = { QUESTION_TALK }, c1[1] = { flagw(F_QUESTION_LOADED, 0) }, s1[1] = { flagw(F_QUESTION_LOADED, 1) };
      uint32_t a2[1] = { STATUS_TALK }, c2[1] = { flagw(F_STATUS_LOADED, 0) }, s2[1] = { flagw(F_STATUS_LOADED, 1) };
      b_record(b, rec, OP_LOAD_TALK, a1, 1, c1, 1, s1, 1);
      b_record(b, rec + RECORD_SIZE, OP_LOAD_TALK, a2, 1, c2, 1, s2, 1);
      b_grow(b, H_LOADING, rec, 2, RECORD_SIZE); }
    { uint32_t a1[2] = { QUESTION_TALK, k }, c1[2] = { flagw(F_TALKED, 1), flagw(F_TOWER_OPEN, 1) },
               s1[2] = { flagw(F_TALKED, 0), flagw(F_ASKED, 1) };
      uint32_t a2[2] = { STATUS_TALK, k }, c2[2] = { flagw(F_TALKED, 1), flagw(F_TOWER_OPEN, 0) }, s2[1] = { flagw(F_TALKED, 0) };
      b_record(b, rec, OP_TALK, a1, 2, c1, 2, s1, 2);
      b_record(b, rec + RECORD_SIZE, OP_TALK, a2, 2, c2, 2, s2, 1);
      b_grow(b, H_EVENTS, rec, 2, RECORD_SIZE); }
    return b->bad ? "out of memory" : NULL;
}

/* ---- the files as the game reads them ------------------------------------------------------- */
enum { VF_TE001, VF_TE005, VF_TE006, VF_GARAGE, VF_MISC, VF_COUNT, VF_TAPES = VF_COUNT + 1 };
static const char *const k_vf_tail[VF_COUNT] = {
    "\\media\\event\\talkevent\\te001.bin", "\\media\\event\\talkevent\\te005.bin",
    "\\media\\event\\talkevent\\te006.bin", "\\media\\mission\\mssn0900.bin", "\\media\\misc\\misc.dat",
};
static const char *const k_vf_disc[VF_COUNT] = {
    "Media\\Event\\TalkEvent\\TE001.bin", "Media\\Event\\TalkEvent\\TE005.bin",
    "Media\\Event\\TalkEvent\\TE006.bin", "Media\\Mission\\mssn0900.bin", "Media\\Misc\\Misc.dat",
};
static struct { uint8_t *data; uint32_t len; } g_vf[VF_COUNT];   /* this file's version; len 0 = the game's own */
static uint32_t g_cache_need[VF_COUNT];                               /* the cache copy must be at least this big */

static void vf_set(int id, const uint8_t *data, uint32_t len)
{
    uint8_t *old = NULL, *copy = NULL;
    if (len) {
        copy = (uint8_t *)malloc(len);
        if (!copy) return;
        memcpy(copy, data, len);
    }
    lock();
    old = g_vf[id].data;
    g_vf[id].data = copy;
    g_vf[id].len = len;
    unlock();
    free(old);
}

static int lines_differ(const char *const *a, const char *const *b, int n)
{
    int i;
    for (i = 0; i < n; i++)
        if (strcmp(a[i] ? a[i] : "", b[i] ? b[i] : "")) return 1;
    return 0;
}

void rando_talk_corn_pages(const char *const lines[8])
{
    uint8_t out[2048];
    uint32_t n;
    if (!lines) { vf_set(VF_TE001, NULL, 0); return; }
    n = build_pages(out, sizeof out, lines);
    if (n && n <= 1024) vf_set(VF_TE001, out, n);
    else fprintf(stderr, "[RANDO] Corn's words could not be built (TE001 not read or not as expected)\n");
}

void rando_talk_corn_question(const char *const lines[6])
{
    uint8_t out[2048];
    uint32_t n = build_question(out, sizeof out, lines);
    if (n && n <= 1024) vf_set(VF_TE001, out, n);
    else fprintf(stderr, "[RANDO] Corn's question could not be built (TE124 / TE001 not read or not as expected)\n");
}

void rando_talk_garage_question(const char *const lines[6])
{
    uint8_t out[2048];
    uint32_t n = build_question(out, sizeof out, lines);
    if (n && n <= 1024) vf_set(VF_TE005, out, n);
}

void rando_talk_garage_status(const char *const lines[8])
{
    static const char *shown[8];
    static char keep[8][MAX_LINE + 1];
    uint8_t out[2048];
    uint32_t n;
    int i;
    if (shown[0] && !lines_differ(lines, shown, 8)) return;
    n = build_pages(out, sizeof out, lines);
    if (!n || n > 1024) return;
    vf_set(VF_TE006, out, n);
    for (i = 0; i < 8; i++) { snprintf(keep[i], sizeof keep[i], "%s", lines[i] ? lines[i] : ""); shown[i] = keep[i]; }
}

void rando_talk_corn_intro(const char *start_area)
{
    char area[MAX_LINE + 2];
    if (start_area && start_area[0]) {
        const char *lines[8] = {
            "Welcome to the GG's Garage. Heads up,", "the rest of Tokyo-to is locked down.",
            "Areas open when their Unlock items", "show up. The one open right now is",
            area, "Skate into a locked one and I'll",
            "send you right back here. Got it?", "Good luck, kid!",
        };
        snprintf(area, sizeof area, "%.36s.", start_area);
        rando_talk_corn_pages(lines);
    } else {
        const char *lines[8] = {
            "Welcome to the GG's Garage. Heads up,", "the rest of Tokyo-to is locked down.",
            "Areas open when their Unlock items", "show up out there in the city.",
            "Skate into a locked one and I'll", "send you right back here.",
            "Got it? Good luck, kid!", "Now go tag something.",
        };
        rando_talk_corn_pages(lines);
    }
}

/* talk.bounce_pages */
void rando_talk_corn_bounce(const char *area, int tower)
{
    char place[MAX_LINE + 8];
    size_t n = strlen(area);
    const char *lines[8] = {
        "Yo, hold up! You can't go to", place,
        tower ? "Gouji's Tower is sealed until you've" : "That place stays locked until its",
        tower ? "got its Unlock item and enough Souls." : "Unlock item turns up somewhere.",
        "Keep skating, find it, and I'll let", "you right on through.",
        "For now the whole Garage is yours.", "Go tag something!",
    };
    snprintf(place, sizeof place, n + 5 <= MAX_LINE ? "%s yet." : n + 1 <= MAX_LINE ? "%s." : "%s", area);
    rando_talk_corn_pages(lines);
}

/* talk.tower_question / DECLINES: where 0 = Corn's own question (mission 1:1, TE001) with him waiting in the Garage,
 * 1 = asked in the Garage (TE005), 2 = his own question when he cannot stand in the Garage (TE001) */
void rando_talk_tower_question(int where)
{
    static const char *const no[3][2] = {
        { "No sweat. I'll be here in the Garage.", "Talk to me again to hit the Tower." },
        { "No sweat. Whenever you're ready,", "talk to me again to hit the Tower." },
        { "No sweat. Take your time.", "Gouji's Tower isn't going anywhere." },
    };
    const char *lines[6] = {
        "Yo! Gouji's Tower is open for you.", "You ready to take him down?",
        "Then get up there and take Gouji", "down! Tokyo-to is counting on you!",
        no[where < 0 || where > 2 ? 2 : where][0], no[where < 0 || where > 2 ? 2 : where][1],
    };
    if (where == 1) rando_talk_garage_question(lines); else rando_talk_corn_question(lines);
}

/* talk.tower_status_pages: what the Tower still needs, at most four short lines */
void rando_talk_tower_status(const char *const missing[], int n)
{
    const char *mid[4];
    int k = 0, i;
    for (i = 0; i < n && k < 4; i++)
        if (missing[i] && missing[i][0]) mid[k++] = missing[i];
    if (!k) {
        const char *lines[8] = {
            "Hold up, Gouji's Tower just opened!", "Talk to me again in a second.",
            "I've got something to ask you,", "so don't go too far.",
            "Keep it moving out there.", "Tokyo-to is counting on you.",
            "Catch you in a sec.", "Now go tag something!",
        };
        rando_talk_garage_status(lines);
        return;
    }
    if (k % 2) mid[k++] = "That's everything on the list.";
    if (k == 2) { mid[2] = "Keep skating and tagging,"; mid[3] = "it'll all come together."; k = 4; }
    {
        const char *lines[8] = {
            "Gouji's Tower is still sealed.", "Here's what you're still missing:",
            mid[0], mid[1], mid[2], mid[3],
            "Come talk to me again once", "you've got it all. Good luck!",
        };
        rando_talk_garage_status(lines);
    }
}

/* talk.jet_status_pages: the Jet Ranks goal (jets / ready -1 = not known) */
void rando_talk_jet_status(int jets, int needed, int ready)
{
    char a[64], b[64], c[64];
    if (jets >= 0 && needed && jets >= needed) {
        const char *lines[8] = { a, "That's the whole goal, done.", "Tokyo-to's never seen skating", "like that. Respect.",
                                 "Keep skating if you want.", "The city's all yours now.", "Catch you around!", "Now go tag something!" };
        snprintf(a, sizeof a, "%d Jet ranks! You did it, kid.", jets);
        rando_talk_garage_status(lines);
        return;
    }
    if (jets >= 0) snprintf(b, sizeof b, "Test Runs. You've got %d of %d.", jets, needed);
    else snprintf(b, sizeof b, "Test Runs. You need %d of them.", needed);
    if (ready > 0) snprintf(c, sizeof c, "Test Runs are ready in %d area%s.", ready, ready == 1 ? "" : "s");
    {
        const char *lines[8] = {
            "Your goal: Jet ranks on Roboy's", b,
            "Roboy opens an area's Test Runs", "once you've got all its Souls.",
            ready > 0 ? c : "No area is ready for them yet.", ready > 0 ? "Go talk to Roboy about 'em!" : "Grab every Soul in one first.",
            "Get Jet on enough of them and", "you're done. Good luck, kid!",
        };
        rando_talk_garage_status(lines);
    }
}

int rando_talk_garage_ready(void)
{
    int ok;
    lock();
    ok = g_vf[VF_GARAGE].len && g_vf[VF_TE005].len && g_vf[VF_TE006].len;
    unlock();
    return ok;
}

/* ---- the file bridge's hooks ------------------------------------------------------------------ */
#define OPEN_MAX 16
static struct { uint32_t token; int id; int64_t pos; int serving; } g_open[OPEN_MAX];
static int g_garage_on = 1;     /* 0 while the loaded save belongs to another seed: the Garage stays the game's own */
static int g_tapes_on;          /* Mystery Tape items: the area missions number their tape 13 + N */

void rando_talk_tapes(int on) { __atomic_store_n(&g_tapes_on, on ? 1 : 0, __ATOMIC_RELEASE); }

/* garage.build_tape_mission, in the read buffer: each tape of the mission's tape table (header +0x10C offset, +0x110
 * count, 16 bytes each, the number at +12) numbered 13 + N. Returns how many. */
static int patch_tapes(uint8_t *b, uint32_t len)
{
    uint32_t at, n, k;
    int done = 0;
    if (len < 0x1A0) return 0;
    at = rd32(b + 0x10C);
    n = rd32(b + 0x110);
    if (!n || n > 16 || !at || at + n * 16u > len) return 0;
    for (k = 0; k < n; k++) {
        uint32_t num = rd32(b + at + 16u * k + 12u);
        if (num < 13) { wr32(b + at + 16u * k + 12u, 13u + num); done++; }
    }
    return done;
}

void rando_talk_garage_enable(int on) { __atomic_store_n(&g_garage_on, on ? 1 : 0, __ATOMIC_RELEASE); }

static int ends_with_ci(const char *s, size_t n, const char *tail)
{
    size_t t = strlen(tail), i;
    if (n < t) return 0;
    for (i = 0; i < t; i++) {
        char a = s[n - t + i];
        if (a >= 'A' && a <= 'Z') a = (char)(a + 32);
        if (a == '/') a = '\\';
        if (a != tail[i]) return 0;
    }
    return 1;
}

/* The cache drive: Z:, or the partition device behind it. The disc (D:, CdRom) is left alone. */
static int on_cache_drive(const char *s, size_t n)
{
    return (n > 2 && (s[0] == 'Z' || s[0] == 'z') && s[1] == ':')
        || (n > 28 && !strncmp(s, "\\Device\\Harddisk0\\Partition5", 28));
}

/* a free-skate area mission: ...\media\mission\mssn09NN.bin (not the Garage, mssn0900) */
static int is_area_mission(const char *s, size_t n)
{
    const char *t;
    if (n < 27 || !ends_with_ci(s, n - 12, "\\media\\mission\\")) return 0;
    t = s + n - 12;
    return (t[0] == 'm' || t[0] == 'M') && !strncmp(t + 1, "ssn09", 5) && t[6] >= '0' && t[6] <= '9' && t[7] >= '0'
        && t[7] <= '9' && !(t[6] == '0' && t[7] == '0') && ends_with_ci(s, n, ".bin");
}

static void misc_prepare(void);
void rando_file_open(uint32_t token, const char *path, uint32_t len)
{
    int i, id;
    if (!path || !token) return;
    misc_prepare();                                             /* once, before the game reaches Misc.dat */
    if (rando_graffiti_open(token, path, len)) {                /* a graffiti design (rando_graffiti.c) */
        lock();
        for (i = 0; i < OPEN_MAX; i++)
            if (g_open[i].token == token) g_open[i].token = 0;  /* a token reused without a close we saw */
        unlock();
        return;
    }
    for (id = 0; id < VF_COUNT; id++)
        if (ends_with_ci(path, len, k_vf_tail[id])) break;
    if (id == VF_COUNT && is_area_mission(path, len)) id = VF_TAPES;
    if (id == VF_COUNT || !on_cache_drive(path, len)) return;
    if (id == VF_TAPES && !__atomic_load_n(&g_tapes_on, __ATOMIC_ACQUIRE)) return;
    if (id != VF_TE001 && id != VF_MISC && !__atomic_load_n(&g_garage_on, __ATOMIC_ACQUIRE)) return;
    lock();
    for (i = 0; i < OPEN_MAX; i++)
        if (g_open[i].token == token) g_open[i].token = 0;      /* a token reused without a close we saw */
    for (i = 0; i < OPEN_MAX; i++)
        if (!g_open[i].token) { g_open[i].token = token; g_open[i].id = id; g_open[i].pos = 0; g_open[i].serving = 0; break; }
    unlock();
}

void rando_file_read(uint32_t token, int64_t pos, void *buf, uint32_t got)
{
    int i, hit = -1, id = 0, served = 0;
    int64_t at = 0;
    uint32_t len = 0;
    if (!token || !buf || !got) return;
    if (rando_graffiti_read(token, pos, buf, got)) return;
    lock();
    for (i = 0; i < OPEN_MAX; i++)
        if (g_open[i].token == token) { hit = i; break; }
    if (hit >= 0 && g_open[hit].id == VF_TAPES) {
        int64_t first = pos >= 0 ? pos : g_open[hit].pos;
        g_open[hit].pos = first + got;
        unlock();
        if (first == 0) {
            int n = patch_tapes((uint8_t *)buf, got);
            if (n) fprintf(stderr, "[RANDO] an area mission's Mystery Tape numbered 13 + N (%d)\n", n);
        }
        return;
    }
    if (hit >= 0) {
        id = g_open[hit].id;
        at = pos >= 0 ? pos : g_open[hit].pos;
        g_open[hit].pos = at + got;
        len = g_vf[id].len;
        if (len && at == 0 && got >= len) g_open[hit].serving = 1;   /* the whole version fits in what the file holds */
        if (len && g_open[hit].serving) {
            uint8_t *b = (uint8_t *)buf;
            uint32_t k = at < (int64_t)len ? (uint32_t)((int64_t)len - at) : 0;
            if (k > got) k = got;
            if (k) memcpy(b, g_vf[id].data + at, k);
            memset(b + k, 0, got - k);
            served = 1;
        }
    }
    unlock();
    if (hit < 0) return;
    if (served && at == 0)
        fprintf(stderr, "[RANDO] %s: the fork's version (%u bytes) in a read of %u\n", k_vf_disc[id], len, got);
    else if (len && at == 0)
        fprintf(stderr, "[RANDO] %s: the game's own (its cache copy, %u bytes, is smaller than the fork's %u)\n",
                k_vf_disc[id], got, len);
}

void rando_file_close(uint32_t token)
{
    int i;
    if (!token) return;
    rando_graffiti_close(token);
    lock();
    for (i = 0; i < OPEN_MAX; i++)
        if (g_open[i].token == token) g_open[i].token = 0;
    unlock();
}

/* ---- reading the disc, the cache copies ------------------------------------------------------- */
#ifdef RANDO_NATIVE_TEST
/* tests: the game's files from a folder (RANDO_TEST_MEDIA), no cache copies */
static int read_disc(const char *rel, Blob *out)
{
    char p[600];
    const char *dir = getenv("RANDO_TEST_MEDIA");
    const char *name = strrchr(rel, '\\');
    FILE *f;
    long n;
    snprintf(p, sizeof p, "%s/%s", dir ? dir : ".", name ? name + 1 : rel);
    f = fopen(p, "rb");
    if (!f) return 0;
    fseek(f, 0, SEEK_END); n = ftell(f); fseek(f, 0, SEEK_SET);
    out->data = (uint8_t *)malloc((size_t)n);
    out->size = (uint32_t)n;
    if (!out->data || fread(out->data, 1, (size_t)n, f) != (size_t)n) { fclose(f); free(out->data); out->data = NULL; return 0; }
    fclose(f);
    return 1;
}
static void cache_copy(int id) { (void)id; }
static void cache_copy_rel(const char *rel, uint32_t need) { (void)rel; (void)need; }
#else
#include "platform/xbox_winnt.h"
#if defined(_WIN32)
typedef WCHAR host_char;
#define HOST_FOPEN(p, m) _wfopen(p, L##m)
#else
typedef char host_char;
#define HOST_FOPEN(p, m) fopen(p, m)
#include <sys/stat.h>
#endif
BOOL xbox_translate_path(const char *xbox_path, host_char *host_path_buf, DWORD buf_size);
static uint32_t padded_size(uint32_t n) { return (n + SECTOR - 1) / SECTOR * SECTOR; }

static int read_host(const host_char *path, Blob *out)
{
    FILE *f = HOST_FOPEN(path, "rb");
    long n;
    if (!f) return 0;
    fseek(f, 0, SEEK_END); n = ftell(f); fseek(f, 0, SEEK_SET);
    if (n <= 0 || n > (8L << 20)) { fclose(f); return 0; }
    out->data = (uint8_t *)malloc((size_t)n);
    out->size = (uint32_t)n;
    if (!out->data || fread(out->data, 1, (size_t)n, f) != (size_t)n) { fclose(f); free(out->data); out->data = NULL; return 0; }
    fclose(f);
    return 1;
}

static int read_disc(const char *rel, Blob *out)
{
    char x[300];
    host_char p[MAX_PATH];
    snprintf(x, sizeof x, "D:\\%s", rel);
    return xbox_translate_path(x, p, MAX_PATH) && read_host(p, out);
}

static void make_dirs(host_char *path)
{
    size_t i;
    for (i = 1; path[i]; i++) {
        host_char c;
        if (path[i] != '\\' && path[i] != '/') continue;
        if (path[i - 1] == '\\' || path[i - 1] == '/' || path[i - 1] == ':') continue;
        c = path[i];
        path[i] = 0;
#if defined(_WIN32)
        CreateDirectoryW(path, NULL);
#else
        mkdir(path, 0755);
#endif
        path[i] = c;
    }
}

/* The cache copy of file `id`: written as the game writes it when missing, padded with more zeros when it is smaller
 * than g_cache_need (the Garage: Corn's version is longer). Its bytes stay the game's own. */
static void cache_copy_rel(const char *rel, uint32_t need);
static void cache_copy(int id) { cache_copy_rel(k_vf_disc[id], g_cache_need[id]); }

static void cache_copy_rel(const char *rel, uint32_t need)
{
    char x[300];
    host_char p[MAX_PATH], marker[MAX_PATH + 2];
    Blob disc = { 0, 0 };
    FILE *f;
    long have = -1;
    uint32_t want;
    size_t i;
    uint8_t *data;
    snprintf(x, sizeof x, "\\Device\\Harddisk0\\Partition5\\%s", rel);
    if (!xbox_translate_path(x, p, MAX_PATH)) return;
    for (i = 0; p[i] && i < MAX_PATH - 1; i++) marker[i] = p[i];
    marker[i++] = '~';
    marker[i] = 0;
    f = HOST_FOPEN(marker, "rb");
    if (f) { fclose(f); return; }                              /* the game is writing it: leave it to the game */
    f = HOST_FOPEN(p, "rb");
    if (f) { fseek(f, 0, SEEK_END); have = ftell(f); fclose(f); }
    if (!read_disc(rel, &disc)) return;
    want = padded_size(disc.size);
    if (need > want) want = padded_size(need);
    if (have >= (long)want) { free(disc.data); return; }       /* there, and big enough */
    data = (uint8_t *)calloc(1, want);
    if (!data) { free(disc.data); return; }
    memcpy(data, disc.data, disc.size);
    free(disc.data);
    make_dirs(p);
    f = HOST_FOPEN(p, "wb");
    if (f) {
        fwrite(data, 1, want, f);
        fclose(f);
        fprintf(stderr, "[RANDO] %s: wrote the game's cache copy (%u bytes%s)\n", rel, want,
                have >= 0 ? ", it was smaller" : "");
    } else fprintf(stderr, "[RANDO] %s: the cache copy could not be written\n", rel);
    free(data);
}
#endif

/* Game thread, once Archipelago is on: read the game's files from the disc, build Corn's Garage, and make sure the
 * cache copies are there. Returns 1 when Corn can stand in the Garage. */
/* A file of the game's disc (e.g. "Media\\Font\\jetfont.dat"), read whole: 1 with *data (malloc'd) and *size. */
int rando_read_game_file(const char *rel, uint8_t **data, uint32_t *size)
{
    Blob b = { 0, 0 };
    if (!read_disc(rel, &b)) return 0;
    *data = b.data;
    *size = b.size;
    return 1;
}

int rando_talk_init(void)
{
    static int done, garage_ok;
    Build b = { 0, 0, 0, 0 };
    const char *why;
    int id;
    if (done) return garage_ok;
    done = 1;
    read_disc("Media\\Event\\TalkEvent\\TE001.bin", &g_te001);
    read_disc("Media\\Event\\TalkEvent\\TE124.bin", &g_te124);
    read_disc("Media\\Mission\\mssn0900.bin", &g_garage_disc);
    read_disc("Media\\Mission\\mssn0101.bin", &g_corn_disc);
    if (!te001_head(&g_te001)) fprintf(stderr, "[RANDO] TE001 could not be read or is not as expected: Corn keeps his words\n");
    why = build_garage(&b);
    if (!why) {                                                /* his two talks first: Corn never stands there without them */
        const char *unknown[1] = { "Item: " "Gouji's Tower Unlock" };
        rando_talk_tower_question(1);
        rando_talk_tower_status(unknown, 1);
        if (!g_vf[VF_TE005].len || !g_vf[VF_TE006].len) why = "his talks could not be built (TE001 / TE124 not as expected)";
    }
    if (!why) {
        g_cache_need[VF_GARAGE] = b.n;
        vf_set(VF_GARAGE, b.d, b.n);
        garage_ok = 1;
        fprintf(stderr, "[RANDO] the free-skate Garage with Corn: %u bytes (the game's %u)\n", b.n, g_garage_disc.size);
    } else fprintf(stderr, "[RANDO] Corn cannot stand in the free-skate Garage: %s\n", why);
    free(b.d);
    for (id = 0; id < VF_COUNT; id++)
        if (id != VF_GARAGE || garage_ok) cache_copy(id);
    {   /* the free-skate area missions that place a Mystery Tape: their cache copies, as the game writes them */
        int k, tapes = 0;
        for (k = 1; k < 100; k++) {
            char rel[64];
            Blob m = { 0, 0 };
            snprintf(rel, sizeof rel, "Media\\Mission\\mssn09%02d.bin", k);
            if (!read_disc(rel, &m)) continue;
            if (m.size >= 0x1A0 && rd32(m.data + 0x110) && rd32(m.data + 0x110) <= 16) { cache_copy_rel(rel, 0); tapes++; }
            free(m.data);
        }
        fprintf(stderr, "[RANDO] %d free-skate missions place a Mystery Tape\n", tapes);
    }
    return garage_ok;
}

/* The Graffiti Soul as an Archipelago item: Misc.dat with its body swapped (rando_soul.c), made at the first file the
 * game opens (start-up, before it reads Misc.dat), and its cache copy made big enough for it (the game reads the whole
 * file into a buffer of the copy's size). Another thread opening a file meanwhile waits for it. */
static void misc_prepare(void)
{
    static int state;                                           /* 0 not yet, 1 being made, 2 done */
    Blob disc = { 0, 0 };
    uint8_t *v = NULL;
    uint32_t n = 0;
    int expect = 0;
    if (__atomic_load_n(&state, __ATOMIC_ACQUIRE) == 2) return;
    if (!__atomic_compare_exchange_n(&state, &expect, 1, 0, __ATOMIC_ACQ_REL, __ATOMIC_ACQUIRE)) {
        while (__atomic_load_n(&state, __ATOMIC_ACQUIRE) != 2) { }
        return;
    }
    if (getenv("JSRF_MISC_AS_IS")) {                            /* test only: the cache copy as it is */
        fprintf(stderr, "[RANDO] Misc.dat: the cache copy as it is (JSRF_MISC_AS_IS)\n");
        __atomic_store_n(&state, 2, __ATOMIC_RELEASE);
        return;
    }
    if (read_disc(k_vf_disc[VF_MISC], &disc) && rando_soul_misc(disc.data, disc.size, &v, &n)) {
        g_cache_need[VF_MISC] = n;
        vf_set(VF_MISC, v, n);
        cache_copy(VF_MISC);
        fprintf(stderr, "[RANDO] the Graffiti Soul and the Mystery Tape as Archipelago items: Misc.dat %u bytes (the game's %u)\n", n, disc.size);
    } else fprintf(stderr, "[RANDO] the Graffiti Soul stays the game's own (Misc.dat could not be read or changed)\n");
    free(v);
    free(disc.data);
    __atomic_store_n(&state, 2, __ATOMIC_RELEASE);
}

/* Game thread, when a level changes: a cache copy the game wrote again (after a "~" marker) may be too small now. */
void rando_talk_verify(void)
{
    int id;
    for (id = 0; id < VF_COUNT; id++)
        if (g_cache_need[id]) cache_copy(id);
}
