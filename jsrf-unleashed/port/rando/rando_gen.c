/*
 * rando_gen.c -- Archipelago fork: the in-game randomizer (rando_gen.h).
 *
 * A seed is made the way the apworld makes a JSRF slot when it is the only game:
 *  - the locations (create_regions): every Graffiti Soul, and Street Challenges, Mystery Tapes, tag spots, character
 *    unlocks, rival battles and Jet ranks as their options say (a starting character's unlock is never a location);
 *  - the items (create_items): the other areas' Unlocks, Gouji's Tower Unlock, the 13 Mystery Tape items when tapes are
 *    on, the characters you don't start with, Graffiti Souls, then traps (Traps By, Trap Mix), Hint Points (for the
 *    tracker's offline hints, rando_local.c) and refills. Death Link is off (it needs other players);
 *  - the placement: Archipelago's assumed fill. The progression items (Unlocks, the Tower Unlock, tapes, souls) go one at a
 *    time, each into an empty location reachable with every progression item not placed yet, so the seed can always be
 *    finished and every location reached (accessibility full); the rest goes anywhere.
 * The logic is the tracker's (rando_track.c, from the apworld's set_rules through gen_tables.py): an area needs its
 * Unlock and a way in from the Garage, a soul its extra areas, a Street Challenge its area's tape item, a Test Run (Jet
 * ranks, the Test Run characters) its area's souls and tape; Gouji's Tower its Unlock, Shibuya Terminal and the Tower's
 * requirements (souls, tag spots, Street Challenges); the Jet Ranks goal that many Test Runs.
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include "rando/rando.h"
#include "rando/rando_gen.h"
#include "rando/rando_track.h"

#define TRAP_KINDS 7
#define FILL_TRIES 30

/* ---- random numbers: xoshiro256**, seeded with splitmix64 ---- */
typedef struct { uint64_t s[4]; } Rng;
static uint64_t splitmix(uint64_t *x)
{
    uint64_t z = (*x += 0x9E3779B97F4A7C15ull);
    z = (z ^ (z >> 30)) * 0xBF58476D1CE4E5B9ull;
    z = (z ^ (z >> 27)) * 0x94D049BB133111EBull;
    return z ^ (z >> 31);
}
static void rng_seed(Rng *r, uint64_t seed) { int i; for (i = 0; i < 4; i++) r->s[i] = splitmix(&seed); }
static uint64_t rotl(uint64_t x, int k) { return (x << k) | (x >> (64 - k)); }
static uint64_t rng_next(Rng *r)
{
    uint64_t *s = r->s, out = rotl(s[1] * 5, 7) * 9, t = s[1] << 17;
    s[2] ^= s[0]; s[3] ^= s[1]; s[1] ^= s[2]; s[0] ^= s[3]; s[2] ^= t; s[3] = rotl(s[3], 45);
    return out;
}
static int rng_below(Rng *r, int n)          /* 0..n-1, n > 0 */
{
    uint64_t lim = UINT64_MAX - UINT64_MAX % (uint64_t)n, x;
    do x = rng_next(r); while (x >= lim);
    return (int)(x % (uint64_t)n);
}
static void shuffle64(Rng *r, int64_t *a, int n)
{
    int i;
    for (i = n - 1; i > 0; i--) { int j = rng_below(r, i + 1); int64_t t = a[i]; a[i] = a[j]; a[j] = t; }
}
static void shuffle_int(Rng *r, int *a, int n)
{
    int i;
    for (i = n - 1; i > 0; i--) { int j = rng_below(r, i + 1); int t = a[i]; a[i] = a[j]; a[j] = t; }
}

/* ---- items ---- */
const RandoItem *rando_gen_item(int64_t id)
{
    size_t i;
    for (i = 0; i < RANDO_ITEMS; i++) if (k_rando_items[i].item == id) return &k_rando_items[i];
    return NULL;
}
static int64_t item_of(int kind, int arg)
{
    size_t i;
    for (i = 0; i < RANDO_ITEMS; i++)
        if (k_rando_items[i].kind == kind && (kind != RANDO_ITEM_AREA && kind != RANDO_ITEM_CHAR && kind != RANDO_ITEM_TAPE
                                              && kind != RANDO_ITEM_TRAP ? 1 : k_rando_items[i].arg == arg))
            return k_rando_items[i].item;
    return 0;
}
static int is_progression(int64_t id)
{
    const RandoItem *k = rando_gen_item(id);
    return k && (k->kind == RANDO_ITEM_AREA || k->kind == RANDO_ITEM_TOWER || k->kind == RANDO_ITEM_TAPE
                 || k->kind == RANDO_ITEM_SOUL);
}

/* ---- the logic ---- */
typedef struct { uint16_t unlocked, tapes; int tower, souls; } State;
static void collect(State *st, int64_t id)
{
    const RandoItem *k = rando_gen_item(id);
    if (!k) return;
    switch (k->kind) {
    case RANDO_ITEM_AREA: st->unlocked |= (uint16_t)(1u << k->arg); break;
    case RANDO_ITEM_TAPE: st->tapes |= (uint16_t)(1u << k->arg); break;
    case RANDO_ITEM_TOWER: st->tower = 1; break;
    case RANDO_ITEM_SOUL: st->souls++; break;
    default: break;
    }
}
static int loc_ok(const RandoGenSeed *s, int i, const State *st, uint16_t reach)
{
    return rando_track_why(i, reach, st->unlocked, st->tapes, s->opt[RANDO_O_INCLUDE_MYSTERY_TAPES] != 0) == 0;
}
/* how many locations of a kind (any, check or not) are open: the Tower's tag spots and Street Challenges, the Jet Ranks
   goal's Test Runs */
