/*
 * rando_track.c -- Archipelago fork: the tracker's logic and the snapshot exchange (rando_track.h).
 *
 * In logic, as the apworld decides it: every area in the location's `areas` bits is reachable (its Unlock item and a
 * connection to the Garage through reachable areas), and with Mystery Tape items, every tape item in its `tapes` bits
 * has arrived. That covers each soul's extra reach, Street Challenges' tapes, and Roboy's Test Runs for Jet ranks and
 * the Test Run characters (their area, its souls' reach and its tape). gen_tables.py writes the bits.
 */
#include <string.h>
#include "rando/rando_track.h"

uint16_t rando_track_reachable(uint16_t unlocked)
{
    uint16_t reach = 0;
    int grew = 1;
    while (grew) {
        size_t c;
        grew = 0;
        for (c = 0; c < RANDO_CONNECTIONS; c++) {
            int d;
            for (d = 0; d < 2; d++) {
                unsigned src = d ? k_rando_connections[c].b : k_rando_connections[c].a;
                unsigned dst = d ? k_rando_connections[c].a : k_rando_connections[c].b;
                if (dst == RANDO_GARAGE_NODE || (reach >> dst & 1u) || !(unlocked >> dst & 1u)) continue;
                if (src == RANDO_GARAGE_NODE || (reach >> src & 1u)) { reach |= (uint16_t)(1u << dst); grew = 1; }
            }
        }
    }
    return reach;
}

static int first_bit(unsigned m) { int a = 0; while (m && !(m & 1u)) { m >>= 1; a++; } return a; }

int rando_track_why(int i, uint16_t reachable, uint16_t unlocked, uint16_t tapes, int tape_items)
{
    const RandoLogic *l = &k_rando_logic[i];
    unsigned miss = l->areas & (uint16_t)~reachable;
    if (miss) {
        /* name the location's own area first, then an area whose Unlock is missing, then one with no way in */
        unsigned locked = miss & (uint16_t)~unlocked;
        int a = (miss >> l->region & 1u) ? l->region : first_bit(locked ? locked : miss);
        return ((unlocked >> a & 1u) ? RANDO_WHY_PATH : RANDO_WHY_UNLOCK) << 4 | a;
    }
    if (tape_items && (l->tapes & (uint16_t)~tapes)) {
        unsigned need = l->tapes & (uint16_t)~tapes;
        int a = (need >> l->region & 1u) ? l->region : first_bit(need);
        return RANDO_WHY_TAPE << 4 | a;
    }
    return 0;
}

/* ---- the exchange: a spin lock around one copy (the game thread writes a few times a second, the window reads) ---- */
static RandoTrack g_copy;
static unsigned g_serial;
static int g_lock, g_want;

static void lock(void)   { while (__atomic_exchange_n(&g_lock, 1, __ATOMIC_ACQUIRE)) { } }
static void unlock(void) { __atomic_store_n(&g_lock, 0, __ATOMIC_RELEASE); }

void rando_track_want(int on) { __atomic_store_n(&g_want, on ? 1 : 0, __ATOMIC_RELEASE); }
int  rando_track_wanted(void) { return __atomic_load_n(&g_want, __ATOMIC_ACQUIRE); }

void rando_track_publish(RandoTrack *t)
{
    lock();
    t->serial = ++g_serial;
    memcpy(&g_copy, t, sizeof g_copy);
    unlock();
}

void rando_track_clear(void)
{
    static RandoTrack blank;
    memset(&blank, 0, sizeof blank);
    rando_track_publish(&blank);
}

int rando_track_take(RandoTrack *out, unsigned *serial)
{
    int newer;
    lock();
    newer = g_serial != *serial;
    if (newer) { memcpy(out, &g_copy, sizeof *out); *serial = g_serial; }
    unlock();
    return newer;
}
