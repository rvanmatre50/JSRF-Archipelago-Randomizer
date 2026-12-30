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
 *   Auto Boost        a boost dash you didn't ask for, and 10 spray cans gone (all of them with fewer than 10; it boosts
 *                    even with none) (user, 2026-12-24 07:20)
 * The timed ones count down only while you are skating in an area (not in the Garage, a menu of the window or a load).
 *
 * The player object, from the recompiled code (default.xbe):
 *   +0xCA4  position (x, y, z); +0xCB0 the position the frame before (sub_00080320 copies it at the end of the update)
 *   +0xCD4  forward speed, signed, game units a frame: every movement state reads and writes it (sub_00097DC0 the ground
 *           one: speed += acceleration, held to the physics settings' maximum at +0x80 of the table at +0x2A0;
 *           sub_0008F070 turns (0, +0xCDC, +0xCD4) into this frame's move). The game's own speeds are km/h / 216:
 *           0.2778 = 60, 1.1574 = 250 (the "fast" flag, sub_00097DC0 +0xA64), 1.3889 = 300.
 *   +0xCDC  vertical speed; +0xE60 the boost timer (B, sub_0009C6A5); +0xC44 1 = knocked out
 *
 * The boost dash (sub_0009C690, called with 1 every frame by the movement states): when the controller object
 * (player +0x24) has 0x20000 in its +0x8C4 (button bit 1, B, newly pressed: sub_000A8xxx builds it from the pad),
 * the boost timer is 0 and +0xC0C is 0, it asks sub_0007FC90 whether the cans (+0xFA0) are at least the boost's cost
 * (the character table at +0xC90, +0x4C) and sub_0007FC60 takes them (never below 0); then +0xE60 = the physics
 * table's (+0x2A0) +0x20, the boost's length. Auto Boost lends the cost for a moment and presses B for you, so the
 * game does its own boost, and takes the loan back if no boost came (in the air, already boosting the whole time). */
#include <stdio.h>
#include <string.h>
#include <stdint.h>
#include <math.h>
#include "recomp/gen/recomp_types.h"
#include "rando/rando.h"
#include "rando/rando_mem.h"

#define P_POS       0xCA4u
#define P_SPEED     0xCD4u
#define P_HEALTH    0xF98u
#define P_CANS      0xFA0u
#define P_BOOST     0xE60u
#define P_CHARACTER 0xC90u                 /* the character's table: +0x4C = a boost's cost in spray cans */

#define AUTOBOOST_CANS     10                   /* Auto Boost takes this many spray cans */
#define AUTOBOOST_TRY_MS   3000u                /* how long it keeps trying to boost (skating time) */
#define AUTOBOOST_PULSE_MS 80u                  /* B up, then down, then up ...: the game boosts on a fresh press */
#define AUTOBOOST_PRESS    (1 << 30)            /* in g_input: B pressed now (with 1 << RANDO_TRAP_AUTO_BOOST: B is ours) */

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
    { "Auto Boost",       0,     NULL },
};

static uint32_t g_left[RANDO_TRAPS];   /* ms a timed trap still runs (counted only while skating in an area) */
static uint32_t g_last_now;
static int g_input;                    /* bit = trap acting on the controller now (read by the input thread) */
static uint32_t g_leak_player;         /* Leaky Cans: the player object and the can count it may not go above */
static int32_t g_leak_cans = -1;
static struct { uint32_t player, left, pulse; int32_t loan; int idle_seen; } g_autoboost;   /* Auto Boost's boost to come */

static float getf(uint32_t addr) { uint32_t u = MEM32(addr); float f; memcpy(&f, &u, sizeof f); return f; }
static void setf(uint32_t addr, float f) { uint32_t u; memcpy(&u, &f, sizeof u); MEM32(addr) = u; }

static void tell(const char *fmt, const char *name, const char *rest)
{
    char text[160];
    snprintf(text, sizeof text, fmt, RANDO_COLOR_TRAP, name, RANDO_COLOR_END, rest);
    nv_window_notice(text);
}

const char *rando_trap_name(int trap) { return trap >= 0 && trap < RANDO_TRAPS && k_traps[trap].name ? k_traps[trap].name : "?"; }

