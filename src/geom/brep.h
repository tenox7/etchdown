/*
 * brep.h - the non-manifold boundary representation (ARCHITECTURE 4).
 *
 * An entity set owns one pool per entity kind.  References are 32-bit
 * handles (pool indices); 0 means none.  Edges around a vertex form its
 * disk cycle; the coedges on an edge form its radial cycle (0..n faces);
 * a face has one outer loop and 0..n inner loops.
 *
 * Only the low-level operators below change topology.  Each one records
 * every entity it is about to change in the open journal (its "before
 * image"), so undo needs no hand-written inverse operations (ARCH 5.3).
 *
 * Pointers from the ED_G* macros are valid only until the next
 * allocation in the same pool: fetch them again after any ed_g_mk*.
 */
#ifndef ED_BREP_H
#define ED_BREP_H

#include "port/ed_types.h"
#include "math/vec.h"
#include "math/plane.h"
#include "math/mat.h"

typedef ed_u32 ed_h;

enum { ED_GV, ED_GE, ED_GC, ED_GL, ED_GF, ED_GU, ED_GI, ED_GG, ED_GD,
       ED_GT, ED_GM, ED_GX, ED_GS, ED_GKINDS };

#define ED_G_TOL    0.001       /* default merge tolerance, mm (ARCH 4.4) */

#define ED_ALIVE    0x0001u     /* every kind */
#define ED_E_SOFT   0x0002u     /* edge flags */
#define ED_E_SMOOTH 0x0004u
#define ED_E_HIDDEN 0x0008u
#define ED_C_REV    0x0002u     /* coedge runs v[1] -> v[0] */
#define ED_L_OUTER  0x0002u     /* the outer loop of its face */

typedef struct {
    ed_v3  p;
    ed_h   e;           /* an incident edge: the disk cycle; 0 if none */
    ed_u32 fl;
} ed_gvert;

typedef struct {
    ed_h   v[2];
    ed_h   dn[2], dp[2]; /* disk cycle next/prev around v[i] */
    ed_h   c;           /* a coedge: the radial cycle; 0 if no face */
    ed_h   cu;          /* the curve it is a segment of; 0 if none */
    ed_u32 fl;
} ed_gedge;

typedef struct {
    ed_h   e, l;        /* edge, loop */
    ed_h   n, p;        /* next/prev coedge in the loop */
    ed_h   rn, rp;      /* next/prev coedge around the edge */
    ed_u32 fl;
} ed_gcoed;

typedef struct {
    ed_h   f, c;        /* face, first coedge */
    ed_h   n;           /* next loop of the face (outer first) */
    ed_u32 fl;
} ed_gloop;

typedef struct {
    ed_plane pl;        /* the outer loop is counterclockwise about n */
    ed_h     l;         /* first (outer) loop */
    ed_u32   fl;
    ed_u32   mat;       /* materials, front and back (ED_FM_*); kept by
                           splits and copies */
} ed_gface;

/* A face's materials in its one word: the front's in the low 16 bits,
   the back's in the high; 0 the default. */
#define ED_FM_FRONT(m)      ((m) & 0xFFFFu)
#define ED_FM_BACK(m)       (((m) >> 16) & 0xFFFFu)
#define ED_FM_MAKE(f, b)    (((ed_u32)(b) << 16) | ((ed_u32)(f) & 0xFFFFu))
#define ED_MAT_MAX          65535

/* A curve (ARCHITECTURE 4.2): what a run of edges was drawn as, so
   Entity Info can show "Circle, r = 3 mm, 24 segments". */
enum { ED_CU_ARC = 1, ED_CU_CIRCLE, ED_CU_POLYGON };

typedef struct {
    ed_v3  c;           /* center */
    ed_v3  n;           /* unit normal */
    ed_v3  x;           /* unit: toward the start point */
    double r;           /* radius */
    double a;           /* sweep in radians: 2 pi when closed */
    int    kind;        /* ED_CU_* */
    int    nseg;
    ed_u32 fl;
} ed_gcurve;

/* An instance (a group; ARCHITECTURE 4.5): another entity set of the
   model, placed by an affine transform (3 x 4: rotation and scale, then
   the translation in column 3), from that set's space to this one's. */
#define ED_I_HIDDEN 0x0002u
#define ED_I_LOCKED 0x0004u

typedef struct {
    double m[3][4];
    ed_u32 def;         /* the model's set index */
    ed_u32 tag;         /* a tag in the model's root set; 0: untagged */
    ed_u32 mat;         /* a material in the root set, for the faces in
                           it that have none; 0: none */
    ed_u32 fl;
} ed_ginst;

/* A guide (construction geometry, UX_SPEC 8: Tape Measure, Protractor):
   an infinite line through p along the unit d, or a point at p.  Not
   part of the solid: faces never use it. */
