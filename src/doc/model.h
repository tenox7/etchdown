/*
 * model.h - the document (ARCHITECTURE 5): the entity sets (the root and
 * one per group), the editing context, the undo stack, the selection,
 * units and observers.  Tools change geometry only through an operation
 * bracket (ed_md_begin ... ed_md_commit), so every change is one undo
 * step and is checked against the invariants.
 *
 * The editing context (ARCHITECTURE 4.5): a path of instances entered
 * from the root.  The active set is the innermost one; tools draw and
 * select there, in its own coordinates (axf maps them to the world).
 */
#ifndef ED_MODEL_H
#define ED_MODEL_H

#include "geom/gops.h"
#include "doc/undo.h"

enum { ED_UNIT_MM, ED_UNIT_CM, ED_UNIT_M, ED_UNIT_IN, ED_UNIT_FT };

enum { ED_SEL_SET, ED_SEL_ADD, ED_SEL_TOGGLE, ED_SEL_DEL };

/* selection kinds */
enum { ED_SK_EDGE, ED_SK_FACE, ED_SK_INST, ED_SK_GUIDE, ED_SK_DIM,
       ED_SK_SECT, ED_SK_COUNT };

/* what changed, for observers */
#define ED_MD_GEOM 0x1
#define ED_MD_SEL  0x2
#define ED_MD_UNDO 0x4          /* the undo stack (menu labels) */
#define ED_MD_CTX  0x8          /* the editing context */
#define ED_MD_MOVE 0x10         /* only where some vertices are, with
                                   every face still turned the same way
                                   (ed_md_moved); GEOM comes too when
                                   more changed */

#define ED_MD_WATCHERS 8
#define ED_MD_DEPTH    16       /* groups inside groups */

typedef void (*ed_md_cb)(void *ctx, int what);

typedef struct ed_model {
    ed_eset  s;                 /* the root entity set: sets[0] */
    ed_eset **sets;             /* every set; sets[k > 0]: a group's */
    int      nsets, capsets;
    int      nsets0;            /* sets when the open operation began */
    ed_h     path[ED_MD_DEPTH]; /* the instances entered, outermost first */
    int      npath;
    ed_eset *as;                /* the active set: sets[asid] */
    int      asid;
    ed_m4    axf, iaxf;         /* active set -> world, and back */
    ed_undo  un;
    int      units;             /* display units, ED_UNIT_* */
    int      prec;              /* display decimals */
    int      checks;            /* 0 none, 1 the touched entities, 2 all */
    ed_u8   *sel[ED_SK_COUNT];  /* per handle in the active set */
    int      selcap[ED_SK_COUNT];
    int      nsel;
    ed_md_cb cb[ED_MD_WATCHERS];
    void    *cbctx[ED_MD_WATCHERS];
    int      ncb;
    int      pending;
    ed_hvec  mv;            /* ED_MD_MOVE: the vertices */
    char     err[128];          /* why the last operation was refused */
    ed_v3    bed;               /* the printer's bed, mm; 0: not set */
    char     bedname[48];       /* ... and its name (printer.h) */
    long     gen;               /* this model's own number (new, open) */
    long     srcgen;            /* a clipboard: the model it came from */
    int     *orig;              /* ... and per set, the set it copies */
} ed_model;

void ed_md_init(ed_model *m);
void ed_md_free(ed_model *m);
void ed_md_new(ed_model *m);            /* empty model, empty undo */
int  ed_md_newset(ed_model *m);         /* a new empty set: its index */

/* operation bracket */
void ed_md_begin(ed_model *m, const char *name);
int  ed_md_commit(ed_model *m);         /* 0: refused and rolled back */
void ed_md_abort(ed_model *m);
int  ed_md_undo(ed_model *m);
int  ed_md_redo(ed_model *m);
/* Undo the tool's own last step to redo it with a typed value (UX_SPEC
   7.1): the selection stays, less what no longer exists. */
int  ed_md_reenter(ed_model *m);

/* one-step operations in the active set: each is a whole undoable
   operation */
int  ed_md_line(ed_model *m, ed_v3 a, ed_v3 b, const ed_gopt *o,
                ed_gres *r);            /* ED_G_* */
/* a polyline as one operation (Rectangle, Circle, Polygon, Arc) */
int  ed_md_poly(ed_model *m, const char *name, const ed_v3 *pts, int n,
                int closed, const ed_gcurve *cu, const ed_gopt *o);
int  ed_md_pushpull(ed_model *m, ed_h f, double dist, int newface,
                    const ed_gopt *o, ed_h *top);
