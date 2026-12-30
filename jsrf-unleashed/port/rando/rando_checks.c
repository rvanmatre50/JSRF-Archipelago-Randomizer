/* Archipelago fork: the jsrf apworld's checks and items inside the engine.
 *
 * This is the external client's job (jsrf.apworld, client.py and game.py)
 * moved into the game: the same flags, the same tables (rando_tables.h is made
 * from the apworld's own data by gen_tables.py) and the same rules, run on the
 * game's own thread instead of reading the game from another process.
 *
 * Checks found in the save, scanned a few times a second:
 *   Graffiti Souls and Street Challenge souls (Get bits), Mystery Tapes
 *   (Riddle Tape flag N, or 13 + N in a save from the client's tape missions),
 *   rival battles (Global flags 15-17), Jet ranks (the Test Run top-5 tables),
 *   tag spots (the saved tag record and the loaded spots; only with the
 *   include_tags option), and characters the game unlocks (roster bits that
 *   were not put there by an item).
 * A check from an area whose Unlock item has not arrived is held until it does
 * (client.split_by_unlock).
 *
 * Items acted on:
 *   area Unlocks (they release held checks), characters (the roster:
 *   client.sync_roster), Graffiti Souls (the game's soul counter:
 *   client.sync_soul_counter), Spray Can and Health Refills (once each, counted
 *   in a file so a restart does not hand them out again), traps (rando_traps.c; set off once each, one at a time,
 *   while skating in an area, and counted in the same file).
 *   Mystery Tape items, the Tower Unlock and the goal are not handled yet.
 *
 * Saves: a save is tied to the seed by the same marker the client writes
 * (Global flags 480-511), so a save the client tied is recognised here. A save
 * with progress this seed has not seen, or another seed's, is left alone (no
 * checks sent, nothing written) until Archipelago > Use This Save. */
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdint.h>
#include <stddef.h>
/* where "Use This Save" is: the window's menu, or on Android the settings button's Archipelago entry */
#ifdef __ANDROID__
#define USE_SAVE_WHERE "Settings > Archipelago > Use this save"
#else
#define USE_SAVE_WHERE "Archipelago > Use This Save"
#endif
#ifdef _WIN32
#include <windows.h>
#else
#include <time.h>
#endif
#include "recomp/gen/recomp_types.h"
#include "rando/rando.h"
#include "rando/rando_mem.h"
#include "rando/rando_tables.h"
#include "rando/rando_track.h"
#include "rando/rando_local.h"

/* ---- game addresses (default.xbe; the client's game.py) ---------------------- */
#define XBOX_RAM          (64u << 20)
#define FLAG_MGR          0x001EFFB0u
#define CHAPTER_NUMBER    (FLAG_MGR + 0x4u)        /* the story chapter (New Game 1; Roboy's Test Runs need 9) */
#define ROSTER            (FLAG_MGR + 0x14u)       /* playable characters, bit = character id */
#define GLOBAL_FLAGS      (FLAG_MGR + 0x58u)       /* story flag bank 2, LSB first */
#define SAVE_MARKER       (GLOBAL_FLAGS + 0x3Cu)   /* Global flags 480-511: the seed's save marker */
#define RIDDLE_TAPE_FLAGS (FLAG_MGR + 0x98u)       /* bank 3: Mystery Tape N = bit N */
#define SOUL_APPEAR       (FLAG_MGR + 0xD8u)       /* 256 bits each: a Street Challenge soul appeared (cleared) */
#define SOUL_GET          (FLAG_MGR + 0xF8u)
#define SOUL_POSSESS      (FLAG_MGR + 0x118u)
#define TAG_RECORD        (FLAG_MGR + 4u * 0x5Eu)  /* slot (area, s) at + 8 * (area * 80 + s) */
#define TAG_AREAS         16
#define TAG_SLOTS         80
#define JET_RECORDS       (FLAG_MGR + 0x2A9Cu)     /* Test Run top-5 tables */
#define GAME_MGR_PTR      0x0022FCE0u
#define LOADER_SLOT       (0x98u + 4u * 7u)        /* manager sub-object 7: the stage loader */
#define STAGE_CODE        0x1D4u                   /* the stage last asked for (hi << 16 | lo), 0 = Garage */
#define STAGE_CODE_MASK   0xFFF0FFF0u
#define VAR_BASE          0x7868u                  /* manager variables */
#define CHAR_VAR          0x151u                   /* + character: -1 once the character has joined */
#define GRAFFITI_MGR      0x002314B0u
#define SPOT_LIST         0x808u                   /* first loaded spot; next at spot + 0x10C */
#define SPOT_PARTS        0x98u
#define SPOT_STATE        0xA4u
#define SPOT_STAGE        0xB8u
#define SPOT_SLOT         0xBCu
#define SPOT_NEXT         0x10Cu
#define MAX_SPOTS         1024
#define P_CANS            0xFA0u                   /* player object: spray cans, max at + 4 */
#define P_HEALTH          0xF98u

#define SCAN_MS           300      /* how often the save is scanned for checks */
#define RESTORE_MS        2000     /* how often a save is looked at for progress it lacks */
#define SETTLE_MS         3000     /* after connecting, wait for the item list before changing the game */

static uint32_t now_ms(void)
{
#ifdef _WIN32
    return (uint32_t)GetTickCount64();
#else
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (uint32_t)(ts.tv_sec * 1000u + ts.tv_nsec / 1000000u);
#endif
}

static int in_ram(uint32_t addr, uint32_t span) { return rando_readable(addr, span); }   /* rando_mem.h */
static int bit_of(uint32_t base, unsigned i) { return (int)((MEM32(base + 4u * (i >> 5)) >> (i & 31u)) & 1u); }

/* An on-screen notice, printf-style (drawn in the game's own font, src/nv2a_gl/nv2a_gl.c) */
static void notice(const char *fmt, ...) __attribute__((format(printf, 1, 2)));
static void notice(const char *fmt, ...)
{
    char text[160];
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(text, sizeof text, fmt, ap);
    va_end(ap);
    nv_window_notice(text);
}

/* ---- tables ------------------------------------------------------------------ */
static int64_t g_loc_ids[RANDO_LOCATIONS];
enum { K_OTHER, K_SOUL, K_RIVAL, K_JET, K_TAG, K_TAPE, K_RECRUIT };
static uint8_t g_kind[RANDO_LOCATIONS];    /* what a location is, and its row in that table */
static uint16_t g_row[RANDO_LOCATIONS];
static int loc_index(int64_t id);
static int16_t g_tag_at[TAG_AREAS][TAG_SLOTS];       /* tag spot -> k_rando_tags index, -1 = none */
static int g_tables_ready;

static void tables_init(void)
{
    size_t i;
    if (g_tables_ready) return;
    for (i = 0; i < RANDO_LOCATIONS; i++) g_loc_ids[i] = k_rando_locations[i].location;
    memset(g_tag_at, 0xFF, sizeof g_tag_at);
    for (i = 0; i < RANDO_TAGS; i++)
        if (k_rando_tags[i].record_area < TAG_AREAS && k_rando_tags[i].slot < TAG_SLOTS)
            g_tag_at[k_rando_tags[i].record_area][k_rando_tags[i].slot] = (int16_t)i;
#define KIND(table, count, k) for (i = 0; i < count; i++) { int x_ = loc_index(table[i].location); \
                                  if (x_ >= 0) { g_kind[x_] = k; g_row[x_] = (uint16_t)i; } }
    KIND(k_rando_soul_checks, RANDO_SOUL_CHECKS, K_SOUL)
    KIND(k_rando_rivals, RANDO_RIVALS, K_RIVAL)
    KIND(k_rando_jets, RANDO_JETS, K_JET)
    KIND(k_rando_tags, RANDO_TAGS, K_TAG)
    KIND(k_rando_tapes, RANDO_TAPES, K_TAPE)
    for (i = 0; i < RANDO_CHAR_UNLOCKS; i++) {       /* recruits: their own record, so a game over can't bring them back */
        int x_ = loc_index(k_rando_char_unlocks[i].location);
        if (x_ >= 0 && k_rando_char_unlocks[i].gflag) { g_kind[x_] = K_RECRUIT; g_row[x_] = (uint16_t)i; }
    }
#undef KIND
    g_tables_ready = 1;
}

/* ---- hinted tag spots, drawn green (rando_spot_hinted; recomp_manual.c asks while the game draws) ---- */
static uint8_t g_spot_hint[TAG_AREAS][TAG_SLOTS];
static int g_spots_hinted;
static unsigned g_spot_hint_serial = ~0u;
static uint32_t g_soul_hint[8];          /* soul bits (k_rando_soul_checks: Graffiti Souls, Street Challenge souls) */
static uint32_t g_char_hint;             /* characters whose "Joins" place is hinted (k_rando_char_unlocks) */
static int g_map_hinted;                 /* tags + souls + characters */

