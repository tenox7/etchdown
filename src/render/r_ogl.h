/*
 * r_ogl.h - the model layer drawn by OpenGL (ARCHITECTURE 7.3).
 *
 * Hidden Line, Shaded, Monochrome and Wireframe on a display with GLX:
 * OpenGL draws the sky, the faces, the hatching of selected faces, the
 * scale figure and the lines, with the board's depth buffer, into the
 * back buffer of a window, and end() shows it (the buffers swap).  The
 * colors come from r_soft.c, so both look the same.
 *
 * The window is OpenGL's alone: X never draws in it.  A window that
 * has an OpenGL context takes X's drawing badly on many boards (the
 * two have a queue each, X may draw in planes that are not shown, and
 * IRIS GL does not allow it at all).  So r_xwire.c gives OpenGL a
 * child of the viewport window, over all of it, and unmaps it while
 * the CPU's picture shows in the viewport window under it.  The
 * overlays go into the overlay planes (overlay.h); where there are
 * none, end() draws them with OpenGL on the frame, and a moving
 * overlay needs the frame again.
 *
 * The window needs a TrueColor visual that OpenGL draws in, with a
 * back buffer and a depth buffer: ed_og_visual() finds one.  Boards
 * of 24 planes (SGI's XZ, Extreme, IMPACT) double-buffer only 12-bit
 * color (4 bits each, dithered): that is used where it is all there
 * is.  OpenGL draws nothing where another window covers its own, so
 * a frame drawn then is wrong there when it is uncovered: draw it
 * again.  Built only with ED_HAVE_OGL, or with ED_HAVE_IGL for IRIS GL
 * (r_igl.c) or ED_HAVE_XGL for Sun's XGL (r_xgl.c), or with OpenGL and
 * one of these (r_gl2.c); without them every call says no.
 */
#ifndef ED_R_OGL_H
#define ED_R_OGL_H

#include <stddef.h>
#include <X11/Xlib.h>
#include <X11/Xutil.h>
#include "render/backend.h"
#include "render/r_soft.h"

typedef struct ed_ogl ed_ogl;

/* A visual on screen scr for an OpenGL viewport (TrueColor, a back
   buffer and a depth buffer, the deepest); 0: none (no GLX, or with
   hard 1, OpenGL draws on the CPU there; with hard 2, all of it on
   the CPU: see ed_og_soft). */
VisualID ed_og_visual(Display *dpy, int scr, int hard);

/* OpenGL for window win (of visual vis), which from now on is
   OpenGL's alone; NULL if it can't draw there, and why says why.  font
   (the caller's; NULL: none) is for the overlays' texts. */
ed_ogl *ed_og_open(Display *dpy, Window win, Visual *vis,
                   XFontStruct *font, char *why, size_t n);

/* "OpenGL 1.1 (renderer)": what draws, in a line. */
/* Where OpenGL's library is loaded at run time (cc -DED_DL, dl.c):
   load it now; the first use does that too, but on HP-UX only this
   call does, and it must come before the display is opened
   (ED_DL_EARLY).  1: loaded, or the program is linked with it; 0: it
   can't be, and why says why.  ed_og_there: its files are there. */
int ed_og_load(char *why, size_t n);
int ed_og_there(void);
/* Where the program has both OpenGL and IRIS GL or XGL (r_gl2.c): that
   one is asked first (1), or OpenGL (0, as at the start).  Else
   nothing. */
void ed_og_prefer(int iris);

const char *ed_og_name(const ed_ogl *g);
/* All that OpenGL (or IRIS GL) says of itself and of its window, in
   lines, for Debug > Graphics Info. */
void ed_og_info(ed_ogl *g, ed_sbuf *b);

/* Not 0: OpenGL draws on the CPU here.  1: all of it (Mesa's software
   renderers, the Indy's XL8); 2: all but the spans, on the Indy's
   XL24. */
int ed_og_soft(const ed_ogl *g);

/* The colors of a window with a colormap (8 planes), for the drivers
   that draw in one (r_xgl.c): fn gives each color as r_soft.c gets it,
   a 4 x 4 pattern of cells (xcolor.c's ed_xc_paint, ctx its palette).
   Nothing for the others. */
void ed_og_colors(ed_ogl *g, ed_paint_fn fn, void *ctx);

/* 1: this driver paints its frames in order, without a depth buffer,
   where it can (Sun's XGL, r_xgl.c): fast, a little wrong where faces
   cross, and in coarse colors on 8 planes.  r_xwire.c then gives it
   the quick frames of a moving view only, and r_soft.c draws the
   others; told to draw (-gl), it draws them all. */
int ed_og_paints(const ed_ogl *g);
/* Such a driver: can it paint a frame of the faces pb for camera c?
   1: the next begin() .. end() is that frame (pb stays as it is until
   then).  0: no. */
int ed_og_quick(ed_ogl *g, const ed_camera *c, const ed_pbatch *pb);

/* One frame: begin(), the sky and ground in bands of rows y0 .. y1 - 1
   (0xRRGGBB), the batches, end().  A frame that stops early (new input)
   needs no end(). */
void ed_og_begin(ed_ogl *g, const ed_camera *c, int style);
void ed_og_band(ed_ogl *g, int y0, int y1, unsigned long rgb);
void ed_og_faces(ed_ogl *g, const ed_pbatch *pb);
void ed_og_polys(ed_ogl *g, const ed_pbatch *pb);
/* returns 0 when poll(arg) says new input waits */
int  ed_og_lines(ed_ogl *g, const ed_lbatch *lb, int (*poll)(void *),
                 void *arg);
/* the overlays o[0 .. n-1] on the frame (n 0 where they have a window
   of their own), and the frame into the window */
void ed_og_end(ed_ogl *g, const ed_oitem *o, int n);

/* The frame the window shows: w x h pixels from (x, y) of the view, the
   top row first, as R, G, B bytes in rgb.  0: it can't (IRIS GL, where
   boards give their planes each in its own way). */
int ed_og_read(ed_ogl *g, int x, int y, int w, int h, unsigned char *rgb);

void ed_og_close(ed_ogl *g);

#endif
