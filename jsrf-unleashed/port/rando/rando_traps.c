/* Archipelago fork: what the apworld's trap items do (user, 2026-12-22).
 *
 * rando_checks.c decides when a trap goes off (one at a time, once you have been skating in an area for a moment) and
 * counts the ones already set off in the progress file; this file does the trap itself:
 *   Spray Can Spill  you drop half of your spray cans (player +0xFA0)
 *   (1, Bruised, half your health: taken out before the v1.9a release, user 2026-12-22 21:30; its number isn't reused)
 *   Leaky Cans       20 s: spray cans you pick up do not count (the can count is put back when it goes up)
 *   Backwards Day    15 s: the left stick's left and right are swapped (the controller's state, rando_input_filter)
 *   Butterfingers    15 s: A (jump) and the R trigger (spray, talk) swap places
 *   Speed Limit      15 s: the forward speed is held under a cap, and B (the boost dash) does nothing
 *   Death's Door     your health (+0xF98) goes down to 1, never 0: no game over, no Death Link (user, 2026-12-22 21:00)
 * The timed ones count down only while you are skating in an area (not in the Garage, a menu of the window or a load).
 *
 * The player object, from the recompiled code (default.xbe):
 *   +0xCA4  position (x, y, z); +0xCB0 the position the frame before (sub_00080320 copies it at the end of the update)
 *   +0xCD4  forward speed, signed, game units a frame: every movement state reads and writes it (sub_00097DC0 the ground
 *           one: speed += acceleration, held to the physics settings' maximum at +0x80 of the table at +0x2A0;
 *           sub_0008F070 turns (0, +0xCDC, +0xCD4) into this frame's move). The game's own speeds are km/h / 216:
 *           0.2778 = 60, 1.1574 = 250 (the "fast" flag, sub_00097DC0 +0xA64), 1.3889 = 300.
 *   +0xCDC  vertical speed; +0xE60 the boost timer (B, sub_0009C6A5); +0xC44 1 = knocked out */
#include <stdio.h>
#include <string.h>
#include <stdint.h>
#include <math.h>
#include "recomp/gen/recomp_types.h"
#include "rando/rando.h"

#define P_POS       0xCA4u
#define P_SPEED     0xCD4u
#define P_HEALTH    0xF98u
#define P_CANS      0xFA0u

/* Speed Limit's cap, in the game's units (km/h / 216): 0.35 is about 75 "km/h". A first guess until a play test's log
 * gives the usual top speed ("[TRAP] skated ..." lines). */
#define SPEED_CAP   0.35f

static const struct { const char *name; uint32_t ms; const char *what; } k_traps[RANDO_TRAPS] = {
    { "Spray Can Spill", 0,     NULL },
    { NULL,              0,     NULL },     /* 1: was Bruised */
    { "Leaky Cans",      20000, "Spray cans you pick up leak away for 20 seconds" },
    { "Backwards Day",   15000, "Left and right are swapped for 15 seconds" },
    { "Butterfingers",   15000, "Jump and spray are swapped for 15 seconds" },
    { "Speed Limit",     15000, "Slow down for 15 seconds, and no boosting" },
    { "Death's Door",    0,     NULL },
};

static uint32_t g_left[RANDO_TRAPS];   /* ms a timed trap still runs (counted only while skating in an area) */
static uint32_t g_last_now;
static int g_input;                    /* bit = trap acting on the controller now (read by the input thread) */
static uint32_t g_leak_player;         /* Leaky Cans: the player object and the can count it may not go above */
static int32_t g_leak_cans = -1;

static float getf(uint32_t addr) { uint32_t u = MEM32(addr); float f; memcpy(&f, &u, sizeof f); return f; }
static void setf(uint32_t addr, float f) { uint32_t u; memcpy(&u, &f, sizeof u); MEM32(addr) = u; }

