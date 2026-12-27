/*
 * glview.h - what the 3D library backends share: r_ogl.c (OpenGL),
 * r_igl.c (IRIS GL), r_pex.c and r_phigs.c.  The view matrix, the depth
 * range of a frame, the faces' planes and corner colors, faces that go
 * past the eye.  No GL and no X here.
 */
#ifndef ED_GLVIEW_H
#define ED_GLVIEW_H

#include "render/backend.h"

/* The world -> clip matrix for depths nz .. fz (perspective: nz ..
   infinity), with y turned over so that the first row read back is the
   top row of the view.  By columns, as OpenGL loads it; IRIS GL's
   Matrix (row vectors) is the same 16 numbers in the same order.
   Depth grows away from the eye: 1 - 2 nz / z in perspective, linear
   in parallel. */
void ed_gv_matrix(const ed_camera *c, double nz, double fz, double m[16]);

/* The same as two matrices, m = p v: the projection p, and the view v
   (the world to the eye as OpenGL has it: x right, y up, z toward the
   eye, right-handed), for lighting, which is done after v. */
void ed_gv_split(const ed_camera *c, double nz, double fz, double p[16],
                 double v[16]);

/* The depths for a frame whose first faces are pb (NULL: none), for
   ed_gv_matrix(): nothing that shows of them is nearer than nz (but for
   what is nearer than the camera's near plane).  Returns 1 if the far
   side of a solid can show (ed_gv_inside()): then no face is culled. */
int ed_gv_range(const ed_camera *c, const ed_pbatch *pb, double *nz,
                double *fz);

/* 1: the eye is inside a closed solid of pb (their faces have the
   class ED_FC_CULLB or ED_FC_CULLF), or a hair from one of their
   faces: the near plane may open that solid.  Then the sides of faces
   that a solid hides can show.  0 with the eye outside all of them,
   however near and whatever is behind it: a view from among the
   houses of a village culls as one from far away.  (All the faces are
   looked at: for frames with points behind the eye only.) */
int ed_gv_inside(const ed_camera *c, const ed_pbatch *pb);

/* A far end for the depths of a perspective frame whose near plane is
   nz, for the libraries that need one.  HP's PEX and PHIGS draw nothing
   at all in some views (a level eye lower than the model, an eye that
   looks up) when the depth has no far end; nor with one farther than
   10^10 nz.  Farther than all that is drawn, but for a near plane a
   hair from the eye. */
double ed_gv_far(double nz);

/* Polygon p (its first loop k0, its first index off0): its plane in the
   world (wp: the unit normal, then d) and in view space (pl, as r_soft.c
   has it).  0: no area. */
int ed_gv_plane(const ed_camera *c, const ed_pbatch *pb, int p, int k0,
                int off0, double wp[4], double pl[4]);

/* The level of a batch of lines of this color: an edge on a line of
   the bed or the grid, or on an axis, must win.  For the libraries
   that always write the depth of lines: levels 1 .. ED_GV_LEVELS, the
   last one for the edges; each level is drawn ED_GV_UNIT of the depth
   range nearer to the eye than the one before.  Faces are level 0, and
   hatching on faces ED_GV_HATCH. */
#define ED_GV_LEVELS 3
#define ED_GV_HATCH  2
int ed_gv_level(int color);

/* Two steps of a depth buffer of 16 bits (HP's PEX and PHIGS without a
   3D board have that; a coarser one is not known). */
#define ED_GV_UNIT (2.0 / 65536.0)

/* PEX's and PHIGS's mapping matrix m (by rows; the orientation matrix
   is the camera's view matrix): camera.c's projection into an NPC box
   as wide as 1 and as high as h / w, depth 1 at nz and 0 at fz
   (perspective: at ed_gv_far(nz)), growing toward the eye. */
void ed_gv_npc(const ed_camera *c, double nz, double fz, double m[4][4]);

