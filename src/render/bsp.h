/*
 * bsp.h - the faces of a model in a tree of planes (a BSP tree), so that
 * any view of it can be painted far ones first without sorting: no depth
 * buffer.  Faces that a plane crosses are cut, so the order is right for
 * every eye point, also where faces stick through each other.  The tree
 * is made once for a model; a frame walks it once.  No X here.
 *
 * Lines go down the same tree and are cut by it; each piece has its
 * place between the faces.
 */
#ifndef ED_BSP_H
#define ED_BSP_H

#include "render/backend.h"

#define ED_BSP_MAXF 12000       /* polygons of a batch, at most */

/* A piece of a polygon (most are whole). */
typedef struct {
    int f;                      /* its polygon in the batch */
    int l0, nl;                 /* its loops: llen[l0 ..] */
    int i0;                     /* its first corner: idx[i0 ..] */
    int next;                   /* more in this node's plane; -1: none */
} ed_bpiece;

/* A line to find the place of.  over: one that lies in a face's plane
   shows on the face and its edges, else the edges go over it. */
typedef struct {
    ed_v3 a, b;
    int   over;
} ed_bline;

/* What to paint, in this order. */
enum {
    ED_BI_FACE,                 /* piece i and its edges */
    ED_BI_FILL, ED_BI_EDGES,    /* ... one, then the other */
    ED_BI_LINE                  /* piece i of a line: fr[i] */
};

typedef struct {
    int kind, i;
} ed_bitem;

typedef struct {
    int    line;                /* which ed_bline */
    double t0, t1;              /* its part, 0 to 1 from a to b */
    int    next;
} ed_bfrag;

typedef struct {
    double pl[4];
    int    kid[2];              /* before and behind the plane; -1: none */
    int    pc;                  /* the pieces in it, or -1 */
} ed_bnode;

typedef struct {
    int list, n, up, side;      /* pieces still to put below node "up" */
} ed_bjob;

/* Read it, don't change it. */
typedef struct {
    unsigned long key;          /* the batch's it is for; 0: none */
    int        state;           /* 0 in work, 1 ready, -1 can't be made */
    ed_v3     *v;               /* the batch's vertices, then the cuts' */
    int        nv, capv, nv0;   /* nv0: how many are the batch's */
    ed_v3      lo, hi;          /* the box around the batch's */
    int        floor;           /* a face at z = 0 shows from above */
    int       *idx;             /* the pieces' corners */
    int       *side;            /* ... the side from there to the next:
                                   where it starts in the batch's idx[];
                                   -1: a cut */
    int        nidx, capidx;
    int       *llen;
    int        nl, capl;
    ed_bpiece *pc;
    int        npc, cappc;
    ed_bnode  *nd;
    int        nnd, capnd;
    ed_bjob   *job;
    int        njob, capjob;
    double    *pl;              /* the batch's planes */
    int        np, cappl;

    /* ed_bsp_sides(): per entry of the batch's idx[], the side from that
       corner to the next one */
    unsigned long skey;
    int        nside, capside;
    int       *to;              /* that one */
    int       *own;             /* its polygon */
    int       *mate;            /* the polygon beyond it; -1: none; -2:
                                   more than one */
    int       *twin;            /* another such side, or -1: a list of
                                   all between the same two corners */
    int       *hash;            /* the first in each list; -1: none */
    int        nhash, caphash;

    /* ed_bsp_order() */
    ed_bitem  *it;
    int        nit, capit;
    ed_bfrag  *fr;
    int        nfr, capfr;
    int       *first;           /* per polygon the place of its first
                                   piece in it[]; -1: not drawn */
    unsigned char *back;        /* ... 1: the eye sees its back */
    int        capf;
    int       *stk;
    int        capstk;

    /* ed_bsp_order(): what is out of view is not walked */
    int        noprune;         /* set it: every branch is walked */
    int        boxed;           /* the three below are made */
    ed_v3     *blo, *bhi;       /* per node the box around its branch */
    int       *bcnt;            /* ... and the pieces in it */
    int        capbox;
    int        pruned;          /* branches the last order left out */

    /* cutting */
    double    *ds;
    int        capds;
    int        cut[64][3];      /* corners made at this node's plane */
} ed_bsp;

ed_bsp *ed_bsp_create(void);
void    ed_bsp_free(ed_bsp *t);

/* Make the tree for pb, which must have a key and planes, for ms
   milliseconds at most (< 0: to the end).  Returns 1 when it is there (at
   once where the key is the same), 0: not yet, call again; -1: it can't
   be made (too many faces or cuts). */
int ed_bsp_build(ed_bsp *t, const ed_pbatch *pb, double ms);

/* The sides of pb's polygons, for a tree that is there. */
void ed_bsp_sides(ed_bsp *t, const ed_pbatch *pb);

/* A side between vertices a and b, or -1; its twins have the others. */
int ed_bsp_side(const ed_bsp *t, const ed_pbatch *pb, int a, int b);

/* What to paint for camera c, far things first, into it, fr, first and
   back.  among: the eye is among the faces (ed_gv_range()): no face is
   left out because it is the far side of a solid.  A branch of the tree
   whose box is out of the view is not walked (HP's DRIVE demo prunes
   its objects so): its faces get first -1, the lines there are kept. */
void ed_bsp_order(ed_bsp *t, const ed_camera *c, const ed_pbatch *pb,
                  int among, const ed_bline *ln, int nln);

#endif