static void spot_hints_refresh(void)
{
    static uint8_t bits[(RANDO_LOCATIONS + 7) / 8];
    unsigned s = rando_ap_hints_serial();
    size_t i;
    if (s == g_spot_hint_serial) return;
    g_spot_hint_serial = s;
    memset(g_spot_hint, 0, sizeof g_spot_hint);
    memset(g_soul_hint, 0, sizeof g_soul_hint);
    g_spots_hinted = g_map_hinted = 0;
    g_char_hint = 0;
    if (!rando_ap_hinted_places(bits, (int)RANDO_LOCATIONS)) return;
    tables_init();
    for (i = 0; i < RANDO_SOUL_CHECKS; i++) {
        int x = loc_index(k_rando_soul_checks[i].location);
        if (x < 0 || !(bits[x >> 3] >> (x & 7) & 1u)) continue;
        g_soul_hint[k_rando_soul_checks[i].bit >> 5] |= 1u << (k_rando_soul_checks[i].bit & 31);
        g_map_hinted++;
    }
    for (i = 0; i < RANDO_CHAR_UNLOCKS; i++) {
        int x = loc_index(k_rando_char_unlocks[i].location);
        if (x < 0 || !(bits[x >> 3] >> (x & 7) & 1u) || k_rando_char_unlocks[i].chr >= 32) continue;
        g_char_hint |= 1u << k_rando_char_unlocks[i].chr;
        g_map_hinted++;
    }
    for (i = 0; i < RANDO_TAGS; i++) {
        int x = loc_index(k_rando_tags[i].location);
        if (x < 0 || !(bits[x >> 3] >> (x & 7) & 1u)) continue;
        if (k_rando_tags[i].record_area < TAG_AREAS && k_rando_tags[i].slot < TAG_SLOTS) {
            g_spot_hint[k_rando_tags[i].record_area][k_rando_tags[i].slot] = 1;
            g_spots_hinted++;
        }
    }
    g_map_hinted += g_spots_hinted;
    fprintf(stderr, "[RANDO] hinted tag spots (drawn green): %d\n", g_spots_hinted);
    if (g_map_hinted > g_spots_hinted)
        fprintf(stderr, "[RANDO] hinted souls and characters (green on the pause map): %d (characters %06X)\n",
                g_map_hinted - g_spots_hinted, g_char_hint);
}

int rando_map_hinted(void)
{
    spot_hints_refresh();
    return g_map_hinted;
}

int rando_soul_hinted(uint32_t bit)
{
    return bit < 256 && (g_soul_hint[bit >> 5] >> (bit & 31) & 1u);
}

uint32_t rando_soul_glow(uint32_t bit)
{
    size_t i;
    int flags;
    for (i = 0; i < RANDO_SOUL_CHECKS; i++)
        if (k_rando_soul_checks[i].bit == bit) break;
    if (i == RANDO_SOUL_CHECKS) return 0;
    flags = rando_ap_location_flags(k_rando_soul_checks[i].location);
    if (flags < 0) return 0;
    if (flags & RANDO_ITEM_FLAG_PROGRESSION) return 0xAF99EFu;   /* Archipelago's plum */
    if (flags & RANDO_ITEM_FLAG_USEFUL) return 0x6D8BE8u;        /* and slate blue */
    return 0;
}

int rando_char_hinted(uint32_t chr)
{
    return chr < 32 && (g_char_hint >> chr & 1u);
}

int rando_spots_hinted(void)
{
    spot_hints_refresh();
    return g_spots_hinted;
}

int rando_spot_hinted(uint32_t stage, uint32_t slot)
{
    size_t k;
    if (!g_spots_hinted || slot >= TAG_SLOTS) return 0;
    for (k = 0; k < RANDO_TAG_STAGES; k++)
        if (k_rando_tag_stages[k].stage == stage)
            return k_rando_tag_stages[k].record_area < TAG_AREAS && g_spot_hint[k_rando_tag_stages[k].record_area][slot];
    return 0;
}

/* location id -> its index in k_rando_locations (sorted by id), -1 if unknown */
static int loc_index(int64_t id)
{
    int lo = 0, hi = (int)RANDO_LOCATIONS - 1;
    while (lo <= hi) {
        int mid = (lo + hi) / 2;
        if (k_rando_locations[mid].location == id) return mid;
        if (k_rando_locations[mid].location < id) lo = mid + 1; else hi = mid - 1;
    }
    return -1;
}

static const RandoCharUnlock *unlock_of(int c)
{
    size_t i;
    for (i = 0; i < RANDO_CHAR_UNLOCKS; i++)
        if (k_rando_char_unlocks[i].chr == c) return &k_rando_char_unlocks[i];
    return NULL;
}

static const RandoItem *item_kind(int64_t item)
{
    size_t i;
    for (i = 0; i < RANDO_ITEMS; i++)
        if (k_rando_items[i].item == item) return &k_rando_items[i];
    return NULL;
}

/* ---- state ------------------------------------------------------------------- */
static RandoSlotInfo g_info;            /* from the server's Connected packet */
static int g_gen_seen;                  /* g_info.gen acted on */
static uint32_t g_connected_at, g_last_scan;
static int g_scan_now;                  /* a soul was just picked up: scan at once */
static int g_burst;                     /* the first scan after connecting: report what the save has, in one notice */

static uint8_t g_state[RANDO_LOCATIONS];   /* RANDO_LOC_* as the server last said */
static uint8_t g_sent[RANDO_LOCATIONS];    /* sent since this connection was made */
static uint8_t g_held[RANDO_LOCATIONS];    /* found but held for an area Unlock (told once) */
static uint16_t g_held_told;               /* areas whose held checks were told about */
static uint32_t g_char_found;              /* characters the game unlocked whose check is still to go out */

static int64_t *g_items;                   /* the server's item list, in order */
static int g_item_count, g_item_cap;
static uint16_t g_area_items;              /* area Unlock items received (bit = area index) */
static uint32_t g_char_items;              /* character items received (bit = character) */
static int g_soul_items, g_refill_items, g_tower_item;
static int g_trap_items;                   /* trap items received */
static uint16_t g_tape_items;              /* Mystery Tape items received (bit = area index) */
static int g_health_ups, g_can_ups;        /* Progressive Health / Progressive Spray Cans items received */
static uint8_t g_own[RANDO_LOCATIONS];     /* done in this seed's game (kept in the progress file): put back if a save lacks it */
static uint32_t g_restore_at;
static int g_tags_done = -1, g_challenges_done = -1, g_jets_done = -1;   /* the Tower's and the Jet goal's counts (-1: not read) */
static int g_goal_told;
static int g_frame_notices, g_frame_more;  /* item notices this frame (a long list collapses) */

/* What a restart must not repeat, kept per seed and slot in <data folder>/ap-cache. */
static char g_progress_file[700];
static int g_progress_loaded, g_progress_dirty;
static int g_shown;                        /* items of the list announced on screen */
static int g_refills_done;                 /* refill items handed out */
static int g_traps_done;                   /* trap items set off */
static int g_tower_asked;                  /* Corn asked about the Tower by himself */

static enum { SAVE_WAITING, SAVE_OK, SAVE_OLD, SAVE_FOREIGN } g_save, g_save_told = SAVE_WAITING;
static int g_roster_last_valid;
static uint32_t g_roster_last;
static int g_counter_told, g_counter_cap_told;

/* ---- the progress file -------------------------------------------------------- */
static void progress_load(void)
{
    char dir[512], name[160], line[128];
    size_t i;
    FILE *fp;
    if (!g_info.ready || !g_info.seed[0]) return;
    snprintf(name, sizeof name, "jsrf-%s-%d-%d.txt", g_info.seed, g_info.team, g_info.slot_id);
    for (i = 0; name[i]; i++)
        if (!((name[i] >= '0' && name[i] <= '9') || (name[i] >= 'a' && name[i] <= 'z') || (name[i] >= 'A' && name[i] <= 'Z')
              || name[i] == '-' || name[i] == '.')) name[i] = '_';
    rando_data_dir(dir, sizeof dir);
    snprintf(g_progress_file, sizeof g_progress_file, "%s/ap-cache/%s", dir, name);
    g_shown = g_refills_done = g_tower_asked = g_traps_done = 0;
    memset(g_own, 0, sizeof g_own);
    fp = fopen(g_progress_file, "rb");
    if (fp) {
        while (fgets(line, sizeof line, fp)) {
            if (!strncmp(line, "shown ", 6)) g_shown = atoi(line + 6);
            else if (!strncmp(line, "refills ", 8)) g_refills_done = atoi(line + 8);
            else if (!strncmp(line, "traps ", 6)) g_traps_done = atoi(line + 6);
            else if (!strncmp(line, "tower_asked ", 12)) g_tower_asked = atoi(line + 12);
            else if (!strncmp(line, "done ", 5)) {
                int ix = loc_index(strtoll(line + 5, NULL, 10));
                if (ix >= 0) g_own[ix] = 1;
            }
        }
        fclose(fp);
    }
    g_progress_loaded = 1;
    g_progress_dirty = 0;
    fprintf(stderr, "[RANDO] progress %s: %d items shown, %d refills handed out, %d traps set off\n", g_progress_file,
            g_shown, g_refills_done, g_traps_done);
}

static void progress_save(void)
{
    FILE *fp;
    if (!g_progress_loaded || !g_progress_dirty) return;
    fp = fopen(g_progress_file, "wb");
    if (!fp) { fprintf(stderr, "[RANDO] could not write %s\n", g_progress_file); g_progress_dirty = 0; return; }
    fprintf(fp, "shown %d\nrefills %d\ntower_asked %d\ntraps %d\n", g_shown, g_refills_done, g_tower_asked, g_traps_done);
    {   /* what this seed's game has shown done (put back into a save that lacks it: a game over, a New Game) */
        size_t i;
        for (i = 0; i < RANDO_LOCATIONS; i++)
            if (g_own[i]) fprintf(fp, "done %lld\n", (long long)k_rando_locations[i].location);
    }
    fclose(fp);
    g_progress_dirty = 0;
}

