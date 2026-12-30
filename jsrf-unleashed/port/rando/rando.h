/* Archipelago fork: the randomizer's code inside the engine.
 *
 * rando.c: the soul hook, the offline seed file and the Archipelago
 * connection's life (status, notices, the menu's requests).
 * rando_checks.c: what the old external client did in the game (checks,
 * character roster, soul counter, refills, held checks, the save marker).
 * rando_ap.cpp: the connection itself (APCpp). */
#ifndef JSRF_RANDO_H
#define JSRF_RANDO_H
#include <stdint.h>
#include <stddef.h>

/* Called around sub_00039E80 (default.xbe 0x39E80: flag manager 0x1EFFB0,
 * thiscall, one argument = soul number 0-255; sets the soul's Get and Possess
 * bits). Callers: the end of the soul pickup (0x42A30, the soul from the
 * pickup object's +0xA4) and the Test Run rewards (0x11ABAC..0x11ABEA). */
int  rando_soul_had(uint32_t soul);                 /* before: was it already picked up? */
void rando_soul_picked(uint32_t soul, int had);     /* after the game set it */
/* a tag spot (stage code, slot) that holds a hinted item not found yet: the game draws its arrow and its pause map
   dot green (recomp_manual.c, while drawing; game thread) */
int  rando_spot_hinted(uint32_t stage, uint32_t slot);
int  rando_spots_hinted(void);                       /* how many such spots there are (0: draw as the game does) */
/* The pause map's other dots: a soul (Graffiti Soul or Street Challenge soul, by its soul bit) or a character waiting
   to join (by character number) whose place holds a hinted item. rando_map_hinted() counts tags, souls and characters
   (0: draw as the game does); call it first, it refreshes the lists. */
int  rando_map_hinted(void);
int  rando_soul_hinted(uint32_t bit);
/* rando_checks.c: the colour of soul `bit`'s glow (0xRRGGBB) for what its location holds, 0 for the game's own white:
   progression plum, useful blue (Archipelago's colours); filler and traps (not given away) and unknown ones white */
uint32_t rando_soul_glow(uint32_t bit);
int  rando_char_hinted(uint32_t chr);

/* Called on the game thread every frame (recomp_manual.c, the mission update
 * sub_00051FC0, with its flow object): starts and runs the Archipelago
 * connection. rando_frame is the same without a flow (tests). */
void rando_flow_tick(uint32_t flow);
void rando_frame(void);

/* From the window's Archipelago menu (any thread); the game thread acts on it
 * in rando_frame. CONNECT reads archipelago.txt again and (re)connects;
 * USE_SAVE ties the loaded save to the seed even though it has older progress. */
enum { RANDO_REQ_NONE, RANDO_REQ_CONNECT, RANDO_REQ_DISCONNECT, RANDO_REQ_USE_SAVE };
void rando_ap_request(int what);
void rando_ap_status_text(char *out, size_t size);   /* for the window: "Connected as ...", ... */
void rando_data_dir(char *out, size_t size);         /* where archipelago.txt lives */
void rando_ap_dialog(void *hwnd);                    /* rando_win_ui.c (Windows): the Connect window */

/* rando_checks.c (Archipelago mode, game thread): the apworld's checks and items, as the old client did them. */
void rando_checks_reset(void);                                       /* another server or slot */
void rando_checks_item(int index, int64_t item, int flags, int from, const char *finder, const char *name);   /* the server's item list, in order */
void rando_checks_frame(int connected);                              /* every frame, after the items */
void rando_checks_soul_picked(uint32_t soul);                        /* from the soul hook */
void rando_checks_use_save(void);                                    /* Archipelago > Use This Save (any thread) */
int  rando_checks_save_ok(void);           /* connected, and the loaded save is tied to this seed */
uint32_t rando_checks_crew(void);          /* roster bits: start characters and character items */
uint32_t rando_checks_start_chars(void);
int  rando_checks_settled(void);           /* save OK, and the item list has had time to arrive */
uint16_t rando_checks_open_areas(void);    /* area bits: Unlock items and the start area */
const char *rando_checks_start_area(void); /* NULL when the slot names none */
int  rando_checks_goal_jets(void);         /* the goal is Jet ranks */
int  rando_checks_death_link(void);        /* the slot has Death Link on */
int  rando_checks_tower_open(void);        /* every requirement of Gouji's Tower is met */
int  rando_checks_tower_asked(void);       /* Corn asked about the Tower by himself (once per seed and slot) */
void rando_checks_set_tower_asked(void);
void rando_checks_goal(const char *why);   /* the goal is done: told to the server once per session */

