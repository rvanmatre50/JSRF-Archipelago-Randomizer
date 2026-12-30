/* Archipelago fork: Play Offline -- a seed made in the game (rando_gen.c) played without a server.
 *
 * This file answers the calls rando_ap.cpp answers with a server (rando.h, rando_track.h), so the rest of the client
 * (rando_checks.c, the tracker, the hints, the glow of the souls) works the same way with no change:
 *   - the item list: the starting items (as Archipelago's starting inventory), then the item at each location checked,
 *     in the order they were checked (as "You found your own ...");
 *   - the slot: team 0, slot 1, the seed's name (so the save marker and the progress file are the seed's own);
 *   - the slot data: the seed's options and Tower needs, as the apworld's fill_slot_data gives them;
 *   - hints, kept here and shown in the tracker: Archipelago's default points (1 for each location checked; a hint costs
 *     10% of the seed's locations, at least 1) plus the Hint Points items found (each Hint Points Value percent of a
 *     hint). A hint names the item's place at once; asking again for an item already hinted or found is free.
 * What it keeps, beside the seed file: <data>/offline/<name> progress.txt (the locations checked, in order, the hints
 * and the points spent, and the goal). archipelago.txt's offline=<name> line says which seed to play. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdint.h>
#include "rando/rando.h"
#include "rando/rando_tables.h"
#include "rando/rando_track.h"
#include "rando/rando_gen.h"
#include "rando/rando_local.h"

#define HINT_COST_PERCENT   10   /* Archipelago's default hint_cost */
#define CHECK_POINTS        1    /* and location_check_points */

static int g_lock;                         /* the tracker reads the hints from its own thread */
static void lock(void) { while (__atomic_exchange_n(&g_lock, 1, __ATOMIC_ACQUIRE)) { } }
static void unlock(void) { __atomic_store_n(&g_lock, 0, __ATOMIC_RELEASE); }

static int g_on;                           /* playing an offline seed */
static RandoGenSeed g_seed;
static char g_progress[700];               /* the progress file */
static uint8_t g_checked[RANDO_LOCATIONS];
static int16_t g_order[RANDO_LOCATIONS];   /* locations checked, in order */
static int g_norder;
static int g_next;                         /* the next item of the list rando_ap_next hands out */
static int g_goal;
static int g_gen;                          /* goes up with each start, as Connected packets do */
/* hints */
static int16_t g_hinted[RANDO_HINTS_MAX];  /* k_rando_items indexes hinted, in order */
static int g_nhinted;
static int g_spent;
static char g_answer[240];
static unsigned g_serial = 1;
static char g_missing[40];                 /* the seed archipelago.txt named last, when it could not be read */

int rando_local_on(void) { return g_on; }
const char *rando_local_missing(void) { return g_missing; }
void rando_local_missing_clear(void) { g_missing[0] = 0; }

static int item_index(int64_t id)
{
    size_t i;
    for (i = 0; i < sizeof k_rando_items / sizeof k_rando_items[0]; i++) if (k_rando_items[i].item == id) return (int)i;
    return -1;
}
static int location_index(int64_t id)
{
    size_t i;
    for (i = 0; i < RANDO_LOCATIONS; i++) if (k_rando_locations[i].location == id) return (int)i;
    return -1;
}
/* where the seed placed item k (a k_rando_items index): its location index, -1 none (given at the start, or absent) */
static int place_of(int k)
{
    size_t i;
    for (i = 0; i < RANDO_LOCATIONS; i++) if (g_seed.item_at[i] == k_rando_items[k].item) return (int)i;
    return -1;
}
static int started_with(int k)
{
    int j;
    for (j = 0; j < g_seed.nstart; j++) if (g_seed.start[j] == k_rando_items[k].item) return 1;
    return 0;
}

