/*
 * pick.h - which model entity is under the cursor (ARCHITECTURE 6.2).
 * CPU-side and backend-independent: edges in screen space against the
 * pick aperture, faces by a ray from the eye.  No X here.
 */
#ifndef ED_PICK_H
#define ED_PICK_H

#include "view/camera.h"
#include "geom/brep.h"
#include "math/bbox.h"

enum { ED_HIT_NONE, ED_HIT_EDGE, ED_HIT_FACE, ED_HIT_INST, ED_HIT_GUIDE,
       ED_HIT_DIM, ED_HIT_SECT };

typedef struct {
    int    kind;        /* ED_HIT_* */
    ed_h   h;
    ed_v3  p;           /* the picked point on it */
    double t;           /* distance along the ray, for faces */
} ed_hit;

#define ED_PICK_HIDDEN 1        /* hidden and soft edges count too */

int  ed_pick_edge(const ed_camera *c, ed_eset *s, double sx, double sy,
                  double ap, int flags, ed_hit *h);
int  ed_pick_face(const ed_camera *c, ed_eset *s, double sx, double sy,
                  ed_hit *h);
/* An edge within the aperture, else the nearest face under the cursor. */
int  ed_pick(const ed_camera *c, ed_eset *s, double sx, double sy,
             double ap, int flags, ed_hit *h);

/* A group (instance) of s under the cursor: its geometry, or its
   groups', hit by an edge within the aperture (h->t = 0) or by a face
   (h->t: the distance from c's eye).  sets: the model's sets. */
int  ed_pick_inst(const ed_camera *c, ed_eset *s, ed_eset *const *sets,
                  int nsets, double sx, double sy, double ap, ed_hit *h);

/* The nearest point of a face under the pixel: a face of s or of a
   group in it (sets may be NULL: s's own faces only).  0: none. */
int  ed_pick_surface(const ed_camera *c, ed_eset *s, ed_eset *const *sets,
                     int nsets, double sx, double sy, ed_v3 *p);

/* As ed_pick_surface, and the unit normal of that face there, in s's
   space (its front or its back: not told). */
int  ed_pick_normal(const ed_camera *c, ed_eset *s, ed_eset *const *sets,
                    int nsets, double sx, double sy, ed_v3 *p, ed_v3 *n);
/* A guide line or point of s within the aperture (the nearest). */
int  ed_pick_guide(const ed_camera *c, ed_eset *s, double sx, double sy,
                   double ap, ed_hit *h);

/* A dimension of s within the aperture: its line or one of its two
   extension lines (the nearest).  Not one of ed_pick_any()'s. */
int  ed_pick_dim(const ed_camera *c, ed_eset *s, double sx, double sy,
                 double ap, ed_hit *h);

/* The section cut (UX_SPEC 8): what plane pl cuts away is not picked
   by any function here, until the next call.  pl is in the space that
   M places the picked set in (M NULL: in the set's own); pl NULL: no
   cut.  ed_pick_cut_away: is p, in the picked set's space, cut away? */
void ed_pick_cut(const ed_plane *pl, const ed_m4 *M);
int  ed_pick_cut_away(ed_v3 p);
/* The box that section planes' frames go around: all of the model. */
void ed_sect_box(ed_eset *root, ed_eset *const *sets, int nsets,
                 ed_box *box);
/* A section plane of the root set within the aperture of its frame's
   lines (the nearest).  c: a camera in the model's own space. */
int  ed_pick_sect(const ed_camera *c, ed_eset *root, ed_eset *const *sets,
                  int nsets, double sx, double sy, double ap, ed_hit *h);
/* Loose geometry or a group, whichever is in front (edges first, then
   guides). */
int  ed_pick_any(const ed_camera *c, ed_eset *s, ed_eset *const *sets,
                 int nsets, double sx, double sy, double ap, int flags,
                 ed_hit *h);

/* The 8 corners of the box around set s's vertices (and its groups'),
   mapped by M.  Returns 0 if s is empty. */
int  ed_set_box(ed_eset *s, ed_eset *const *sets, int nsets,
                const ed_m4 *M, ed_v3 *corners);
/* The box around set s's vertices (and its groups') after M, along the
   axes M maps to: tight there, where ed_set_box's corners need not be.
   Grows *lo, *hi (set them first if *any); returns *any, 0 while the
   box is still empty. */
int  ed_set_mbox(ed_eset *s, ed_eset *const *sets, int nsets,
                 const ed_m4 *M, ed_v3 *lo, ed_v3 *hi, int *any);

/* Is p (on f's plane) inside face f? */
int  ed_face_has(ed_eset *s, ed_h f, ed_v3 p);

/* Rectangle selection (UX_SPEC 5): entities fully inside it (window),
   or touching it (crossing).  fn gets kind 0 for edges, 1 for faces. */
typedef void (*ed_pick_fn)(void *ctx, int kind, ed_h h);
void ed_pick_rect(const ed_camera *c, ed_eset *s, double x0, double y0,
                  double x1, double y1, int crossing, int flags,
                  ed_pick_fn fn, void *ctx);

#endif