/* rando_traps.c (Archipelago mode, game thread but rando_input_filter): what a trap item does. rando_checks.c sets
 * them off one at a time while you skate in an area; the timed ones run only while you do (active). */
enum { RANDO_TRAP_SPILL, RANDO_TRAP_RETIRED_1, RANDO_TRAP_LEAKY, RANDO_TRAP_BACKWARDS, RANDO_TRAP_BUTTERFINGERS,
       RANDO_TRAP_SPEED_LIMIT, RANDO_TRAP_DEATHS_DOOR, RANDO_TRAP_AUTO_BOOST, RANDO_TRAPS };   /* the apworld's
       data.TRAP_NUMBERS; 1 was Bruised */
const char *rando_trap_name(int trap);
int  rando_traps_fire(int trap, uint32_t player);              /* now, on the live player object */
void rando_traps_step(uint32_t now_ms, uint32_t player, int active);   /* every frame */
int  rando_traps_running(void);                                /* a timed trap is under way */
void rando_traps_cans_set(uint32_t player);                    /* the client itself changed the can count (a refill) */
void rando_traps_reset(void);                                  /* every timed trap ends (another server or slot) */
void rando_input_filter(unsigned port, unsigned short *buttons, unsigned char *analog, short *axes);   /* any thread */

/* rando_flow.c (Archipelago mode, game thread): the New Game skip to the free-skate Garage. */
void rando_flow_frame(uint32_t flow);
int  rando_flow_busy(void);                /* Corn's flow is under way (a talk, a jump being made) */

/* rando_talk.c: Corn's words and Corn in the free-skate Garage, put into the game's files as the game reads them.
 * The setters build on the game thread; the file hooks run on any thread. */
int  rando_talk_init(void);                                      /* game thread, once: 1 when Corn can be in the Garage */
void rando_talk_verify(void);                                    /* game thread, at a level change */
void rando_talk_corn_intro(const char *start_area);              /* TE001: the New Game words (NULL: no area named) */
void rando_talk_corn_bounce(const char *area, int tower);        /* TE001: "you can't go to <area> yet" */
void rando_talk_corn_question(const char *const lines[6]);       /* TE001: a Yes / No question */
void rando_talk_corn_pages(const char *const lines[8]);          /* TE001: four pages (NULL: Corn's own words) */
void rando_talk_garage_question(const char *const lines[6]);     /* TE005: his question in the Garage */
void rando_talk_garage_status(const char *const lines[8]);       /* TE006: his status talk in the Garage */
void rando_talk_tower_question(int where);                       /* 0: TE001 (Corn asks), 1: TE005 (the Garage) */
void rando_talk_tower_status(const char *const missing[], int n); /* TE006: what the Tower still needs */
void rando_talk_jet_status(int jets, int needed, int ready);      /* TE006: the Jet Ranks goal (-1 = not known) */
int  rando_talk_garage_ready(void);
void rando_talk_garage_enable(int on);                            /* off for a save of another seed */
void rando_talk_tapes(int on);                                    /* Mystery Tape items: tapes numbered 13 + N */
/* rando_graffiti.c: the player's own pictures for the game's graffiti designs (Archipelago > Custom Graffiti...).
 * Sizes SS, S, M, L, XL (0-4), 28 designs each (0-27: the game's grf_<size>_<01-28>). */