/* ---- the progress file ---- */
static void progress_save(void)
{
    char tmp[720];
    FILE *f;
    int k;
    snprintf(tmp, sizeof tmp, "%s.new", g_progress);
    f = fopen(tmp, "wb");
    if (!f) { fprintf(stderr, "[RANDO] offline: could not write %s\n", tmp); return; }
    fprintf(f, "JSRF-OFFLINE-PROGRESS\t1\nseed\t%s\ngoal\t%d\nspent\t%d\n", g_seed.name, g_goal, g_spent);
    for (k = 0; k < g_nhinted; k++) fprintf(f, "hint\t%lld\n", (long long)k_rando_items[g_hinted[k]].item);
    for (k = 0; k < g_norder; k++) fprintf(f, "check\t%lld\n", (long long)k_rando_locations[g_order[k]].location);
    if (fclose(f) != 0) { remove(tmp); return; }
    remove(g_progress);
    if (rename(tmp, g_progress) != 0) fprintf(stderr, "[RANDO] offline: could not replace %s\n", g_progress);
}

static void progress_load(void)
{
    char line[200];
    FILE *f = fopen(g_progress, "rb");
    if (!f) return;
    while (fgets(line, sizeof line, f)) {
        char *tab = strchr(line, '\t');
        long long v;
        int i;
        if (!tab) continue;
        *tab++ = 0;
        v = strtoll(tab, NULL, 10);
        if (!strcmp(line, "goal")) g_goal = (int)v;
        else if (!strcmp(line, "spent")) g_spent = (int)v;
        else if (!strcmp(line, "hint") && g_nhinted < RANDO_HINTS_MAX && (i = item_index(v)) >= 0) g_hinted[g_nhinted++] = (int16_t)i;
        else if (!strcmp(line, "check") && (i = location_index(v)) >= 0 && g_seed.item_at[i] && !g_checked[i]) {
            g_checked[i] = 1;
            g_order[g_norder++] = (int16_t)i;
        }
    }
    fclose(f);
}

/* ---- start and stop ---- */
int rando_local_init(const char *data_dir, const char *name)
{
    char path[700], why[200];
    static RandoGenSeed s;
    rando_gen_seed_path(data_dir, name, path, sizeof path);
    if (!rando_gen_load(path, &s, why, sizeof why)) {
        fprintf(stderr, "[RANDO] offline seed %s: %s (%s)\n", name, why, path);
        snprintf(g_missing, sizeof g_missing, "%s", name);
        return 0;
    }
    g_missing[0] = 0;
    lock();
    g_seed = s;
    memset(g_checked, 0, sizeof g_checked);
    g_norder = g_next = g_goal = g_nhinted = g_spent = 0;
    g_answer[0] = 0;
    snprintf(g_progress, sizeof g_progress, "%s/offline/%s progress.txt", data_dir, g_seed.name);
    progress_load();
    g_gen++;
    g_serial++;
    g_on = 1;
    unlock();
    fprintf(stderr, "[RANDO] offline seed %s (release %s): %d locations, %d checked, %d hints, goal %s\n", g_seed.name,
            g_seed.release[0] ? g_seed.release : "?", g_seed.nlocations, g_norder, g_nhinted, g_goal ? "done" : "not yet");
    return 1;
}

void rando_local_stop(void)
{
    lock();
    g_on = 0;
    g_next = 0;
    g_serial++;
    unlock();
    fprintf(stderr, "[RANDO] offline seed stopped\n");
}

int rando_local_status(void) { return g_on ? RANDO_AP_IN : RANDO_AP_OFF; }
const char *rando_local_slot(void) { return g_seed.name; }
const char *rando_local_server(void) { return "Play Offline"; }

void rando_local_slot_info(RandoSlotInfo *out)
{
    memset(out, 0, sizeof *out);
    if (!g_on) { out->start_area = -1; return; }
    out->ready = 1;
    out->gen = g_gen;
    out->team = 0;
    out->slot_id = 1;
    snprintf(out->seed, sizeof out->seed, "%s", g_seed.name);
    out->start_area = g_seed.start_area;
    out->start_chars = g_seed.start_chars;
    out->include_tags = g_seed.opt[RANDO_O_INCLUDE_TAGS];
    out->character_unlocks = g_seed.opt[RANDO_O_CHARACTER_UNLOCKS];
    out->tape_items = g_seed.opt[RANDO_O_INCLUDE_MYSTERY_TAPES];
    out->goal_jets = g_seed.goal_jets;
    out->souls_required = g_seed.souls_required;
    out->tags_needed = g_seed.tags_needed;
    out->challenges_needed = g_seed.challenges_needed;
    out->jets_needed = g_seed.jets_needed;
    out->death_link = 0;
    snprintf(out->release, sizeof out->release, "%s", g_seed.release);
    out->base_health = RANDO_BASE_HEALTH;
    out->base_cans = RANDO_BASE_CANS;
    out->health_upgrades = g_seed.health_upgrades;
    out->can_upgrades = g_seed.can_upgrades;
    {
        size_t k;
        for (k = 0; k < sizeof k_rando_health_steps / sizeof k_rando_health_steps[0]; k++) out->health_steps[k] = k_rando_health_steps[k];
        out->nhealth_steps = (int)k;
        for (k = 0; k < sizeof k_rando_can_steps / sizeof k_rando_can_steps[0]; k++) out->can_steps[k] = k_rando_can_steps[k];
        out->ncan_steps = (int)k;
    }
}

