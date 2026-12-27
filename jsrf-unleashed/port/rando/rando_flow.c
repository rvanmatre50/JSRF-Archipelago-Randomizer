/* Archipelago fork: where Corn sends the player, as the old client did it (jsrf.apworld client.py: auto_garage_due,
 * try_auto_garage, bounce_due, try_corn, corn_poll, tower_ask_due, try_tower_ask, finish_tower_ask, garage_poll,
 * track_goal).
 *
 * It runs at the top of the flow's own per-frame step (sub_00051FC0, the flow object in ecx), so every change is made
 * on the game's thread, right before the flow's state machine runs. The flow object is the running mission: +0x4C/+0x54
 * the next chapter and number, +0x58 its id, +0x5C its state (15 = running), +0x2A0 the answer of its last Yes / No
 * talk, +0x1040 its loaded file (first dword: its own stage). A mission is started the way one ends, the engine's map
 * selector's way: next chapter and number, then state 93.
 *
 * Corn's mission is 1:1 (mssn0101, the New Game talk in the Garage). Its text box is TE001, which rando_talk.c fills:
 *   New Game:     his randomizer words; when the box ends (Mission flag 103) the player goes to the free-skate Garage
 *                 (9:97, its character select, then the hub 9:900) instead of Gum's tutorial.
 *   Locked area:  a second in an area whose Unlock item has not arrived (or Gouji's Tower and its finale while the Tower
 *                 is shut) sends the player to Corn with "you can't go to <area> yet", then to the free-skate Garage.
 *   The Tower:    the first time the Tower is open in the free-skate Garage, Corn asks by himself (Yes: the Tower, 8:890;
 *                 No: back to the Garage); after that he stands in the Garage (rando_talk.c's Garage) and asks when the
 *                 player talks to him (Mission flag 143 = the Tower is open, 144 = his question is over).
 * The goal: Gouji beaten (the Tower, then the finale's cutscene stage; or the credits, 8:899). The Jet Ranks goal is
 * counted in rando_checks.c.
 * Also (client.sync_test_runs, garage_return_due, death_step, note_rival_fight):
 *   the save's story chapter number set to 9 in the free-skate Garage (Roboy's Test Run menu and the Test Run character
 *   rewards need it); a story-chapter Garage (doors shut: hi 1-8, where leaving Roboy's menu or the credits put the
 *   player) left for the free-skate Garage after two seconds; Death Link: the player going down (health out) or a rival
 *   battle ending without a win sends a death, a death from another player knocks the player out the game's own way
 *   (game over, the main menu) once they skate in an area, and what the save then lacks comes back (rando_checks.c).
 * Before a jump, as the client did: Mission flags 110-113 cleared when leaving Corn's mission (the walk towards Gum's
 * talk); the played character switched to one in the crew; manager variable 0x198 (the next spawn's start point) set and
 * held for a second; for a Garage entry, variable 6 (where its character select goes) = the chapter's hub. Only for a
 * save tied to the connected seed, only from a mission that has run for a second with its own stage agreeing with the
 * loader's (the client's guard against writing between levels). */
#include <stdio.h>
#include <stdint.h>
#ifdef _WIN32
#include <windows.h>
#else
#include <time.h>
#endif
#include "recomp/gen/recomp_types.h"
#include "rando/rando.h"
#include "rando/rando_mem.h"
#include "rando/rando_tables.h"