static int count_open(const RandoGenSeed *s, int kind, const State *st, uint16_t reach)
{
    size_t i;
    int n = 0;
    for (i = 0; i < RANDO_LOCATIONS; i++)
        if (k_rando_logic[i].kind == kind && loc_ok(s, (int)i, st, reach)) n++;
    return n;
}
static int goal_ok(const RandoGenSeed *s, const State *st, uint16_t reach)
{
    if (s->goal_jets) return count_open(s, RANDO_K_JET, st, reach) >= s->jets_needed;
    if (!(reach >> RANDO_TOWER_PARENT & 1u) || !st->tower) return 0;
    if (s->souls_required && st->souls < s->souls_required) return 0;
    if (s->tags_needed && count_open(s, RANDO_K_TAG, st, reach) < s->tags_needed) return 0;
    if (s->challenges_needed && count_open(s, RANDO_K_CHALLENGE, st, reach) < s->challenges_needed) return 0;
    return 1;
}
/* every location reachable from st, collecting what the seed's placed ones hold (got: reached) */
static uint16_t sweep(const RandoGenSeed *s, const uint8_t *included, State *st, uint8_t *got)
{
    uint16_t reach;
    int grew = 1;
    while (grew) {
        size_t i;
        grew = 0;
        reach = rando_track_reachable(st->unlocked);
        for (i = 0; i < RANDO_LOCATIONS; i++) {
            if (!included[i] || got[i] || !loc_ok(s, (int)i, st, reach)) continue;
            got[i] = 1;
            if (s->item_at[i]) collect(st, s->item_at[i]);
            grew = 1;
        }
    }
    return rando_track_reachable(st->unlocked);
}

/* ---- which locations the options make ---- */
static int char_of_location(int64_t loc, int *recruit)
{
    size_t i;
    for (i = 0; i < RANDO_CHAR_UNLOCKS; i++)
        if (k_rando_char_unlocks[i].location == loc) { *recruit = k_rando_char_unlocks[i].recruit; return k_rando_char_unlocks[i].chr; }
    return -1;
}
static int included(const RandoGenSeed *s, size_t i)
{
    const int *o = s->opt;
    switch (k_rando_logic[i].kind) {
    case RANDO_K_SOUL: return 1;
    case RANDO_K_CHALLENGE: return o[RANDO_O_INCLUDE_STREET_CHALLENGES] != 0;
    case RANDO_K_TAPE: return o[RANDO_O_INCLUDE_MYSTERY_TAPES] != 0;
    case RANDO_K_TAG: return o[RANDO_O_INCLUDE_TAGS] != 0;
    case RANDO_K_RIVAL: return o[RANDO_O_INCLUDE_RIVAL_BATTLES] != 0;
    case RANDO_K_JET: return o[RANDO_O_INCLUDE_JET_RANKS] != 0;
    case RANDO_K_CHARACTER: {
        int recruit = 0, c = char_of_location(k_rando_locations[i].location, &recruit), mode = o[RANDO_O_CHARACTER_UNLOCKS];
        if (c < 0 || (s->start_chars >> c & 1u)) return 0;
        return mode == 2 || (mode == 1 && recruit);
    }
    default: return 0;
    }
}

/* ---- traps (the apworld's trap_shares / trap_counts / _trap_names) ---- */
static void trap_split(Rng *r, int total, int weighting, int *count)
{
    int k;
    memset(count, 0, TRAP_KINDS * sizeof *count);
    if (total <= 0) return;
    if (weighting == 1) {                       /* Random Weights: shares from weights 1-100, none above a third */
        double w[TRAP_KINDS], share[TRAP_KINDS], exact[TRAP_KINDS], sum = 0, cap = 1.0 / 3;
        int held[TRAP_KINDS] = { 0 }, order[TRAP_KINDS], most = (int)(total * cap + 1e-9), base, rest, n = 0, i, j;
        for (k = 0; k < TRAP_KINDS; k++) { w[k] = 1 + rng_below(r, 100); sum += w[k]; }
        for (k = 0; k < TRAP_KINDS; k++) share[k] = w[k] / sum;
        for (;;) {
            int over = 0, nheld = 0;
            double left, free_w = 0;
            for (k = 0; k < TRAP_KINDS; k++) if (!held[k] && share[k] > cap + 1e-9) { held[k] = 1; over = 1; }
            if (!over) break;
            for (k = 0; k < TRAP_KINDS; k++) if (held[k]) nheld++; else free_w += w[k];
            left = 1 - cap * nheld;
            for (k = 0; k < TRAP_KINDS; k++) share[k] = held[k] ? cap : left * w[k] / free_w;
        }
        if (most < 1) most = 1;                 /* most = max(1, int(total * cap)) */
        base = total >= TRAP_KINDS ? 1 : 0;     /* every kind once first, when there are enough */
        rest = total - base * TRAP_KINDS;
        for (k = 0; k < TRAP_KINDS; k++) {      /* count = base + min(most - base, int(exact)) */
            int whole;
            exact[k] = rest * share[k];
            whole = (int)exact[k];
            count[k] = base + (whole < most - base ? whole : most - base);
            n += count[k];
            order[k] = k;
        }
        for (i = 0; i < TRAP_KINDS; i++)        /* largest remainder first, then the larger share */
            for (j = i + 1; j < TRAP_KINDS; j++) {
                int a = order[i], b = order[j];
                double ra = exact[a] - (int)exact[a], rb = exact[b] - (int)exact[b];
                if (rb > ra || (rb == ra && share[b] > share[a])) { order[i] = b; order[j] = a; }
            }
        while (n < total) {
            int added = 0;
            for (i = 0; i < TRAP_KINDS && n < total; i++)
                if (count[order[i]] < most) { count[order[i]]++; n++; added = 1; }
            if (!added) break;
        }
    } else {                                    /* Equal: the same number of each, the few left over to random kinds */
        int pick[TRAP_KINDS], rest = total % TRAP_KINDS;
        for (k = 0; k < TRAP_KINDS; k++) { count[k] = total / TRAP_KINDS; pick[k] = k; }
        shuffle_int(r, pick, TRAP_KINDS);
        for (k = 0; k < rest; k++) count[pick[k]]++;
    }
}

