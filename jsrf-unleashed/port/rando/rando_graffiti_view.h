/*
 * rando_graffiti_view.h -- Archipelago fork: the Custom Graffiti window's layout, as a list of shapes, texts and
 * pictures. rando_graffiti_view.c builds it from the window's state; the window (rando_graffiti_win.c) draws it with GDI
 * and asks it what a click hit. No Windows code here, so the layout can be drawn and tested anywhere.
 */
#ifndef JSRF_RANDO_GRAFFITI_VIEW_H
#define JSRF_RANDO_GRAFFITI_VIEW_H

#include <stdint.h>

enum { GV_FILL, GV_ROUND, GV_TEXT, GV_PICTURE, GV_HIT };   /* GV_PICTURE: design `id - GV_ID_DESIGN0` of the size shown */
enum { GV_SMALL, GV_BODY, GV_BOLD, GV_TITLE, GV_FONTS };   /* 12, 14, 14 semibold, 17 bold px at 96 dpi */
enum { GV_LEFT, GV_CENTER, GV_RIGHT };

/* what a click hits (the item's `id`) */
enum { GV_ID_NONE, GV_ID_SIZE0 = 100,                     /* GV_ID_SIZE0 + size */
       GV_ID_DESIGN0 = 200,                               /* GV_ID_DESIGN0 + design */
       GV_ID_CHOOSE = 300, GV_ID_ORIGINAL, GV_ID_FIT, GV_ID_FILL, GV_ID_FOLDER,
       GV_ID_GRID = 400, GV_ID_PREVIEW };                 /* GV_ID_GRID: the mouse wheel; GV_ID_PREVIEW: the big picture */

typedef struct {
    uint8_t  op, font, align;
    int16_t  x, y, w, h, radius;
    uint32_t color;              /* 0xRRGGBB */
    int      id;                 /* GV_ID_* (GV_HIT, GV_PICTURE) */
    char     text[160];          /* UTF-8, cut with "..." to fit */
} GvItem;

typedef struct {
    int size, design;            /* the size shown (0-4: SS S M L XL) and the design picked (0-27) */
    int fill;                    /* new pictures: 0 Fit, 1 Fill */
    int scroll;                  /* the grid's scroll, pixels (kept in range by gv_layout) */
    uint32_t custom[5];          /* bit d: design d of that size is the player's */
    char message[160];           /* the last thing done ("" = the help line) */
    int message_bad;
    float scale;                 /* dpi / 96 */
    int (*measure)(void *ctx, int font, const char *utf8);   /* text width in pixels at this scale */
    void *measure_ctx;
    int touch;                   /* a touch screen (Android): no "Open folder", and the help line says tap */
} GvView;

/* the window's contents at w x h pixels: up to `max` items into `out`, returns how many */
int gv_layout(GvView *v, int w, int h, GvItem *out, int max);
/* the GV_ID_* under (x, y), 0 for none (the last item drawn wins) */
int gv_hit(const GvItem *items, int n, int x, int y);
/* the mouse wheel over the grid: `notches` up (> 0) or down; 1 when it scrolled */
int gv_wheel(GvView *v, const GvItem *items, int n, int x, int y, int notches);

#endif