/* ---- a frame of PEX or PHIGS ---------------------------------------
   These libraries have no polygon offset, and a line in a face's plane
   loses to the face at about every second pixel where the face slopes
   away.  So each face is drawn behind its place, by as much depth as
   it has over ED_GV_SLOPE pixels: its corners move along the rays from
   the eye, and the picture of it stays the same.  The lines move the
   same way: nearer by their level, and those below the edges' level
   back by one pixel of their own depth, which is what a line needs to
   win over another line in the same place (an edge on an axis or on a
   line of the bed).  A line shows whole on a face from 1.5 pixels of
   the face's depth on (HP's PEX, measured).  With 2 for the faces a
   line of the bed that runs away from the eye on a floor loses some
   pixels; with 2.5 edges that are hidden close behind a face show (a
   window's reveal, seen from far).  All is drawn through one view.
   (Up to 0.0.10 a view for each level drew the lines a fixed part of
   their depth nearer: they showed through faces in parallel views and
   lost on faces that slope.  Views that add the level to the depth
   make HP's PEX drop all lines of a level in about 3 of 10 views.)
   Faces and edges that can't show are not sent: all of it on one side
   outside the view, or an edge between two faces that are not drawn. */
#define ED_GV_SLOPE  2.0
#define ED_GV_LSLOPE 1.0

typedef struct {
    const ed_camera *c;
    double           nz, fz;
    double           a;         /* perspective: depth = a / z + b */
    double           ia;        /* 1 / a */
    double           unit;      /* a level, as a move toward the eye */
    double           hx, hy;    /* the view's sides (see glview.c) */
    const ed_v3     *of;        /* the points z[] and out[] are of */
    int              n, cap;
    double          *z;         /* their depths */
    unsigned char   *out;       /* the sides they are outside of */
    int              any;       /* some of them are outside */
    int              cuts;      /* some are nearer than 1.01 nz */
    unsigned char   *used;      /* a polygon has them as a corner */
    unsigned long    ukey;      /* ... of this batch */
    const ed_v3     *uof;
    int              un;
    unsigned char   *hid;       /* per polygon of the faces: not drawn */
    int              nhid, caphid;
    unsigned char   *shape;     /* ... 1 convex, 2 not, 0 not known */
    unsigned long    skey;      /* ... of this batch */
    const ed_v3     *sof;
    int              sn;
    unsigned long    key;       /* the faces' batch */
} ed_gvframe;

/* Start a frame of the faces pb (NULL: none).  The depths and sides
   of pb's points are worked out, once for all the polygons and edges
   that use them.  nz, fz and the return value: as ed_gv_range(), but
   only from what can show in the view: a point of the model outside
   the window does not bring the near end to the eye (the 16 bits of
   depth are spent between nz and about 10 nz).  A polygon can have
   corners nearer than nz then: see ed_gv_nearer().  A frame struct
   starts as all zeros; ed_gv_frame_free() frees what it holds. */
int ed_gv_frame(ed_gvframe *f, const ed_camera *c, const ed_pbatch *pb,
                double *nz, double *fz);
void ed_gv_frame_free(ed_gvframe *f);
/* 1: one of the n points idx[] of v[] is nearer than 1.01 nz: the
   polygon is for ed_gv_cut(). */
int ed_gv_nearer(const ed_gvframe *f, const ed_v3 *v, const int *idx,
                 int n);
/* Polygon p of the frame's faces is not drawn (the far side of a
   solid). */
void ed_gv_hide(ed_gvframe *f, int p);
/* 1: the n points idx[] of v[] are all outside the view on one side
   (0 also when v is not the frame's faces' points). */
int ed_gv_outside(const ed_gvframe *f, const ed_v3 *v, const int *idx,
                  int n);
/* 1: edge e of lb can't show. */
int ed_gv_edge_out(const ed_gvframe *f, const ed_lbatch *lb, int e);
/* How far behind its place a face with the plane pl (ed_gv_plane())
   and the n corners idx[] of v[] is drawn, for ed_gv_pushed(). */
double ed_gv_push(const ed_gvframe *f, const double pl[4], const ed_v3 *v,
                  const int *idx, int n);