/* ---- options ---- */
static int roll_option(Rng *r, size_t i)
{
    const RandoOption *o = &k_rando_options[i];
    if (i == RANDO_O_STARTING_CHARACTER) return rng_below(r, RANDO_CHAR_CLASSIC);   /* "random": a character, never Classic */
    if (o->kind == RANDO_OPT_RANGE) return o->min + rng_below(r, o->max - o->min + 1);
    return o->choices[rng_below(r, o->nchoices)].value;
}
static int valid_option(size_t i, int v)
{
    const RandoOption *o = &k_rando_options[i];
    int c;
    if (o->kind == RANDO_OPT_RANGE) return v >= o->min && v <= o->max;
    for (c = 0; c < o->nchoices; c++) if (o->choices[c].value == v) return 1;
    return 0;
}

static void say(char *why, size_t n, const char *text) { if (why && n) snprintf(why, n, "%s", text); }

int rando_gen_make(const int *options, uint64_t number, RandoGenSeed *out, char *why, size_t whyn)
{
    static uint8_t inc[RANDO_LOCATIONS], got[RANDO_LOCATIONS];
    static int64_t pool[RANDO_LOCATIONS], prog[RANDO_LOCATIONS];
    static int empty[RANDO_LOCATIONS];
    RandoGenSeed *s = out;
    Rng r;
    size_t i;
    int npool = 0, nprog = 0, nloc = 0, k, room, chars[RANDO_CHAR_COUNT], nchars = 0, wanted, souls, keep, filler_slots,
        traps, try_;
    memset(s, 0, sizeof *s);
    if (!number) {                                  /* a new number: the clock and an address, 1..9999999999 */
        uint64_t x = (uint64_t)time(NULL) * 1000003u ^ (uint64_t)clock() ^ (uint64_t)(uintptr_t)&r;
        number = splitmix(&x) % 9999999999ull + 1;
    }
    s->number = number;
    snprintf(s->name, sizeof s->name, "Offline-%llu", (unsigned long long)number);
    snprintf(s->release, sizeof s->release, "%s", RANDO_RELEASE);
    rng_seed(&r, number);

    /* the options: given, or rolled; Death Link (it needs other players) is off */
    for (i = 0; i < RANDO_OPTIONS; i++) {
        int v = options ? options[i] : k_rando_options[i].def;
        if (v == RANDO_GEN_RANDOM) v = roll_option(&r, i);
        if (!valid_option(i, v)) v = k_rando_options[i].def;
        if (!k_rando_options[i].offline) v = 0;
        s->opt[i] = v;
    }
    /* generate_early */
    {
        int pct = s->opt[RANDO_O_TAGS_NEEDED_PERCENT], need = (RANDO_TAG_TOTAL * pct + 99) / 100;
        s->tags_needed = pct <= 0 ? 0 : need < 1 ? 1 : need > RANDO_TAG_TOTAL ? RANDO_TAG_TOTAL : need;
    }
    s->challenges_needed = s->opt[RANDO_O_CHALLENGES_NEEDED] < RANDO_CHALLENGE_TOTAL ? s->opt[RANDO_O_CHALLENGES_NEEDED]
                                                                                    : RANDO_CHALLENGE_TOTAL;
    s->goal_jets = s->opt[RANDO_O_GOAL] == 1;
    s->jets_needed = !s->goal_jets ? 0 : s->opt[RANDO_O_JET_RANKS_NEEDED] < RANDO_TEST_RUN_TOTAL
                   ? s->opt[RANDO_O_JET_RANKS_NEEDED] : RANDO_TEST_RUN_TOTAL;
    s->start_chars = s->opt[RANDO_O_STARTING_CHARACTER] == RANDO_CHAR_CLASSIC ? RANDO_START_CHARS_DEFAULT
                   : 1u << s->opt[RANDO_O_STARTING_CHARACTER];
    s->start_area = k_rando_start_areas[s->opt[RANDO_O_STARTING_AREA]];

    /* create_regions: the locations */
    for (i = 0; i < RANDO_LOCATIONS; i++) { inc[i] = (uint8_t)included(s, i); nloc += inc[i]; }
    s->nlocations = nloc;

    /* create_items */
    s->start[s->nstart++] = item_of(RANDO_ITEM_AREA, s->start_area);
    for (k = 0; k < RANDO_AREA_COUNT; k++) if (k != s->start_area) pool[npool++] = item_of(RANDO_ITEM_AREA, k);
    pool[npool++] = item_of(RANDO_ITEM_TOWER, 0);
    if (s->opt[RANDO_O_INCLUDE_MYSTERY_TAPES])
        for (k = 0; k < RANDO_AREA_COUNT; k++) pool[npool++] = item_of(RANDO_ITEM_TAPE, k);
    {   /* health and spray can upgrades: 4 and 9 when on, while a slot is left for the rest (fewer, cans first) */
        int health = s->opt[RANDO_O_PROGRESSIVE_HEALTH] ? RANDO_HEALTH_UPGRADES : 0;
        int cans = s->opt[RANDO_O_PROGRESSIVE_SPRAY_CANS] ? RANDO_CAN_UPGRADES : 0, spare = nloc - npool - 1;
        if (spare < 0) spare = 0;
        while (health + cans > spare) { if (cans >= health && cans > 0) cans--; else health--; }
        s->health_upgrades = health;
        s->can_upgrades = cans;
        for (k = 0; k < health; k++) pool[npool++] = item_of(RANDO_ITEM_HEALTH_UP, 0);
        for (k = 0; k < cans; k++) pool[npool++] = item_of(RANDO_ITEM_CANS_UP, 0);
    }
    room = nloc - npool;
    if (room < 1) { say(why, whyn, "No location is left for Graffiti Souls with these options."); return 0; }
    for (k = 0; k < RANDO_CHAR_COUNT; k++) if (!(s->start_chars >> k & 1u)) chars[nchars++] = k;
    shuffle_int(&r, chars, nchars);
    wanted = s->opt[RANDO_O_SOULS_REQUIRED_PERCENT] ? s->opt[RANDO_O_SOULS_IN_POOL] : 0;
    souls = 0;
    if (wanted) { souls = room - nchars < wanted ? room - nchars : wanted; if (souls < 1) souls = 1; }
    keep = room - souls < nchars ? room - souls : nchars;          /* characters that fit; the rest are given at the start */
    s->souls_in_pool = souls;
    if (souls) {
        int need = (souls * s->opt[RANDO_O_SOULS_REQUIRED_PERCENT] + 99) / 100;
        s->souls_required = need < 1 ? 1 : need > souls ? souls : need;
    }
    for (k = keep; k < nchars && s->nstart < RANDO_GEN_START_MAX; k++) s->start[s->nstart++] = item_of(RANDO_ITEM_CHAR, chars[k]);
    for (k = 0; k < keep; k++) pool[npool++] = item_of(RANDO_ITEM_CHAR, chars[k]);
    for (k = 0; k < souls; k++) pool[npool++] = item_of(RANDO_ITEM_SOUL, 0);
    filler_slots = nloc - npool;
    traps = s->opt[RANDO_O_TRAP_MODE] == 1 ? (s->opt[RANDO_O_TRAP_COUNT] < filler_slots ? s->opt[RANDO_O_TRAP_COUNT] : filler_slots)
                                           : (filler_slots * s->opt[RANDO_O_TRAP_PERCENT] + 50) / 100;
    {
        int count[TRAP_KINDS], t, n;
        static const int number_of[TRAP_KINDS] = { 0, 2, 3, 4, 5, 6, 7 };   /* data.TRAP_NUMBERS, in item order */
        trap_split(&r, traps, s->opt[RANDO_O_TRAP_WEIGHTING], count);
        for (t = 0; t < TRAP_KINDS; t++) {
            s->traps[number_of[t]] = count[t];
            for (n = 0; n < count[t]; n++) pool[npool++] = item_of(RANDO_ITEM_TRAP, number_of[t]);
        }
    }
    {   /* Hint Points: Hint Points Items percent of the filler slots left after traps, rounded */
        int n, hints = ((filler_slots - traps) * s->opt[RANDO_O_HINT_POINTS_PERCENT] + 50) / 100;
        s->hint_points_items = hints;
        for (n = 0; n < hints; n++) pool[npool++] = item_of(RANDO_ITEM_HINT_POINTS, 0);
    }
    while (npool < nloc) pool[npool++] = item_of(rng_below(&r, 2) ? RANDO_ITEM_HEALTH : RANDO_ITEM_CANS, 0);

    /* the fill */
    for (try_ = 0; try_ < FILL_TRIES; try_++) {
        int ok = 1, nempty = 0, n;
        memset(s->item_at, 0, sizeof s->item_at);
        nprog = 0;
        for (k = 0; k < npool; k++) if (is_progression(pool[k])) prog[nprog++] = pool[k];
        shuffle64(&r, prog, nprog);
        for (n = nprog - 1; n >= 0 && ok; n--) {   /* the last first: each with every one before it still to come */
            State st;
            uint16_t reach;
            int cand = 0, c = 0;
            memset(&st, 0, sizeof st);
            for (k = 0; k < s->nstart; k++) collect(&st, s->start[k]);
            for (k = 0; k < n; k++) collect(&st, prog[k]);
            memset(got, 0, sizeof got);
            reach = sweep(s, inc, &st, got);
            (void)reach;
            for (i = 0; i < RANDO_LOCATIONS; i++) if (got[i] && !s->item_at[i]) cand++;
            if (!cand) { ok = 0; break; }
            cand = rng_below(&r, cand);
            for (i = 0; i < RANDO_LOCATIONS; i++)
                if (got[i] && !s->item_at[i] && c++ == cand) { s->item_at[i] = prog[n]; break; }
        }
        if (!ok) continue;
        for (i = 0; i < RANDO_LOCATIONS; i++) if (inc[i] && !s->item_at[i]) empty[nempty++] = (int)i;
        shuffle_int(&r, empty, nempty);
        n = 0;
        for (k = 0; k < npool; k++)
            if (!is_progression(pool[k]) && n < nempty) s->item_at[empty[n++]] = pool[k];
        if (n != nempty) { say(why, whyn, "The item pool doesn't match the locations (a bug)."); return 0; }
        if (rando_gen_verify(s, NULL)) return 1;
    }
    say(why, whyn, "No placement could be found that finishes with these options. Try again, or another seed number.");
    return 0;
}