static void tell(const char *fmt, const char *name, const char *rest)
{
    char text[160];
    snprintf(text, sizeof text, fmt, RANDO_COLOR_TRAP, name, RANDO_COLOR_END, rest);
    nv_window_notice(text);
}

const char *rando_trap_name(int trap) { return trap >= 0 && trap < RANDO_TRAPS && k_traps[trap].name ? k_traps[trap].name : "?"; }

void rando_traps_reset(void)
{
    memset(g_left, 0, sizeof g_left);
    g_leak_cans = -1;
    __atomic_store_n(&g_input, 0, __ATOMIC_RELEASE);
}

int rando_traps_fire(int trap, uint32_t player)
{
    char rest[96];
    if (trap < 0 || trap >= RANDO_TRAPS || !k_traps[trap].name) return 0;
    if (trap == RANDO_TRAP_SPILL) {
        int32_t cans = (int32_t)MEM32(player + P_CANS);
        if (cans <= 0 || cans > 9999) snprintf(rest, sizeof rest, "You had no spray cans to drop");
        else {
            int32_t lost = cans - cans / 2;
            MEM32(player + P_CANS) = (uint32_t)(cans / 2);
            snprintf(rest, sizeof rest, "You dropped %d spray can%s", (int)lost, lost == 1 ? "" : "s");
            if (g_leak_cans >= 0) g_leak_cans = cans / 2;
        }
        fprintf(stderr, "[TRAP] Spray Can Spill: cans %d -> %d\n", (int)cans, (int)(int32_t)MEM32(player + P_CANS));
        tell("%s%s%s! %s", k_traps[trap].name, rest);
        return 1;
    }
    if (trap == RANDO_TRAP_DEATHS_DOOR) {
        int32_t hp = (int32_t)MEM32(player + P_HEALTH);
        if (hp <= 1 || hp > 9999) snprintf(rest, sizeof rest, "You were already down to your last bit of health");
        else {
            MEM32(player + P_HEALTH) = 1;
            snprintf(rest, sizeof rest, "You are down to your last bit of health");
        }
        fprintf(stderr, "[TRAP] Death's Door: health %d -> %d\n", (int)hp, (int)(int32_t)MEM32(player + P_HEALTH));
        tell("%s%s%s! %s", k_traps[trap].name, rest);
        return 1;
    }
    g_left[trap] = k_traps[trap].ms;                /* again while it runs: the full time again */
    fprintf(stderr, "[TRAP] %s for %u ms\n", k_traps[trap].name, (unsigned)k_traps[trap].ms);
    tell("%s%s%s! %s", k_traps[trap].name, k_traps[trap].what);
    return 1;
}

int rando_traps_running(void)
{
    int k;
    for (k = 0; k < RANDO_TRAPS; k++) if (g_left[k]) return 1;
    return 0;
}

void rando_traps_cans_set(uint32_t player)
{
    if (g_leak_cans >= 0 && player == g_leak_player) g_leak_cans = (int32_t)MEM32(player + P_CANS);
}

/* How fast the player really goes (the log only): the top forward speed and distance a frame of each stay in an
 * area, and every second of a Speed Limit. */
static struct { uint32_t player; float pos[3]; int have; float top_speed, top_moved; uint32_t frames, since, said; } g_probe;