/* ---- items ------------------------------------------------------------------- */
void rando_checks_reset(void)
{
    g_item_count = 0;
    g_area_items = 0;
    g_char_items = 0;
    g_soul_items = g_refill_items = g_tower_item = 0;
    g_trap_items = 0;
    g_health_ups = g_can_ups = 0;
    rando_traps_reset();
    g_tape_items = 0;
    g_progress_loaded = 0;
    g_gen_seen = 0;
    g_char_found = 0;
    g_roster_last_valid = 0;
    memset(g_sent, 0, sizeof g_sent);
    memset(g_state, 0, sizeof g_state);
}

static int g_live_ready;                /* the current connection's Connected packet has been handled */

static void take_info(void)
{
    RandoSlotInfo info;
    char before[100], after[100];
    rando_ap_slot_info(&info);
    g_live_ready = info.ready;
    if (!info.ready || info.gen == g_gen_seen) return;
    snprintf(before, sizeof before, "%s|%d|%d", g_info.seed, g_info.team, g_info.slot_id);
    snprintf(after, sizeof after, "%s|%d|%d", info.seed, info.team, info.slot_id);
    g_info = info;
    g_gen_seen = info.gen;
    rando_talk_corn_intro(info.start_area >= 0 && info.start_area < RANDO_AREA_COUNT ? k_rando_area_names[info.start_area] : NULL);
    rando_talk_tapes(info.tape_items);
    if (!g_progress_loaded || strcmp(before, after) != 0) progress_load();
    /* (re)connected: the server has the item list sent again and wants every check again */
    memset(g_sent, 0, sizeof g_sent);
    memset(g_held, 0, sizeof g_held);
    g_held_told = 0;
    g_connected_at = now_ms();
    g_burst = 1;
    g_scan_now = 1;
    g_save = SAVE_WAITING;
    rando_ap_location_states(g_loc_ids, g_state, (int)RANDO_LOCATIONS);
}

void rando_checks_item(int index, int64_t item, int flags, int from, const char *finder, const char *name)
{
    const RandoItem *k;
    if (index < g_item_count) return;              /* already had: the list comes again on each connect */
    take_info();
    if (g_item_count == g_item_cap) {
        int cap = g_item_cap ? g_item_cap * 2 : 256;
        int64_t *p = (int64_t *)realloc(g_items, (size_t)cap * sizeof *p);
        if (!p) return;
        g_items = p;
        g_item_cap = cap;
    }
    g_items[g_item_count++] = item;
    k = item_kind(item);
    if (k) {
        switch (k->kind) {
        case RANDO_ITEM_AREA: g_area_items |= (uint16_t)(1u << k->arg); g_scan_now = 1; break;
        case RANDO_ITEM_CHAR: g_char_items |= 1u << k->arg; break;
        case RANDO_ITEM_SOUL: g_soul_items++; break;
        case RANDO_ITEM_CANS: case RANDO_ITEM_HEALTH: g_refill_items++; break;
        case RANDO_ITEM_TOWER: g_tower_item = 1; break;
        case RANDO_ITEM_TAPE: g_tape_items |= (uint16_t)(1u << k->arg); break;
        case RANDO_ITEM_TRAP: g_trap_items++; break;
        case RANDO_ITEM_HINT_POINTS: break;   /* the tracker's Hint Points balance (rando_ap.cpp) */
        case RANDO_ITEM_HEALTH_UP: g_health_ups++; break;
        case RANDO_ITEM_CANS_UP: g_can_ups++; break;
        default: break;
        }
    }
    fprintf(stderr, "[RANDO] item %d: %s (%lld) from %s%s\n", index, name, (long long)item,
            from == RANDO_FROM_OWN ? "this slot" : from == RANDO_FROM_PLAYER ? finder : from == RANDO_FROM_START ? "the start"
            : "the server", g_progress_loaded && index < g_shown ? " (had)" : "");
    if (g_progress_loaded && index >= g_shown) {
        if (g_frame_notices < 4) {                  /* the old client's wording (overlay.format_notice) */
            const char *c;
            /* starting and console items come without their class (the server sends flags 0): the apworld's own */
            if ((from == RANDO_FROM_START || from == RANDO_FROM_SERVER) && k) flags = k->flags;
            c = rando_item_color(flags);
            switch (from) {
            case RANDO_FROM_OWN:    notice("You found your own %s%s%s", c, name, RANDO_COLOR_END); break;
            case RANDO_FROM_PLAYER: notice("%s found your %s%s%s", finder, c, name, RANDO_COLOR_END); break;
            case RANDO_FROM_START:  notice("You start with %s%s%s", c, name, RANDO_COLOR_END); break;
            default:                notice("Received %s%s%s", c, name, RANDO_COLOR_END); break;
            }
        }
        else g_frame_more++;
        g_frame_notices++;
        g_shown = index + 1;
        g_progress_dirty = 1;
    }
}

/* ---- health and spray can capacity (user, 2026-12-28 14:05: "have the hp bar and can capacity seperate from the
 * character"): every character gets the seed's max health and spray cans (data.py BASE_*, 110 and 30, the game's own),
 * scaled by the upgrade items received (rando_capacity: 17:54, 10% at the start, then 25% steps up to a full health bar
 * and 200% of the cans). Set on the player object (+0xF9C, +0xFA4), which pickups and refills fill to. The character's
 * data the game made it from gets the normal max health (+0: the HUD draws health as a share of it, so the bar shows the
 * capacity, full at 100%) and the spray can capacity (+0xC, which the game clamps the carried cans to when it makes the
 * next player object, and the can icon's full colour). The game carries health (per character,
 * variable 0x151 + character, -1 = full) and spray cans (variable 0x172) from one player object to the next and clamps
 * them to the character's own maximums as it makes it: a new player object gets them back at this capacity. A
 * Progressive Health item heals by what it adds. ---- */
#define P_HEALTH_MAX      0xF9Cu
#define P_CANS_MAX        0xFA4u
#define P_CHARACTER       0xFBCu
#define P_CHAR_DATA       0xC90u                   /* the character's data: +0 max health, +0xC max spray cans */
#define CHAR_DATA_DEFAULT 0x002158B0u              /* the game's built-in one (in default.xbe): left alone */
#define CANS_VAR          0x172u
static uint32_t g_cap_player, g_cap_char = ~0u;   /* the player object the capacity was last set on */
static int g_cap_health = -1;                      /* the max health last set (-1: none yet) */
static void hud_bar_frame(uint32_t p, int capacity);
static void hud_cans_frame(uint32_t p, int capacity);

/* The HUD's health bar (user, 2026-12-29 14:23: "the max health (*gray part*) doesnt exist, so the game thinks the
 * character is permanently low health"). It is an object of the game manager's (slots 0x1208-0x1287, made by
 * sub_00108870; vtable 0x1D1F98) with three quads of four corners each (0x18 bytes a corner, x first): the grey frame
 * (+0x48), the black of the character's health over it (+0xA8) and the orange of the health left (+0x108). The game
 * makes the frame 190.5 long (0x2209B8, by +0x2A8 x 2) and the black a share of it by the character's health stat
 * (0x220648: 0.28, 0.46, 0.64, 0.82 or 1, by +0x290, from the table 0x21C510 by character), and each frame (sub_00105A60,
 * state +0x28C = 2) it sets the orange's right edge to the health / the max (+0x298, a float kept when the bar is made)
 * of the black. Here the bar is the same for everyone: the whole frame is the full 110, the black stops at the max
 * health the upgrades give, so the grey past it is what's still locked, and the orange is the health of the 110. */
#define HUD_BAR_VTABLE    0x001D1F98u
#define HUD_SLOT_FIRST    0x1208u
#define HUD_SLOT_END      0x1288u
#define HUD_SHARE_TABLE   0x00220648u               /* floats: the black's share of the frame, by +0x290 */
#define HUD_SHARE_FULL    15u                       /* the index whose share is the whole frame */
#define HUD_LENGTH_TABLE  0x002209B8u               /* floats, 8 bytes apart: the frame's length, by +0x2A8 */
/* The HUD's spray can counter (user, 2026-12-29 18:10: "the green max capacity symbol stays on the same number until a
 * scene change"): made with the bar (sub_00108870, the same slots), vtable 0x1D2370 (sub_0010D820). It keeps the max
 * cans at +0xD8 (an int, from the stat getter's 4 when it's made), and its update and draw (sub_0010DA30,
 * sub_0010DC60) compare the cans (+0xB8) with it for the full colour, so it's set to the capacity each frame. Its
 * source's id is at +0x100. */
#define HUD_CANS_VTABLE   0x001D2370u
static uint32_t g_hud_slot, g_hud_cans_slot;        /* the bar's and the counter's manager slots: freed objects' pages
                                                       can go away, so never keep the pointers themselves */

/* the player a HUD part shows: its source (the id at +idoff) keeps the id of an object whose +0x24 is the player (the
   stat getter, sub_001084E0) */
static uint32_t hud_part_player(uint32_t gm, uint32_t q, uint32_t idoff)
{
    uint32_t id = MEM32(q + idoff), src, holder;
    if (id >= 0x2000u) return 0;
    src = MEM32(gm + 0x98u + 4u * id);
    if (!in_ram(src, 0x16BCu) || (id = MEM32(src + 0x16B8u)) >= 0x2000u) return 0;
    holder = MEM32(gm + 0x98u + 4u * id);
    return in_ram(holder, 0x28u) ? MEM32(holder + 0x24u) : 0;
}