int rando_gen_verify(const RandoGenSeed *s, int *spheres)
{
    static uint8_t inc[RANDO_LOCATIONS], got[RANDO_LOCATIONS], now[RANDO_LOCATIONS];
    State st;
    size_t i;
    int k, rounds = 0, all = 1;
    uint16_t reach;
    memset(&st, 0, sizeof st);
    memset(got, 0, sizeof got);
    for (i = 0; i < RANDO_LOCATIONS; i++) inc[i] = s->item_at[i] != 0;
    for (k = 0; k < s->nstart; k++) collect(&st, s->start[k]);
    for (;;) {                                      /* spheres: everything reachable at the start of a round */
        int n = 0;
        reach = rando_track_reachable(st.unlocked);
        for (i = 0; i < RANDO_LOCATIONS; i++) {
            now[i] = inc[i] && !got[i] && loc_ok(s, (int)i, &st, reach);
            n += now[i];
        }
        if (!n) break;
        for (i = 0; i < RANDO_LOCATIONS; i++) if (now[i]) { got[i] = 1; collect(&st, s->item_at[i]); }
        rounds++;
    }
    reach = rando_track_reachable(st.unlocked);
    for (i = 0; i < RANDO_LOCATIONS; i++) if (inc[i] && !got[i]) all = 0;
    if (spheres) *spheres = rounds;
    return all && goal_ok(s, &st, reach);
}

