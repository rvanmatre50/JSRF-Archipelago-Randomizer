/*
 * rando_local.h -- Archipelago fork: Play Offline (rando_local.c). The same calls as rando_ap.cpp's (rando.h,
 * rando_track.h), for a seed made in the game; rando_ap.cpp hands each call here while an offline seed is played
 * (archipelago.txt: offline=<name>).
 */
#ifndef JSRF_RANDO_LOCAL_H
#define JSRF_RANDO_LOCAL_H
#include <stdint.h>
#include <stddef.h>
#include "rando/rando.h"
#include "rando/rando_track.h"
#ifdef __cplusplus
extern "C" {
#endif
int  rando_local_on(void);
int  rando_local_init(const char *data_dir, const char *name);   /* 1 when the seed file was read */
const char *rando_local_missing(void);   /* the seed archipelago.txt named, when it could not be read ("" else) */
void rando_local_missing_clear(void);
void rando_local_stop(void);
int  rando_local_status(void);
const char *rando_local_slot(void);
const char *rando_local_server(void);
void rando_local_slot_info(RandoSlotInfo *out);
int  rando_local_next(int *index, int64_t *item, int *notify, int *flags, int *from, char *finder, size_t finder_size,
                      char *name, size_t name_size);
int  rando_local_next_sent(char *item, size_t item_size, char *player, size_t player_size, int *flags, int *dropped);
void rando_local_send(const int64_t *locations, int count);
void rando_local_location_states(const int64_t *locations, uint8_t *state, int count);
int  rando_local_location_flags(int64_t location);
void rando_local_goal(void);
unsigned rando_local_hints(RandoHints *out);
int  rando_local_hint(const char *item_name);
unsigned rando_local_hints_serial(void);
int  rando_local_hinted_places(uint8_t *bits, int count);
#ifdef __cplusplus
}
#endif
#endif