#define XBOX_RAM          (64u << 20)
#define FLAG_MGR          0x001EFFB0u
#define CHAPTER_NUMBER    (FLAG_MGR + 0x4u)
#define GLOBAL_FLAGS      (FLAG_MGR + 0x58u)
#define TEST_MENU_SLOT    0x128Au                  /* manager slot of Roboy's Test Run menu */
#define TEST_MENU_VTABLE  0x001CCCD8u
#define VAR_TEST_MENU_SHUT 0x1A2u                  /* 0 while the menu is open */
#define P_DOWN            0xC44u                   /* player: 1 = knocked out */
#define P_HEALTH          0xF98u
#define DEATH_QUIET_MS    30000u                   /* after a death is sent or taken, the knockout it causes is not sent */
#define SHUT_GARAGE_MS    2000u
#define MISSION_FLAGS     (FLAG_MGR + 0x6A14u)     /* story flag bank 0, LSB first */
#define GAME_MGR_PTR      0x0022FCE0u
#define LOADER_SLOT       (0x98u + 4u * 7u)
#define STAGE_CODE        0x1D4u
#define VAR_BASE          0x7868u
#define VAR_SELECT_EXIT   6u
#define VAR_CURRENT_CHAR  0xDu
#define VAR_START         0x198u
#define VAR_CHOSEN_CHAR   0x1ACu
#define MISSION_VTABLE    0x001CAAB0u
#define M_HI              0x4Cu
#define M_NEXT_LO         0x54u
#define M_ID              0x58u
#define M_STATE           0x5Cu
#define M_ANSWER          0x2A0u
#define M_RECORD          0x1040u
#define STATE_RUNNING     15u
#define STATE_START_NEXT  93u
#define CORN_HI           1u
#define CORN_LO           1u
#define CORN_MISSION      0x10001u
#define CREDITS_MISSION   0x80383u                 /* 8:899 */
#define F_SETUP           100u
#define F_TALK            101u
#define F_TALKING         102u
#define F_DONE            103u
#define F_TOWER_OPEN      143u
#define F_ASKED           144u
#define FREE_SKATE        9u
#define GARAGE_LO         97u
#define GARAGE_START      24                       /* the middle of the Garage */
#define STEADY_MS         1000u                    /* a mission must have run this long */
#define LOCKED_MS         1000u                    /* in a locked area this long before Corn sends the player back */
#define HOLD_MS           1000u
#define COOLDOWN_MS       15000u                   /* after a jump, leave the game alone while it loads */
#define ARRIVE_MS         40000u                   /* Corn's mission must show up this soon, else a plain Garage jump */
#define TALK_MS           300000u                  /* his box must be done this soon */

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

static uint32_t var_addr(uint32_t k)
{
    uint32_t gm = MEM32(GAME_MGR_PTR);
    return in_ram(gm, VAR_BASE + 4u * (k + 1u)) ? gm + VAR_BASE + 4u * k : 0;
}

/* Writes variable k when what it holds now is in [lo, hi] (else the address is not what we think). 1 when written. */
static int set_var(uint32_t k, int32_t value, int32_t lo, int32_t hi)
{
    uint32_t a = var_addr(k);
    int32_t now;
    if (!a) return 0;
    now = (int32_t)MEM32(a);
    if (now < lo || now > hi) return 0;
    MEM32(a) = (uint32_t)value;
    return 1;
}

static int mission_flag(uint32_t n) { return (int)(MEM8(MISSION_FLAGS + n / 8u) >> (n % 8u) & 1u); }
static void set_mission_flag(uint32_t n, int v)
{
    if (v) MEM8(MISSION_FLAGS + n / 8u) |= (uint8_t)(1u << (n % 8u));
    else MEM8(MISSION_FLAGS + n / 8u) &= (uint8_t)~(1u << (n % 8u));
}

static int64_t loader_stage(void)
{
    uint32_t gm = MEM32(GAME_MGR_PTR), loader, code;
    if (!in_ram(gm, 0x400)) return -1;
    loader = MEM32(gm + LOADER_SLOT);
    if (!in_ram(loader, 0x400)) return -1;
    code = MEM32(loader + STAGE_CODE);
    return code & 0xFFF0FFF0u ? -1 : (int64_t)code;
}

/* Is there a stage with this code on the disc? The game names a stage Stg<a><b> from a = (code >> 16) % 10 and
   b = (code & 0xFFFF) % 10, in Media\Stage\Custom when a is 4 or b is 6 or more (sub_00036210). The disc has
   Stg00, 10-13, 20-24, 30-34, 50-54 and Custom 08, 09, 18, 19, 28, 29, 38-43, 48, 49. */
