/*
 * r_phigs.h - the model layer drawn by HP-PHIGS (ARCHITECTURE 7.3).
 *
 * Hidden Line, Shaded and Monochrome on an HP workstation with PHIGS
 * (HP-UX 10.20 and 11.x, /opt/graphics/phigs): PHIGS draws the sky,
 * the faces, the hatching of selected faces and the lines, with the
 * board's depth buffer, in the viewport window itself.  The window is
 * double-buffered, so a frame shows only when it is all drawn.  end()
 * leaves the picture there, and r_xwire.c draws its overlays on it;
 * redraw() draws it again without them.  The colors come from
 * r_soft.c, so both look the same.
 *
 * PHIGS draws colors as RGB, so the viewport needs a TrueColor visual:
 * ed_ph_visual() finds one.  PHIGS draws nothing where another window
 * covers the viewport, so a frame drawn then is wrong there when it is
 * uncovered: draw it again.  PHIGS draws in one window only.  Built
 * only with ED_HAVE_PHIGS; without it every call says no.
 */
#ifndef ED_R_PHIGS_H
#define ED_R_PHIGS_H

#include <stddef.h>
#include <X11/Xlib.h>
#include "render/backend.h"

typedef struct ed_phigs ed_phigs;

/* A visual on screen scr for a PHIGS viewport: the deepest TrueColor
   one, of mindepth bits or more, when the default visual is not
   TrueColor; 0: keep the default (no PHIGS, none so deep, or the
   default is TrueColor already). */
VisualID ed_ph_visual(Display *dpy, int scr, int mindepth);

/* PHIGS for window win (of visual vis); NULL if it can't draw there,
   and why says why. */
ed_phigs *ed_ph_open(Display *dpy, Window win, Visual *vis, char *why,
                     size_t n);

/* "HP-PHIGS": what draws, in a line. */
/* As ed_og_load and ed_og_there (r_ogl.h), for PHIGS's libraries. */
int ed_ph_load(char *why, size_t n);
int ed_ph_there(void);

const char *ed_ph_name(const ed_phigs *p);
/* All that PHIGS says of its workstation, in lines, for Debug >
   Graphics Info. */
void ed_ph_info(ed_phigs *p, ed_sbuf *b);

/* One frame: begin(), the sky and ground in bands of rows y0 .. y1 - 1
   (0xRRGGBB), the batches, end().  A frame that stops early (new input)
   needs no end(): the next begin() ends it. */
void ed_ph_begin(ed_phigs *p, const ed_camera *c, int style);
void ed_ph_band(ed_phigs *p, int y0, int y1, unsigned long rgb);
void ed_ph_faces(ed_phigs *p, const ed_pbatch *pb);
void ed_ph_polys(ed_phigs *p, const ed_pbatch *pb);
/* returns 0 when poll(arg) says new input waits */
int  ed_ph_lines(ed_phigs *p, const ed_lbatch *lb, int (*poll)(void *),
                 void *arg);
/* draw the frame: the picture is then in the window */
void ed_ph_end(ed_phigs *p);

/* draw the last whole frame again (what was drawn on it goes) */
void ed_ph_redraw(ed_phigs *p);

void ed_ph_close(ed_phigs *p);

#endif