/* ---- items and checks ---- */
int rando_local_next(int *index, int64_t *item, int *notify, int *flags, int *from, char *finder, size_t finder_size,
                     char *name, size_t name_size)
{
    int i = g_next, k;
    if (!g_on || i >= g_seed.nstart + g_norder) return 0;
    if (i < g_seed.nstart) { *item = g_seed.start[i]; *from = RANDO_FROM_START; }
    else { *item = g_seed.item_at[g_order[i - g_seed.nstart]]; *from = RANDO_FROM_OWN; }
    k = item_index(*item);
    *index = i;
    *notify = 1;
    *flags = k >= 0 ? k_rando_items[k].flags : 0;
    if (finder_size) finder[0] = 0;
    snprintf(name, name_size, "%s", k >= 0 ? k_rando_items[k].name : "Unknown item");
    g_next++;
    return 1;
}

int rando_local_next_sent(char *item, size_t item_size, char *player, size_t player_size, int *flags, int *dropped)
{
    (void)item; (void)item_size; (void)player; (void)player_size; (void)flags;
    *dropped = 0;
    return 0;                                      /* nothing goes to other players */
}

void rando_local_send(const int64_t *locations, int count)
{
    int n, any = 0;
    if (!g_on) return;
    lock();
    for (n = 0; n < count; n++) {
        int i = location_index(locations[n]);
        if (i < 0 || !g_seed.item_at[i] || g_checked[i]) continue;
        g_checked[i] = 1;
        g_order[g_norder++] = (int16_t)i;
        any = 1;
    }
    if (any) { g_serial++; progress_save(); }
    unlock();
}

void rando_local_location_states(const int64_t *locations, uint8_t *state, int count)
{
    int n;
    for (n = 0; n < count; n++) {
        int i = location_index(locations[n]);
        state[n] = !g_on || i < 0 || !g_seed.item_at[i] ? RANDO_LOC_NONE : g_checked[i] ? RANDO_LOC_CHECKED : RANDO_LOC_MISSING;
    }
}

int rando_local_location_flags(int64_t location)
{
    int i = location_index(location), k;
    if (!g_on || i < 0 || !g_seed.item_at[i] || g_checked[i]) return -1;
    k = item_index(g_seed.item_at[i]);
    return k >= 0 ? k_rando_items[k].flags : 0;
}

void rando_local_goal(void)
{
    if (!g_on || g_goal) return;
    lock();
    g_goal = 1;
    progress_save();
    unlock();
}

/* ---- hints ---- */
/* points: 1 for each check, plus the Hint Points items found; what a hint costs (under the lock) */
static void points_now(int *server, int *cost, int *bonus_items, int *bonus, int *total)
{
    int k, items = 0, value = g_seed.opt[RANDO_O_HINT_POINTS_VALUE];
    for (k = 0; k < g_seed.nstart; k++) { int i = item_index(g_seed.start[k]); if (i >= 0 && k_rando_items[i].kind == RANDO_ITEM_HINT_POINTS) items++; }
    for (k = 0; k < g_norder; k++) { int i = item_index(g_seed.item_at[g_order[k]]); if (i >= 0 && k_rando_items[i].kind == RANDO_ITEM_HINT_POINTS) items++; }
    *server = g_norder * CHECK_POINTS;
    *cost = g_seed.nlocations * HINT_COST_PERCENT / 100;
    if (*cost < 1) *cost = 1;
    *bonus_items = items;
    *bonus = (int)((int64_t)items * value * *cost / 100);
    *total = *server + *bonus - g_spent;
    if (*total < 0) *total = 0;
}