static int stage_on_disc(uint32_t code)
{
    static const uint8_t ok[] = { 0, 10, 11, 12, 13, 20, 21, 22, 23, 24, 30, 31, 32, 33, 34, 50, 51, 52, 53, 54,
                                  8, 9, 18, 19, 28, 29, 38, 39, 40, 41, 42, 43, 48, 49 };
    unsigned pair = (code >> 16) % 10u * 10u + (code & 0xFFFFu) % 10u, k;
    for (k = 0; k < sizeof ok; k++) if (ok[k] == pair) return 1;
    return 0;
}

/* A Garage screen of the free-skate chapter that asks the loader for a stage the disc does not have gets the Garage's
   own stage (0) instead. Tester Elf's swap to Love Shockers by talking to them in the Garage (mission 9:995) asked for
   Stg07, which the game retried 4,471 times and then stopped on its "disc error" (2026-12-23 log). The loader builds
   the file name from +0x1D4 again on every try (0x362B7), so the next try loads the Garage. */
static void guard_stage(uint32_t hi, uint32_t lo)
{
    static uint32_t told;
    uint32_t gm = MEM32(GAME_MGR_PTR), loader, code;
    if (hi != FREE_SKATE || !(lo % 100u == 0 || (lo % 100u >= 94u && lo % 100u <= 99u))) return;
    if (!in_ram(gm, 0x400)) return;
    loader = MEM32(gm + LOADER_SLOT);
    if (!in_ram(loader, 0x400)) return;
    code = MEM32(loader + STAGE_CODE);
    if (stage_on_disc(code)) return;
    MEM32(loader + STAGE_CODE) = 0;
    if (told++ < 20)
        fprintf(stderr, "[RANDO] mission %u:%u asked for stage %08X (Stg%u%u), which is not on the disc: the Garage's "
                "own stage instead\n", hi, lo, code, (code >> 16) % 10u, (code & 0xFFFFu) % 10u);
}

/* client.ensure_playable: never arrive as a character who is not in the crew. */
static void ensure_playable(void)
{
    uint32_t crew = rando_checks_crew(), start = rando_checks_start_chars(), a = var_addr(VAR_CURRENT_CHAR);
    int32_t cur, target = -1, c;
    if (!a || !start) return;
    cur = (int32_t)MEM32(a);
    if (cur < 0 || cur >= 24 || crew >> cur & 1u) return;
    if (start >> 6 & 1u) target = 6;                     /* Yoyo, as the client picks among several */
    for (c = 0; c < 24 && target < 0; c++)
        if (start >> c & 1u) target = c;
    if (target < 0) return;
    MEM32(a) = (uint32_t)target;
    set_var(VAR_CHOSEN_CHAR, target, 0, 23);           /* a chosen character waiting to be copied in, if any */
    fprintf(stderr, "[RANDO] playing as character %d, who is not in the crew: switched to %d\n", cur, target);
}

static uint32_t s_flow, s_id, s_state, s_since;          /* how long the flow has been where it is */
static int64_t s_stage = -2;
static uint32_t s_stage_since;
static uint32_t s_hold_until, s_hold_value, s_cooldown_until;
static enum { PH_NONE, PH_ARRIVE, PH_TALK } s_phase;
static enum { PU_NEWGAME, PU_BOUNCE, PU_TOWER } s_purpose;
static uint32_t s_phase_since, s_locked_since;
static int s_corn_off;                                    /* Corn's mission did not show up once: plain jumps from now on */
static int s_asked_this_stay, s_tower_seen;
static int s_knocked, s_rival = -1, s_death_pending;
static uint32_t s_rival_seen, s_rival_over_at;       /* the rival battle's mission last ticking; when it ended */
static uint32_t s_restart_flow;                      /* a fight's old copy handing over to its retry (an id, not read) */
static uint32_t s_death_quiet_until;
static char s_death_source[64];

int rando_flow_busy(void) { return s_phase != PH_NONE; }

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

static int test_menu_open(void)
{
    uint32_t gm = MEM32(GAME_MGR_PTR), obj, a;
    if (!in_ram(gm, 0x8000)) return 0;
    obj = MEM32(gm + 0x98u + 4u * TEST_MENU_SLOT);
    a = var_addr(VAR_TEST_MENU_SHUT);
    return in_ram(obj, 0x200) && MEM32(obj) == TEST_MENU_VTABLE && a && MEM32(a) == 0;
}