#define ED_D_POINT  0x0002u     /* a guide point: d is unused */

typedef struct {
    ed_v3  p, d;
    ed_u32 fl;
} ed_gguide;

/* A dimension (UX_SPEC 8): the distance between two points, shown on a
   line beside them.  An end is the vertex v[i], and moves with it, or
   with v[i] 0 the point p[i]; when its vertex goes, the end stays where
   it was (ed_g_kvert).  off: from the ends to the dimension line (what
   of it lies across the two ends counts).  Not part of the solid.
   With cu not 0 it is the radius of that curve (an arc, a circle), or
   with ED_X_DIA its diameter: a line from the center, or from the far
   side, to the curve where off points (what of off lies in the
   curve's plane); v and p are not used.  It goes with its curve. */
#define ED_X_DIA 0x0002u
typedef struct {
    ed_v3  p[2];
    ed_v3  off;
    ed_h   v[2];
    ed_h   cu;
    ed_u32 fl;
} ed_gdim;

/* A section plane (UX_SPEC 8), in the model's root set only: the plane
   through p with the unit normal n.  The active one cuts the picture
   of the model: what lies on n's side of it is not drawn.  The model
   itself stays whole. */
#define ED_S_ACTIVE 0x0002u
typedef struct {
    ed_v3  p, n;
    ed_u32 fl;
} ed_gsect;

/* A set's own record (ARCHITECTURE 4.5), at most one alive: the name
   of a component's definition.  A set without it is a group's. */
#define ED_DEF_COMP 0x0002u     /* a component: its copies share the set */
#define ED_DEF_NAME 48          /* bytes, with the NUL */

typedef struct {
    char   name[ED_DEF_NAME];
    ed_u32 fl;
} ed_gdef;

/* A tag (UX_SPEC 9.6), in the model's root set only: the same record.
   Instances name it (ed_ginst.tag); a hidden tag hides them. */
#define ED_T_HIDDEN 0x0002u

/* A material (UX_SPEC 9.8), in the model's root set only: a name and
   a color.  Faces (ed_gface.mat) and instances (ed_ginst.mat) name it
   by handle. */
typedef struct {
    char   name[ED_DEF_NAME];
    ed_u32 rgb;         /* 0xRRGGBB */
    ed_u32 fl;
} ed_gmat;

typedef union {
    ed_gvert v;
    ed_gedge e;
    ed_gcoed c;
    ed_gloop l;
    ed_gface f;
    ed_gcurve u;
    ed_ginst i;
    ed_gguide g;
    ed_gdef d;
    ed_gmat m;
    ed_gdim x;
    ed_gsect s;
} ed_gimg;

typedef struct {
    void   *a;          /* records; slot 0 is never used */
    size_t  sz;         /* record size */
    int     n, cap;     /* slots in use (high water, incl. 0); allocated */
    ed_u32 *stamp;      /* journal stamp per slot; not part of the image */
    int    *fr;         /* free slots */
    int     nfr, capfr, frdirty;
    int     live;
} ed_gpool;

/* One changed entity: its state before the operation and after it,
   in the journal's buffer at off and next to it, each image the size of
   its kind (rounded up to 8 bytes): not an ed_gimg, which is the size of
   the biggest kind and would make a big import take 5 times the memory.
   Read them with ed_g_jimg. */
typedef struct {
    int     kind;
    ed_h    h;
    size_t  off;
} ed_jrec;

typedef struct {
    ed_jrec *r;
    int      n, cap;
    char    *buf;       /* the images */
    size_t   nb, capb;
} ed_jrnl;

typedef struct {        /* the welding grid: a cache of vertex cells */
    ed_h   *head;       /* bucket heads; nb is a power of two */
    int     nb;
    ed_h   *next;       /* chain per vertex handle */
    int     cap;
    int     dirty;
} ed_ggrid;

typedef struct ed_eset {
    ed_gpool p[ED_GKINDS];
    double   tol;
    ed_jrnl *jr;        /* open journal, NULL if none */
    ed_u32   op;        /* serial of the open journal */
    ed_u32   ver;       /* changes on every change: caches compare it */
    ed_ggrid grid;
    int      mesh;      /* a mesh as a file had it (Import as Mesh): its
                           faces may cross; only how its parts hang
                           together is checked, not their shape */
} ed_eset;

