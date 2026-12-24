/*
 * xcolor.h - the viewport palette (ARCHITECTURE 7.5): the fixed colors
 * of UX_SPEC 4.1 as X pixels.
 *
 * - TrueColor/DirectColor: exact colors and a sky gradient.
 * - PseudoColor and other 8-bit: about a dozen shared cells; when the
 *   colormap is full, the nearest color already in it.  Flat sky.
 * - 1-bit or -mono: black and white only.
 * Hidden Line and Shaded are drawn by r_soft.c straight into pixels;
 * ed_xc_paint() gives it each color as a 4 x 4 pattern of them: one
 * value on TrueColor; on 8-bit an ordered dither of the two colors it
 * lies between, of a few shade ramps (made on first use); black and
 * white on 1-bit.  On 8-bit, a color far
 * from all of those (a material's) gets cells of its own as it is
 * asked for, up to ED_XC_MATCELLS.
 */
#ifndef ED_XCOLOR_H
#define ED_XCOLOR_H

#include <X11/Xlib.h>
#include "render/backend.h"
#include "render/r_soft.h"

#define ED_SKY_BANDS 16
#define ED_XC_MATCELLS 64       /* 8-bit: cells for material colors */

typedef struct {
    Display      *dpy;
    Colormap      cmap;
    unsigned long pix[ED_NCOL];
    unsigned long sky[ED_SKY_BANDS];    /* top .. horizon */
    int           nsky;                 /* 0 = flat sky (pix[ED_COL_SKY]) */
    int           mono;
    int           nearest;              /* colors that fell back */
    unsigned long cells[ED_NCOL + ED_SKY_BANDS + 64 + ED_XC_MATCELLS];
                                        /* ours, to free */
    int           ncells;
    XColor       *qc;                   /* colormap copy, while filling */
    int           nqc;
    int           cls, depth, cmap_size;
    Visual       *visual;               /* set by the caller */
    unsigned long black, white;
    /* paints on indexed visuals: the nearest pixel to each 5-bit color,
       and which of the candidate colors cq it is */
    unsigned long *lut;
    unsigned char *lix;
    unsigned char *mix;             /* per 6-bit color: the candidate to
                                       mix the nearest one with */
    XColor        *cq;
    int            ncq, capcq, nmat;
    int            full;            /* no cell left: others' cells */
    XColor        *all;             /* ... the colormap, read once */
    int            nall;
    int           shifts, rs, gs, bs, rn, gn, bn;   /* TrueColor masks */
} ed_xpal;

/* Allocate 0xRRGGBB in cmap.  Returns fallback if the colormap is full. */
unsigned long ed_xc_alloc(Display *dpy, Colormap cmap, unsigned long rgb,
                          unsigned long fallback);

/* Fill the palette.  cls is the visual class, cmap_size its colormap
   size; black and white are the pixels to use in mono. */
void ed_xc_palette(ed_xpal *p, Display *dpy, Colormap cmap, int cls,
                   int depth, int cmap_size, int mono,
                   unsigned long black, unsigned long white);
void ed_xc_free(ed_xpal *p);

/* An ed_paint_fn (r_soft.h): ctx is the ed_xpal. */
void ed_xc_paint(void *ctx, unsigned long rgb, ed_paint *out);
/* The same from the cells there are now: a new color gets none of its
   own (that takes the X server and a pass over the table: too long for
   a frame that must be fast, r_xgl.c's). */
void ed_xc_near(void *ctx, unsigned long rgb, ed_paint *out);

/* The sky gradient's band (0 at the top .. ED_SKY_BANDS - 1) as
   0xRRGGBB. */
unsigned long ed_xc_sky_rgb(int band);

#endif
