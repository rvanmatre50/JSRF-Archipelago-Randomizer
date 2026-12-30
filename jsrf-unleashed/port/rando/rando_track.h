/*
 * rando_track.h -- Archipelago fork: the tracker's data. The game thread fills a snapshot of the slot (rando_checks.c)
 * a few times a second while the tracker window is open; the window (rando_tracker_win.c) takes the newest one.
 * The logic is the apworld's own (create_regions / set_rules), from the tables gen_tables.py writes.
 */
#ifndef JSRF_RANDO_TRACK_H
#define JSRF_RANDO_TRACK_H

#include <stdint.h>
#include "rando/rando_tables.h"

#define RANDO_TRACK_LOCATIONS (sizeof k_rando_locations / sizeof k_rando_locations[0])

/* a location, as the tracker shows it */
enum { RANDO_TR_NONE,        /* not in this slot */
       RANDO_TR_GET,         /* in logic: the items you have let you get it */
       RANDO_TR_NOT_YET,     /* not in logic yet */
       RANDO_TR_HELD,        /* found in the game, held until its area's Unlock arrives */
       RANDO_TR_DONE };      /* checked */
/* why a location isn't in logic: (RANDO_WHY_* << 4) | area index */
enum { RANDO_WHY_NONE, RANDO_WHY_UNLOCK, RANDO_WHY_PATH, RANDO_WHY_TAPE };

typedef struct {
    unsigned serial;             /* set by rando_track_publish */
    int      connected, ready;   /* connected to the server / the slot's details are in */
    int      offline;            /* Play Offline: a seed made in the game, no server (rando_local.c) */
    char     slot[64];
    int      goal_jets, tape_items, goal_done;
    int      souls, souls_needed;               /* Graffiti Soul items / Souls Required */
    int      tags, tags_needed;                 /* tag spots sprayed (-1 not read yet) / needed (0 = off) */
    int      challenges, challenges_needed;
    int      jets, jets_needed;
    int      tower_unlock, tower_open;          /* Gouji's Tower Unlock item / every Tower requirement met */
    int      health_ups, health_ups_total, max_health;   /* Progressive Health received / in the seed / the max health now */
    int      can_ups, can_ups_total, max_cans;           /* the same for spray cans */
    uint16_t unlocked, reachable, tapes;        /* area bits: Unlock items (start area included), reachable, tape items */
    uint32_t chars;                             /* character items received (bit = character id) */
    int      start_area;                        /* the starting area (its Unlock is given at the start), -1 not known */
    uint32_t start_chars;                       /* the starting characters (not items in the seed) */
    uint8_t  state[RANDO_TRACK_LOCATIONS];      /* RANDO_TR_* */
    uint8_t  why[RANDO_TRACK_LOCATIONS];        /* for RANDO_TR_NOT_YET and RANDO_TR_HELD */
} RandoTrack;

/* ---- hints: the server's hint list for this slot. rando_ap.cpp keeps it (from the network thread) and the window
 * reads it itself, so it stays live while the game is paused. The server only shares the hints that involve this
 * slot: items for it, wherever they are, and items in its world, whoever they are for. ---- */
#define RANDO_HINTS_MAX 160
enum { RANDO_HINT_UNSPECIFIED = 0, RANDO_HINT_NO_PRIORITY = 10, RANDO_HINT_AVOID = 20, RANDO_HINT_PRIORITY = 30,
       RANDO_HINT_FOUND = 40 };          /* Archipelago's HintStatus */
typedef struct {
    int64_t  item, location;
    int16_t  item_index;                 /* for_me: the item's index in k_rando_items, else -1 */
    int16_t  loc_index;                  /* in_my_world: the location's index in k_rando_locations, else -1 */
    uint8_t  for_me, in_my_world;        /* the item is for this slot / the location is in this slot's world */
    uint8_t  found, status, flags;       /* checked already / RANDO_HINT_* / the item's classification (1 progression) */
    char     item_name[64];
    char     location_name[96];
    char     player[48];                 /* the other player (whose world, or whose item); empty when both are this slot */
    char     entrance[48];
} RandoHint;
typedef struct {
    int       on;                        /* connected, and the server's list has come in */
    int       points, cost;              /* hint points (-1 not known yet) / what a hint costs (0: free) */
    int       count;
    RandoHint hint[RANDO_HINTS_MAX];
    char      asking[64];                /* the item asked for here, until the server answers */
    char      answer[240];               /* the server's answer to the last hint asked here */
    /* points (above) = the server's points + this slot's Hint Points balance (apworld Hint Points items) */
    int       server_points;             /* the server's own (-1 not known yet) */
    int       bonus_items, bonus_value;  /* Hint Points items received / each worth this percent of a hint */
    int       bonus_points, spent;       /* what they come to at today's cost / spent by this slot's CreateHints */
    int       offline;                   /* Play Offline (rando_local.c): the hints are the client's own, no server */
} RandoHints;

/* the areas reachable from the Garage with these Unlock items (two-way connections, k_rando_connections) */
uint16_t rando_track_reachable(uint16_t unlocked);
/* 0 when location i (index into k_rando_locations) is in logic, else (RANDO_WHY_* << 4) | area */
int rando_track_why(int i, uint16_t reachable, uint16_t unlocked, uint16_t tapes, int tape_items);

/* the exchange between the game thread and the window (any thread) */
void rando_track_want(int on);                 /* the window opened / closed */
int  rando_track_wanted(void);
void rando_track_publish(RandoTrack *t);       /* game thread: stamps t->serial and keeps a copy */
void rando_track_clear(void);                  /* not connected any more (Disconnect) */
int  rando_track_take(RandoTrack *out, unsigned *serial);   /* 1 with a copy when newer than *serial */

/* rando_ap.cpp, from any thread: a copy of the hints (returns a number that changes when they do), and asking the
 * server for a hint for one of this slot's items (Archipelago's !hint, paid with the server's hint points; when those
 * fall short and the Hint Points balance covers it, CreateHints at the item's place, paid from the balance; 0 when not
 * connected) */
unsigned rando_ap_hints(RandoHints *out);
int      rando_ap_hint(const char *item_name);
unsigned rando_ap_hints_serial(void);
int      rando_ap_hinted_places(uint8_t *bits, int count);   /* the places in this world holding a hinted item */
/* rando_tracker_win.c (Windows), from the game window's thread: open the tracker window or bring it to the front;
 * toggle (F4) also closes it when it is open */
void rando_tracker_open(void *game_hwnd);
void rando_tracker_toggle(void *game_hwnd);

#endif
