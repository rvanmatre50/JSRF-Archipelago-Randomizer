/*
 * rando_tracker_view.h -- Archipelago fork: the tracker window's layout, as a list of shapes and texts.
 * rando_tracker_view.c builds the list from a snapshot (rando_track.h) and the window's own state; the window
 * (rando_tracker_win.c) draws it with GDI and asks it what a click hit. No Windows code here, so the layout can be
 * drawn and tested anywhere.
 */
#ifndef JSRF_RANDO_TRACKER_VIEW_H
#define JSRF_RANDO_TRACKER_VIEW_H

#include <stdint.h>
#include "rando/rando_track.h"

enum { RT_FILL, RT_ROUND, RT_DOT, RT_TEXT, RT_HIT };        /* RT_HIT: an invisible click or scroll area */
enum { RT_SMALL, RT_BODY, RT_BOLD, RT_TITLE, RT_FONTS };    /* 12, 14, 14 semibold, 17 bold px at 96 dpi */
enum { RT_LEFT, RT_CENTER, RT_RIGHT };

/* what a click hits (the item's `id`) */
enum { RT_ID_NONE, RT_ID_HINTS = 99, RT_ID_ALL_AREAS = 100, RT_ID_AREA0 = 101,  /* RT_ID_AREA0 + area index */
       RT_ID_FILTER_ALL = 200, RT_ID_FILTER_GET, RT_ID_HIDE_DONE, RT_ID_ON_TOP,
       RT_ID_LEFT_PANE = 300, RT_ID_RIGHT_PANE,                 /* for the mouse wheel */
       /* a section header, folding or unfolding it: an area's kind of check (one area listed), an area (all areas
          listed), a section of the Hints page */
       RT_ID_SECT_KIND0 = 400, RT_ID_SECT_AREA0 = 450, RT_ID_SECT_HINT0 = 500, RT_ID_SECT_END = 600,
       RT_ID_HINT0 = 1000 };                                    /* a Hint button: RT_ID_HINT0 + index in k_rando_items */

typedef struct {
    uint8_t  op, font, align;
    int16_t  x, y, w, h, radius;
    uint32_t color;              /* 0xRRGGBB */
    int      id;                 /* RT_ID_* for RT_HIT */
    char     text[160];          /* UTF-8, cut with "..." to fit */
} RtItem;

typedef struct {
    int area;                    /* the area listed on the right, -1 = all areas */
    int only_get, hide_done, on_top;
    int scroll_left, scroll_right;   /* pixels, kept in range by rt_layout */
    float scale;                 /* dpi / 96 */
    int waiting;                 /* RT_WAIT_*: the window has had no snapshot yet, or none for a while */
    int (*measure)(void *ctx, int font, const char *utf8);   /* text width in pixels at this scale */
    void *measure_ctx;
    int page;                    /* 0: the checks (by area), 1: the Hints page */
    const RandoHints *hints;     /* the server's hints (rando_ap_hints), NULL: none */
    /* folded sections (bit = section): kinds of check in one area's list, areas in the all-areas list, the Hints page's
       sections (RT_HINT_SECT_*) */
    uint32_t fold_kinds, fold_areas, fold_hints;
    int touch;                   /* a touch screen (Android): the tracker is a panel over the game, no "Always on top" */
} RtView;
enum { RT_HINT_SECT_UNLOCKS, RT_HINT_SECT_TAPES, RT_HINT_SECT_TOWER, RT_HINT_SECT_CHARS, RT_HINT_SECT_HERE,
       RT_HINT_SECT_MINE };

/* The snapshots come from the game's mission update, so none come while the game is paused, loading or on the title
   screen: that is not "not connected" (a tester saw "Not connected" while the client was connected, 2026-12-23). */
enum { RT_WAIT_NO = 0, RT_WAIT_STALE = 1, RT_WAIT_NONE_YET = 2 };
#define RT_STALE_MS 2000

/* the window's contents at w x h pixels: up to `max` items into `out`, returns how many */
int rt_layout(const RandoTrack *t, RtView *v, int w, int h, RtItem *out, int max);
/* the RT_ID_* under (x, y), 0 for none (the last item drawn wins) */
int rt_hit(const RtItem *items, int n, int x, int y);
/* the click on `id`: changes the view; 1 when anything changed */
int rt_click(RtView *v, int id);
/* the item a Hint button asks for (`id` from rt_hit), NULL when `id` is no Hint button */
const char *rt_hint_item(int id);
/* the mouse wheel at (x, y): `notches` up (> 0) or down; 1 when anything scrolled */
int rt_wheel(RtView *v, const RtItem *items, int n, int x, int y, int notches);

#endif