/* ---- files ---- */
void rando_gen_seed_path(const char *dir, const char *name, char *out, size_t n)
{
    snprintf(out, n, "%s/offline/%s.jsrfseed", dir, name);
}
void rando_gen_spoiler_path(const char *dir, const char *name, char *out, size_t n)
{
    snprintf(out, n, "%s/offline/%s spoiler.txt", dir, name);
}

#ifdef _WIN32
#include <direct.h>
#define MKDIR(p) _mkdir(p)
#else
#include <sys/stat.h>
#define MKDIR(p) mkdir(p, 0755)
#endif

static const char *item_name(int64_t id) { const RandoItem *k = rando_gen_item(id); return k ? k->name : "?"; }
static const char *option_text(const RandoGenSeed *s, size_t i, char *buf, size_t n)
{
    const RandoOption *o = &k_rando_options[i];
    int c;
    if (o->kind == RANDO_OPT_RANGE) { snprintf(buf, n, "%d", s->opt[i]); return buf; }
    for (c = 0; c < o->nchoices; c++) if (o->choices[c].value == s->opt[i]) return o->choices[c].name;
    if (i == RANDO_O_STARTING_CHARACTER && s->opt[i] == RANDO_CHAR_CLASSIC) return "Classic";
    snprintf(buf, n, "%d", s->opt[i]);
    return buf;
}

