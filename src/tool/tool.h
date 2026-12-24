/*
 * tool.h - the tool interface (ARCHITECTURE 8.2).  A tool gets abstract
 * mouse events (left button only: the middle button always navigates),
 * Measurements box values and lock keys, and answers with overlay
 * items, a status-bar hint and the Measurements text.  Tools change the
 * model only through doc/ operations, so undo works by itself.  No X.
 */
#ifndef ED_TOOL_H
#define ED_TOOL_H

#include "doc/model.h"
#include "view/camera.h"
#include "infer/infer.h"
#include "vcb/vcb.h"
#include "math/mat.h"

enum { ED_TE_PRESS, ED_TE_RELEASE, ED_TE_MOTION, ED_TE_LEAVE };

#define ED_TM_SHIFT 1
#define ED_TM_CTRL  2
#define ED_TM_ALT   4

typedef struct {
    int type;           /* ED_TE_* */
    int x, y;
    int mods;           /* ED_TM_* */
    int clicks;         /* presses: 1, 2 (double) or 3 (triple) */
} ed_tev;

enum { ED_TK_RIGHT, ED_TK_LEFT, ED_TK_UP, ED_TK_DOWN };

/* status-bar hints, one per tool state (UX_SPEC 8): strings in app.c */
enum {
    ED_HINT_SELECT, ED_HINT_LINE0, ED_HINT_LINE1, ED_HINT_ERASER,
    ED_HINT_ORBIT, ED_HINT_PAN, ED_HINT_ZOOM, ED_HINT_REFUSED,
    ED_HINT_BADVALUE, ED_HINT_RECT0, ED_HINT_RECT1, ED_HINT_CIRCLE0,
    ED_HINT_CIRCLE1, ED_HINT_POLY0, ED_HINT_POLY1, ED_HINT_ARC0,
    ED_HINT_ARC1, ED_HINT_ARC2, ED_HINT_PUSH0, ED_HINT_PUSH1,
    ED_HINT_MOVE0, ED_HINT_MOVE1, ED_HINT_ROT0, ED_HINT_ROT1, ED_HINT_ROT2,
    ED_HINT_TAPE0, ED_HINT_TAPE1, ED_HINT_SCALE0, ED_HINT_SCALE1,
    ED_HINT_PROT0, ED_HINT_PROT1, ED_HINT_PROT2, ED_HINT_OFFSET0,
    ED_HINT_OFFSET1, ED_HINT_PASTE, ED_HINT_PUSHLIM, ED_HINT_FOLLOW0,
    ED_HINT_FOLLOW1, ED_HINT_SOLID0, ED_HINT_SOLID1, ED_HINT_CUT0,
    ED_HINT_CUT1, ED_HINT_NOTSOLID, ED_HINT_SOLIDEMPTY, ED_HINT_SOLIDFAIL,
    ED_HINT_NOCUT, ED_HINT_PAINT, ED_HINT_DIM0, ED_HINT_DIM1,
    ED_HINT_DIM2, ED_HINT_SECT0, ED_HINT_SECT1, ED_HINT_ARCC0,
    ED_HINT_ARCC1, ED_HINT_ARCC2, ED_HINT_ARCT0, ED_HINT_ARCT1,
    ED_HINT_ARCT2, ED_HINT_DIM3, ED_HINT_COUNT
};

/* questions a tool asks (UX_SPEC 7.2): strings in app.c */
enum { ED_ASK_RESIZE, ED_ASK_COUNT };

/* Measurements box labels */
enum {
    ED_VL_NONE, ED_VL_LENGTH, ED_VL_DIMS, ED_VL_RADIUS, ED_VL_SIDES,
    ED_VL_BULGE, ED_VL_DIST, ED_VL_ANGLE, ED_VL_SCALE, ED_VL_COUNT
};

/* shape tooltips (UX_SPEC 6.3): strings in app.c */
enum { ED_ST_SQUARE, ED_ST_GOLDEN, ED_ST_HALF, ED_ST_TANGENT, ED_ST_COUNT };

/* navigation tools: left-drag does what the middle button does */
enum { ED_TN_NONE, ED_TN_ORBIT, ED_TN_PAN, ED_TN_ZOOM };

#define ED_TOOL_OV 200

