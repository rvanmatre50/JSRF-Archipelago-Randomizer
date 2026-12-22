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
    char     slot[64];
    int      goal_jets, tape_items, goal_done;
    int      souls, souls_needed;               /* Graffiti Soul items / Souls Required */
    int      tags, tags_needed;                 /* tag spots sprayed (-1 not read yet) / needed (0 = off) */
    int      challenges, challenges_needed;
    int      jets, jets_needed;
    int      tower_unlock, tower_open;          /* Gouji's Tower Unlock item / every Tower requirement met */
    uint16_t unlocked, reachable, tapes;        /* area bits: Unlock items (start area included), reachable, tape items */
    uint8_t  state[RANDO_TRACK_LOCATIONS];      /* RANDO_TR_* */
    uint8_t  why[RANDO_TRACK_LOCATIONS];        /* for RANDO_TR_NOT_YET and RANDO_TR_HELD */
} RandoTrack;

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

/* rando_tracker_win.c (Windows), from the game window's thread: open the tracker window or bring it to the front;
 * toggle (F4) also closes it when it is open */
void rando_tracker_open(void *game_hwnd);
void rando_tracker_toggle(void *game_hwnd);

#endif