static void write_spoiler(const RandoGenSeed *s, FILE *f)
{
    static uint8_t got[RANDO_LOCATIONS], now[RANDO_LOCATIONS];
    State st;
    size_t i;
    int k, a, round = 0;
    char buf[32];
    fprintf(f, "JSRF Archipelago offline seed %s (release %s, made in the game)\n\n", s->name, RANDO_RELEASE);
    fprintf(f, "Options:\n");
    for (i = 0; i < RANDO_OPTIONS; i++)
        if (k_rando_options[i].offline) fprintf(f, "  %-36s %s\n", k_rando_options[i].name, option_text(s, i, buf, sizeof buf));
    fprintf(f, "\nGouji's Tower needs: Gouji's Tower Unlock");
    if (s->souls_required) fprintf(f, ", %d of the %d Graffiti Soul items", s->souls_required, s->souls_in_pool);
    if (s->tags_needed) fprintf(f, ", %d tag spots", s->tags_needed);
    if (s->challenges_needed) fprintf(f, ", %d Street Challenges", s->challenges_needed);
    fprintf(f, "\n");
    if (s->goal_jets) fprintf(f, "Goal: Jet ranks on %d Test Runs\n", s->jets_needed);
    fprintf(f, "Locations: %d\n", s->nlocations);
    {
        static const char *const trap_name[8] = { "Spray Can Spill", "", "Leaky Cans", "Backwards Day", "Butterfingers",
                                                  "Speed Limit", "Death's Door", "Auto Boost" };
        int any = 0;
        for (k = 0; k < 8; k++) if (s->traps[k]) { fprintf(f, "%s%s x%d", any ? ", " : "Traps: ", trap_name[k], s->traps[k]); any = 1; }
        if (any) fprintf(f, "\n");
    }
    if (s->hint_points_items)
        fprintf(f, "Hint Points items: %d, each worth %d%% of a hint\n", s->hint_points_items, s->opt[RANDO_O_HINT_POINTS_VALUE]);
    if (s->health_upgrades || s->can_upgrades) {
        int k;
        fprintf(f, "Upgrades:");
        if (s->health_upgrades) {
            fprintf(f, " %d Progressive Health (max health", s->health_upgrades);
            for (k = 0; k <= s->health_upgrades; k++)
                fprintf(f, "%s%d", k ? ", " : " ", rando_capacity(k_rando_health_steps, (int)(sizeof k_rando_health_steps / sizeof k_rando_health_steps[0]),
                                                              RANDO_BASE_HEALTH, k, s->health_upgrades));
            fprintf(f, ")%s", s->can_upgrades ? "," : "");
        }
        if (s->can_upgrades) {
            fprintf(f, " %d Progressive Spray Cans (can capacity", s->can_upgrades);
            for (k = 0; k <= s->can_upgrades; k++)
                fprintf(f, "%s%d", k ? ", " : " ", rando_capacity(k_rando_can_steps, (int)(sizeof k_rando_can_steps / sizeof k_rando_can_steps[0]),
                                                              RANDO_BASE_CANS, k, s->can_upgrades));
            fprintf(f, ")");
        }
        fprintf(f, "\n");
    }
    fprintf(f, "\nYou start with:\n");
    for (k = 0; k < s->nstart; k++) fprintf(f, "  %s\n", item_name(s->start[k]));

    /* the playthrough: the progression items, round by round */
    fprintf(f, "\nPlaythrough (where the Unlocks, the Tower Unlock, the tapes and the souls are, in the order they can be found):\n");
    memset(&st, 0, sizeof st);
    memset(got, 0, sizeof got);
    for (k = 0; k < s->nstart; k++) collect(&st, s->start[k]);
    for (;;) {
        int n = 0, shown = 0;
        uint16_t reach = rando_track_reachable(st.unlocked);
        for (i = 0; i < RANDO_LOCATIONS; i++) {
            now[i] = s->item_at[i] && !got[i] && loc_ok(s, (int)i, &st, reach);
            n += now[i];
        }
        if (!n) break;
        round++;
        for (i = 0; i < RANDO_LOCATIONS; i++) {
            if (!now[i]) continue;
            got[i] = 1;
            collect(&st, s->item_at[i]);
            if (is_progression(s->item_at[i]) && rando_gen_item(s->item_at[i])->kind != RANDO_ITEM_SOUL) {
                if (!shown++) fprintf(f, "  Round %d:\n", round);
                fprintf(f, "    %s: %s\n", k_rando_locations[i].name, item_name(s->item_at[i]));
            }
        }
    }
    /* every location, by area */
    fprintf(f, "\nEvery location:\n");
    for (a = 0; a < RANDO_AREA_COUNT; a++) {
        fprintf(f, "\n%s\n", k_rando_area_names[a]);
        for (i = 0; i < RANDO_LOCATIONS; i++)
            if (s->item_at[i] && k_rando_logic[i].region == a)
                fprintf(f, "  %s: %s\n", k_rando_locations[i].name, item_name(s->item_at[i]));
    }
}

int rando_gen_save(const RandoGenSeed *s, const char *dir, char *why, size_t whyn)
{
    char path[700], tmp[720];
    FILE *f;
    size_t i;
    int k;
    snprintf(path, sizeof path, "%s/offline", dir);
    MKDIR(path);
    rando_gen_seed_path(dir, s->name, path, sizeof path);
    snprintf(tmp, sizeof tmp, "%s.new", path);
    if (!(f = fopen(tmp, "wb"))) { say(why, whyn, "Couldn't write the seed file in the offline folder."); return 0; }
    fprintf(f, "JSRF-OFFLINE\t1\nrelease\t%s\nname\t%s\nnumber\t%llu\n", RANDO_RELEASE, s->name, (unsigned long long)s->number);
    for (i = 0; i < RANDO_OPTIONS; i++) fprintf(f, "option\t%s\t%d\n", k_rando_options[i].key, s->opt[i]);
    fprintf(f, "start_area\t%d\nstart_chars\t%u\nsouls_in_pool\t%d\nsouls_required\t%d\ntags_needed\t%d\n"
               "challenges_needed\t%d\njets_needed\t%d\ngoal_jets\t%d\nhint_points_items\t%d\nhealth_upgrades\t%d\n"
               "can_upgrades\t%d\n", s->start_area,
            (unsigned)s->start_chars, s->souls_in_pool, s->souls_required, s->tags_needed, s->challenges_needed,
            s->jets_needed, s->goal_jets, s->hint_points_items, s->health_upgrades, s->can_upgrades);
    for (k = 0; k < 8; k++) if (s->traps[k]) fprintf(f, "traps\t%d\t%d\n", k, s->traps[k]);
    for (k = 0; k < s->nstart; k++) fprintf(f, "start\t%lld\n", (long long)s->start[k]);
    for (i = 0; i < RANDO_LOCATIONS; i++)
        if (s->item_at[i]) fprintf(f, "place\t%lld\t%lld\n", (long long)k_rando_locations[i].location, (long long)s->item_at[i]);
    if (fclose(f) != 0) { remove(tmp); say(why, whyn, "Couldn't write the seed file in the offline folder."); return 0; }
    remove(path);
    if (rename(tmp, path) != 0) { remove(tmp); say(why, whyn, "Couldn't put the seed file in place."); return 0; }
    rando_gen_spoiler_path(dir, s->name, path, sizeof path);
    if ((f = fopen(path, "wb"))) { write_spoiler(s, f); fclose(f); }
    return 1;
}

