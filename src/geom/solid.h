/*
 * solid.h - solids (UX_SPEC 9.3) and what keeps a set from being one,
 * for Entity Info and the Solid Check (UX_SPEC 11).
 *
 * A set is a solid when it holds faces and edges only (no groups),
 * every edge lies between exactly two faces that run it opposite ways,
 * and every closed shell faces out: its front sides away from the
 * material.  A shell inside another (a hollow) faces in.  Then the
 * faces enclose a volume a printer can fill.
 */
#ifndef ED_SOLID_H
#define ED_SOLID_H

#include "geom/brep.h"

enum {
    ED_SI_STRAY,        /* edges on no face */
    ED_SI_HOLE,         /* a run of edges on one face each: a hole */
    ED_SI_INNER,        /* faces inside: each of their edges on 3+ faces */
    ED_SI_FLAP,         /* faces stuck on: each edge on 3+ faces or on
                           this face alone */
    ED_SI_REVERSED,     /* faces turned the other way */
    ED_SI_SHARED,       /* edges on 3 or more faces, inner faces aside */
    ED_SI_TWIST,        /* edges where the faces of a shell can't all
                           agree which way they look */
    ED_SI_CROSS,        /* faces that pass through each other */
    ED_SI_GROUP,        /* groups inside */
    ED_SI_KINDS
};

/* what an issue's entities are */
#define ED_SI_ON_EDGES(k) ((k) == ED_SI_STRAY || (k) == ED_SI_HOLE || \
                           (k) == ED_SI_SHARED || (k) == ED_SI_TWIST)
#define ED_SI_ON_FACES(k) ((k) == ED_SI_INNER || (k) == ED_SI_FLAP || \
                           (k) == ED_SI_REVERSED || (k) == ED_SI_CROSS)
#define ED_SI_FIXABLE(k)  ((k) <= ED_SI_REVERSED)

typedef struct {
    int kind;           /* ED_SI_* */
    int first, n;       /* its entities: hs.a[first .. first + n - 1] */
} ed_sissue;

typedef struct {
    ed_sissue *is;      /* in order of kind, then of their first handle */
    int        n, cap;
    ed_hvec    hs;      /* edges, faces or instances, as the kind says */
    int        faces;   /* live faces */
    int        shells;  /* closed shells */
    int        solid;   /* faces and no issue */
    double     vol;     /* mm3 in the set's own coordinates: what the
                           faces enclose, holes taken off */
} ed_sreport;

/* Look at s.  r needs no setup; free it with ed_sd_free. */
void ed_sd_check(ed_eset *s, ed_sreport *r);
void ed_sd_free(ed_sreport *r);

/* The edges of every closed shell of solid s that lies inside another
   one, into edges: a hollow, and what is in it.  Outer Shell erases
   them.  Returns the shells found.  (Which shell is in which is found
   by a ray from a point of the one through the faces of the other.) */
int  ed_sd_inner(ed_eset *s, ed_hvec *edges);

#endif
