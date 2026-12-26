/*
 * infer.h - the inference engine, version 2 (ARCHITECTURE 6.3, UX_SPEC
 * 6): where a click would land.  Point inferences (endpoint, guide
 * point, midpoint, the center of a circle or arc, the intersection of a
 * guide with an edge or guide, on edge, on a guide line, the origin),
 * linear inferences
 * from the anchor (the tool's last point) along the red, green and blue
 * axes or parallel or perpendicular to a reference edge, From Point
 * (axis lines through remembered points), on face, and else the drawing
 * plane.  Locks (an axis from the arrow keys, or the current direction
 * held with Shift) constrain the point to a line.  Where a section
 * plane cuts the model: the ends of the cut's lines (Section Point), on
 * a cut line, and on a cap.
 *
 * Inference memory (UX_SPEC 6.5): the caller calls ed_inf_remember()
 * when the pointer has rested about 400 ms; the point or edge found
 * last then becomes a reference (a ring of four).  Edges at the anchor
 * are references too.  Pure math over the model and the camera: no X.
 */
#ifndef ED_INFER_H
#define ED_INFER_H

#include "view/camera.h"
#include "geom/brep.h"
#include "render/backend.h"
#include "math/plane.h"

enum {
    ED_INF_FREE, ED_INF_ENDPOINT, ED_INF_MIDPOINT, ED_INF_ONEDGE,
    ED_INF_ONFACE, ED_INF_RED, ED_INF_GREEN, ED_INF_BLUE, ED_INF_ORIGIN,
    ED_INF_LINE, ED_INF_CENTER, ED_INF_FROMPT, ED_INF_PARALLEL,
    ED_INF_PERP, ED_INF_GPOINT, ED_INF_ONGUIDE, ED_INF_ISECT,
    ED_INF_SECTPT, ED_INF_ONSECT, ED_INF_ONCAP, ED_INF_COUNT
};

#define ED_INF_REFS   4         /* the memory ring */
#define ED_INF_REST   400       /* ms the pointer rests to remember */

typedef struct {
    int    type;        /* ED_INF_* */
    ed_v3  p;
    ed_h   ent;         /* the vertex, edge or face it refers to */
    int    axis;        /* 0..2 on an axis through the anchor, else -1 */
    int    grp;         /* found in a group's geometry (ent is 0) */
    /* what a linear inference refers to; read only for these types */
    int    nref;        /* From Point: remembered points used, 1 or 2 */
    ed_v3  ref[2];      /* those points */
    ed_v3  ea, eb;      /* Parallel, Perpendicular: the reference edge */
} ed_inf;

/* a remembered reference */
typedef struct {
    int    kind;        /* 0 none, 1 a point, 2 an edge */
    ed_v3  p, q;        /* the point; or the edge's ends */
} ed_iref;

typedef struct {
    int      on;        /* 0 none, 1 an axis, 2 a held direction, 3 a plane */
    int      axis;      /* 0..2 when on == 1 */
    ed_v3    dir;       /* unit, when on == 2 */
    ed_plane pl;        /* when on == 3: points land in it */
} ed_ilock;

/* Projected vertices, kept while the model and camera stay the same. */
typedef struct {
    const ed_eset *set;
    ed_u32     ver;
    ed_camera  cam;
    int        n, cap, valid;
    double    *xy;
    ed_u8     *ok;
    /* the model's sets, so points in groups count too (may be NULL) */
    ed_eset  *const *sets;
    int        nsets;
    /* 1: a face hides the points and edges behind it (the caller sets
       it: not in Wireframe, X-ray or Back Edges) */
    int        faces;
    /* inference memory, in the space of rset (cleared when it changes) */
    ed_iref    ref[ED_INF_REFS];
    int        nextref;
    const ed_eset *rset;
    int        lastk;       /* the last point or edge found: 0 none */
    ed_v3      lastp, lastq;
    /* the section cut, in the world, as drawn (the caller sets it from
       the drawing's snapshot; ncs 0: none): the cut's lines, pairs of
       cv indices in cs; its caps, nk of them, cap i of knl[i] loops of
       klen points (cv indices in kidx); the plane cpl.  tow: the set's
       space to the world, tos: back (NULL: the same space). */
    const ed_v3 *cv;
    const int  *cs, *kidx, *klen, *knl;
    int         ncs, nk;
    ed_plane    cpl;
    const ed_m4 *tow, *tos;
} ed_icache;

void ed_inf_init(ed_icache *ic);
void ed_inf_free(ed_icache *ic);

/* anchor and lock may be NULL. */
void ed_infer(ed_icache *ic, ed_eset *s, const ed_camera *cam, double sx,
              double sy, double ap, const ed_v3 *anchor,
              const ed_ilock *lock, int hidden, ed_inf *out);

/* Remember the point or edge the last ed_infer() found under the
   pointer.  Returns 1 if it is a new reference. */
int  ed_inf_remember(ed_icache *ic);
void ed_inf_forget(ed_icache *ic);

/* Overlay items for an inference: the axis line from the anchor (thick
   when locked), From Point's dotted lines, the reference edge, the
   glyph and the tooltip text (tips indexed by ED_INF_*, may hold NULL).
   Returns how many were written to ov (at most 6). */
int  ed_inf_overlay(const ed_inf *f, const ed_camera *cam,
                    const ed_v3 *anchor, int locked,
                    const char *const *tips, int sx, int sy,
                    ed_oitem *ov, int max);

#endif