/* client.death_place */
static const char *place_of(int64_t stage)
{
    size_t i;
    if (stage == RANDO_TOWER_STAGE) return RANDO_TOWER_NAME;
    for (i = 0; i < sizeof k_rando_finale_stages / sizeof k_rando_finale_stages[0]; i++)
        if (stage == k_rando_finale_stages[i]) return "Shibuya Terminal";
    for (i = 0; i < RANDO_AREA_STAGES; i++)
        if (stage == k_rando_area_stages[i].stage) return k_rando_area_names[k_rando_area_stages[i].area];
    return "the city";
}

static int in_an_area(int64_t stage)
{
    size_t i;
    if (stage == RANDO_TOWER_STAGE) return 1;
    for (i = 0; i < sizeof k_rando_finale_stages / sizeof k_rando_finale_stages[0]; i++)
        if (stage == k_rando_finale_stages[i]) return 1;
    for (i = 0; i < RANDO_TAG_STAGES; i++)                   /* the areas and the Expo stadium */
        if (stage == k_rando_tag_stages[i].stage) return 1;
    return 0;
}

/* Death Link (client.death_step, note_rival_fight). Runs before everything else on every frame.
 * A rival battle starts when its mission runs (state 15). It is lost, and everyone goes down, when its Global flag is
 * still clear and: it starts over (a retry counts as a loss: its mission loads again, or hands
 * over to itself), or its mission has not ticked for a second while others do and then
 * another mission runs, the title is up, or eight seconds have passed. While one mission hands over to the next, the game runs both for a few frames, so "the mission
 * ticking now is not the fight" alone does not end it (an early build sent a death as a fight started), and the fight's mission object is never kept: it is freed when the fight ends, and reading freed memory crashed
 * the engine on the way back to the title. */
/* A rival battle lost (or given up with a retry): everyone with Death Link goes down. */
static void lost_rival(int r, uint32_t now)
{
    char cause[160];
    if ((int32_t)(now - s_death_quiet_until) < 0) {
        fprintf(stderr, "[RANDO] (no death sent: one was sent or taken in the last 30 s)\n");
        return;
    }
    s_death_quiet_until = now + DEATH_QUIET_MS;
    snprintf(cause, sizeof cause, "%s lost the rival battle against the %s.", rando_ap_slot(), k_rando_rivals[r].gang);
    rando_ap_death_send(cause);
    fprintf(stderr, "[RANDO] Death Link out: %s\n", cause);
    nv_window_notice("Death Link: a lost rival battle takes everyone down");
}

