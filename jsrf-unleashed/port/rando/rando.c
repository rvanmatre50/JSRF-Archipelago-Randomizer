/* Archipelago fork: the randomizer's code inside the engine. See rando.h.
 *
 * Game addresses are default.xbe's (the standalone USA disc), the same ones the
 * external Archipelago client reads (jsrf.apworld, game.py). The hooks run on
 * the game's own thread (recomp_manual.c), so this file can read and write the
 * game's memory without racing the game.
 *
 * Three ways to run, chosen at start:
 *  - Archipelago (step 4): archipelago.txt in the data folder. The checks and
 *    items are rando_checks.c's (step 5: everything the old client found and
 *    did). Built only with RANDO_AP (rando_ap.cpp, APCpp).
 *  - Offline seed (step 3): jsrf_seed.txt beside the settings file (or the file
 *    named by JSRF_SEED_FILE) says which item each Graffiti Soul gives.
 *  - Neither (step 2): a notice and full spray cans on each soul. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdint.h>
#include <stddef.h>
#include "recomp/gen/recomp_types.h"
#include "rando/rando.h"
#include "rando/rando_mem.h"
#include "rando/rando_tables.h"
#ifdef RANDO_AP
#include "rando/rando_track.h"
#ifdef RANDO_AP
#include "rando/rando_local.h"
#endif
#endif

#define XBOX_RAM          (64u << 20)
#define FLAG_MGR          0x001EFFB0u             /* the story flag manager */
#define SOUL_GET          (FLAG_MGR + 0xF8u)      /* 256 bits: picked up */
#define GAME_MGR_PTR      0x0022FCE0u             /* pointer to the game manager */
#define PLAYER_CTRL_SLOT  12                      /* manager slot of player 1's controller */
#define CTRL_PLAYER_SLOT  0x8D4                   /* controller field: manager slot of the player */
#define P_DOWN            0xC44                   /* player object: 1 = knocked out */
#define P_HEALTH          0xF98
#define P_HEALTH_MAX      0xF9C
#define P_CANS            0xFA0                   /* spray cans */
#define P_CANS_MAX        0xFA4

/* ---- the seed --------------------------------------------------------------- */
typedef struct { int have, own; uint32_t loc, item; char item_name[64]; } SoulCheck;
static SoulCheck g_soul[256];
static char g_seed_name[40], g_slot[40], g_seed_file[600];
static int g_seed_loaded, g_seed_souls, g_seed_checks;

/* The engine's data folder: where the launcher keeps the settings file
 * (JSRF_SETTINGS_FILE = <data folder>\settings), else the current folder. */
static void data_dir(char *out, size_t n)
{
    const char *f = getenv("JSRF_SETTINGS_FILE");
    if (f && f[0]) {
        const char *a = strrchr(f, '\\'), *b = strrchr(f, '/');
        if (b > a) a = b;
        if (a) { snprintf(out, n, "%.*s", (int)(a - f), f); return; }
    }
    snprintf(out, n, ".");
}

void rando_data_dir(char *out, size_t size) { data_dir(out, size); }

static void seed_path(char *out, size_t n)
{
    char dir[512];
    const char *f = getenv("JSRF_SEED_FILE");
    if (f && f[0]) { snprintf(out, n, "%s", f); return; }
    data_dir(dir, sizeof dir);
    snprintf(out, n, "%s/jsrf_seed.txt", dir);
}

/* Splits a line at tabs in place; returns the number of fields. */
static int split_tabs(char *line, char **field, int max)
{
    int n = 0;
    char *p = line;
    while (n < max) {
        field[n++] = p;
        p = strchr(p, '\t');
        if (!p) break;
        *p++ = 0;
    }
    return n;
}