/* Auto Boost is over: the lent cans go back, unless the game took them for its boost */
static void autoboost_end(const char *how)
{
    if (!g_autoboost.left) return;
    if (g_autoboost.loan && rando_readable(g_autoboost.player + P_CANS, 4)) {
        int32_t cans = (int32_t)MEM32(g_autoboost.player + P_CANS), was = cans;
        if (cans >= 0 && cans <= 9999) {
            cans = cans > g_autoboost.loan ? cans - g_autoboost.loan : 0;
            MEM32(g_autoboost.player + P_CANS) = (uint32_t)cans;
            if (g_leak_cans >= 0 && g_autoboost.player == g_leak_player) g_leak_cans = cans;
            fprintf(stderr, "[TRAP] Auto Boost: %s; the %d lent cans back (%d -> %d)\n", how, (int)g_autoboost.loan, (int)was,
                    (int)cans);
        }
    } else fprintf(stderr, "[TRAP] Auto Boost: %s\n", how);
    memset(&g_autoboost, 0, sizeof g_autoboost);
}

void rando_traps_reset(void)
{
    autoboost_end("stopped");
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
    if (trap == RANDO_TRAP_AUTO_BOOST) {
        int32_t cans, taken, cost = 0;
        uint32_t table = MEM32(player + P_CHARACTER);
        autoboost_end("another Auto Boost");                    /* first the last one's loan back */
        cans = (int32_t)MEM32(player + P_CANS);
        if (cans < 0 || cans > 9999) cans = 0;
        taken = cans < AUTOBOOST_CANS ? cans : AUTOBOOST_CANS;
        if (rando_readable(table + 0x4Cu, 4)) {
            cost = (int32_t)MEM32(table + 0x4Cu);
            if (cost < 0 || cost > 100) cost = 0;
        }
        MEM32(player + P_CANS) = (uint32_t)(cans - taken + cost);
        if (g_leak_cans >= 0 && player == g_leak_player) g_leak_cans = cans - taken + cost;
        g_autoboost.player = player;
        g_autoboost.loan = cost;
        g_autoboost.left = AUTOBOOST_TRY_MS;
        g_autoboost.pulse = 0;
        g_autoboost.idle_seen = MEM32(player + P_BOOST) == 0;
        if (taken) snprintf(rest, sizeof rest, "You boost off and burn %d spray can%s", (int)taken, taken == 1 ? "" : "s");
        else snprintf(rest, sizeof rest, "You boost off with no spray cans to burn");
        fprintf(stderr, "[TRAP] Auto Boost: cans %d -> %d, with the boost's %d lent until it goes\n", (int)cans,
                (int)(cans - taken), (int)cost);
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
    return g_autoboost.left != 0;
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
    if (g_autoboost.left) {                              /* Auto Boost: press B until the game boosts */
        if (!active || player != g_autoboost.player) autoboost_end("no boost: left the area or went down");
        else {
            uint32_t boost = MEM32(player + P_BOOST);
            if (g_autoboost.idle_seen && boost) {
                fprintf(stderr, "[TRAP] Auto Boost: boosted (cans now %d)\n", (int)(int32_t)MEM32(player + P_CANS));
                memset(&g_autoboost, 0, sizeof g_autoboost);       /* the game took the lent cans for it */
            } else if (g_autoboost.left <= dt) autoboost_end("no boost in time");
            else {
                g_autoboost.left -= dt;
                if (!boost) g_autoboost.idle_seen = 1;           /* a boost already going: wait for it to end first */
                if (g_autoboost.idle_seen) {
                    g_autoboost.pulse += dt;
                    bits |= 1 << RANDO_TRAP_AUTO_BOOST;
                    if (g_autoboost.pulse / AUTOBOOST_PULSE_MS % 2u) bits |= AUTOBOOST_PRESS;   /* up first, so the press is new */
                }
            }
        }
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
    if (bits & (1 << RANDO_TRAP_AUTO_BOOST)) analog[1] = bits & AUTOBOOST_PRESS ? 255 : 0;   /* over Speed Limit's */
}