static void death_frame(uint32_t flow, uint32_t id, uint32_t state, uint32_t now, int64_t stage, int steady)
{
    uint32_t p = player_object(), hi = id >> 16, lo = id & 0xFFFFu;
    int down = p && MEM32(p + P_DOWN) == 1;
    size_t i;
    char cause[160], source[64];
    if (!rando_checks_death_link()) { s_death_pending = 0; return; }
    if (rando_ap_death_take(source, sizeof source)) {
        if (s_knocked || (int32_t)(now - s_death_quiet_until) < 0)
            fprintf(stderr, "[RANDO] Death Link from %s while you were down already: not taken\n", source);
        else { s_death_pending = 1; snprintf(s_death_source, sizeof s_death_source, "%s", source); }
    }
    if (down && !s_knocked) {                                  /* the player went down: everyone does */
        s_knocked = 1;
        if (hi && (int32_t)(now - s_death_quiet_until) >= 0) {
            s_death_quiet_until = now + DEATH_QUIET_MS;
            snprintf(cause, sizeof cause, "%s went down in %s.", rando_ap_slot(), place_of(stage));
            rando_ap_death_send(cause);
            fprintf(stderr, "[RANDO] Death Link out: %s\n", cause);
            nv_window_notice("Death Link: you went down, so everyone does");
        }
    } else if (p && !down) s_knocked = 0;
    {   /* a rival battle: followed by which missions tick, never through a kept pointer */
        int r = -1;
        if (hi == FREE_SKATE)
            for (i = 0; i < RANDO_RIVALS; i++)
                if (k_rando_rivals[i].mission == lo) r = (int)i;
        if (r >= 0 && state == STATE_START_NEXT && flow == s_restart_flow) {
            /* the old copy, still handing over to the retried fight: already counted */
        } else if (r >= 0 && r == s_rival
            && (state < STATE_RUNNING
                || (state == STATE_START_NEXT && MEM32(flow + M_HI) == FREE_SKATE && MEM32(flow + M_NEXT_LO) == lo))) {
            /* the fight starts over (a retry): its mission loads again, or hands over to itself. Not won: a death */
            if (!(MEM32(GLOBAL_FLAGS) >> k_rando_rivals[r].flag & 1u)) {
                fprintf(stderr, "[RANDO] the %s fight starts over without a win (state %u)\n", k_rando_rivals[r].gang, state);
                lost_rival(r, now);
            }
            s_rival = -1;
            s_rival_over_at = 0;
            s_restart_flow = state == STATE_START_NEXT ? flow : 0;   /* only compared, never read */
        } else if (r >= 0 && state != STATE_START_NEXT) {   /* the fight's own mission, not handing over */
            if (r != s_rival && state == STATE_RUNNING) {
                s_rival = r;
                fprintf(stderr, "[RANDO] the %s fight started (mission 9:%u)\n", k_rando_rivals[r].gang, lo);
            }
            if (r == s_rival) { s_rival_seen = now; s_rival_over_at = 0; }
        } else if (s_rival >= 0) {
            /* another mission ticks: once the fight's own has not ticked for a second, the fight is over */
            if (!s_rival_over_at && now - s_rival_seen >= 1000u) s_rival_over_at = now ? now : 1;
            /* won or not? Decided once another mission runs (the area again after a win) or the title is up (a loss: the
               game over's "return to title"), or after eight seconds */
            if (s_rival_over_at && ((state == STATE_RUNNING && now - s_rival_over_at >= 500u) || hi == 0
                                    || now - s_rival_over_at >= 8000u)) {
                if (MEM32(GLOBAL_FLAGS) >> k_rando_rivals[s_rival].flag & 1u)
                    fprintf(stderr, "[RANDO] the %s fight was won\n", k_rando_rivals[s_rival].gang);
                else {
                    fprintf(stderr, "[RANDO] the %s fight ended without a win\n", k_rando_rivals[s_rival].gang);
                    lost_rival(s_rival, now);
                }
                s_rival = -1;
                s_rival_over_at = 0;
            }
        }
    }
    if (!s_death_pending) return;
    if (s_knocked) { s_death_pending = 0; return; }            /* down already: that death is this one */
    if (!in_an_area(stage) || !p || !steady || !hi || s_phase != PH_NONE || !rando_checks_save_ok()) return;
    MEM32(p + P_HEALTH) = 0;                                   /* the way a hit does it when health runs out */
    MEM32(p + P_DOWN) = 1;
    s_death_pending = 0;
    s_knocked = 1;
    s_death_quiet_until = now + DEATH_QUIET_MS;
    fprintf(stderr, "[RANDO] Death Link in: %s took you down\n", s_death_source);
    {
        char text[120];
        snprintf(text, sizeof text, "Death Link: %s took you down with them", s_death_source);
        nv_window_notice(text);
    }
}

/* client.try_send / send_to_mission */
static void start_mission(uint32_t flow, uint32_t hi, uint32_t lo, int32_t start, const char *why)
{
    uint32_t now = now_ms();
    ensure_playable();
    if (set_var(VAR_START, start, -1, 255)) { s_hold_until = now + HOLD_MS; s_hold_value = (uint32_t)start; }
    if (lo == GARAGE_LO) set_var(VAR_SELECT_EXIT, (int32_t)(hi * 100u), -1, 9999);
    MEM32(flow + M_HI) = hi;
    MEM32(flow + M_NEXT_LO) = lo;
    MEM32(flow + M_STATE) = STATE_START_NEXT;
    s_cooldown_until = now + COOLDOWN_MS;
    s_locked_since = 0;
    fprintf(stderr, "[RANDO] mission %08X -> %u:%u (start point %d): %s\n", MEM32(flow + M_ID), hi, lo, start, why);
}

