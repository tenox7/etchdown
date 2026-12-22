/*
 * r_soft.h - the software rasterizer: a backend that draws into memory.
 * No X: the headless driver (eddrive) uses it as it is; r_xwire.c uses it
 * for Hidden Line and Shaded, with pixels in the display's own format.
 *
 * A pixel is 1, 2 or 4 bytes.  A color is a paint: a 4 x 4 pattern of
 * pixel values (a dither where the display has few colors, 16 times one
 * value where it has the color), so the picture needs no conversion
 * afterwards.  The default is 4 bytes holding 0x00RRGGBB.
 */
#ifndef ED_R_SOFT_H
#define ED_R_SOFT_H

#include "port/ed_port.h"
#include "render/backend.h"

typedef struct {
    ed_u32 p[16];               /* by (y & 3) * 4 + (x & 3) */
} ed_paint;

/* The pixel values for 0xRRGGBB. */
typedef void (*ed_paint_fn)(void *ctx, unsigned long rgb, ed_paint *out);

ed_backend *ed_sw_create(int w, int h);

/* Pixels of bpp bytes (1, 2 or 4) with values from fn (NULL: 0x00RRGGBB,
   bpp 4).  2 and 4 are stored as the host's ed_u16 and ed_u32. */
void ed_sw_format(ed_backend *b, int bpp, ed_paint_fn fn, void *ctx);

/* mono: a white background (1-bit displays dither everything else);
   flat_sky: one sky color, no gradient (displays with few colors). */
void ed_sw_options(ed_backend *b, int mono, int flat_sky);

/* Draw the model layer into mem (rows of stride bytes, the view's
   height of them) instead of the rasterizer's own memory; NULL: its own
   again.  resize() to another size goes back to its own. */
void ed_sw_target(ed_backend *b, unsigned char *mem, int stride);

/* The model layer (no overlays): rows of *stride bytes. */
const unsigned char *ed_sw_data(ed_backend *b, int *stride);

/* What changed in the model layer since the last call: rectangles
   (x, y, w, h), at most max of them (one for everything if they do not
   fit).  Returns how many.  Hidden Line and Shaded draw again only the
   32 x 32 tiles that a face or line touched. */
int ed_sw_damage(ed_backend *b, int *r, int max);

/* The composed image as w * h RGB triples, top row first (the default
   format only). */
const unsigned char *ed_sw_pixels(ed_backend *b, int *w, int *h);

/* Write the composed image as a binary PPM.  0: could not write. */
int ed_sw_write_ppm(ed_backend *b, const char *path);

/* Quick frames leave out the branches of the plane tree that are out
   of the view (bsp.h).  ed_sw_prune(b, 0): they do not (tests: the
   picture must be the same); ed_sw_pruned(): the branches the last
   quick frame left out. */
void ed_sw_prune(ed_backend *b, int on);
int  ed_sw_pruned(ed_backend *b);

/* The far side of a closed solid is not drawn (backend.h: ED_FC_CULLB).
   ed_sw_cull(b, 0): it is (tests: the picture must be the same). */
void ed_sw_cull(ed_backend *b, int on);

/* The colors of these pictures, for backends that draw them another
   way (r_pex.c).  A palette entry (ED_COL_*) as 0xRRGGBB; a face's flat
   color as faces() paints it, from its plane in view space (x right, y
   up, z away from the eye; the unit normal out of its front, then d)
   and back = 1 where the eye sees its back; a smooth face's color at a
   corner whose normal, in view space, is n. */
unsigned long ed_sw_rgb(int col);
unsigned long ed_sw_face_rgb(const double pl[4], int back, int cls,
                             int style, const unsigned long *mrgb);
unsigned long ed_sw_corner_rgb(const double n[3], int back, int cls,
                               int style, const unsigned long *mrgb);

/* The light, for backends that light faces themselves (r_ogl.c's
   lists): a side's color is its base times AMBIENT + (1 - AMBIENT) *
   max(0, n . l), with l (from ed_sw_light) the way to the light in view
   space; a face outside the editing context then goes FADE / 256 of the
   way to the sky color. */
#define ED_SW_AMBIENT 0.5
#define ED_SW_FADE    154
void          ed_sw_light(double l[3]);
unsigned long ed_sw_base(int back, int style, const unsigned long *mrgb);

#endif