enum { RANDO_GRF_SIZES = 5, RANDO_GRF_DESIGNS = 28 };
void rando_graffiti_size(int size, int *w, int *h);
const char *rando_graffiti_size_name(int size);
int  rando_graffiti_is_custom(int size, int design);
/* the design as top-down RGBA (malloc'd): the player's picture, or with `original` the game's own */
int  rando_graffiti_picture(int size, int design, int original, uint8_t **rgba, int *w, int *h);
/* a picture file's bytes (PNG, JPEG, BMP, GIF, TGA) for a design: Fit (fill 0) or Fill (1); 0 + why on failure */
int  rando_graffiti_set(int size, int design, const uint8_t *file, size_t len, int fill, char *why, size_t whyn);
int  rando_graffiti_clear(int size, int design);
int  rando_graffiti_open(uint32_t token, const char *path, uint32_t len);   /* from the file hooks below: 1 = its file */
int  rando_graffiti_read(uint32_t token, int64_t pos, void *buf, uint32_t got);
int  rando_graffiti_close(uint32_t token);
void rando_graffiti_window(void *game_hwnd);              /* rando_graffiti_win.c (Windows) */

void rando_file_open(uint32_t token, const char *path, uint32_t len);   /* src/kernel/kernel_bridge.c */
void rando_file_read(uint32_t token, int64_t pos, void *buf, uint32_t got);
void rando_file_close(uint32_t token);

/* Where a received item came from */
enum { RANDO_FROM_OWN, RANDO_FROM_PLAYER, RANDO_FROM_START, RANDO_FROM_SERVER };
/* An item's kind, as the server gives it (NetworkItem flags) */
#define RANDO_ITEM_FLAG_PROGRESSION 1
#define RANDO_ITEM_FLAG_USEFUL      2
#define RANDO_ITEM_FLAG_TRAP        4
/* Colour marks inside a notice's text (bytes that never occur in UTF-8 text): what follows one of RANDO_COLOR_ITEM..TRAP
 * is drawn in Archipelago's colour for that kind of item (the Text Client's: plum, slate blue, cyan, salmon) up to
 * RANDO_COLOR_END. Pass them as %s arguments, never inside a string literal next to text ("\x03" "f..." is fine,
 * "\x03f" is one byte 0x3F). */
#define RANDO_COLOR_PROGRESSION "\x01"
#define RANDO_COLOR_USEFUL      "\x02"
#define RANDO_COLOR_ITEM        "\x03"   /* filler */
#define RANDO_COLOR_TRAP        "\x04"
#define RANDO_COLOR_END         "\x0F"
/* the mark for an item with these flags, as the Text Client picks it: progression, then useful, then trap */
static inline const char *rando_item_color(int flags)
{
    return (flags & RANDO_ITEM_FLAG_PROGRESSION) ? RANDO_COLOR_PROGRESSION : (flags & RANDO_ITEM_FLAG_USEFUL) ? RANDO_COLOR_USEFUL
         : (flags & RANDO_ITEM_FLAG_TRAP) ? RANDO_COLOR_TRAP : RANDO_COLOR_ITEM;
}
/* rando_soul.c: the game's Misc.dat with the Graffiti Soul's body (model 4) swapped for the Archipelago logo: 1 with
 * *out (malloc'd) and *out_size; 0 when the file is not as expected. */
int rando_soul_misc(const uint8_t *misc, uint32_t size, uint8_t **out, uint32_t *out_size);
/* rando_talk.c: a file of the game's disc ("Media\\Font\\jetfont.dat"), read whole: 1 with *data (malloc'd) and *size. */
int rando_read_game_file(const char *rel, uint8_t **data, uint32_t *size);
/* rando_font.c: one line of text in the game's own lettering (Media\Font\jetfont.dat), as an alpha mask (one byte a
 * pixel, rows top to bottom, malloc'd) line_px tall, or narrower to fit max_w; *colors (when not NULL; malloc'd, the
 * same size) the colour mark 0-6 of each pixel (0 white). 0 when the font can't be read. */