__attribute__((constructor)) static void rando_load_seed(void)
{
    char line[512], *f[8], text[96];
    FILE *fp;
    int lineno = 0, bad = 0;
    seed_path(g_seed_file, sizeof g_seed_file);
    fp = fopen(g_seed_file, "rb");
    if (!fp) {
        fprintf(stderr, "[RANDO] no seed file (%s): step 2 behaviour\n", g_seed_file);
        return;
    }
    while (fgets(line, sizeof line, fp)) {
        size_t l = strlen(line);
        int n;
        while (l && (line[l - 1] == '\n' || line[l - 1] == '\r')) line[--l] = 0;
        if (!l) continue;
        n = split_tabs(line, f, 8);
        if (++lineno == 1) {
            if (n < 2 || strcmp(f[0], "JSRFSEED") != 0 || atoi(f[1]) != 1) {
                fprintf(stderr, "[RANDO] %s is not a version 1 JSRF seed file: ignored\n", g_seed_file);
                fclose(fp);
                return;
            }
            continue;
        }
        if (!strcmp(f[0], "seed") && n >= 2) snprintf(g_seed_name, sizeof g_seed_name, "%s", f[1]);
        else if (!strcmp(f[0], "slot") && n >= 2) snprintf(g_slot, sizeof g_slot, "%s", f[1]);
        else if (!strcmp(f[0], "soul") && n >= 6) {
            unsigned bit = (unsigned)strtoul(f[1], NULL, 10);
            if (bit >= 256) { bad++; continue; }
            g_soul[bit].have = 1;
            g_soul[bit].loc = (uint32_t)strtoul(f[2], NULL, 10);
            g_soul[bit].item = (uint32_t)strtoul(f[3], NULL, 10);
            g_soul[bit].own = atoi(f[4]) != 0;
            snprintf(g_soul[bit].item_name, sizeof g_soul[bit].item_name, "%s", f[5]);
            g_seed_souls++;
            g_seed_checks++;
        } else if (!strcmp(f[0], "loc") && n >= 5) g_seed_checks++;
        else bad++;
    }
    fclose(fp);
    g_seed_loaded = 1;
    fprintf(stderr, "[RANDO] seed %s for %s: %d checks, %d of them Graffiti Souls (%s)%s\n",
            g_seed_name, g_slot, g_seed_checks, g_seed_souls, g_seed_file, bad ? " -- some lines not understood" : "");
    snprintf(text, sizeof text, "Seed loaded for %s: %d checks", g_slot[0] ? g_slot : "?", g_seed_checks);
    nv_window_notice(text);
}

/* ---- the game --------------------------------------------------------------- */
static int in_ram(uint32_t addr, uint32_t span) { return rando_readable(addr, span); }   /* rando_mem.h */

int rando_soul_had(uint32_t soul)
{
    if (soul >= 256) return 1;
    return (int)((MEM32(SOUL_GET + 4u * (soul >> 5)) >> (soul & 31)) & 1u);
}

/* The live player object, or 0 when there is none (loading, menus). */
static uint32_t player_object(void)
{
    uint32_t gm = MEM32(GAME_MGR_PTR), ctrl, slot, p;
    if (!in_ram(gm, 0x8000)) return 0;                  /* slots up to +0x494 */
    ctrl = MEM32(gm + 0x98u + 4u * PLAYER_CTRL_SLOT);
    if (!in_ram(ctrl, 0x1000)) return 0;
    slot = MEM32(ctrl + CTRL_PLAYER_SLOT);
    if (slot >= 0x100) return 0;
    p = MEM32(gm + 0x98u + 4u * slot);
    return in_ram(p, 0x1000) ? p : 0;
}

/* Fills one of the player's meters (value at off, its max at off + 4). 1 when done. */
static int fill(uint32_t off, const char *what)
{
    uint32_t p = player_object();
    int32_t v, max;
    if (!p) { fprintf(stderr, "[RANDO] no player object: %s not filled\n", what); return 0; }
    if (MEM32(p + P_DOWN) == 1) { fprintf(stderr, "[RANDO] player knocked out: %s not filled\n", what); return 0; }
    v = (int32_t)MEM32(p + off);
    max = (int32_t)MEM32(p + off + 4);
    if (max <= 0 || max > 9999 || v < 0) {
        fprintf(stderr, "[RANDO] %s %d of %d look wrong: not filled\n", what, v, max);
        return 0;
    }
    MEM32(p + off) = (uint32_t)max;
    fprintf(stderr, "[RANDO] %s %d -> %d\n", what, v, max);
    return 1;
}

/* ---- Archipelago ------------------------------------------------------------- */
static uint32_t g_flow;             /* the flow object whose step called rando_frame (0 in tests) */

#ifdef RANDO_AP
static int g_ap;                    /* 1: connecting / connected through archipelago.txt */
static int g_ap_status = -1;        /* last status seen (RANDO_AP_...) */
#endif
static int g_ap_request;            /* RANDO_REQ_..., set by the window, taken by the game thread */
static int g_status_lock;
static char g_status_text[160] = "Not connected.";

