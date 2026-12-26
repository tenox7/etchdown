/*
 * export.h - the model as a mesh for other programs (ARCHITECTURE 9.2):
 * STL and 3MF for 3D printing, OBJ and glTF for Blender and game
 * engines.
 *
 * ed_xm_build flattens the groups (each placed copy is its own object,
 * in world coordinates) and cuts every face into triangles with the
 * face's own vertices, so a closed solid gives a closed mesh.  Hidden
 * groups are left out; loose edges and guides too.  A mirrored group
 * turns its triangles over, so they still face out.
 */
#ifndef ED_EXPORT_H
#define ED_EXPORT_H

#include "doc/model.h"

typedef struct {
    double *p;              /* points: 3 each, mm, world */
    int     np, capp;
    int    *t;              /* triangles: 3 point indices each */
    int     nt, capt;       /* triangles; ints allocated */
    int    *pv;             /* polygons: their point indices in order */
    int     npv, cappv;
    int    *pn;             /* points of each polygon */
    int     npn, cappn;
    int    *op, *opol, *oid; /* object k: first point, first polygon,
                               0 the model or n the n-th group copy */
    int    *ot;             /* object k's first triangle */
    int     nob, capob;
    int    *tc;             /* triangle k's material: an index in mc, or
                               -1 the default (white) */
    int    *tf;             /* triangle k's face: an index in fn; the
                               triangles of a face come one after another */
    double *fn;             /* the faces' normals: 3 each, world */
    int     nf, capf;
    char  (*on)[ED_DEF_NAME];   /* object k's name: its component's, or
                                   "" */
    unsigned long *mc;      /* the materials used: 0xRRGGBB, */
    char  (*mn)[ED_DEF_NAME];   /* ... and their names */
    int     nmc, capmc;
} ed_xmesh;

void ed_xm_build(ed_xmesh *x, ed_model *m);
/* The same for the selection only: its faces and groups, in the open
   context, in world coordinates (edges alone print nothing). */
void ed_xm_build_sel(ed_xmesh *x, ed_model *m);
void ed_xm_free(ed_xmesh *x);

/* Edges of the mesh not used exactly once each way: 0 for closed solids
   (what a slicer wants).  Open shells, loose faces and faces that meet
   three at an edge count. */
int  ed_xm_open_edges(const ed_xmesh *x);

/* STL in mm: binary (ascii 0) or ASCII */
void ed_xm_stl(const ed_xmesh *x, int ascii, ed_sbuf *b);

/* OBJ: one object a group copy; faces with holes as triangles, the rest
   as polygons.  mm: mm in a file unit (1000: meters; a division, so
   0.06 m prints as 0.06).  yup: Y up, as Blender's importer and most
   game engines expect (x, z, -y).  unit names it in the comment. */
void ed_xm_obj(const ed_xmesh *x, double mm, int yup, const char *unit,
               ed_sbuf *b);

/* 3MF (3MF Core 1.3): a ZIP package with one model part in mm, one
   mesh object a group copy (and one for the loose geometry), each a
   build item where it is.  Painted faces' triangles get their front's
   material (or their group's) as a base material: its name and color
   go to the slicer. */
void ed_xm_3mf(const ed_xmesh *x, ed_sbuf *b);

/* glTF 2.0 for Blender and game engines: meters, Y up.  One node and
   mesh an object (a group copy), named after its component; one
   primitive a material, with the faces' own normals (flat).  Materials
   are matte colors; an object that is not closed gets double-sided
   ones.  glb: the binary .glb; else .gltf text with the data inside it
   (base64). */
void ed_xm_gltf(const ed_xmesh *x, int glb, ed_sbuf *b);

#endif