static uint32_t hud_part_at(uint32_t gm, uint32_t slot, uint32_t vtable, uint32_t idoff, uint32_t size, uint32_t p)
{
    uint32_t q = MEM32(gm + 0x98u + 4u * slot);
    return in_ram(q, size) && MEM32(q) == vtable && hud_part_player(gm, q, idoff) == p ? q : 0;
}

/* the player's HUD part with this vtable, by its slot from last time or a search */
static uint32_t hud_part_find(uint32_t gm, uint32_t *slot, uint32_t vtable, uint32_t idoff, uint32_t size, uint32_t p)
{
    uint32_t o = 0, k;
    if (*slot >= HUD_SLOT_FIRST && *slot < HUD_SLOT_END) o = hud_part_at(gm, *slot, vtable, idoff, size, p);
    for (k = HUD_SLOT_FIRST; k < HUD_SLOT_END && !o; k++)
        if ((o = hud_part_at(gm, k, vtable, idoff, size, p)) != 0) *slot = k;
    return o;
}

static void hud_cans_frame(uint32_t p, int capacity)
{
    uint32_t gm = MEM32(GAME_MGR_PTR), o;
    if (!in_ram(gm, 0x98u + 4u * HUD_SLOT_END) || capacity <= 0) return;
    o = hud_part_find(gm, &g_hud_cans_slot, HUD_CANS_VTABLE, 0x100u, 0x104u, p);
    if (o && MEM32(o + 0xD8u) != (uint32_t)capacity) MEM32(o + 0xD8u) = (uint32_t)capacity;
}

static void hud_bar_frame(uint32_t p, int capacity)
{
    uint32_t gm = MEM32(GAME_MGR_PTR), o, state, mode;
    float base = (float)g_info.base_health, w, left, right;
    if (!in_ram(gm, 0x98u + 4u * HUD_SLOT_END) || g_info.base_health <= 0) return;
    if (!(o = hud_part_find(gm, &g_hud_slot, HUD_BAR_VTABLE, 0x2B4u, 0x2B8u, p))) return;
    state = MEM32(o + 0x28Cu);
    mode = MEM32(o + 0x2A8u);
    if ((state != 1 && state != 2) || mode > 16) return;   /* not set up yet */
    if (MEMF(HUD_SHARE_TABLE + 4u * HUD_SHARE_FULL) == 1.0f) MEM32(o + 0x290u) = HUD_SHARE_FULL;
    MEMF(o + 0x298u) = base;                               /* the orange: the health of the full 110 */
    if (MEM32(o + 0x290u) > 31u) return;
    w = MEMF(HUD_SHARE_TABLE + 4u * MEM32(o + 0x290u)) * MEMF(HUD_LENGTH_TABLE + 8u * mode);
    left = MEMF(o + 0xA8u);
    if (!(w > 0.0f && w < 4000.0f) || !(left > -4000.0f && left < 4000.0f)) return;
    right = left + w * (float)(capacity < g_info.base_health ? capacity : g_info.base_health) / base;
    MEMF(o + 0xC0u) = right;                               /* the black's right corners */
    MEMF(o + 0xF0u) = right;
}

static int32_t game_var(uint32_t k, int32_t fallback)
{
    uint32_t gm = MEM32(GAME_MGR_PTR);
    return in_ram(gm, VAR_BASE + 4u * (k + 1u)) ? (int32_t)MEM32(gm + VAR_BASE + 4u * k) : fallback;
}

static void capacity_frame(uint32_t p)
{
    uint32_t ch, data;
    int32_t max_h, max_c, h, c;
    if (!p || !g_info.base_health || !g_info.base_cans) { g_cap_player = 0; return; }
    ch = MEM32(p + P_CHARACTER);
    if (ch >= 32) return;
    max_h = rando_capacity(g_info.health_steps, g_info.nhealth_steps, g_info.base_health, g_health_ups, g_info.health_upgrades);
    max_c = rando_capacity(g_info.can_steps, g_info.ncan_steps, g_info.base_cans, g_can_ups, g_info.can_upgrades);
    h = (int32_t)MEM32(p + P_HEALTH);
    c = (int32_t)MEM32(p + P_CANS);
    if (p != g_cap_player || ch != g_cap_char) {          /* a new player object: what the game carried, at this capacity */
        int32_t own_h = (int32_t)MEM32(p + P_HEALTH_MAX), own_c = (int32_t)MEM32(p + P_CANS_MAX);
        int32_t hv = game_var(CHAR_VAR + ch, h), cv = game_var(CANS_VAR, c);
        if (hv < 0) { if (h >= own_h) h = max_h; }        /* full health */
        else if (h == (hv < own_h ? hv : own_h)) h = hv;   /* the carried health, as the game clamped it */
        if (cv >= 0 && c == (cv < own_c ? cv : own_c)) c = cv;
        if (g_cap_health > 0 && max_h > g_cap_health && h > 0) h += max_h - g_cap_health;   /* an upgrade during the load */
        fprintf(stderr, "[RANDO] character %u: health %d of %d, spray cans %d of %d (the character's own %d and %d; "
                "upgrades %d of %d and %d of %d)\n", ch, h < max_h ? h : max_h, max_h, c < max_c ? c : max_c, max_c, own_h,
                own_c, g_health_ups, g_info.health_upgrades, g_can_ups, g_info.can_upgrades);
        g_cap_player = p;
        g_cap_char = ch;
    } else if (g_cap_health > 0 && max_h > g_cap_health && h > 0) {
        h += max_h - g_cap_health;                         /* Progressive Health: heal by what it adds */
        fprintf(stderr, "[RANDO] max health %d -> %d\n", g_cap_health, max_h);
    }
    g_cap_health = max_h;
    MEM32(p + P_HEALTH_MAX) = (uint32_t)max_h;
    MEM32(p + P_CANS_MAX) = (uint32_t)max_c;
    if (h > max_h) h = max_h;
    if (c > max_c) c = max_c;
    if (c < 0) c = 0;
    if (h != (int32_t)MEM32(p + P_HEALTH)) MEM32(p + P_HEALTH) = (uint32_t)h;
    if (c != (int32_t)MEM32(p + P_CANS)) { MEM32(p + P_CANS) = (uint32_t)c; rando_traps_cans_set(p); }   /* not a pickup */
    data = MEM32(p + P_CHAR_DATA);
    if (data != CHAR_DATA_DEFAULT && in_ram(data, 0x24)) {
        if (MEM32(data) != (uint32_t)g_info.base_health) MEM32(data) = (uint32_t)g_info.base_health;
        MEM32(data + 0xCu) = (uint32_t)max_c;
        /* +0x20: below this the character is hurt (the tired moves, sub_000A0150; the warning as health drops past it,
           sub_00092FF0): the game's 22 of 110, a fifth of the capacity, so full health at any capacity isn't hurt */
        MEM32(data + 0x20u) = (uint32_t)(max_h * 20 + 50 >= 200 ? (max_h * 20 + 50) / 100 : 1);
    }
    hud_bar_frame(p, max_h);
    hud_cans_frame(p, max_c);
}

/* Refill items not handed out yet: fill the spray cans and/or health once (several waiting collapse into one). */
static void apply_refills(uint32_t player)
{
    int i, n = 0, cans = 0, health = 0;
    if (g_refills_done >= g_refill_items || !player) return;
    if (MEM32(player + 0xC44u) == 1) return;       /* knocked out */
    for (i = 0; i < g_item_count; i++) {
        const RandoItem *k = item_kind(g_items[i]);
        if (!k || (k->kind != RANDO_ITEM_CANS && k->kind != RANDO_ITEM_HEALTH)) continue;
        if (n++ < g_refills_done) continue;
        if (k->kind == RANDO_ITEM_CANS) cans = 1; else health = 1;
    }
    if (cans) {
        int32_t max = (int32_t)MEM32(player + P_CANS + 4u);
        if (max <= 0 || max > 9999) return;
        fprintf(stderr, "[RANDO] spray cans %d -> %d\n", (int32_t)MEM32(player + P_CANS), max);
        MEM32(player + P_CANS) = (uint32_t)max;
        rando_traps_cans_set(player);              /* not a pickup for Leaky Cans to take back */
    }
    if (health) {
        int32_t max = (int32_t)MEM32(player + P_HEALTH + 4u);
        if (max <= 0 || max > 9999) return;
        fprintf(stderr, "[RANDO] health %d -> %d\n", (int32_t)MEM32(player + P_HEALTH), max);
        MEM32(player + P_HEALTH) = (uint32_t)max;
    }
    g_refills_done = g_refill_items;
    g_progress_dirty = 1;
}

/* ---- the game ---------------------------------------------------------------- */
static int game_loaded(void)
{
    uint32_t w;
    for (w = 0; w < 8; w++) {
        uint64_t preset = w < 2 ? RANDO_TEST_RUN_SOULS_LO >> (32 * w) : w < 4 ? RANDO_TEST_RUN_SOULS_HI >> (32 * (w - 2)) : 0;
        uint32_t m = (uint32_t)preset;
        if ((MEM32(SOUL_GET + 4u * w) & m) != m) return 0;
    }
    return 1;
}