void rando_ap_request(int what) { __atomic_store_n(&g_ap_request, what, __ATOMIC_RELEASE); }

static void set_status_text(const char *text)
{
    while (__atomic_exchange_n(&g_status_lock, 1, __ATOMIC_ACQUIRE)) { }
    snprintf(g_status_text, sizeof g_status_text, "%s", text);
    __atomic_store_n(&g_status_lock, 0, __ATOMIC_RELEASE);
}

void rando_ap_status_text(char *out, size_t size)
{
    while (__atomic_exchange_n(&g_status_lock, 1, __ATOMIC_ACQUIRE)) { }
    snprintf(out, size, "%s", g_status_text);
    __atomic_store_n(&g_status_lock, 0, __ATOMIC_RELEASE);
}

#ifdef RANDO_AP
static void ap_frame(void)
{
    char name[96], finder[64], text[128];
    int status = rando_ap_status(), index, notify, flags, from;
    int64_t item;
    if (status != g_ap_status && rando_local_on()) {   /* Play Offline: in at once (ap_connect said so) */
        snprintf(text, sizeof text, "Playing the offline seed %s (no server).", rando_ap_slot());
        set_status_text(text);
        g_ap_status = status;
    }
    if (status != g_ap_status) {
        if (status == RANDO_AP_IN) {
            snprintf(text, sizeof text, "Connected to Archipelago as %s", rando_ap_slot());
            nv_window_notice(text);
            snprintf(text, sizeof text, "Connected to %s as %s.", rando_ap_server(), rando_ap_slot());
            set_status_text(text);
        } else if (status == RANDO_AP_REFUSED) {
            nv_window_notice("Archipelago refused the connection: check the slot name and password");
            snprintf(text, sizeof text, "%s refused %s: check the slot name and password.", rando_ap_server(), rando_ap_slot());
            set_status_text(text);
        } else {
            if (g_ap_status == RANDO_AP_IN) nv_window_notice("Lost the connection to Archipelago: trying again");
            snprintf(text, sizeof text, "Connecting to %s as %s...", rando_ap_server(), rando_ap_slot());
            set_status_text(text);
        }
        fprintf(stderr, "[RANDO] Archipelago status %d -> %d\n", g_ap_status, status);
        g_ap_status = status;
    }
    {   /* each new connection: was the seed made with the apworld release these tables come from? (the old
           client's check_release) */
        static int release_gen;
        RandoSlotInfo si;
        rando_ap_slot_info(&si);
        if (si.ready && si.gen != release_gen) {
            release_gen = si.gen;
            if (strcmp(si.release, RANDO_RELEASE) != 0) {
                char made[32];
                if (si.release[0]) snprintf(made, sizeof made, "JSRF v%.15s", si.release);
                else snprintf(made, sizeof made, "an older JSRF build");
                snprintf(text, sizeof text, "Seed made with %s; this JSRF Unleashed is for v%s: some checks may not work",
                         made, RANDO_RELEASE);
                nv_window_notice(text);
            }
            fprintf(stderr, "[RANDO] seed release %s, engine release %s\n", si.release[0] ? si.release : "(none)",
                    RANDO_RELEASE);
        }
    }
    while (rando_ap_next(&index, &item, &notify, &flags, &from, finder, sizeof finder, name, sizeof name))
        rando_checks_item(index, item, flags, from, finder, name);
    rando_checks_frame(status == RANDO_AP_IN);
    if (g_flow) rando_flow_frame(g_flow);
}
#endif