#define ED_GVP(s, h) (((ed_gvert *)(s)->p[ED_GV].a) + (h))
#define ED_GEP(s, h) (((ed_gedge *)(s)->p[ED_GE].a) + (h))
#define ED_GCP(s, h) (((ed_gcoed *)(s)->p[ED_GC].a) + (h))
#define ED_GLP(s, h) (((ed_gloop *)(s)->p[ED_GL].a) + (h))
#define ED_GFP(s, h) (((ed_gface *)(s)->p[ED_GF].a) + (h))
#define ED_GUP(s, h) (((ed_gcurve *)(s)->p[ED_GU].a) + (h))
#define ED_GIP(s, h) (((ed_ginst *)(s)->p[ED_GI].a) + (h))
#define ED_GGP(s, h) (((ed_gguide *)(s)->p[ED_GG].a) + (h))
#define ED_GDP(s, h) (((ed_gdef *)(s)->p[ED_GD].a) + (h))
#define ED_GTP(s, h) (((ed_gdef *)(s)->p[ED_GT].a) + (h))
#define ED_GMP(s, h) (((ed_gmat *)(s)->p[ED_GM].a) + (h))
#define ED_GXP(s, h) (((ed_gdim *)(s)->p[ED_GX].a) + (h))
#define ED_GSP(s, h) (((ed_gsect *)(s)->p[ED_GS].a) + (h))
#define ED_GN(s, k)  ((s)->p[k].n)      /* handles run 1 .. ED_GN - 1 */

/* ---- sets ---------------------------------------------------------- */

void ed_g_init(ed_eset *s, double tol);     /* tol <= 0: ED_G_TOL */
void ed_g_free(ed_eset *s);
void ed_g_clear(ed_eset *s);                /* empty; not journaled */
/* dst: a copy of src to look at, with the same handles (no journal);
   what it held is freed */
void ed_g_freeze(ed_eset *dst, const ed_eset *src);
int  ed_g_alive(const ed_eset *s, int kind, ed_h h);
int  ed_g_count(const ed_eset *s, int kind); /* live entities */

/* ---- journal -------------------------------------------------------- */

/* Record every change into j (emptied first) until ed_g_jclose, which
   fills in the after-images.  Undo writes the before-images back in
   reverse order; redo writes the after-images in order. */
void   ed_g_jopen(ed_eset *s, ed_jrnl *j);
void   ed_g_jclose(ed_eset *s);
void   ed_g_jundo(ed_eset *s, const ed_jrnl *j);
void   ed_g_jredo(ed_eset *s, const ed_jrnl *j);
void   ed_g_jfree(ed_jrnl *j);
/* record i's image before the operation (after: 1, after it); aligned
   for its kind */
const void *ed_g_jimg(const ed_jrnl *j, int i, int after);
size_t ed_g_jbytes(const ed_jrnl *j);
void   ed_g_touch(ed_eset *s, int kind, ed_h h);

/* ---- low-level operators (the only code that changes topology) ----- */

ed_h ed_g_mkvert(ed_eset *s, ed_v3 p);
void ed_g_kvert(ed_eset *s, ed_h v);        /* must have no edges */
ed_h ed_g_mkedge(ed_eset *s, ed_h a, ed_h b);
void ed_g_kedge(ed_eset *s, ed_h e);        /* must have no faces */

/* A face from nl loops (outer first).  Loop i has len[i] coedges, given
   in order as edge handles ce[] and directions rev[] (1: v[1] -> v[0]),
   all loops concatenated.  The outer loop must run counterclockwise
   about pl->n and the inner loops clockwise. */
ed_h ed_g_mkface(ed_eset *s, const ed_plane *pl, int nl, const int *len,
                 const ed_h *ce, const ed_u8 *rev);
void ed_g_kface(ed_eset *s, ed_h f);        /* edges stay */

/* Split edge e at p (on the edge): e keeps v[0]; returns the new vertex.
   Every face loop through e gets the extra coedge. */
ed_h ed_g_split(ed_eset *s, ed_h e, ed_v3 p);

/* Heal: join the two collinear edges at a 2-valent vertex v into one and
   delete v.  Returns 0 (and changes nothing) if v doesn't qualify. */
int  ed_g_join(ed_eset *s, ed_h v);

void ed_g_eflags(ed_eset *s, ed_h e, ed_u32 set, ed_u32 clr);

/* Move a vertex.  Faces through it keep their planes: the caller makes
   sure they stay planar (ed_g_fplane) or the check refuses the op. */
void ed_g_vmove(ed_eset *s, ed_h v, ed_v3 p);
void ed_g_fplane(ed_eset *s, ed_h f, const ed_plane *pl);
void ed_g_flip(ed_eset *s, ed_h f);         /* front and back swap */

/* curves: copied in; ed_g_curve_gc deletes the ones no edge uses */
ed_h ed_g_mkcurve(ed_eset *s, const ed_gcurve *u);
void ed_g_setcurve(ed_eset *s, ed_h cu, const ed_gcurve *u);
void ed_g_ecurve(ed_eset *s, ed_h e, ed_h cu);
void ed_g_curve_gc(ed_eset *s);