/* The stage the game last loaded (0 = Garage), or -1 while the loader is not set up or mid-load. */
static int64_t current_stage(void)
{
    uint32_t gm = MEM32(GAME_MGR_PTR), loader, code;
    if (!in_ram(gm, 0x400)) return -1;
    loader = MEM32(gm + LOADER_SLOT);
    if (!in_ram(loader, 0x400)) return -1;
    code = MEM32(loader + STAGE_CODE);
    return code & STAGE_CODE_MASK ? -1 : (int64_t)code;
}

static uint32_t player_object(void)
{
    uint32_t gm = MEM32(GAME_MGR_PTR), ctrl, slot, p;
    if (!in_ram(gm, 0x8000)) return 0;                  /* slots up to +0x494 */
    ctrl = MEM32(gm + 0x98u + 4u * 12u);
    if (!in_ram(ctrl, 0x1000)) return 0;
    slot = MEM32(ctrl + 0x8D4u);
    if (slot >= 0x100) return 0;
    p = MEM32(gm + 0x98u + 4u * slot);
    return in_ram(p, 0x1000) ? p : 0;
}

static int tag_done(uint32_t state, uint32_t parts)
{
    uint32_t i, n = parts < 10 ? parts : 10;
    for (i = 0; i < n; i++)
        if (((state >> (3 * i)) & 7u) == 7u) return 0;
    return 1;
}

static int loc_open(int i) { return i >= 0 && g_state[i] == RANDO_LOC_MISSING && !g_sent[i]; }

/* Every check the save shows done, as indexes into k_rando_locations (client: collected_locations + char_found). */
static int find_checks(int *out)
{
    int n = 0, i;
    size_t k;
    uint32_t w;
#define ADD(id) do { int ix_ = loc_index(id); if (ix_ >= 0) out[n++] = ix_; } while (0)
    for (k = 0; k < RANDO_SOUL_CHECKS; k++)
        if (bit_of(SOUL_GET, k_rando_soul_checks[k].bit)) ADD(k_rando_soul_checks[k].location);
    w = MEM32(RIDDLE_TAPE_FLAGS);
    for (k = 0; k < RANDO_TAPES; k++)        /* with tape items flag N follows the item: the pickup is 13 + N */
        if ((!g_info.tape_items && (w >> k_rando_tapes[k].flag & 1u)) || (w >> (RANDO_TAPE_PICKED_BASE + k_rando_tapes[k].flag) & 1u))
            ADD(k_rando_tapes[k].location);
    w = MEM32(GLOBAL_FLAGS);
    for (k = 0; k < RANDO_RIVALS; k++)
        if (w >> k_rando_rivals[k].flag & 1u) ADD(k_rando_rivals[k].location);
    for (k = 0; k < RANDO_JETS; k++) {
        uint8_t rank = MEM8(JET_RECORDS + k_rando_jets[k].offset);
        if (rank >= RANDO_JET_RANK && rank <= RANDO_JET_RANK_MAX) ADD(k_rando_jets[k].location);
    }
    {   /* tag spots: counted for the Tower always, checks only with include_tags */
        static uint8_t seen[RANDO_TAGS];
        int written[TAG_AREAS];
        uint32_t p, count = 0, visited[64];
        memset(seen, 0, sizeof seen);
        for (i = 0; i < TAG_AREAS; i++) {             /* an area record never written has nothing to read */
            uint32_t s;
            written[i] = 0;
            for (s = 0; s < TAG_SLOTS * 2 && !written[i]; s++)
                if (MEM32(TAG_RECORD + 8u * (uint32_t)i * TAG_SLOTS + 4u * s)) written[i] = 1;
        }
        for (k = 0; k < RANDO_TAGS; k++) {
            const RandoTag *t = &k_rando_tags[k];
            if (written[t->record_area] && tag_done(MEM32(TAG_RECORD + 8u * (t->record_area * TAG_SLOTS + t->slot)), t->parts))
                seen[k] = 1;
        }
        /* the loaded stage's spots show a spray at once, before the game saves it */
        p = MEM32(GRAFFITI_MGR + SPOT_LIST);
        while (in_ram(p, 0x200) && count < MAX_SPOTS) {
            uint32_t stage = MEM32(p + SPOT_STAGE), slot = MEM32(p + SPOT_SLOT);
            int area = -1;
            if (count < 64) {                         /* a loop in the list ends the walk */
                uint32_t j;
                for (j = 0; j < count; j++) if (visited[j] == p) break;
                if (j < count) break;
                visited[count] = p;
            }
            count++;
            for (k = 0; k < RANDO_TAG_STAGES; k++)
                if (k_rando_tag_stages[k].stage == stage) { area = k_rando_tag_stages[k].record_area; break; }
            if (area >= 0 && slot < TAG_SLOTS && g_tag_at[area][slot] >= 0 && tag_done(MEM32(p + SPOT_STATE), MEM32(p + SPOT_PARTS)))
                seen[g_tag_at[area][slot]] = 1;
            p = MEM32(p + SPOT_NEXT);
        }
        g_tags_done = 0;
        for (k = 0; k < RANDO_TAGS; k++)
            if (seen[k]) {
                g_tags_done++;
                if (g_info.include_tags) ADD(k_rando_tags[k].location);
            }
    }
    {   /* Street Challenges cleared (their soul appeared or was picked up) and Jet ranks, for the Tower and the goal */
        int c = 0, j = 0;
        for (k = 0; k < RANDO_CHALLENGE_SOULS; k++)
            if (bit_of(SOUL_APPEAR, k_rando_challenge_souls[k]) || bit_of(SOUL_GET, k_rando_challenge_souls[k])) c++;
        for (k = 0; k < RANDO_JETS; k++) {
            uint8_t rank = MEM8(JET_RECORDS + k_rando_jets[k].offset);
            if (rank >= RANDO_JET_RANK && rank <= RANDO_JET_RANK_MAX) j++;
        }
        g_challenges_done = c;
        g_jets_done = j;
    }
    for (i = 0; i < 24; i++)
        if (g_char_found >> i & 1u) {
            const RandoCharUnlock *u = unlock_of(i);
            if (u) ADD(u->location);
        }
#undef ADD
    return n;
}

/* The old client's save marker: crc32("seed|team|slot") (zlib's CRC-32), never 0. */
static uint32_t marker_value(void)
{
    char text[120];
    uint32_t crc = 0xFFFFFFFFu;
    size_t i;
    int b;
    if (!g_info.ready || !g_info.seed[0]) return 0;
    snprintf(text, sizeof text, "%s|%d|%d", g_info.seed, g_info.team, g_info.slot_id);
    for (i = 0; text[i]; i++) {
        crc ^= (uint8_t)text[i];
        for (b = 0; b < 8; b++) crc = (crc >> 1) ^ (0xEDB88320u & (0u - (crc & 1u)));
    }
    crc = ~crc;
    return crc ? crc : 1;
}

/* client.save_ok: may this save be used with this seed? */
static void check_save(const int *found, int n)
{
    uint32_t mine = marker_value(), marker = MEM32(SAVE_MARKER);
    int i, fresh = 1;
    if (!mine) { g_save = SAVE_WAITING; return; }
    if (marker == mine) g_save = SAVE_OK;
    else if (marker == 0) {
        for (i = 0; i < n; i++)
            if (g_state[found[i]] == RANDO_LOC_MISSING) fresh = 0;
        if (!fresh) g_save = SAVE_OLD;
        else {
            MEM32(SAVE_MARKER) = mine;
            g_save = SAVE_OK;
            g_roster_last_valid = 0;
            fprintf(stderr, "[RANDO] this save is now tied to this seed (marker %08X)%s\n", mine,
                    n ? ": its progress matches the seed" : "");
        }
    } else g_save = SAVE_FOREIGN;
    rando_talk_garage_enable(g_save != SAVE_OLD && g_save != SAVE_FOREIGN);
    if (g_save != g_save_told) {
        g_save_told = g_save;
        if (g_save == SAVE_OLD) {
            notice("This save has progress this seed hasn't seen: nothing is sent");
            notice("Start a New Game, or use " USE_SAVE_WHERE);
        } else if (g_save == SAVE_FOREIGN) {
            notice("This save belongs to another seed: nothing is sent");
            notice("Start a New Game, or use " USE_SAVE_WHERE);
        }
        fprintf(stderr, "[RANDO] save status %d (marker %08X, this seed %08X)\n", (int)g_save, marker, mine);
    }
}

int rando_checks_save_ok(void) { return g_live_ready && g_info.ready && g_save == SAVE_OK; }
int rando_checks_settled(void) { return rando_checks_save_ok() && now_ms() - g_connected_at >= SETTLE_MS; }
uint16_t rando_checks_open_areas(void)
{
    return g_area_items | (g_info.start_area >= 0 && g_info.start_area < RANDO_AREA_COUNT ? (uint16_t)(1u << g_info.start_area) : 0);
}
const char *rando_checks_start_area(void)
{
    return g_info.start_area >= 0 && g_info.start_area < RANDO_AREA_COUNT ? k_rando_area_names[g_info.start_area] : NULL;
}
int rando_checks_goal_jets(void) { return g_info.goal_jets; }
int rando_checks_death_link(void) { return g_info.ready && g_info.death_link; }
int rando_checks_tower_asked(void) { return g_tower_asked; }
void rando_checks_set_tower_asked(void) { if (!g_tower_asked) { g_tower_asked = 1; g_progress_dirty = 1; } }