static void to_garage(uint32_t flow, const char *why)
{
    start_mission(flow, FREE_SKATE, GARAGE_LO, GARAGE_START, why);
}

/* back to Corn's resting words (the New Game text) */
static void corn_rest(void)
{
    s_phase = PH_NONE;
    s_purpose = PU_NEWGAME;
    rando_talk_corn_intro(rando_checks_start_area());
}

/* client.locked_stage_area: the locked area this stage is in (an area index, RANDO_AREA_COUNT for the Tower), or -1 */
static int locked_area(int64_t stage)
{
    size_t i;
    if (stage <= 0 || !rando_checks_settled()) return -1;
    if (stage == RANDO_TOWER_STAGE) return rando_checks_goal_jets() || rando_checks_tower_open() ? -1 : RANDO_AREA_COUNT;
    for (i = 0; i < sizeof k_rando_finale_stages / sizeof k_rando_finale_stages[0]; i++)
        if (stage == k_rando_finale_stages[i]) return rando_checks_goal_jets() || rando_checks_tower_open() ? -1 : RANDO_AREA_COUNT;
    for (i = 0; i < RANDO_AREA_STAGES; i++)
        if (stage == k_rando_area_stages[i].stage)
            return rando_checks_open_areas() >> k_rando_area_stages[i].area & 1u ? -1 : k_rando_area_stages[i].area;
    return -1;
}

