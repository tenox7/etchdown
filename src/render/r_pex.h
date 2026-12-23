/*
 * r_pex.h - the model layer drawn by PEX 5.1 (ARCHITECTURE 7.3).
 *
 * Hidden Line, Shaded and Monochrome on a display with PEX: the X
 * server's PEX draws the faces, the hatching of selected faces and the
 * lines, with its own depth buffer, into the hidden one of the viewport
 * window's two multibuffers (MBX).  r_xwire.c draws the sky there
 * first; show() then shows it, and r_xwire.c draws its overlays on it.
 * There is no copy of the picture without them: a copy reads the
 * board, which on HP's takes 250 ms (800 x 560, VISUALIZE-FXE).  The
 * colors come from r_soft.c, so both look the same.  On HP boards a
 * graphics accelerator ("Z" boards) does the work; elsewhere the X
 * server does it on its CPU, still faster than r_soft.c over X.
 *
 * PEX draws colors as RGB, so the viewport needs a TrueColor visual:
 * ed_px_visual() finds one.  HP's PEX does not draw into Pixmaps, so
 * MBX buffers are the only hidden place to draw.  Built only with
 * ED_HAVE_PEX; without it every call says no.
 */
#ifndef ED_R_PEX_H
#define ED_R_PEX_H

#include <stddef.h>
#include <X11/Xlib.h>
#include "render/backend.h"

typedef struct ed_pex ed_pex;

/* A visual on screen scr for a PEX viewport: the deepest TrueColor one
   that PEX draws in, of mindepth bits or more, when the default visual
   is not TrueColor; 0: keep the default (no PEX, none so deep, or the
   default is TrueColor already). */
VisualID ed_px_visual(Display *dpy, int scr, int mindepth);

/* PEX for window win (of visual vis); NULL if it can't draw there, and
   why says why. */
ed_pex *ed_px_open(Display *dpy, Window win, Visual *vis, char *why,
                   size_t n);

/* "PEX 5.1 (vendor)": what draws, in a line. */
/* As ed_og_load and ed_og_there (r_ogl.h), for PEX's library. */
int ed_px_load(char *why, size_t n);
int ed_px_there(void);

const char *ed_px_name(const ed_pex *p);
/* All that PEX says of itself here, in lines, for Debug > Graphics
   Info. */
void ed_px_info(ed_pex *p, ed_sbuf *b);

/* Where the frame is drawn: draw the sky there (Xlib) after begin(). */
Drawable ed_px_target(const ed_pex *p);

/* One frame: begin(), the batches, end().  A frame that stops early
   (new input) needs no end(): the next begin() ends it. */
void ed_px_begin(ed_pex *p, const ed_camera *c, int style);
void ed_px_faces(ed_pex *p, const ed_pbatch *pb);
void ed_px_polys(ed_pex *p, const ed_pbatch *pb);
/* returns 0 when poll(arg) says new input waits */
int  ed_px_lines(ed_pex *p, const ed_lbatch *lb, int (*poll)(void *),
                 void *arg);
void ed_px_end(ed_pex *p);
/* after end(): show the frame (the buffers swap); drawing on the window
   then draws on it */
void ed_px_show(ed_pex *p);

void ed_px_close(ed_pex *p);

#endif