/* The same, by slope pixels of the face's depth in place of
   ED_GV_SLOPE: for the GLs without a polygon offset (IRIS GL, OpenGL
   1.0), which draw lines as they draw faces, ED_GV_GSLOPE.  With it
   their pictures (Mesa's) were nearest to those of a polygon offset;
   with 1.5 or 2 edges under a roof showed through it in parallel
   views. */
#define ED_GV_GSLOPE 1.0
double ed_gv_push_by(const ed_gvframe *f, double slope, const double pl[4],
                     const ed_v3 *v, const int *idx, int n);
/* Point p of such a face, where it is drawn. */
ed_v3 ed_gv_pushed(const ed_gvframe *f, double push, ed_v3 p);
/* The same for the n points idx[] of v[], as x, y, z in floats, each
   stride bytes after the one before (PEX's and PHIGS's points). */
void ed_gv_pushn(const ed_gvframe *f, double push, const ed_v3 *v,
                 const int *idx, int n, float *xyz, size_t stride);
/* The same for hatching on a face that has push: half of the way
   behind, and ED_GV_HATCH levels nearer (in front of the face, behind
   its edges).  For ed_gv_pushed() too. */
double ed_gv_hatch(const ed_gvframe *f, double push);
/* A line of level (ed_gv_level()), a to b: where it is drawn.  Its
   ends are cut off at the near plane (perspective) and, below the
   edges' level, where no depth is left to draw it behind its place:
   the last two pixels to where it vanishes, or the far end.  0: none
   of it can show. */
int ed_gv_line(const ed_gvframe *f, int level, ed_v3 *a, ed_v3 *b);
/* Edge e of lb, a line of level, as two points of 3 floats: where it
   is drawn (ed_gv_line()).  0: it can't show (ed_gv_edge_out(), or
   none of it is left). */
int ed_gv_edge(const ed_gvframe *f, const ed_lbatch *lb, int e, int level,
               float xyz[6]);

/* A face that goes past the eye, cut off in front of it: HP's PEX and
   PHIGS drop the triangles of a face that have a corner behind the eye.
   Returns pb if no corner of polygon p (first loop k0, first index
   off0) is nearer than 1.01 nz, else a batch of one polygon: what is
   left of p, good until the next call.  NULL: nothing is left.
   normals: its corners' normals too (pb->vn).  nz: from
   ed_gv_range(). */
typedef struct ed_gvcut ed_gvcut;
ed_gvcut *ed_gv_cut_create(void);
void ed_gv_cut_free(ed_gvcut *g);
const ed_pbatch *ed_gv_cut(ed_gvcut *g, const ed_camera *c, double nz,
                           const ed_pbatch *pb, int p, int k0, int off0,
                           int normals);

/* 1: the single loop idx[0..n-1] of v[], normal wp, is convex. */
int ed_gv_convex(const ed_v3 *v, const int *idx, int n, const double *wp);
/* The same for polygon p of pb in a frame of PEX or PHIGS: for the
   frame's faces it is worked out once and kept while their key stays
   (the test of each polygon in each frame was a third of our own time
   for the faces). */
int ed_gv_shape(ed_gvframe *f, const ed_pbatch *pb, int p, const int *idx,
                int n, const double *wp);

/* 1: a polygon of class cls with its back (back = 1) or front to the
   eye is not drawn: the far side of a closed solid.  among: from
   ed_gv_range() or ed_gv_frame(). */
int ed_gv_culled(int cls, int back, int among);

/* 1: pl (ed_gv_plane) has its back to the eye. */
int ed_gv_back(const ed_camera *c, const double pl[4]);

/* 1: through ed_gv_matrix(), a face whose corners go counter-clockwise
   about its normal goes counter-clockwise in the window (y up) when its
   front is to the eye; 0: clockwise. */
int ed_gv_ccw(const ed_camera *c);

/* The color (0xRRGGBB) at a corner with world normal vn (3 numbers) of
   a smooth face, as r_soft.c shades it. */
unsigned long ed_gv_corner(const ed_camera *c, const double *vn, int back,
                           int cls, int style, const unsigned long *mr);

#endif