/* client.tower_missing_lines: what Gouji's Tower still needs, one short line each */
static int tower_missing(char lines[4][64])
{
    int n = 0;
    if (!g_tower_item) snprintf(lines[n++], 64, "Item: %s", RANDO_TOWER_UNLOCK_NAME);
    if (g_soul_items < g_info.souls_required)
        snprintf(lines[n++], 64, "%ss: %d of %d", RANDO_SOUL_ITEM_NAME, g_soul_items, g_info.souls_required);
    if (g_info.tags_needed && g_tags_done < g_info.tags_needed) {
        if (g_tags_done < 0) snprintf(lines[n++], 64, "Tag spots: %d needed", g_info.tags_needed);
        else snprintf(lines[n++], 64, "Tag spots: %d of %d", g_tags_done, g_info.tags_needed);
    }
    if (g_info.challenges_needed && g_challenges_done < g_info.challenges_needed) {
        if (g_challenges_done < 0) snprintf(lines[n++], 64, "Street Challenges: %d needed", g_info.challenges_needed);
        else snprintf(lines[n++], 64, "Street Challenges: %d of %d", g_challenges_done, g_info.challenges_needed);
    }
    return n;
}

int rando_checks_tower_open(void)
{
    char lines[4][64];
    return g_info.ready && !g_info.goal_jets && !tower_missing(lines);
}

void rando_checks_goal(const char *why)
{
    if (g_goal_told) return;
    g_goal_told = 1;
    rando_ap_goal();
    fprintf(stderr, "[RANDO] goal complete: %s\n", why);
    notice("Goal complete! %s", why);
}

/* Corn's status talk in the Garage (TE006), kept up to date; and the Jet Ranks goal */
static void corn_status(void)
{
    if (g_info.goal_jets) {
        int ready = -1, a;
        if (game_loaded()) {
            uint16_t open = rando_checks_open_areas();
            ready = 0;
            for (a = 0; a < RANDO_AREA_COUNT; a++) {
                unsigned w, all = 1;
                if (!(open >> a & 1u)) continue;
                for (w = 0; w < 8; w++)
                    if ((MEM32(SOUL_GET + 4u * w) & k_rando_area_souls[a][w]) != k_rando_area_souls[a][w]) all = 0;
                ready += (int)all;
            }
        }
        rando_talk_jet_status(g_jets_done, g_info.jets_needed, ready);
        if (g_info.jets_needed && g_jets_done >= g_info.jets_needed) {
            char why[40];
            snprintf(why, sizeof why, "%d Jet ranks", g_jets_done);
            rando_checks_goal(why);
        }
    } else {
        char lines[4][64];
        const char *p[4];
        int n = tower_missing(lines), i;
        for (i = 0; i < n; i++) p[i] = lines[i];
        rando_talk_tower_status(p, n);
    }
}
uint32_t rando_checks_crew(void) { return g_info.start_chars | g_char_items; }
uint32_t rando_checks_start_chars(void) { return g_info.start_chars; }

static int g_use_save;
void rando_checks_use_save(void) { __atomic_store_n(&g_use_save, 1, __ATOMIC_RELEASE); }

static void use_save(void)
{
    uint32_t mine = marker_value();
    if (!mine) { notice("Connect to Archipelago first"); return; }
    if (!game_loaded()) { notice("Load the save first"); return; }
    MEM32(SAVE_MARKER) = mine;
    g_roster_last_valid = 0;
    g_save = g_save_told = SAVE_OK;
    rando_talk_garage_enable(1);
    g_burst = g_scan_now = 1;
    notice("This save is now tied to this seed: its checks will be sent");
    fprintf(stderr, "[RANDO] save tied to this seed by the menu (marker %08X)\n", mine);
}

/* ---- characters (client.roster_wanted / sync_roster) ------------------------- */
static uint32_t roster_wanted(int64_t stage)
{
    uint32_t have = g_info.start_chars | g_char_items, mask = 0;
    int c;
    for (c = 0; c < 24; c++) {
        const RandoCharUnlock *u;
        if (!(have >> c & 1u)) continue;
        u = unlock_of(c);
        /* a received character whose own unlock is still to find stays out where that unlock happens (the game only runs
           it for a character who has not joined) */
        if (u && stage >= 0 && ((uint32_t)stage == u->stages[0] || (u->nstages > 1 && (uint32_t)stage == u->stages[1]))
            && loc_open(loc_index(u->location)) && !(g_char_found >> c & 1u))
            continue;
        mask |= 1u << c;
    }
    for (c = 0; c < 24; c++)                          /* a found unlock keeps its bit until its check has gone out */
        if (g_char_found >> c & 1u) {
            const RandoCharUnlock *u = unlock_of(c);
            int ix = u ? loc_index(u->location) : -1;
            if (ix >= 0 && !g_sent[ix]) mask |= 1u << c;
        }
    if (!(mask & g_info.start_chars)) mask |= g_info.start_chars;   /* never an empty crew (the Garage would hang) */
    return mask;
}

static void sync_roster(int64_t stage)
{
    uint32_t current = MEM32(ROSTER), wanted, received, baseline, added, removed, gm;
    int c;
    if (g_info.character_unlocks < 0) return;        /* a seed from before characters were items: hands off */
    if (!current || current & ~0xFFFFFFu) return;
    wanted = roster_wanted(stage);
    received = g_info.start_chars | g_char_items;
    baseline = g_roster_last_valid ? g_roster_last : received;
    for (c = 0; c < 24; c++) {
        const RandoCharUnlock *u;
        int ix;
        if (!(current >> c & 1u) || wanted >> c & 1u || baseline >> c & 1u) continue;
        u = unlock_of(c);
        if (!u) continue;
        ix = loc_index(u->location);
        if (ix >= 0 && g_state[ix] == RANDO_LOC_MISSING && !(g_char_found >> c & 1u)) {
            g_char_found |= 1u << c;
            wanted |= 1u << c;
            g_scan_now = 1;
            fprintf(stderr, "[RANDO] %s joined the crew in the game: the check \"%s\"\n", k_rando_char_names[c],
                    k_rando_locations[ix].name);
        }
    }
    if (wanted == current) { g_roster_last = current; g_roster_last_valid = 1; return; }
    added = wanted & ~current;
    removed = current & ~wanted;
    MEM32(ROSTER) = wanted;
    gm = MEM32(GAME_MGR_PTR);
    if (added && in_ram(gm, 0x8000))
        for (c = 0; c < 24; c++)
            if (added >> c & 1u) MEM32(gm + VAR_BASE + 4u * (CHAR_VAR + (uint32_t)c)) = 0xFFFFFFFFu;
    g_roster_last = wanted;
    g_roster_last_valid = 1;
    fprintf(stderr, "[RANDO] roster %06X -> %06X (added %06X, took out %06X)\n", current, wanted, added, removed);
}

/* ---- the soul counter (client.sync_soul_counter, mode "items") ----------------- */
static void sync_soul_counter(void)
{
    uint32_t pos[8], want[8], filler[8] = {0};
    int real = 0, n, k;
    unsigned w;
    for (k = 0; k < (int)RANDO_COUNTER_FILLERS; k++) filler[k_rando_counter_filler[k] >> 5] |= 1u << (k_rando_counter_filler[k] & 31);
    for (w = 0; w < 8; w++) {
        pos[w] = want[w] = MEM32(SOUL_POSSESS + 4u * w);
        real += __builtin_popcount(pos[w] & ~filler[w]);
    }
    n = g_soul_items - real;
    if (n < 0) n = 0;
    if (n > (int)RANDO_COUNTER_FILLERS) {
        n = (int)RANDO_COUNTER_FILLERS;
        if (!g_counter_cap_told) { g_counter_cap_told = 1; fprintf(stderr, "[RANDO] the soul counter tops out at %d\n", real + n); }
    }
    for (k = 0; k < (int)RANDO_COUNTER_FILLERS; k++) {
        unsigned b = k_rando_counter_filler[k];
        if (k < n) want[b >> 5] |= 1u << (b & 31); else want[b >> 5] &= ~(1u << (b & 31));
    }
    for (w = 0; w < 8; w++)
        if (want[w] != pos[w]) {
            MEM32(SOUL_POSSESS + 4u * w) = want[w];
            if (!g_counter_told) {
                g_counter_told = 1;
                fprintf(stderr, "[RANDO] the soul counter now follows the Graffiti Soul items (%d; %d picked up)\n",
                        g_soul_items, real);
            }
        }
}

/* ---- checks ------------------------------------------------------------------- */
static int soul_number(int64_t location)
{
    size_t k;
    for (k = 0; k < RANDO_SOUL_CHECKS; k++)
        if (k_rando_soul_checks[k].location == location) return k_rando_soul_checks[k].bit + 1;
    return 0;
}