typedef struct ed_tctx {
    ed_model           *m;
    const ed_camera    *cam;
    ed_icache          *ic;
    const char *const  *tips;       /* inference tooltips, ED_INF_* */
    const char *const  *stips;      /* shape tooltips, ED_ST_* */
    double              ap;         /* pick aperture, pixels */
    int                 hidden;     /* hidden geometry shown */
    int                 nocut;      /* View > Section Cuts is off */
    int                 nosect;     /* View > Section Planes is off */
    ed_gopt             gopt;       /* the eye: new faces face it */
    /* written by the tool */
    ed_oitem            ov[ED_TOOL_OV];
    int                 nov;
    int                 hint;       /* ED_HINT_* */
    int                 label;      /* ED_VL_* */
    char                vcb[64];    /* the Measurements text */
    int                 refused;    /* the last operation was refused */
    ed_h                hface;      /* a face to highlight, 0 none */
    /* a yes/no question (ED_ASK_*): 1 yes; NULL answers yes */
    int               (*ask)(struct ed_tctx *c, int what);
    void               *askctx;
    ed_model           *clip;       /* the clipboard (Paste), may be NULL */
    /* set by the tool: the caller switches to this tool after the call
       (Paste goes back to Select), then sets it to NULL */
    const struct ed_tool *next;
} ed_tctx;

typedef struct ed_tool {
    const char *name;
    int         nav;                            /* ED_TN_* */
    void (*activate)(ed_tctx *c);
    void (*event)(ed_tctx *c, const ed_tev *e);
    int  (*vcb)(ed_tctx *c, const ed_vcb *v);   /* 1: used */
    void (*key)(ed_tctx *c, int key);           /* ED_TK_* */
    void (*cancel)(ed_tctx *c);                 /* Esc, undo, new model */
    void (*refresh)(ed_tctx *c);                /* camera moved */
} ed_tool;

extern const ed_tool ed_tool_select, ed_tool_line, ed_tool_eraser;
extern const ed_tool ed_tool_bucket;

/* bucket.c: the current material (NULL: the default, *rgb its color),
   and a hook run when it changes (the Materials window's) */
void        ed_bucket_set(const char *name, unsigned long rgb);
const char *ed_bucket_get(unsigned long *rgb);
extern void (*ed_bucket_changed)(void);
extern const ed_tool ed_tool_orbit, ed_tool_pan, ed_tool_zoom;
extern const ed_tool ed_tool_rect, ed_tool_circle, ed_tool_polygon;
extern const ed_tool ed_tool_arc, ed_tool_pushpull;
extern const ed_tool ed_tool_move, ed_tool_rotate, ed_tool_tape;
extern const ed_tool ed_tool_scale, ed_tool_protractor, ed_tool_offset;
extern const ed_tool ed_tool_follow, ed_tool_dim, ed_tool_sect;
extern const ed_tool ed_tool_arcc, ed_tool_arc3;        /* arcs.c */
/* the Solid Tools (solidtl.c) */
extern const ed_tool ed_tool_union, ed_tool_intersect, ed_tool_subtract;
extern const ed_tool ed_tool_trim, ed_tool_split, ed_tool_shell;
extern const ed_tool ed_tool_paste;

/* Paste in Place (paste.c): the clipboard where it was copied, as one
   step; the pasted entities become the selection.  ED_G_OK, ED_G_SHORT
   (an empty clipboard) or ED_G_FAIL (the reason in c->m->err). */
int  ed_tl_paste_in_place(ed_tctx *c);

/* Drop to Bed (center 0) and Center on Bed (bed.c): move the selection,
   else all the open context's geometry and groups, so its lowest point
   is at z = 0, or its middle over (bx / 2, by / 2).  One step.  ED_G_OK,
   ED_G_SHORT (nothing to move, or there already) or ED_G_FAIL (the
   reason in c->m->err). */
int  ed_tl_bed(ed_tctx *c, int center, double bx, double by);

/* Before each call into a tool: update cam to w x h, point c->cam at it
   (or at lcam, the camera in the group being edited) and give the
   inference cache the model's sets.  m and ic must be set. */
void ed_tl_setup(ed_tctx *c, ed_camera *cam, ed_camera *lcam, int w, int h);