int rando_font_line(const char *utf8, int line_px, int max_w, int *w, int *h, uint8_t **mask, uint8_t **colors);
/* src/nv2a_gl/nv2a_gl.c: an on-screen notice (any thread). */
void nv_window_notice(const char *text);

/* The max health or spray cans with `have` of `total` upgrade items (data.py upgraded_capacity): steps[have], the last
 * step with all of them; the normal amount (base) when the seed has none. */
static inline int rando_capacity(const int *steps, int nsteps, int base, int have, int total)
{
    if (total <= 0 || nsteps <= 0) return base;
    if (have >= total) return steps[nsteps - 1];
    if (have < 0) have = 0;
    return steps[have < nsteps ? have : nsteps - 1];
}

/* rando_ap.cpp (built only with RANDO_AP): the Archipelago connection. */
enum { RANDO_AP_OFF, RANDO_AP_CONNECTING, RANDO_AP_IN, RANDO_AP_REFUSED };
#ifdef __cplusplus
extern "C" {
#endif
int  rando_ap_init(const char *data_dir);   /* 1 when archipelago.txt was found and APCpp started */
int  rando_ap_location_flags(int64_t location);   /* a location's item flags as scouted (the souls, at connect); -1 unknown or found */
void rando_ap_stop(void);
int  rando_ap_status(void);                 /* RANDO_AP_... */
void rando_ap_send(const int64_t *locations, int count);
/* The next item from the server's list (oldest first): flags RANDO_ITEM_FLAG_*, from RANDO_FROM_*, finder the name of
 * the player who found it (RANDO_FROM_PLAYER only, else ""). */
int  rando_ap_next(int *index, int64_t *item, int *notify, int *flags, int *from, char *finder, size_t finder_size,
                   char *name, size_t name_size);
/* An item this slot found for another player (oldest first): 1 with its name and the player's, 0 when none wait.
 * *dropped: how many more came than were kept since the last call. */
int  rando_ap_next_sent(char *item, size_t item_size, char *player, size_t player_size, int *flags, int *dropped);
/* What the server said about the slot when the connection was made. ready = 0 until the Connected packet has been
 * fully handled (the location lists and slot data below are complete); gen goes up with each Connected packet. */
typedef struct {
    int      ready, gen;
    int      team, slot_id;        /* team and slot number (the old client's save marker uses them) */
    char     seed[64];             /* the room's seed name */
    int      start_area;           /* index into k_rando_area_names; -1 = none given */
    uint32_t start_chars;          /* roster bits of the characters the seed starts with */
    int      include_tags, character_unlocks, tape_items;   /* character_unlocks: 0 off, 1 recruits, 2 all; -1 not given */
    int      goal_jets;            /* goal "jet_ranks" (else Gouji in his Tower) */
    int      souls_required, tags_needed, challenges_needed, jets_needed;
    int      death_link;
    char     release[16];          /* the apworld release the seed was made with ("" = before v1.0a) */
    /* every character's max health and spray cans, and the upgrades (data.py BASE_*, upgraded_capacity) */
    int      base_health, base_cans;
    int      health_upgrades, can_upgrades;          /* in the seed (0: the base from the start) */
    int      health_steps[16], nhealth_steps;      /* the max with 0, 1, 2 ... of them (slot data health_steps) */
    int      can_steps[16], ncan_steps;
} RandoSlotInfo;
void rando_ap_slot_info(RandoSlotInfo *out);
enum { RANDO_LOC_NONE, RANDO_LOC_MISSING, RANDO_LOC_CHECKED };   /* not in the slot / still to find / found */
void rando_ap_location_states(const int64_t *locations, uint8_t *state, int count);
const char *rando_ap_slot(void);
void rando_ap_goal(void);                   /* the goal is done (StatusUpdate) */
void rando_ap_death_send(const char *cause);        /* Death Link out (APCpp sends it only when the slot has it on) */
int  rando_ap_death_take(char *source, size_t size); /* Death Link in: 1 once per death from another player */
const char *rando_ap_server(void);
#ifdef __cplusplus
}
#endif

#endif