int rando_gen_load(const char *path, RandoGenSeed *out, char *why, size_t whyn)
{
    FILE *f = fopen(path, "rb");
    char line[256];
    int first = 1;
    memset(out, 0, sizeof *out);
    if (!f) { say(why, whyn, "The offline seed file is missing."); return 0; }
    for (size_t i = 0; i < RANDO_OPTIONS; i++) out->opt[i] = k_rando_options[i].def;
    while (fgets(line, sizeof line, f)) {
        char *field[4], *p = line;
        int n = 0;
        size_t l = strlen(line);
        while (l && (line[l - 1] == '\n' || line[l - 1] == '\r')) line[--l] = 0;
        while (n < 4) { field[n++] = p; p = strchr(p, '\t'); if (!p) break; *p++ = 0; }
        if (first) {
            first = 0;
            if (strcmp(field[0], "JSRF-OFFLINE") != 0 || n < 2 || atoi(field[1]) != 1) {
                fclose(f);
                say(why, whyn, "That isn't an offline seed file this client can read.");
                return 0;
            }
            continue;
        }
        if (!strcmp(field[0], "name") && n >= 2) snprintf(out->name, sizeof out->name, "%s", field[1]);
        else if (!strcmp(field[0], "release") && n >= 2) snprintf(out->release, sizeof out->release, "%s", field[1]);
        else if (!strcmp(field[0], "number") && n >= 2) out->number = strtoull(field[1], NULL, 10);
        else if (!strcmp(field[0], "option") && n >= 3) {
            for (size_t i = 0; i < RANDO_OPTIONS; i++)
                if (!strcmp(k_rando_options[i].key, field[1])) out->opt[i] = atoi(field[2]);
        }
        else if (!strcmp(field[0], "start_area") && n >= 2) out->start_area = atoi(field[1]);
        else if (!strcmp(field[0], "start_chars") && n >= 2) out->start_chars = (uint32_t)strtoul(field[1], NULL, 10);
        else if (!strcmp(field[0], "souls_in_pool") && n >= 2) out->souls_in_pool = atoi(field[1]);
        else if (!strcmp(field[0], "souls_required") && n >= 2) out->souls_required = atoi(field[1]);
        else if (!strcmp(field[0], "tags_needed") && n >= 2) out->tags_needed = atoi(field[1]);
        else if (!strcmp(field[0], "challenges_needed") && n >= 2) out->challenges_needed = atoi(field[1]);
        else if (!strcmp(field[0], "jets_needed") && n >= 2) out->jets_needed = atoi(field[1]);
        else if (!strcmp(field[0], "goal_jets") && n >= 2) out->goal_jets = atoi(field[1]);
        else if (!strcmp(field[0], "hint_points_items") && n >= 2) out->hint_points_items = atoi(field[1]);
        else if (!strcmp(field[0], "health_upgrades") && n >= 2) out->health_upgrades = atoi(field[1]);
        else if (!strcmp(field[0], "can_upgrades") && n >= 2) out->can_upgrades = atoi(field[1]);
        else if (!strcmp(field[0], "traps") && n >= 3) { int t = atoi(field[1]); if (t >= 0 && t < 8) out->traps[t] = atoi(field[2]); }
        else if (!strcmp(field[0], "start") && n >= 2 && out->nstart < RANDO_GEN_START_MAX)
            out->start[out->nstart++] = strtoll(field[1], NULL, 10);
        else if (!strcmp(field[0], "place") && n >= 3) {
            int64_t loc = strtoll(field[1], NULL, 10);
            for (size_t i = 0; i < RANDO_LOCATIONS; i++)
                if (k_rando_locations[i].location == loc) { if (!out->item_at[i]) out->nlocations++; out->item_at[i] = strtoll(field[2], NULL, 10); break; }
        }
    }
    fclose(f);
    if (!out->name[0] || !out->nlocations) { say(why, whyn, "The offline seed file is incomplete."); return 0; }
    return 1;
}

#ifdef __ANDROID__
#define TRACKER_WHERE "settings > Archipelago > Tracker"
#else
#define TRACKER_WHERE "Archipelago > Tracker, or F4"
#endif
/* an option's help, as the apworld words it, a few words changed for a seed played alone */
void rando_gen_option_help(size_t i, char *out, size_t n)
{
    static const struct { const char *from, *to; } k_words[] = {
        { "shuffled into the multiworld", "shuffled into the seed" },
        { "Tick Random? to have", "Pick Random to have" },
        { " on top of the points Archipelago gives for your checks", " on top of the points your checks earn" },
        { "whatever hint cost the host sets", "whatever a hint costs" },
        { "\n\nThe tracker adds these points to the ones the server gives for your checks. When the server's points alone "
          "can't pay for a hint on one of your own items, the tracker pays the rest from them.", "" },
    };
    const RandoOption *o = &k_rando_options[i];
    char body[1600], *p;
    size_t k, l;
    snprintf(body, sizeof body, "%s", o->desc);
    for (k = 0; k < sizeof k_words / sizeof k_words[0]; k++)
        if ((p = strstr(body, k_words[k].from)) != NULL) {
            char rest[1600];
            snprintf(rest, sizeof rest, "%s", p + strlen(k_words[k].from));
            snprintf(p, sizeof body - (size_t)(p - body), "%s%s", k_words[k].to, rest);
        }
    if (o->kind == RANDO_OPT_RANGE) snprintf(out, n, "%s (%d to %d, %d by default)\n", o->name, o->min, o->max, o->def);
    else snprintf(out, n, "%s\n", o->name);
    l = strlen(out);
    snprintf(out + l, n - l, "%s", body);
    if (!strcmp(k_rando_option_panels[o->panel], "Multiworld")) {
        l = strlen(out);
        snprintf(out + l, n - l, "\n\nPlaying offline, each check earns 1 point and a hint costs 10%% of the seed's "
                 "locations. Ask for hints on the tracker's Hints page (%s).", TRACKER_WHERE);
    }
}

