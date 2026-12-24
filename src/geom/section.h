/*
 * section.h - the geometry of a section cut (UX_SPEC 8, Section Plane):
 * a face cut at a plane, the cut's outline closed into cap polygons,
 * and the frame a section plane is drawn as.  Pure math over vertex
 * numbers and their points: no model, no X.
 *
 * What lies on the side of the cut plane that its normal points to
 * (farther than ED_CUT_EPS) is cut away.  A point on the plane stays.
 */
#ifndef ED_SECTION_H
#define ED_SECTION_H

#include "port/ed_types.h"
#include "math/vec.h"
#include "math/plane.h"
#include "math/bbox.h"

#define ED_CUT_EPS 1.0e-5       /* mm */

/* Is p cut away? */
int ed_cut_out(const ed_plane *cut, ed_v3 p);

/* One corner of a face's loop.  x: the vertex where the edge from this
   corner to the next one crosses the plane (the caller makes it, one
   per model edge, so faces that share the edge share the vertex; where
   the edge's end that stays lies on the plane, x is that end's own
   vertex); -1 where the two corners are on one side. */
typedef struct {
    int   v;            /* its vertex: an index into the points */
    int   x;
    ed_u8 out;          /* the corner is cut away */
} ed_ccorner;

/* What ed_cut_face and ed_cut_cap make: polygons, each nloop[] loops
   (the outer one first), each loop llen[] vertices in idx[].  src[]
   says where an idx entry of ed_cut_face comes from: corner j of the
   input (j >= 0), or the crossing on the edge from corner k (-1 - k).
   seg[]: the cut's lines, pairs of vertices.  The arrays are kept
   between calls; free them with ed_cut_free. */
typedef struct {
    int *idx, *src, nidx, capidx;
    int *llen, nll, capll;
    int *nloop, np, capnp;
    int *seg, nseg, capseg;
    /* work */
    int *w, capw;
    double *t;
    int capt;
} ed_cutres;

void ed_cut_init(ed_cutres *r);
void ed_cut_free(ed_cutres *r);

#define ED_CUT_GONE 0           /* all of the face is cut away */
#define ED_CUT_ALL  1           /* none of it: nothing is written */
#define ED_CUT_PART 2           /* what stays is in r (np may be 0) */

/* Cut a face: nl loops (the outer one first) of len[] corners each, all
   in c[]; v: the points; fn: the unit normal the outer loop runs
   counterclockwise about.  r->seg gets the lines the cut makes in the
   face; the caller empties r->nseg. */
int ed_cut_face(ed_cutres *r, const ed_ccorner *c, const int *len, int nl,
                const ed_v3 *v, ed_v3 fn, const ed_plane *cut);

/* Close the cut's lines seg[0 .. 2 * ns - 1] into polygons in the cut
   plane: each outer loop counterclockwise about n, with the loops
   right inside it as its holes.  Lines that close no loop make none.
   Writes r's polygons (not r->seg). */
void ed_cut_cap(ed_cutres *r, const int *seg, int ns, const ed_v3 *v,
                ed_v3 n);

/* The frame a section plane (through p, normal n) is drawn as: the 4
   corners of a rectangle in it, around the box (empty: a small one). */
void ed_cut_frame(ed_v3 p, ed_v3 n, const ed_box *box, ed_v3 *c);

/* The frame's lines, to fn: its 4 sides, then at each corner an arrow
   to the side that stays. */
typedef void (*ed_cut_fn)(void *ctx, ed_v3 a, ed_v3 b);
void ed_cut_symbol(const ed_v3 *c, ed_v3 n, ed_cut_fn fn, void *ctx);

#endif