/* Move, Rotate, Scale: vertices by M; copies of edges and faces */
int  ed_md_xform(ed_model *m, const char *name, const ed_h *verts, int nv,
                 const ed_m4 *M);
int  ed_md_copy(ed_model *m, const char *name, const ed_h *edges, int ne,
                const ed_h *faces, int nf, const ed_m4 *M, const ed_gopt *o);
int  ed_md_erase(ed_model *m, const ed_h *edges, int n);
int  ed_md_erase_sel(ed_model *m);     /* selected edges, faces, groups,
                                          guides, dimensions */
/* the selected faces turn over (front and back swap), and the
   selected section planes: each then cuts its other side away */
int  ed_md_reverse_sel(ed_model *m);
/* guides (construction lines and points) in the active set */
int  ed_md_guide(ed_model *m, ed_v3 p, ed_v3 d, int point);
int  ed_md_del_guides(ed_model *m);    /* all of them */
/* A dimension in the active set (UX_SPEC 8): between a and b, each on
   the vertex va, vb if that is not 0; its line lies off from them.
   ED_G_SHORT: a and b are one point. */
int  ed_md_dimension(ed_model *m, ed_v3 a, ed_h va, ed_v3 b, ed_h vb,
                     ed_v3 off);
/* The radius (dia 1: the diameter) of curve cu of the active set, an
   arc or a circle, as a dimension drawn toward dir.  It follows the
   curve and goes with it.  ED_G_SHORT: dir is no direction in the
   curve's plane. */
int  ed_md_dim_radial(ed_model *m, ed_h cu, ed_v3 dir, int dia);
/* Section planes (UX_SPEC 8).  They are the model's own: in the root
   set, in world coordinates, whatever context is open; they can be
   selected only there.  The active one cuts the picture: what lies on
   its normal's side is not drawn.
   ed_md_sect_make: a new, active one through p with the normal n,
   inside the caller's open operation (a tool shows it live); returns 0
   if n is no direction.  ed_md_section: the same as one operation.
   ed_md_sect_active: x active (the only one) or not.
   ed_md_sect_plane: 1 and the active one's plane (world), else 0. */
ed_h ed_md_sect_make(ed_model *m, ed_v3 p, ed_v3 n);
int  ed_md_section(ed_model *m, ed_v3 p, ed_v3 n);
int  ed_md_sect_active(ed_model *m, ed_h x, int on);
int  ed_md_sect_plane(const ed_model *m, ed_plane *pl);
/* set and clear edge flags (ED_E_*): hide, soften, unsoften */
int  ed_md_eflags(ed_model *m, const char *name, const ed_h *edges, int n,
                  ed_u32 set, ed_u32 clr);

/* groups (UX_SPEC 9.2) */
int  ed_md_group(ed_model *m);          /* the selection -> one group */
int  ed_md_explode(ed_model *m, ed_h inst, const ed_gopt *o);
/* inside an open operation: move instance i by M (M * its transform);
   or a copy of it (a new set) placed at M * its transform */
int  ed_md_inst_xform(ed_model *m, ed_h i, const ed_m4 *M);
int  ed_md_inst_copy(ed_model *m, ed_h i, const ed_m4 *M);

/* Components (UX_SPEC 9.2): a set with a name that its copies share, so
   an edit inside one changes all.  A group's copy is a set of its own
   (and so are the groups inside it; components inside stay shared). */
int  ed_md_is_comp(const ed_model *m, int k);
const char *ed_md_def_name(const ed_model *m, int k);   /* "" if none */
/* Make Component: the selection -> one component, named name (NULL:
   "Component#N", the first free N) */
int  ed_md_component(ed_model *m, const char *name);
/* Make Unique: the selected component instances get a copy of their
   definition ("Name#N"), one for those that shared one */
int  ed_md_unique(ed_model *m);
/* set k's name (a component's definition), as the step "Rename" */
int  ed_md_rename(ed_model *m, int k, const char *name);
/* instances of set k in the sets the model uses */
int  ed_md_uses(const ed_model *m, int k);
/* File > Import (STL): nt triangles (9 numbers each, mm, in the model's
   axes) as a new group in the open context, selected; with merge, the
   faces of one plane that meet become one.  With mesh, the group is a
   mesh (ed_eset.mesh): the triangles as they are, not merged, their
   shape not checked (Import as Mesh).  Returns ED_G_OK, ED_G_SHORT (no
   triangle could be used) or ED_G_FAIL; *nfaces gets the faces. */
int  ed_md_import_tris(ed_model *m, const double *tri, long nt, int merge,
                       int mesh, int *nfaces);