/* ---- the Play Offline window's options, between runs ---- */
static void options_path(const char *dir, char *out, size_t n) { snprintf(out, n, "%s/offline/options.txt", dir); }

void rando_gen_options_load(const char *dir, int *options, char *last, size_t lastn)
{
    char path[600], line[256];
    FILE *f;
    size_t i;
    for (i = 0; i < RANDO_OPTIONS; i++) options[i] = k_rando_options[i].def;
    if (last && lastn) last[0] = 0;
    options_path(dir, path, sizeof path);
    f = fopen(path, "rb");
    if (!f) return;
    while (fgets(line, sizeof line, f)) {
        char *eq = strchr(line, '=');
        size_t l = strlen(line);
        while (l && (line[l - 1] == '\n' || line[l - 1] == '\r' || line[l - 1] == ' ')) line[--l] = 0;
        if (line[0] == '#' || !eq) continue;
        *eq++ = 0;
        if (!strcmp(line, "last")) { if (last && lastn) snprintf(last, lastn, "%s", eq); continue; }
        for (i = 0; i < RANDO_OPTIONS; i++) {
            if (strcmp(line, k_rando_options[i].key) != 0) continue;
            if (!strcmp(eq, "random")) options[i] = RANDO_GEN_RANDOM;
            else {
                char *end;
                long v = strtol(eq, &end, 10);
                if (end != eq && !*end && valid_option(i, (int)v)) options[i] = (int)v;
            }
        }
    }
    fclose(f);
}

int rando_gen_options_save(const char *dir, const int *options, const char *last)
{
    char path[600], tmp[620];
    FILE *f;
    size_t i;
    snprintf(path, sizeof path, "%s/offline", dir);
    MKDIR(path);
    options_path(dir, path, sizeof path);
    snprintf(tmp, sizeof tmp, "%s.new", path);
    f = fopen(tmp, "wb");
    if (!f) return 0;
    fprintf(f, "# Play Offline: the options last used (\"random\" = rolled for each seed) and the seed played last\n");
    for (i = 0; i < RANDO_OPTIONS; i++) {
        if (options[i] == RANDO_GEN_RANDOM) fprintf(f, "%s=random\n", k_rando_options[i].key);
        else fprintf(f, "%s=%d\n", k_rando_options[i].key, options[i]);
    }
    if (last && last[0]) fprintf(f, "last=%s\n", last);
    if (fclose(f) != 0) { remove(tmp); return 0; }
    remove(path);
    return rename(tmp, path) == 0;
}

#ifdef RANDO_GEN_TEST
/* Tests only (forktools/offline/aplogic.py, against Archipelago's own world): the seed these options make (number 1),
 * and the logic with these items. in[i]: location i is in the seed; ok[i]: it is in logic; *goal: the goal is reached;
 * info: souls_in_pool, souls_required, tags_needed, challenges_needed, jets_needed, start_chars, hint_points_items,
 * traps, characters given at the start, characters in the pool, health and spray can upgrades placed. */
int rando_gen_test(const int *options, uint16_t unlocked, uint16_t tapes, int tower, int souls, uint8_t *in, uint8_t *ok,
                   int *goal, int *info)
{
    static RandoGenSeed s;
    State st;
    uint16_t reach;
    size_t i;
    int k, t = 0, start_chars = 0;
    char why[200];
    if (!rando_gen_make(options, 1, &s, why, sizeof why)) return 0;
    st.unlocked = unlocked; st.tapes = tapes; st.tower = tower; st.souls = souls;
    reach = rando_track_reachable(unlocked);
    for (i = 0; i < RANDO_LOCATIONS; i++) { in[i] = s.item_at[i] != 0; ok[i] = (uint8_t)loc_ok(&s, (int)i, &st, reach); }
    *goal = goal_ok(&s, &st, reach);
    for (k = 0; k < 8; k++) t += s.traps[k];
    for (k = 0; k < s.nstart; k++) { const RandoItem *it = rando_gen_item(s.start[k]); if (it && it->kind == RANDO_ITEM_CHAR) start_chars++; }
    info[0] = s.souls_in_pool; info[1] = s.souls_required; info[2] = s.tags_needed; info[3] = s.challenges_needed;
    info[4] = s.jets_needed; info[5] = (int)s.start_chars; info[6] = s.hint_points_items; info[7] = t;
    info[8] = start_chars;
    info[9] = info[10] = info[11] = 0;
    for (i = 0; i < RANDO_LOCATIONS; i++) {
        const RandoItem *it = s.item_at[i] ? rando_gen_item(s.item_at[i]) : NULL;
        if (it && it->kind == RANDO_ITEM_CHAR) info[9]++;
        if (it && it->kind == RANDO_ITEM_HEALTH_UP) info[10]++;
        if (it && it->kind == RANDO_ITEM_CANS_UP) info[11]++;
    }
    return 1;
}
#endif