/* instances: M as a 4 x 4 whose last row is 0 0 0 1 */
ed_h ed_g_mkinst(ed_eset *s, ed_u32 def, const ed_m4 *M);
void ed_g_kinst(ed_eset *s, ed_h i);
void ed_g_setinst(ed_eset *s, ed_h i, const ed_m4 *M);
void ed_g_instm(const ed_eset *s, ed_h i, ed_m4 *M);

/* guides: a line (d is made unit) or, with ED_D_POINT, a point */
ed_h ed_g_mkguide(ed_eset *s, ed_v3 p, ed_v3 d, ed_u32 fl);
void ed_g_kguide(ed_eset *s, ed_h g);
void ed_g_setguide(ed_eset *s, ed_h g, ed_v3 p, ed_v3 d);
/* dimensions: the ends as in ed_gdim (v[i] a live vertex or 0) */
ed_h ed_g_mkdim(ed_eset *s, const ed_h *v, const ed_v3 *p, ed_v3 off);
void ed_g_kdim(ed_eset *s, ed_h x);
void ed_g_setdim(ed_eset *s, ed_h x, const ed_h *v, const ed_v3 *p,
                 ed_v3 off);
/* a radius (dia 1: diameter) of curve cu, drawn toward dir */
ed_h ed_g_mkdimr(ed_eset *s, ed_h cu, ed_v3 dir, int dia);
/* where end i of dimension x is now, and from its ends to its line
   (a radius, a diameter: none) */
ed_v3 ed_g_dimend(const ed_eset *s, ed_h x, int i);
ed_v3 ed_g_dimoff(const ed_eset *s, ed_h x);
/* section planes (n is made unit; fl: ED_S_ACTIVE or 0) */
ed_h ed_g_mksect(ed_eset *s, ed_v3 p, ed_v3 n, ed_u32 fl);
void ed_g_ksect(ed_eset *s, ed_h x);
void ed_g_setsect(ed_eset *s, ed_h x, ed_v3 p, ed_v3 n);
void ed_g_sectfl(ed_eset *s, ed_h x, ed_u32 set, ed_u32 clr);
/* the set's own record: make or change it (name cut to fit), or NULL /
   0 if it has none */
void ed_g_setdef(ed_eset *s, const char *name, ed_u32 fl);
void ed_g_kdef(ed_eset *s);
const ed_gdef *ed_g_def(const ed_eset *s);
ed_h ed_g_defh(const ed_eset *s);
/* tags (in the root set): make one, kill one; an instance is hidden by
   its own flag or by its tag (root: the model's root set) */
ed_h ed_g_mktag(ed_eset *root, const char *name, ed_u32 fl);
void ed_g_ktag(ed_eset *root, ed_h t);
int  ed_g_tagok(const ed_eset *root, ed_u32 t);
int  ed_g_ihidden(const ed_eset *root, const ed_ginst *in);
/* materials (in the root set): make one (name cut to fit), kill one;
   ok: m names a live one */
ed_h ed_g_mkmat(ed_eset *root, const char *name, ed_u32 rgb);
void ed_g_kmat(ed_eset *root, ed_h m);
int  ed_g_matok(const ed_eset *root, ed_u32 m);

/* ---- queries -------------------------------------------------------- */

ed_h ed_g_edge_of(const ed_eset *s, ed_h a, ed_h b);   /* 0 if none */
ed_h ed_g_dnext(const ed_eset *s, ed_h e, ed_h v);     /* around v */
ed_h ed_g_other(const ed_eset *s, ed_h e, ed_h v);
int  ed_g_valence(const ed_eset *s, ed_h v);
ed_h ed_g_cfrom(const ed_eset *s, ed_h c);
ed_h ed_g_cto(const ed_eset *s, ed_h c);
ed_h ed_g_cface(const ed_eset *s, ed_h c);
int  ed_g_nfaces(const ed_eset *s, ed_h e);            /* coedges on e */
int  ed_g_llen(const ed_eset *s, ed_h l);              /* coedges in l */
ed_v3 ed_g_pos(const ed_eset *s, ed_h v);

/* ---- handle lists --------------------------------------------------- */

typedef struct {
    ed_h *a;
    int   n, cap;
} ed_hvec;

void ed_hv_push(ed_hvec *v, ed_h h);
void ed_hv_free(ed_hvec *v);
int  ed_hv_has(const ed_hvec *v, ed_h h);

/* ---- welding queries (weld.c) --------------------------------------- */

/* The nearest live vertex within r of p, or 0. */
ed_h ed_g_near_vert(ed_eset *s, ed_v3 p, double r);

/* The nearest live edge whose closest point to p is within r and
   strictly inside the edge (not an end); *t gets its parameter. */
ed_h ed_g_near_edge(ed_eset *s, ed_v3 p, double r, double *t);

void ed_g_grid_add(ed_eset *s, ed_h v);     /* used by ed_g_mkvert */

#endif
