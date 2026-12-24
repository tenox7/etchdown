/*
 * text3d.h - 3D Text (UX_SPEC 8): a line of text as outlines, and as
 * solids to print.  The letters are EtchDown's own: each is made of
 * strokes, drawn with a broad pen, and the outline is what the pen
 * leaves.  So the outlines are closed, with holes, on every system: no
 * font files, no X.  ASCII; any other character is a question mark.
 */
#ifndef ED_TEXT3D_H
#define ED_TEXT3D_H

#include "geom/gops.h"

/* The outlines of text: nl loops, loop i of len[i] points in p (z 0).
   A loop that lies in another one is a hole of it, and so on. */
typedef struct {
    ed_v3 *p;
    int   *len;
    int    np, nl, capp, capl;
} ed_t3;

/* text, its capital letters size mm high, from the origin along x on
   the plane z = 0, the base line on y = 0.  o: zero (memset) before
   the first call; free it with ed_t3_free. */
void ed_t3_loops(const char *text, double size, ed_t3 *o);
void ed_t3_free(ed_t3 *o);

/* The same as faces in the set s (best an empty one), pushed up depth
   mm into solids (0: flat faces).  ED_G_OK, ED_G_SHORT (nothing to
   draw: an empty text, a size or depth that makes no sense) or
   ED_G_FAIL (ed_g_why). */
int  ed_g_text3d(ed_eset *s, const char *text, double size, double depth);

#endif