static void report(const int *found, int n)
{
    static int64_t send[RANDO_LOCATIONS];
    uint16_t open_areas = g_area_items | (g_info.start_area >= 0 ? (uint16_t)(1u << g_info.start_area) : 0);
    int i, count = 0;
    for (i = 0; i < n; i++) {
        int ix = found[i];
        const RandoLocation *l = &k_rando_locations[ix];
        uint16_t locked = l->needs & (uint16_t)~open_areas;
        if (!loc_open(ix)) continue;
        if (locked) {
            if (!g_held[ix]) {
                int a, soul = soul_number(l->location);
                g_held[ix] = 1;
                for (a = 0; a < RANDO_AREA_COUNT && !(locked >> a & 1u); a++) { }
                fprintf(stderr, "[RANDO] holding \"%s\" until the %s Unlock\n", l->name, k_rando_area_names[a]);
                if (!g_burst && soul) {
                    notice("Graffiti Soul %d: held until %s Unlock", soul, k_rando_area_names[a]);
                    g_held_told |= (uint16_t)(1u << a);
                } else if (!(g_held_told >> a & 1u)) {
                    notice("Checks held until %s Unlock", k_rando_area_names[a]);
                    g_held_told |= (uint16_t)(1u << a);
                }
            }
            continue;
        }
        send[count++] = l->location;
        g_sent[ix] = 1;
        fprintf(stderr, "[RANDO] check: %s\n", l->name);
        /* No notice for the check itself (user, 2026-12-22 21:31: no "Graffiti Soul N: check sent" or Mystery Tape
         * lines): what it held shows as "You found your own ..." or "You sent ... to ...". */
    }
    if (count) {
        rando_ap_send(send, count);
        if (g_burst) notice("Sent %d check%s this save has", count, count == 1 ? "" : "S");
    }
}

/* ---- Mystery Tapes with tape items (client.sync_tapes) ----------------------------------------------------- */
static void set_bit(uint32_t base, unsigned i, int v)
{
    uint32_t a = base + 4u * (i >> 5), m = 1u << (i & 31u);
    MEM32(a) = v ? MEM32(a) | m : MEM32(a) & ~m;
}

/* An area's tape flag N and its five Street Challenge open flags (32 + 5N ..) follow the area's tape ITEM: the pause
 * menu shows the tape and its challenges, and they can be played, only with the item. The level's tape carries 13 + N
 * (rando_talk.c), so its pickup records itself in flag 13 + N and opens nothing. A tape the server already has (an earlier
 * session, a game over) gets 13 + N again. A pickup of a tape that still carried N (its mission read before the
 * numbering was on) is recorded and its challenges shut until the item comes. */
static void sync_tapes(void)
{
    size_t k;
    if (!g_info.tape_items) return;
    for (k = 0; k < RANDO_TAPES; k++) {
        const RandoTape *t = &k_rando_tapes[k];
        unsigned n = t->flag, picked = RANDO_TAPE_PICKED_BASE + n, f, opened = 0;
        int ix = loc_index(t->location), have = g_tape_items >> t->area & 1u;
        if (!bit_of(RIDDLE_TAPE_FLAGS, picked) && ix >= 0 && (g_state[ix] == RANDO_LOC_CHECKED || g_sent[ix] || g_own[ix])) {
            set_bit(RIDDLE_TAPE_FLAGS, picked, 1);
            fprintf(stderr, "[RANDO] %s Mystery Tape: picked up in this seed's game, marked again\n", k_rando_area_names[t->area]);
        }
        for (f = 0; f < 5; f++) opened += (unsigned)bit_of(RIDDLE_TAPE_FLAGS, 32u + 5u * n + f);
        if (have) {
            if (opened != 5) for (f = 0; f < 5; f++) set_bit(RIDDLE_TAPE_FLAGS, 32u + 5u * n + f, 1);
            if (!bit_of(RIDDLE_TAPE_FLAGS, n)) set_bit(RIDDLE_TAPE_FLAGS, n, 1);
        } else {
            int tape_on = bit_of(RIDDLE_TAPE_FLAGS, n);
            if (tape_on && opened == 5 && !bit_of(RIDDLE_TAPE_FLAGS, picked)) {   /* the old-numbered pickup's own mark */
                set_bit(RIDDLE_TAPE_FLAGS, picked, 1);
                fprintf(stderr, "[RANDO] %s Mystery Tape picked up (game's numbering): recorded\n", k_rando_area_names[t->area]);
            }
            if (tape_on) set_bit(RIDDLE_TAPE_FLAGS, n, 0);
            if (opened) {
                static uint16_t told;
                for (f = 0; f < 5; f++) set_bit(RIDDLE_TAPE_FLAGS, 32u + 5u * n + f, 0);
                if (!(told >> t->area & 1u)) {
                    told |= (uint16_t)(1u << t->area);
                    notice("%s Street Challenges wait for its Mystery Tape item", k_rando_area_names[t->area]);
                }
            }
        }
    }
}

/* ---- recruits done (user, 2026-12-29 18:46: "i did the ryth joins check and when i died and respawned in, she appeared
 * back in rokkaku dai heights") ----
 * A recruit's win sets a Global flag (Rhyth 10, Boogie 11, Cube 12, Jazz 13, Soda 14), and its area's mission offers the
 * challenge only while that flag is clear (mssn0930 "if G10 = 0", 0940, 0945, 0965, 0970). A game over goes back to the
 * last save, so a win since then is lost and the recruit waits again. The character itself comes from its item here, and
 * the check is done, so the flag is put back for every recruit whose check is done: in this seed's game (the own record),
 * sent, or checked on the server. Every scan rather than every 2 s, so it's set before the area's mission looks. */
static void keep_recruits(void)
{
    size_t k;
    for (k = 0; k < RANDO_LOCATIONS; k++) {
        const RandoCharUnlock *u;
        if (g_kind[k] != K_RECRUIT || !(g_own[k] || g_sent[k] || g_state[k] == RANDO_LOC_CHECKED)) continue;
        u = &k_rando_char_unlocks[g_row[k]];
        if (bit_of(GLOBAL_FLAGS, u->gflag)) continue;
        set_bit(GLOBAL_FLAGS, u->gflag, 1);
        fprintf(stderr, "[RANDO] %s's challenge is done in this seed: Global flag %u put back, so it isn't offered again\n",
                u->chr < 24 ? k_rando_char_names[u->chr] : "a recruit", (unsigned)u->gflag);
    }
}

/* ---- progress a save lacks (client.restore_progress, game.restore_progress / restore_tags) ------------------ */
/* Puts back what this seed's game showed done but the loaded save lacks (a game over sends the player to the main menu
 * without saving; a New Game): Graffiti Souls (Get, Possess; a Street Challenge's soul with its Appear bit and its
 * cleared mark), rival wins, Jet ranks and tag spots (not the loaded area's: the game copies its live spots over the
 * record; an area's one-time reset flag too, so its first load does not un-spray them). Mystery Tapes come back
 * through sync_tapes. Only in the free-skate chapter (chapter number 9) and outside Corn's talks. */
static void restore(const int *found, int n)
{
    static uint8_t have[RANDO_LOCATIONS];
    int i, souls = 0, marks = 0, rivals = 0, jets = 0, tags = 0, loaded = -1;
    size_t k;
    int64_t stage = current_stage();
    char text[120];
    memset(have, 0, sizeof have);
    for (i = 0; i < n; i++) have[found[i]] = 1;
    for (k = 0; k < RANDO_TAG_STAGES; k++)
        if (stage >= 0 && k_rando_tag_stages[k].stage == (uint32_t)stage) loaded = k_rando_tag_stages[k].record_area;
    for (k = 0; k < RANDO_LOCATIONS; k++) {
        unsigned r = g_row[k];
        if (!g_own[k] || have[k]) continue;
        switch (g_kind[k]) {
        case K_SOUL: {
            unsigned bit = k_rando_soul_checks[r].bit;
            size_t c;
            set_bit(SOUL_GET, bit, 1);
            set_bit(SOUL_POSSESS, bit, 1);
            souls++;
            for (c = 0; c < RANDO_CHALLENGE_MARKS; c++)
                if (k_rando_challenge_marks[c].soul == bit) {
                    set_bit(SOUL_APPEAR, bit, 1);
                    set_bit(RIDDLE_TAPE_FLAGS, k_rando_challenge_marks[c].mark, 1);
                    marks++;
                }
            break;
        }
        case K_RIVAL:
            set_bit(GLOBAL_FLAGS, k_rando_rivals[r].flag, 1);
            rivals++;
            break;
        case K_JET: {
            uint8_t rank = MEM8(JET_RECORDS + k_rando_jets[r].offset);
            if (rank < RANDO_JET_RANK || rank > RANDO_JET_RANK_MAX) MEM8(JET_RECORDS + k_rando_jets[r].offset) = RANDO_JET_RANK;
            jets++;
            break;
        }
        case K_TAG: {
            const RandoTag *t = &k_rando_tags[r];
            uint32_t s2, a = TAG_RECORD + 8u * (t->record_area * TAG_SLOTS + t->slot), state, written = 0;
            uint32_t parts = t->parts < 10 ? t->parts : 10;
            if (t->record_area == loaded) break;                  /* the loaded area: once the player has left it */
            for (s2 = 0; s2 < TAG_SLOTS * 2 && !written; s2++)
                if (MEM32(TAG_RECORD + 8u * t->record_area * TAG_SLOTS + 4u * s2)) written = 1;
            if (!written) break;                                  /* an area record never written */
            state = MEM32(a);
            if (!tag_done(state, t->parts)) MEM32(a) = state & ~((1u << (3u * parts)) - 1u);
            tags++;
            {
                size_t g;
                for (g = 0; g < RANDO_TAG_RESETS; g++)
                    if (k_rando_tag_resets[g].record_area == t->record_area
                        && (k_rando_tag_resets[g].slots[t->slot >> 5] >> (t->slot & 31u) & 1u))
                        set_bit(GLOBAL_FLAGS, k_rando_tag_resets[g].flag, 1);
            }
            break;
        }
        default: break;
        }
    }
    souls -= marks;
    if (!(souls || marks || rivals || jets || tags)) return;
    {
        const char *what[5] = { souls ? "souls" : NULL, marks ? "challenges" : NULL, rivals ? "rival wins" : NULL,
                                jets ? "Jet ranks" : NULL, tags ? "tags" : NULL };
        size_t len = (size_t)snprintf(text, sizeof text, "Put back what this save was missing:");
        int w, first = 1;
        for (w = 0; w < 5; w++)
            if (what[w] && len < sizeof text) {
                len += (size_t)snprintf(text + len, sizeof text - len, "%s %s", first ? "" : ",", what[w]);
                first = 0;
            }
    }
    notice("%s", text);
    fprintf(stderr, "[RANDO] put back: %d souls, %d challenges, %d rival wins, %d Jet ranks, %d tags\n", souls, marks,
            rivals, jets, tags);
}