#ifdef RANDO_AP
static void ap_connect(void)
{
    char dir[512], text[160];
    data_dir(dir, sizeof dir);
    static char last[300];
    char key[300];
    if (g_ap) rando_ap_stop();
    g_ap_status = -1;
    g_ap = rando_ap_init(dir);
    snprintf(key, sizeof key, "%s|%s", g_ap ? rando_ap_server() : "", g_ap ? rando_ap_slot() : "");
    if (strcmp(key, last) != 0) {                   /* another server or slot: its item list starts again */
        rando_checks_reset();
        snprintf(last, sizeof last, "%s", key);
    }
    if (g_ap) {
        static int talk_ready;
        if (!talk_ready) {                          /* Corn's New Game words (the start area once the slot is known) */
            talk_ready = 1;
            rando_talk_init();                      /* the game's files, Corn's Garage, the cache copies */
            rando_talk_corn_intro(NULL);
        }
        if (rando_local_on()) {                     /* Play Offline */
            snprintf(text, sizeof text, "Playing the offline seed %s", rando_ap_slot());
            nv_window_notice(text);
            snprintf(text, sizeof text, "Playing the offline seed %s (no server).", rando_ap_slot());
            set_status_text(text);
            return;
        }
        snprintf(text, sizeof text, "Connecting to Archipelago at %s as %s", rando_ap_server(), rando_ap_slot());
        nv_window_notice(text);
        snprintf(text, sizeof text, "Connecting to %s as %s...", rando_ap_server(), rando_ap_slot());
        set_status_text(text);
    } else if (rando_local_missing()[0]) {           /* archipelago.txt names an offline seed that can't be read */
        snprintf(text, sizeof text, "The offline seed %s could not be read: make a new one with Play Offline", rando_local_missing());
        nv_window_notice(text);
        set_status_text("Not connected (the offline seed could not be read).");
    } else {
        static int hinted;
        set_status_text("Not connected (no server and slot in archipelago.txt).");
        if (!hinted) {                              /* the first start: where to connect */
            hinted = 1;
#ifdef __ANDROID__
            nv_window_notice("To play Archipelago: the settings button (top left) > Archipelago > Connect... or Play offline");
#else
            nv_window_notice("To play Archipelago: Archipelago > Connect... or Play Offline... at the top of the window (F11 leaves full screen)");
#endif
        }
    }
}
#endif

void rando_flow_tick(uint32_t flow)
{
    g_flow = flow;
    rando_frame();
    g_flow = 0;
}

void rando_frame(void)
{
    static int started;
    int req = __atomic_exchange_n(&g_ap_request, RANDO_REQ_NONE, __ATOMIC_ACQ_REL);
#ifdef RANDO_AP
    if (!started) {
        started = 1;
        ap_connect();
    }
    if (req == RANDO_REQ_CONNECT) ap_connect();
    else if (req == RANDO_REQ_DISCONNECT && g_ap) {
        int offline = rando_local_on();
        rando_ap_stop();
        g_ap = 0;
        g_ap_status = -1;
        nv_window_notice(offline ? "Stopped the offline seed" : "Disconnected from Archipelago");
        set_status_text("Not connected.");
        rando_track_clear();
    }
    else if (req == RANDO_REQ_USE_SAVE) {
        if (g_ap) rando_checks_use_save(); else nv_window_notice("Connect to Archipelago first");
    }
    if (g_ap) ap_frame();
    else if (rando_track_wanted()) {                  /* no connection: the tracker still hears so, a few times a second */
        static uint32_t calls;
        if (calls++ % 15u == 0) rando_track_clear();   /* every 15th game update: a few times a second */
    }
#else
    (void)req;
    if (!started) {
        started = 1;
        set_status_text("This build has no Archipelago connection.");
    }
#endif
}

void rando_soul_picked(uint32_t soul, int had)
{
    char text[96];
    if (soul >= 256) return;
    fprintf(stderr, "[RANDO] Graffiti Soul %u (bit %u) %s\n", soul + 1, soul,
            had ? "set again (already picked up)" : "picked up");
    if (had) return;
#ifdef RANDO_AP
    if (g_ap) {                                     /* Archipelago: rando_checks.c sends it (or holds it) */
        rando_checks_soul_picked(soul);
        return;
    }
#endif
    if (!g_seed_loaded) {                           /* step 2: a notice and full spray cans */
        snprintf(text, sizeof text, "Graffiti Soul %u picked up", soul + 1);
        nv_window_notice(text);
        if (fill(P_CANS, "spray cans")) nv_window_notice("Spray cans filled");
        return;
    }
    if (!g_soul[soul].have) {                       /* not a check in this seed */
        snprintf(text, sizeof text, "Graffiti Soul %u (not a check in this seed)", soul + 1);
        nv_window_notice(text);
        return;
    }
    {
        const SoulCheck *c = &g_soul[soul];
        fprintf(stderr, "[RANDO] check %u: %s\n", c->loc, c->item_name);
        snprintf(text, sizeof text, "You found %s", c->item_name);
        nv_window_notice(text);
        if (!strcmp(c->item_name, "Spray Can Refill")) fill(P_CANS, "spray cans");
        else if (!strcmp(c->item_name, "Health Refill")) fill(P_HEALTH, "health");
        else fprintf(stderr, "[RANDO] not handed out yet (step 3 gives only the refills): %s\n", c->item_name);
    }
}
