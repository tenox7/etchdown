/*
 * scene.h - the scene builder (ARCHITECTURE 7.1): turns the model and
 * the style into world-space line batches for a backend.  No X here.
 *
 * Navigation LOD (ARCHITECTURE 7.4): level 0 draws every edge; level 1
 * draws each complex part (more than 12 edges) as its bounding box;
 * level 2 also drops every other small part.
 */
#ifndef ED_SCENE_H
#define ED_SCENE_H

#include "render/backend.h"
#include "render/wmesh.h"

#define ED_LOD_MAX  2
#define ED_SCN_MAXB 26
#define ED_FIG_NV   46          /* the scale figure's corners */
#define ED_FIG_X    (-110.0)    /* ... and its foot, mm: left of the bed */
#define ED_FIG_Y    100.0

typedef struct {
    int axes;           /* View > Axes */
    int ground;         /* View > Sky and Ground */
    int mono;           /* 1-bit: axes told apart by dash pattern */
    int bed;            /* View > Printer Bed (ed_scn_set_bed) */
    int figure;         /* View > Banana for Scale */
} ed_style;

typedef struct {
    const ed_wmesh *mesh;

    /* LOD data, built once per mesh, when a frame first needs it: small
       parts' own edges (indices into mesh->v) and complex parts' boxes
       (own vertices) */
    int    lodok;
    int   *se[ED_LOD_MAX + 1];
    int    nse[ED_LOD_MAX + 1];
    ed_v3 *bv;
    int    nbv;
    int   *be[ED_LOD_MAX + 1];
    int    nbe[ED_LOD_MAX + 1];

    ed_v3  axv[7];      /* origin, +red, +green, +blue ends, then where
                           each meets the bed's box */
    ed_v3  axn[4];      /* origin, -red, -green, -blue ends */
    int    axe[6];      /* the negative halves: 0 - i + 1 */
    int    axpe[12];    /* the positive ones, cut at the bed's corner
                           (the same pixels as the bed's edge there) */
    int    naxp[3];

    /* the printer bed: its box's 12 edges (the 3 on the axes first),
       then the grid's lines; bedp: bedv for this frame, a little
       farther from the eye, so that faces hide what lies on them */
    ed_v3 *bedv;
    ed_v3 *bedp;
    int   *bede;
    int    nbedv, nbox, ngrid;

    /* the scale figure (UX_SPEC 4.4), turned to this frame's eye: its
       outline as lines, its parts as faces */
    ed_v3  figv[ED_FIG_NV];
    ed_pbatch fig;              /* np 0: not drawn */

    const int *ef;      /* set by the caller: the mesh edges' faces
                           (ed_lbatch.ef), or NULL */
    unsigned long mkey; /* set by the caller after ed_scn_set_mesh: the
                           mesh edges' ed_lbatch.key, or 0 */

    /* set by the caller: line batches drawn over the model (selected
       edges, hidden geometry), at every LOD */
    const ed_lbatch *xb[13];
    int    nxb;

    ed_lbatch b[ED_SCN_MAXB];
    int    nb;
    int    edges;       /* model edges in the batches */
} ed_scene;

void ed_scn_init(ed_scene *s);
void ed_scn_free(ed_scene *s);
/* also after m changed; m may be NULL */
void ed_scn_set_mesh(ed_scene *s, const ed_wmesh *m);
/* The printer bed (UX_SPEC 4.1): the build volume x by y by z mm from
   the origin, as a box, with a grid on its floor every 10 mm (100 mm on
   a bed over a meter).  0 sizes: no bed. */
void ed_scn_set_bed(ed_scene *s, double x, double y, double z);

/* Fill s->b[0..nb-1] (bed and axes first, model on top) and *bg. */
void ed_scn_build(ed_scene *s, const ed_camera *c, const ed_style *st,
                  int lod, ed_bg *bg);

/* The model's depth range also holds the scale figure: its faces know
   (before backend.part). */
void ed_scn_depth(const ed_scene *s, ed_pbatch *model);

/* A frame's faces, after ed_scn_build: the model's (whose depth range
   also holds the scale figure), then the figure's. */
void ed_scn_faces(ed_scene *s, ed_backend *be, ed_pbatch *model);

#endif