void rando_checks_soul_picked(uint32_t soul)
{
    int64_t loc = 0;
    size_t k;
    for (k = 0; k < RANDO_SOUL_CHECKS; k++)
        if (k_rando_soul_checks[k].bit == soul) loc = k_rando_soul_checks[k].location;
    g_scan_now = 1;
    if (!loc) notice("Graffiti Soul %u (not a check)", soul + 1);
    else if (rando_ap_status() != RANDO_AP_IN || !g_live_ready) notice("Graffiti Soul %u: check sent when connected", soul + 1);
    /* connected: the scan sends it (or holds it) and says so */
}

/* Items this slot found for other players: "You sent X to Y", at most SENT_BURST in SENT_WINDOW_MS. The rest are
 * counted and told in one line when the window ends (a release or a big batch of checks sends many at once). */
#define SENT_BURST     3
#define SENT_WINDOW_MS 2000u
static void sent_notices(uint32_t now)
{
    static uint32_t window;     /* when the current window began */
    static int shown, more;     /* told in it / still to be counted in its last line */
    char item[96], player[64];
    int got, dropped, flags = 0;
    if ((shown || more) && now - window >= SENT_WINDOW_MS) {
        if (more) notice("And %d more item%s sent to other players", more, more == 1 ? "" : "s");
        shown = more = 0;
    }
    for (;;) {
        got = rando_ap_next_sent(item, sizeof item, player, sizeof player, &flags, &dropped);
        if (!got && !dropped) break;
        if (!shown && !more) window = now;
        more += dropped;
        if (!got) break;
        if (shown < SENT_BURST) { notice("You sent %s%s%s to %s", rando_item_color(flags), item, RANDO_COLOR_END, player); shown++; }
        else more++;
    }
}

/* The tracker window's snapshot (rando_track.h), a few times a second while it is open. */
#define TRACK_MS 250u
static void track_publish(uint32_t now, int connected)
{
    static RandoTrack t;
    static uint32_t last;
    uint16_t open, reach;
    int i;
    if (!rando_track_wanted() || now - last < TRACK_MS) return;
    last = now;
    memset(&t, 0, sizeof t);
    t.connected = connected;
    t.ready = connected && g_live_ready && g_info.ready;
    snprintf(t.slot, sizeof t.slot, "%s", rando_ap_slot());
    t.offline = rando_local_on();
    if (t.ready) {
        t.health_ups = g_health_ups;
        t.health_ups_total = g_info.health_upgrades;
        t.max_health = rando_capacity(g_info.health_steps, g_info.nhealth_steps, g_info.base_health, g_health_ups, g_info.health_upgrades);
        t.can_ups = g_can_ups;
        t.can_ups_total = g_info.can_upgrades;
        t.max_cans = rando_capacity(g_info.can_steps, g_info.ncan_steps, g_info.base_cans, g_can_ups, g_info.can_upgrades);
        open = rando_checks_open_areas();
        reach = rando_track_reachable(open);
        t.goal_jets = g_info.goal_jets;
        t.tape_items = g_info.tape_items;
        t.goal_done = g_goal_told;
        t.souls = g_soul_items;               t.souls_needed = g_info.souls_required;
        t.tags = g_tags_done;                 t.tags_needed = g_info.tags_needed;
        t.challenges = g_challenges_done;     t.challenges_needed = g_info.challenges_needed;
        t.jets = g_jets_done;                 t.jets_needed = g_info.jets_needed;
        t.tower_unlock = g_tower_item;
        t.tower_open = rando_checks_tower_open();
        t.unlocked = open;
        t.reachable = reach;
        t.tapes = g_tape_items;
        t.chars = g_char_items;
        t.start_area = g_info.start_area;
        t.start_chars = g_info.start_chars;
        for (i = 0; i < (int)RANDO_LOCATIONS; i++) {
            if (g_state[i] == RANDO_LOC_NONE) t.state[i] = RANDO_TR_NONE;
            else if (g_state[i] == RANDO_LOC_CHECKED || g_sent[i]) t.state[i] = RANDO_TR_DONE;
            else if (g_held[i]) {
                unsigned locked = k_rando_locations[i].needs & (uint16_t)~open;
                int a = 0;
                while (a < RANDO_AREA_COUNT - 1 && !(locked >> a & 1u)) a++;
                t.state[i] = RANDO_TR_HELD;
                t.why[i] = (uint8_t)(RANDO_WHY_UNLOCK << 4 | a);
            } else {
                int why = rando_track_why(i, reach, open, g_tape_items, g_info.tape_items);
                t.state[i] = why ? RANDO_TR_NOT_YET : RANDO_TR_GET;
                t.why[i] = (uint8_t)why;
            }
        }
    }
    rando_track_publish(&t);
}

/* ---- traps -------------------------------------------------------------------- */
#define TRAP_SETTLE_MS    3000     /* skating in an area this long before a trap goes off (not straight out of a load) */
#define TRAP_GAP_MS       2500     /* between two traps */
static uint32_t g_skating_since, g_trap_at;

/* Every frame: the traps under way, and the next trap item once you have been skating in an area for a moment (not in
 * the Garage, a load or Corn's talk, not knocked out, and in this seed's save). */
static void traps_frame(uint32_t now)
{
    uint32_t player = 0;
    int active = 0, i, n;
    if (g_save == SAVE_OK && game_loaded() && current_stage() > 0 && !rando_flow_busy()) {
        player = player_object();
        active = player && MEM32(player + 0xC44u) != 1;
    }
    if (!active) g_skating_since = 0;
    else if (!g_skating_since) g_skating_since = now ? now : 1;
    rando_traps_step(now, player, active);
    if (!active || !g_live_ready || !g_progress_loaded || g_traps_done >= g_trap_items) return;
    if (now - g_connected_at < SETTLE_MS || now - g_skating_since < TRAP_SETTLE_MS || now - g_trap_at < TRAP_GAP_MS) return;
    for (i = n = 0; i < g_item_count; i++) {          /* the next trap of the list, in the order they came */
        const RandoItem *k = item_kind(g_items[i]);
        if (!k || k->kind != RANDO_ITEM_TRAP) continue;
        if (n++ < g_traps_done) continue;
        fprintf(stderr, "[RANDO] trap %d of %d: %s (item %d)\n", g_traps_done + 1, g_trap_items, rando_trap_name(k->arg), i);
        rando_traps_fire(k->arg, player);
        break;
    }
    g_traps_done++;
    g_trap_at = now;
    g_progress_dirty = 1;
}

void rando_checks_frame(int connected)
{
    static int found[RANDO_LOCATIONS + 64];
    uint32_t now = now_ms();
    int n;
    tables_init();
    if (g_frame_more) notice("And %d more items", g_frame_more);
    sent_notices(now);
    g_frame_notices = g_frame_more = 0;
    g_live_ready = 0;
    if (connected) take_info();
    if (__atomic_exchange_n(&g_use_save, 0, __ATOMIC_ACQ_REL)) {
        if (g_live_ready) use_save(); else notice("Connect to Archipelago first");
    }
    traps_frame(now);
    if (g_live_ready && g_save == SAVE_OK && now - g_connected_at >= SETTLE_MS && game_loaded())
        capacity_frame(player_object());                   /* every frame: before a pickup or the HUD sees the game's own */
    track_publish(now, connected);
    if (!g_live_ready) { progress_save(); return; }
    if (!g_scan_now && now - g_last_scan < SCAN_MS) return;
    g_scan_now = 0;
    g_last_scan = now;
    rando_ap_location_states(g_loc_ids, g_state, (int)RANDO_LOCATIONS);
    if (!game_loaded()) { progress_save(); return; }   /* title screen, loading a save */
    n = find_checks(found);
    check_save(found, n);
    if (g_save != SAVE_OK) { progress_save(); return; }
    if (now - g_connected_at >= SETTLE_MS) {
        sync_roster(current_stage());
        if (g_char_found) n = find_checks(found);   /* a character the game just unlocked */
        sync_soul_counter();
        apply_refills(player_object());
        {   /* this seed's own record: what the game showed done */
            int i;
            for (i = 0; i < n; i++)
                if (!g_own[found[i]] && g_kind[found[i]] != K_OTHER) { g_own[found[i]] = 1; g_progress_dirty = 1; }
        }
        sync_tapes();
        if (MEM32(CHAPTER_NUMBER) == 9 && !rando_flow_busy()) keep_recruits();
        if (now - g_restore_at >= RESTORE_MS) {
            g_restore_at = now;
            if (MEM32(CHAPTER_NUMBER) == 9 && !rando_flow_busy()) {
                restore(found, n);
                n = find_checks(found);
            }
        }
        report(found, n);
        corn_status();
        g_burst = 0;
    }
    progress_save();
}