void rando_flow_frame(uint32_t flow)
{
    uint32_t now = now_ms(), id, state, rec, hi, lo;
    int64_t stage, own;
    int steady, steady_any, area, cooling;

    if (s_hold_until && (int32_t)(now - s_hold_until) < 0) {     /* keep the start point for a moment */
        uint32_t a = var_addr(VAR_START);
        if (a && MEM32(a) != s_hold_value) set_var(VAR_START, (int32_t)s_hold_value, -1, 255);
    } else s_hold_until = 0;
    if (!in_ram(flow, 0x1100) || MEM32(flow) != MISSION_VTABLE) return;
    id = MEM32(flow + M_ID);
    state = MEM32(flow + M_STATE);
    hi = id >> 16;
    if (flow != s_flow || id != s_id || state != s_state) { s_flow = flow; s_id = id; s_state = state; s_since = now; }
    guard_stage(hi, id & 0xFFFFu);
    stage = loader_stage();
    if (stage != s_stage) {
        s_stage = stage;
        s_stage_since = now;
        if (stage >= 0) rando_talk_verify();               /* a cache copy the game wrote again may be too small */
    }
    rec = MEM32(flow + M_RECORD);
    own = in_ram(rec, 4) ? (int64_t)MEM32(rec) : -1;
    steady = state == STATE_RUNNING && now - s_since >= STEADY_MS && now - s_stage_since >= STEADY_MS
             && stage >= 0 && (own < 0 || own == stage);
    lo = id & 0xFFFFu;
    steady_any = steady;
    if (lo % 100u >= 94u && lo % 100u <= 99u) steady = 0;     /* a Garage screen (character select ...): never from there */
    cooling = s_cooldown_until && (int32_t)(now - s_cooldown_until) < 0;
    death_frame(flow, id, state, now, stage, steady);
    if (!rando_checks_save_ok()) return;

    /* ---- the story chapter: 9 in the free-skate chapter, for Roboy's Test Runs (client.sync_test_runs) ---- */
    if (hi == FREE_SKATE && state == STATE_RUNNING && stage == 0 && rando_checks_settled()) {
        uint32_t ch = MEM32(CHAPTER_NUMBER);
        if (ch <= 8) {
            MEM32(CHAPTER_NUMBER) = 9;
            fprintf(stderr, "[RANDO] story chapter number set to 9 (was %u)\n", ch);
        }
    }

    /* ---- the credits after Gouji (8:899): the story chapter back to 8 while they run. At their end the game adds 1
       to the chapter (sub_00053B40, state 101) and, when that makes 9, takes its own post-game road into the free-skate
       chapter; any other number starts mission <chapter>:96, and 10:96 does not exist ("disc error", tester Elf's
       crash after the credits, 2026-12-23 log). The free-skate chapter sets 9 again by itself. ---- */
    if (id == CREDITS_MISSION && MEM32(CHAPTER_NUMBER) == 9) {
        MEM32(CHAPTER_NUMBER) = 8;
        fprintf(stderr, "[RANDO] story chapter number set to 8 for the credits (the game adds 1 at their end)\n");
    }

    /* ---- a story-chapter Garage (doors shut): back to the free-skate one (client.garage_return_due) ---- */
    /* (from any of its missions but the character select, as the client did: after Test Runs the shut Garage runs 1:0,
       then 1:195; after the credits 2:96, then 2:294) */
    if (hi >= 1 && hi <= 8 && id != CORN_MISSION && lo % 100u != 97u && stage == 0 && s_phase == PH_NONE && steady_any && !cooling
        && now - s_since >= SHUT_GARAGE_MS && MEM32(CHAPTER_NUMBER) == 9 && !test_menu_open()) {
        to_garage(flow, "a story-chapter Garage");
        nv_window_notice("Back to the free-skate Garage");
        return;
    }

    /* ---- the goal: Gouji beaten ---- */
    if (!rando_checks_goal_jets() && rando_checks_settled()) {
        if (stage == RANDO_TOWER_STAGE && rando_checks_tower_open()) s_tower_seen = 1;
        if ((s_tower_seen && stage == RANDO_GOAL_STAGE) || (id == CREDITS_MISSION && rando_checks_tower_open()))
            rando_checks_goal("Gouji is down");
    }

    /* ---- Corn's mission: has it arrived, has his box started ---- */
    if (s_phase == PH_ARRIVE) {
        if (id == CORN_MISSION && state != STATE_START_NEXT && stage == 0 && now - s_stage_since >= STEADY_MS) {
            int talk = mission_flag(F_TALK), talking = mission_flag(F_TALKING), done = mission_flag(F_DONE), chain = 0;
            uint32_t n;
            for (n = 110; n < 120; n++) chain |= mission_flag(n);
            if (talk || talking) {
                if (done) set_mission_flag(F_DONE, 0);          /* 103 next to a talk that has not ended is left over */
                fprintf(stderr, "[RANDO] Corn is talking\n");
            } else if (done || chain) {
                fprintf(stderr, "[RANDO] Corn has had his say\n");
            } else if (state == STATE_RUNNING) {               /* his mission's own setup did not start the talk */
                set_mission_flag(F_SETUP, 1);
                set_mission_flag(F_TALK, 1);
                fprintf(stderr, "[RANDO] Corn's talk did not start by itself: started it\n");
            } else return;                                       /* not running yet: look again */
            s_phase = PH_TALK;
            s_phase_since = now;
            return;
        }
        if (now - s_phase_since > ARRIVE_MS) {
            fprintf(stderr, "[RANDO] Corn's mission did not show up: plain jumps to the Garage from now on\n");
            s_corn_off = 1;
            corn_rest();
            if (steady) to_garage(flow, "Corn's mission did not show up");
            return;
        }
    } else if (s_phase == PH_TALK && now - s_phase_since > TALK_MS) {
        fprintf(stderr, "[RANDO] Corn's box did not finish\n");
        corn_rest();
        if (steady) to_garage(flow, "Corn's box did not finish");
        return;
    }

    /* ---- Corn's box is done: the free-skate Garage, or the Tower on Yes ---- */
    if (id == CORN_MISSION && steady && stage == 0 && s_phase != PH_ARRIVE && mission_flag(F_DONE)) {
        int purpose = s_phase == PH_TALK ? (int)s_purpose : PU_NEWGAME;
        set_mission_flag(110, 0); set_mission_flag(111, 0); set_mission_flag(112, 0); set_mission_flag(113, 0);
        if (purpose == PU_TOWER) {
            int32_t answer = (int32_t)MEM32(flow + M_ANSWER);
            corn_rest();
            if (answer == 1 && rando_checks_tower_open()) {
                start_mission(flow, RANDO_TOWER_MISSION_HI, RANDO_TOWER_MISSION_LO, 0, "yes to the Tower");
                nv_window_notice("You said yes: off to Gouji's Tower. Good luck!");
                return;
            }
            to_garage(flow, "no to the Tower");
            nv_window_notice(rando_talk_garage_ready() ? "You said no: talk to Corn in the Garage when you're ready"
                                                       : "You said no: Corn asks again next time you're in the Garage");
            return;
        }
        corn_rest();
        to_garage(flow, purpose == PU_BOUNCE ? "after Corn's words about a locked area" : "after Corn's New Game talk");
        return;
    }

    /* ---- the free-skate Garage's hub: Corn standing there ---- */
    if (hi == FREE_SKATE && lo % 100u == 0 && state == STATE_RUNNING && stage == 0) {
        int open = rando_checks_settled() && rando_checks_tower_open();
        if (mission_flag(F_TOWER_OPEN) != open) set_mission_flag(F_TOWER_OPEN, open);
        if (mission_flag(F_ASKED)) {
            int32_t answer = (int32_t)MEM32(flow + M_ANSWER);
            if (answer == 1 && open && steady) {
                set_mission_flag(F_ASKED, 0);
                start_mission(flow, RANDO_TOWER_MISSION_HI, RANDO_TOWER_MISSION_LO, 0, "yes to the Tower (Garage)");
                nv_window_notice("You said yes: off to Gouji's Tower. Good luck!");
                return;
            }
            if (answer != 1 || !open) {
                set_mission_flag(F_ASKED, 0);
                fprintf(stderr, "[RANDO] Corn's question in the Garage: answer %d\n", answer);
            }
        }
    }

    /* ---- Corn asks about the Tower by himself: once per seed (every Garage stay when he cannot stand there) ---- */
    if (stage != 0) s_asked_this_stay = 0;
    if (cooling) return;                                       /* after a jump: the next one waits */
    if (s_phase == PH_NONE && !s_corn_off && !s_asked_this_stay && hi == FREE_SKATE && lo % 100u == 0 && steady && stage == 0
        && !rando_checks_goal_jets() && rando_checks_settled() && rando_checks_tower_open()
        && !(rando_talk_garage_ready() && rando_checks_tower_asked())) {
        s_asked_this_stay = 1;
        rando_checks_set_tower_asked();
        rando_talk_tower_question(rando_talk_garage_ready() ? 0 : 2);
        s_phase = PH_ARRIVE;
        s_purpose = PU_TOWER;
        s_phase_since = now;
        start_mission(flow, CORN_HI, CORN_LO, 0, "Corn asks about the Tower");
        nv_window_notice("Gouji's Tower is open: Corn has something to ask you");
        return;
    }

    /* ---- a locked area: back to the Garage through Corn ---- */
    area = hi ? locked_area(stage) : -1;                       /* hi 0: the title screen's demo, no visit */
    if (area < 0) { s_locked_since = 0; return; }
    if (!s_locked_since) s_locked_since = now;
    if (now - s_locked_since < LOCKED_MS || !steady) return;
    {
        const char *name = area < RANDO_AREA_COUNT ? k_rando_area_names[area] : RANDO_TOWER_NAME;
        char text[96];
        if (s_phase == PH_ARRIVE) {                            /* still here although Corn's mission was started */
            fprintf(stderr, "[RANDO] Corn's mission did not show up: plain jumps to the Garage from now on\n");
            s_corn_off = 1;
            corn_rest();
        }
        snprintf(text, sizeof text, "%s is locked: back to the Garage", name);
        nv_window_notice(text);
        if (!s_corn_off && s_phase == PH_NONE) {
            rando_talk_corn_bounce(name, area == RANDO_AREA_COUNT);
            s_phase = PH_ARRIVE;
            s_purpose = PU_BOUNCE;
            s_phase_since = now;
            start_mission(flow, CORN_HI, CORN_LO, 0, "a locked area: to Corn");
        } else {
            to_garage(flow, "a locked area");
        }
    }
}
