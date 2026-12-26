/*
 * msnap.h - a snapshot of the model for drawing (ARCHITECTURE 7.1):
 * the visible edges as a wireframe mesh whose parts are the connected
 * pieces (for navigation LOD), the selected edges, the selected faces as
 * polygons, and hidden or soft edges when View > Hidden Geometry is on.
 * Rebuilt when the model or the selection changes.  With an active
 * section plane it is the picture of the cut model.  No X here.
 */
#ifndef ED_MSNAP_H
#define ED_MSNAP_H

#include "doc/model.h"
#include "render/backend.h"
#include "render/wmesh.h"
#include "render/scene.h"
#include "geom/section.h"
#include "infer/infer.h"

typedef struct {
    ed_wmesh  mesh;
    int      *vmap;             /* vertex handle -> index in mesh.v */
    int       capvm;
    int      *sel, nsel, capsel;        /* selected edges: index pairs */
    int      *hid, nhid, caphid;        /* hidden and soft edges */
    int      *dim, ndim, capdim;        /* outside the editing context */
    int      *pidx, npidx, cappidx;     /* selected faces */
    int      *plen, nplen, capplen;
    int      *pnl, npnl, cappnl;
    /* the active set's guides: lines as long dashed segments (own
       vertices, so Zoom Extents ignores them), points for markers */
    ed_v3    *gv;
    int       ngv, capgv;
    int      *gl, ngl, capgl;           /* guide lines: index pairs */
    int      *gs, ngs, capgs;           /* selected guide lines */
    ed_v3    *gp;                       /* guide points */
    ed_u8    *gpsel;
    int       ngp, capgp;
    /* soft edges between two faces: drawn where they are on the
       outline from the eye (profiles); per candidate two mesh vertex
       indices, the two faces' world normals and a class (0 normal,
       1 outside the context, 2 selected) */
    int      *pe;
    ed_v3    *pn;
    ed_u8    *pc;
    int       npe, cappe;
    int      *po[3], npo[3], cappo[3];  /* this view's profiles */
    /* every face, for Hidden Line and Shaded: loops by mesh vertex
       index, as faces, with each face's class (ED_FC_*) */
    int      *aidx, naidx, capaidx;
    int      *alen, nalen, capalen;
    int      *anl, nanl, capanl;
    unsigned char *acls;
    double   *apl;                      /* each face's plane, world */
    unsigned long *argb;                /* ... its front and back colors */
    double   *anrm;                     /* per aidx entry: the corner's
                                           normal (smooth faces) */
    int       capanrm;
    int       capacls;
    int      *ef, nef, capef;           /* per mesh edge its two faces in
                                           that batch (ed_lbatch.ef) */
    /* the dimensions of every set, in the world: for each its two
       ends and its offset (dmp), its class (0 normal, 1 outside the
       context, 2 selected) and, in the active set, its handle (else 0);
       then this view's lines of them (ed_ms_dims), by class */
    ed_v3    *dmp;
    ed_u8    *dmc;
    ed_u8    *dmk;              /* 0 a length, 1 a radius, 2 a diameter */
    ed_h     *dmh;
    int       ndm, capdm;
    int       units, prec;              /* the model's, for their texts */
    ed_v3    *dmv;
    int       ndmv, capdmv;
    int      *dml[3], ndml[3], capdml[3];
    ed_lbatch dmb[3];
    /* the section planes (UX_SPEC 8).  The caller sets nocut (the
       active plane does not cut) and nosym (the planes are not drawn)
       before ed_ms_build.  cut: this snapshot is cut at cpl (world):
       the faces and edges are what stays, the faces also hold the caps
       that close the cut solids, and cs the cut's lines (pairs of mesh
       vertices).  The planes' frames: own vertices sv, and lines by
       class (0 not active, 1 active, 2 selected). */
    int       nocut, nosym;
    int       cut;
    ed_plane  cpl;
    int      *cs, ncs, capcs;
    /* the caps again, for the inference (mesh vertices): klen loops
       of kidx, knl loops a cap */
    int      *kidx, nkidx, capkidx;
    int      *klen, nklen, capklen;
    int      *knl, nknl, capknl;
    ed_v3    *sv;
    int       nsv, capsv;
    int      *sl[3], nsl[3], capsl[3];
    ed_lbatch cutb, sectb[3];
    ed_cutres cr, cap;                  /* work */
    ed_ccorner *cc;
    int       capcc;
    double   *tn;
    int       captn;
    ed_h      hface;                    /* the build's */
    ed_lbatch selb, hidb, dimb, guib, gselb, profb[3];
    ed_pbatch faces;            /* selected faces (and the tool's) */
    ed_pbatch allf;             /* all faces */
    unsigned long key;          /* this snapshot's, new at each build:
                                   allf's and the mesh edges' key */
    ed_m4     am;               /* from the active set to the world */
} ed_msnap;

void ed_ms_init(ed_msnap *ms);
void ed_ms_free(ed_msnap *ms);
/* hface (0: none) is drawn like a selected face: the tool's hover. */
void ed_ms_build(ed_msnap *ms, ed_model *m, int show_hidden, ed_h hface);
/* The profiles for camera c: call before each ed_scn_build. */
void ed_ms_profile(ed_msnap *ms, const ed_camera *c);
/* The dimensions' lines and texts for camera c: call before each
   ed_scn_build, as ed_ms_profile. */
void ed_ms_dims(ed_msnap *ms, const ed_camera *c);
/* Vertices v[0..n-1] of the active set were moved so that every face
   keeps its direction (ED_MD_MOVE): the same snapshot with them there.
   Where the picture from c changes goes into r (x0 y0 x1 y1, the last
   two outside it); returns 0 if that can't be told (near the eye). */
int  ed_ms_slide(ed_msnap *ms, ed_model *m, const ed_h *v, int n,
                 const ed_camera *c, int *r);
/* What differs between the pictures of two snapshots from camera c, into
   r.  0: it can't be told. */
int  ed_ms_diff(const ed_msnap *a, const ed_msnap *b, const ed_camera *c,
                int *r);
/* Hand the snapshot to a scene: its mesh, and the batches drawn over it
   (outside the editing context dimmed, guides, selected, hidden). */
void ed_ms_attach(ed_msnap *ms, ed_scene *scn, int show_hidden);
/* Markers for the guide points (crosses), as overlay items: at most max.
   Returns how many. */
int  ed_ms_marks(const ed_msnap *ms, const ed_camera *c, ed_oitem *ov,
                 int max);
/* The section cut as drawn (its lines and caps), for the inference
   engine: into ic, which keeps pointers into ms until its next build.
   ms NULL, or not cut: no cut. */
void ed_ms_cut_infer(const ed_msnap *ms, const ed_model *m,
                     ed_icache *ic);

#endif
