/*
 * dimline.h - a dimension as lines (UX_SPEC 8): two extension lines,
 * the dimension line with an arrow head at each end, and the length as
 * text over its middle.  The text is made of lines too (a small vector
 * font), upright on the screen and of one size in pixels, and lies in
 * the dimension's own plane: so every backend draws a dimension as
 * world-space lines, and a face hides it as it hides an edge.  No X
 * here.
 */
#ifndef ED_DIMLINE_H
#define ED_DIMLINE_H

#include "view/camera.h"

typedef void (*ed_dm_fn)(void *ctx, ed_v3 a, ed_v3 b);

/* The ends of the dimension line: a and b moved by what of off lies
   across them.  0: a and b are one point. */
int  ed_dm_place(ed_v3 a, ed_v3 b, ed_v3 off, ed_v3 *a1, ed_v3 *b1);

/* The lines of the dimension from a to b, as camera c sees it, each
   one given to fn.  text (NULL: none) is its length: digits, '.', '-',
   '~', ''', '"', blanks and the letters of mm, cm and m; R before a
   radius, D (drawn as the diameter sign) before a diameter.  one: an
   arrow head at b only (a radius, from the center a). */
void ed_dm_lines(const ed_camera *c, ed_v3 a, ed_v3 b, ed_v3 off,
                 const char *text, int one, ed_dm_fn fn, void *ctx);

#endif
