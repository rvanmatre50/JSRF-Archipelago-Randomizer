/*
 * rando_gen.h -- Archipelago fork: the in-game randomizer (Play Offline). rando_gen.c makes a JSRF-only seed from the
 * apworld's options, the way the apworld does (its create_regions, create_items and set_rules), with the same logic
 * tables as the tracker; rando_local.c then plays it without a server.
 */
#ifndef JSRF_RANDO_GEN_H
#define JSRF_RANDO_GEN_H
#include <stdint.h>
#include <stddef.h>
#include "rando/rando_tables.h"

#define RANDO_GEN_RANDOM (-1)          /* an option left to chance (as Archipelago's "random") */
#define RANDO_GEN_START_MAX 40         /* items you start with: the start area's Unlock and characters that don't fit */

typedef struct {
    char     name[40];                 /* "Offline-<number>": the seed's name, also the save marker's */
    uint64_t number;                   /* the seed number it was made from */
    char     release[16];              /* the client release that made it (RANDO_RELEASE) */
    int      opt[RANDO_OPTIONS];       /* every option's value as used (random ones rolled), k_rando_options order */
    /* what the apworld's slot data says */
    int      start_area;               /* index into k_rando_area_names */
    uint32_t start_chars;              /* roster bits of the starting characters */
    int      souls_in_pool, souls_required, tags_needed, challenges_needed, jets_needed, goal_jets;
    int      traps[8];                 /* traps by number (rando.h RANDO_TRAP_*) */
    int      hint_points_items;        /* Hint Points items in the pool (each Hint Points Value percent of a hint) */
    int      health_upgrades, can_upgrades;   /* Progressive Health / Progressive Spray Cans items in the pool */
    int      nstart;
    int64_t  start[RANDO_GEN_START_MAX];   /* the items you start with, in order */
    int      nlocations;                   /* locations in this seed */
    int64_t  item_at[RANDO_LOCATIONS];     /* by k_rando_locations index: the item there, 0 = not a location of this seed */
} RandoGenSeed;

/* A new seed: options as k_rando_options lists them (RANDO_GEN_RANDOM: rolled), number 0 = one from the clock. 1 when it
 * worked; 0 and why (an option combination that leaves no room, or no beatable placement found). */
int rando_gen_make(const int *options, uint64_t number, RandoGenSeed *out, char *why, size_t whyn);

/* Checks a seed as Archipelago would: from the starting items, collecting what each reachable location holds, the goal
 * is reached and every location of the seed can be reached. 1 when it is; spheres (when not NULL) gets the number of
 * collection rounds. */
int rando_gen_verify(const RandoGenSeed *s, int *spheres);

/* The seed file (<dir>/offline/<name>.jsrfseed) and its spoiler log (<dir>/offline/<name> spoiler.txt). */
int rando_gen_save(const RandoGenSeed *s, const char *dir, char *why, size_t whyn);
int rando_gen_load(const char *path, RandoGenSeed *out, char *why, size_t whyn);
void rando_gen_seed_path(const char *dir, const char *name, char *out, size_t n);
void rando_gen_spoiler_path(const char *dir, const char *name, char *out, size_t n);

/* The Play Offline window's options, kept between runs (<dir>/offline/options.txt: key=value, "random" allowed) and the
 * seed played last. load: defaults for what the file lacks; last may be NULL. */
void rando_gen_options_load(const char *dir, int *options, char *last, size_t lastn);
int  rando_gen_options_save(const char *dir, const int *options, const char *last);

/* option i's help for the Play Offline window: its name (and range), then the apworld's description, worded for a
 * seed played alone */
void rando_gen_option_help(size_t i, char *out, size_t n);

/* the k_rando_items entry of an item id, NULL for none */
const RandoItem *rando_gen_item(int64_t id);

#endif