/* Follow Me (UX_SPEC 9.5): face f swept along the path edges (one line
   of edges, open or closed; it starts at the end nearest the face).
   Returns ED_G_OK, ED_G_SHORT (nothing to do) or ED_G_FAIL (m->err). */
int  ed_md_follow(ed_model *m, ed_h f, const ed_h *edges, int ne);
/* Tags (UX_SPEC 9.6), on instances only: the model's list, in its root
   set.  New (name NULL: "Tag1", "Tag2" ...; a name taken: 0 and m->err),
   Rename, Show/Hide, Delete (its instances become untagged), Assign (to
   the selected instances; 0: untagged).  Each one undo step; SHORT when
   nothing changes. */
ed_h ed_md_tag_new(ed_model *m, const char *name);
int  ed_md_tag_rename(ed_model *m, ed_u32 t, const char *name);
int  ed_md_tag_show(ed_model *m, ed_u32 t, int on);
int  ed_md_tag_delete(ed_model *m, ed_u32 t);
int  ed_md_tag_assign(ed_model *m, ed_u32 t);
ed_h ed_md_tag_find(const ed_model *m, const char *name);
const char *ed_md_tag_name(const ed_model *m, ed_u32 t);
int  ed_md_tag_hidden(const ed_model *m, ed_u32 t);
int  ed_md_tag_uses(const ed_model *m, ed_u32 t);
/* Edit > Hide (the selected groups) and Unhide All (in the open
   context) */
int  ed_md_hide(ed_model *m, int hide);
/* For Components > Place: t (empty) holds one instance of set k at the
   origin, as a clipboard that pastes back into m as k itself. */
void ed_md_clip_def(ed_model *m, int k, ed_model *t);

/* 3D Text (UX_SPEC 8): t becomes a model that holds one group, the
   text as solids on the plane z = 0 from the origin along x (capital
   letters size mm high, depth mm thick; depth 0: flat faces).  It is
   placed as a clipboard is pasted.  ED_G_OK, ED_G_SHORT (nothing to
   draw) or ED_G_FAIL; t is empty then. */
int  ed_md_text3d(ed_model *t, const char *text, double size, double depth);

/* The clipboard (UX_SPEC 9.4): a model of its own.  ed_md_clip copies
   m's selection into t (an empty model) in world coordinates, with
   copies of the groups' sets; it returns how many entities.
   ed_md_paste, inside an open operation, puts all of src's top level
   into m's active set, placed by M (world -> the active set's
   coordinates and where it goes): loose geometry merges with what is
   there, groups come as new copies. */
int  ed_md_clip(ed_model *m, ed_model *t);
/* the selection erased as the step "Cut" (after ed_md_clip) */
int  ed_md_cut(ed_model *m);
int  ed_md_paste(ed_model *m, ed_model *src, const ed_m4 *M,
                 const ed_gopt *o);

/* The Solid Check (UX_SPEC 11): fix issue i of ed_sd_check(set k)
   (geom/solid.h), or with i < 0 every one that can be fixed, as the step
   "Fix Solid".  Stray edges are erased; inner faces and flaps too, and
   the faces they split join again; a flat hole gets a face; reversed
   faces turn.
   Returns how many issues it fixed: 0 if none could be. */
int  ed_md_fix(ed_model *m, int k, int i);

/* the editing context */
int  ed_md_enter(ed_model *m, ed_h inst);   /* an instance in the active set */
int  ed_md_leave(ed_model *m);              /* one level out */
void ed_md_ctx_root(ed_model *m);
/* The editing context as a breadcrumb (UX_SPEC 9.2): "Model > Group >
   Group" in the caller's words, into buf (n bytes); "" at the top. */
void ed_md_path_text(const ed_model *m, const char *model,
                     const char *group, const char *sep, char *buf,
                     size_t n);

/* selection in the active set, by kind ED_SK_* */
int  ed_md_sel(const ed_model *m, int kind, ed_h h);
void ed_md_sel_set(ed_model *m, int kind, ed_h h, int mode);
void ed_md_sel_clear(ed_model *m);
void ed_md_sel_all(ed_model *m);
void ed_md_sel_prune(ed_model *m);     /* drop what no longer exists */

/* the canonical dump of every set (tests, debugging) */
void ed_md_dump(ed_model *m, ed_sbuf *b);

/* observers: called from ed_md_notify with what changed since */
void ed_md_watch(ed_model *m, ed_md_cb cb, void *ctx);
void ed_md_changed(ed_model *m, int what);
/* n vertices of the active set were moved so that every face keeps its
   direction (ed_g_slide): ED_MD_MOVE, and m->mv lists them */
void ed_md_moved(ed_model *m, const ed_h *v, int n);
void ed_md_notify(ed_model *m);

#endif