static void probe(uint32_t now, uint32_t player, int active)
{
    float pos[3], speed, moved;
    int k;
    if (!active || player != g_probe.player) {
        if (g_probe.have && g_probe.frames > 60)
            fprintf(stderr, "[TRAP] skated %u frames in %.1f s: top forward speed %.3f, top distance a frame %.3f\n",
                    (unsigned)g_probe.frames, (now - g_probe.since) / 1000.0, g_probe.top_speed, g_probe.top_moved);
        memset(&g_probe, 0, sizeof g_probe);
        if (!active) return;
        g_probe.player = player;
        g_probe.since = g_probe.said = now;
    }
    for (k = 0; k < 3; k++) pos[k] = getf(player + P_POS + 4u * (uint32_t)k);
    speed = fabsf(getf(player + P_SPEED));
    moved = g_probe.have ? sqrtf((pos[0] - g_probe.pos[0]) * (pos[0] - g_probe.pos[0])
                                 + (pos[1] - g_probe.pos[1]) * (pos[1] - g_probe.pos[1])
                                 + (pos[2] - g_probe.pos[2]) * (pos[2] - g_probe.pos[2])) : 0.0f;
    memcpy(g_probe.pos, pos, sizeof pos);
    g_probe.have = 1;
    g_probe.frames++;
    if (speed == speed && speed < 100.0f && speed > g_probe.top_speed) g_probe.top_speed = speed;
    if (moved == moved && moved < 10.0f && moved > g_probe.top_moved) g_probe.top_moved = moved;   /* not a warp */
    if (g_left[RANDO_TRAP_SPEED_LIMIT] && now - g_probe.said >= 1000) {
        g_probe.said = now;
        fprintf(stderr, "[TRAP] Speed Limit: forward speed %.3f, moved %.3f this frame\n", speed, moved);
    }
}

void rando_traps_step(uint32_t now, uint32_t player, int active)
{
    uint32_t dt = now - g_last_now;
    int k, bits = 0;
    g_last_now = now;
    if (dt > 250) dt = 0;                          /* a load or a stall: not counted */
    if (!player) active = 0;
    for (k = 0; k < RANDO_TRAPS; k++) {
        if (!g_left[k]) continue;
        if (active) {
            if (g_left[k] <= dt) {
                g_left[k] = 0;
                fprintf(stderr, "[TRAP] %s is over\n", k_traps[k].name);
                tell("%s%s%s is over%s", k_traps[k].name, "");
                continue;
            }
            g_left[k] -= dt;
            bits |= 1 << k;
        }
    }
    if (active && g_left[RANDO_TRAP_LEAKY]) {
        int32_t cans = (int32_t)MEM32(player + P_CANS);
        if (player != g_leak_player || g_leak_cans < 0) { g_leak_player = player; g_leak_cans = cans; }
        else if (cans > g_leak_cans && cans <= 9999) {
            fprintf(stderr, "[TRAP] Leaky Cans: cans %d -> %d\n", (int)cans, (int)g_leak_cans);
            MEM32(player + P_CANS) = (uint32_t)g_leak_cans;
        } else g_leak_cans = cans;
    } else if (!g_left[RANDO_TRAP_LEAKY]) g_leak_cans = -1;
    if (active && g_left[RANDO_TRAP_SPEED_LIMIT]) {
        float s = getf(player + P_SPEED);
        if (s > SPEED_CAP) setf(player + P_SPEED, SPEED_CAP);
        else if (s < -SPEED_CAP) setf(player + P_SPEED, -SPEED_CAP);
    }
    if (player) probe(now, player, active);
    __atomic_store_n(&g_input, bits, __ATOMIC_RELEASE);
}

/* src/input/xinput_device.c, after the pad and the keyboard are read: the controller state the game is about to see.
 * analog: A B X Y Black White LT RT (0-255); axes: left x, left y, right x, right y. */
void rando_input_filter(unsigned port, unsigned short *buttons, unsigned char *analog, short *axes)
{
    int bits = __atomic_load_n(&g_input, __ATOMIC_ACQUIRE);
    (void)buttons;
    if (port != 0 || !bits) return;
    if (bits & (1 << RANDO_TRAP_BACKWARDS)) axes[0] = (short)(-1 - axes[0]);
    if (bits & (1 << RANDO_TRAP_BUTTERFINGERS)) {
        unsigned char a = analog[0];
        analog[0] = analog[7];
        analog[7] = a;
    }
    if (bits & (1 << RANDO_TRAP_SPEED_LIMIT)) analog[1] = 0;
}