/* helpers for tools (tool.c) */
void ed_tl_clear(ed_tctx *c);                   /* no overlays, no text */
ed_oitem *ed_tl_item(ed_tctx *c, int kind);     /* NULL when full */
void ed_tl_line3(ed_tctx *c, ed_v3 a, ed_v3 b, int color, int width);
void ed_tl_length(ed_tctx *c, double mm);       /* into c->vcb */
void ed_tl_dims(ed_tctx *c, double a, double b);    /* "a, b" */
void ed_tl_glyph(ed_tctx *c, ed_v3 p, int shape, int color);
void ed_tl_text(ed_tctx *c, int x, int y, const char *text);
/* The plane to draw a shape in, through p: the face picked at (sx, sy)
   if p lies on it, else the axis plane facing the camera (the ground
   unless the view is nearly level).  axis >= 0 forces that normal. */
ed_plane ed_tl_plane(ed_tctx *c, double sx, double sy, ed_v3 p, int axis);
/* Entity Info (info.c): words (may be NULL, or hold NULLs) by ED_IW_*. */
enum {
    ED_IW_NONE, ED_IW_EDGE, ED_IW_FACE, ED_IW_LENGTH, ED_IW_AREA,
    ED_IW_SIZE, ED_IW_CIRCLE, ED_IW_ARC, ED_IW_POLYGON, ED_IW_RADIUS,
    ED_IW_SEGMENTS, ED_IW_SOFT, ED_IW_SMOOTH, ED_IW_HIDDEN, ED_IW_ENTITIES,
    ED_IW_EDGES, ED_IW_FACES, ED_IW_CENTER, ED_IW_GROUP, ED_IW_GROUPS,
    ED_IW_GUIDE, ED_IW_GPOINT, ED_IW_GUIDES, ED_IW_POS, ED_IW_SOLID,
    ED_IW_VOLUME, ED_IW_MASS, ED_IW_COMP, ED_IW_SOLIDC, ED_IW_DEF,
    ED_IW_INMODEL, ED_IW_TAG, ED_IW_MATERIAL, ED_IW_FRONT, ED_IW_BACK,
    ED_IW_DEFMAT, ED_IW_DIM, ED_IW_DIMS, ED_IW_SECT, ED_IW_SECTS,
    ED_IW_ACTIVE, ED_IW_DIAMETER, ED_IW_DRADIUS, ED_IW_COUNT
};
void ed_info_text(ed_model *m, const char *const *words, ed_sbuf *out);
/* a volume in the model's units: "8000.0 mm3" (with a superscript) */
void ed_info_volume(ed_model *m, double mm3, ed_sbuf *out);
/* The density for a solid's mass (g/cm3) and its material's name; until
   there are materials, one for all (default PLA, 1.24). */
void ed_info_density(double g_cm3, const char *name);

/* What Move, Rotate and Scale act on (xsel.c). */
typedef struct {
    ed_hvec v, e, f;            /* vertices; edges; faces */
    ed_hvec i;                  /* groups */
    ed_hvec g;                  /* guides */
    ed_hvec x;                  /* section planes */
} ed_tsel;

void ed_ts_free(ed_tsel *t);
/* The selection; else what lies under (x, y) at the first click: the
   vertex of an endpoint, an edge, a face, a group, a guide or a section
   plane.  Returns how many vertices, groups, guides and section planes
   it holds. */
int  ed_ts_pick(ed_tsel *t, ed_tctx *c, int x, int y, const ed_inf *at);
/* Undo the open preview, then in a new open step (name) transform t by
   M, or make n copies of it at M, M^2 ... M^n.  ED_G_FAIL: rolled back,
   the reason in c->m->err. */
int  ed_ts_apply(ed_tctx *c, const ed_tsel *t, const ed_m4 *M, int copy,
                 int n, const char *name);

/* Commit the open step; after copies, the copies become the selection
   (as SketchUp).  0: refused and rolled back. */
int  ed_ts_commit(ed_tctx *c, int copy);

/* The protractor (Rotate, Protractor): a blue circle about 40 pixels
   across, with ticks every 15 degrees, at at in the plane with normal n. */
void ed_tl_protractor(ed_tctx *c, ed_v3 at, ed_v3 n);

/* Two unit axes in a plane with normal n: world axes where they lie in
   it, else u level and v up the slope. */
void ed_tl_axes(ed_v3 n, ed_v3 *u, ed_v3 *v);

#endif