unsigned rando_local_hints(RandoHints *out)
{
    int k, server, cost, items, bonus, total;
    memset(out, 0, sizeof *out);
    lock();
    if (!g_on) { unlock(); return g_serial; }
    out->on = 1;
    out->offline = 1;
    for (k = 0; k < g_nhinted && out->count < RANDO_HINTS_MAX; k++) {
        int i = g_hinted[k], at = place_of(i);
        RandoHint *h = &out->hint[out->count];
        if (at < 0) continue;
        memset(h, 0, sizeof *h);
        h->item = k_rando_items[i].item;
        h->location = k_rando_locations[at].location;
        h->item_index = (int16_t)i;
        h->loc_index = (int16_t)at;
        h->for_me = h->in_my_world = 1;
        h->found = g_checked[at];
        h->status = h->found ? RANDO_HINT_FOUND : RANDO_HINT_PRIORITY;
        h->flags = k_rando_items[i].flags;
        snprintf(h->item_name, sizeof h->item_name, "%s", k_rando_items[i].name);
        snprintf(h->location_name, sizeof h->location_name, "%s", k_rando_locations[at].name);
        out->count++;
    }
    points_now(&server, &cost, &items, &bonus, &total);
    out->server_points = server;
    out->cost = cost;
    out->bonus_items = items;
    out->bonus_value = g_seed.opt[RANDO_O_HINT_POINTS_VALUE];
    out->bonus_points = bonus;
    out->spent = g_spent;
    out->points = total;
    snprintf(out->answer, sizeof out->answer, "%s", g_answer);
    unlock();
    return g_serial;
}

int rando_local_hint(const char *item_name)
{
    int k = -1, at, j, had = 0, server, cost, items, bonus, total;
    size_t i;
    if (!g_on || !item_name || !*item_name) return 0;
    for (i = 0; i < sizeof k_rando_items / sizeof k_rando_items[0]; i++)
        if (!strcmp(k_rando_items[i].name, item_name)) { k = (int)i; break; }
    lock();
    g_serial++;
    if (k < 0) {
        snprintf(g_answer, sizeof g_answer, "There is no item called %s.", item_name);
        unlock();
        return 1;
    }
    at = place_of(k);
    if (at < 0) {
        int start_char = k_rando_items[k].kind == RANDO_ITEM_CHAR && k_rando_items[k].arg < 32
                         && (g_seed.start_chars >> k_rando_items[k].arg & 1u);
        snprintf(g_answer, sizeof g_answer, start_char ? "You start with %s." : started_with(k)
                 ? "%s is one of your starting items." : "%s isn't in this seed.", item_name);
        unlock();
        return 1;
    }
    for (j = 0; j < g_nhinted; j++) if (g_hinted[j] == k) had = 1;
    points_now(&server, &cost, &items, &bonus, &total);
    if (!had && !g_checked[at]) {
        if (total < cost) {
            snprintf(g_answer, sizeof g_answer, "You can't afford the hint. You have %d point%s and need %d.", total,
                     total == 1 ? "" : "s", cost);
            unlock();
            return 1;
        }
        g_spent += cost;
    }
    if (!had && g_nhinted < RANDO_HINTS_MAX) g_hinted[g_nhinted++] = (int16_t)k;
    snprintf(g_answer, sizeof g_answer, "%s %s %s in your world.", item_name, g_checked[at] ? "was found at" : "is at",
             k_rando_locations[at].name);
    progress_save();
    unlock();
    fprintf(stderr, "[RANDO] offline hint: %s\n", g_answer);
    return 1;
}

unsigned rando_local_hints_serial(void) { return g_serial; }

int rando_local_hinted_places(uint8_t *bits, int count)
{
    int k, n = 0;
    memset(bits, 0, (size_t)(count + 7) / 8);
    if (!g_on) return 0;
    lock();
    for (k = 0; k < g_nhinted; k++) {
        int at = place_of(g_hinted[k]);
        if (at < 0 || at >= count || g_checked[at]) continue;
        bits[at >> 3] |= (uint8_t)(1u << (at & 7));
        n++;
    }
    unlock();
    return n;
}
