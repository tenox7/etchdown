/*
 * viewport.h - the 3D view: its own X window (own visual and colormap)
 * inside the XmDrawingArea, the camera, navigation, the active tool and
 * redraw.
 */
#ifndef ED_VIEWPORT_H
#define ED_VIEWPORT_H

#include <stddef.h>
#include <X11/Xlib.h>
#include "view/camera.h"

/* declared here only if not yet defined: HP's ANSI C warns otherwise */
#ifndef ED_APP_H
struct ed_app;
#endif
#ifndef ED_TOOL_H
struct ed_tool;
#endif
typedef struct ed_viewport ed_viewport;

/* View and camera commands; arg as noted. */
enum {
    ED_VC_VIEW,         /* arg: ED_VIEW_* (view/nav.h) */
    ED_VC_PREVIOUS,
    ED_VC_EXTENTS,
    ED_VC_ZWINDOW,
    ED_VC_ZIN,
    ED_VC_ZOUT,
    ED_VC_ORTHO,        /* arg: 1 parallel, 0 perspective */
    ED_VC_AXES,         /* arg: on/off */
    ED_VC_GROUND,       /* arg: on/off */
    ED_VC_SCENE,        /* arg: index in ed_ts_names, -1 empty */
    ED_VC_SPIN,         /* arg: on/off */
    ED_VC_FPS,          /* arg: on/off, frame rate in the status bar */
    ED_VC_LOD,          /* arg: on/off, navigation LOD */
    ED_VC_HIDDEN,       /* arg: on/off, View > Hidden Geometry */
    ED_VC_STYLE,        /* arg: ED_STYLE_*, View > Face Style */
    ED_VC_BED,          /* arg: on/off, View > Printer Bed */
    ED_VC_FIGURE,       /* arg: on/off, View > Banana for Scale */
    ED_VC_XRAY,         /* arg: on/off, View > Face Style > X-ray */
    ED_VC_BACKEDGES,    /* arg: on/off, ... > Back Edges */
    ED_VC_NAVWIRE,      /* arg: on/off, ... > Wireframe While Moving */
    ED_VC_EDITWIRE,     /* arg: on/off, ... > Wireframe While Editing */
    ED_VC_NAVSLIDE,     /* arg: on/off, ... > Slide Picture to Pan, Zoom */
    ED_VC_SECTS,        /* arg: on/off, View > Section Planes */
    ED_VC_CUTS,         /* arg: on/off, View > Section Cuts */
    ED_VC_RESET         /* Camera > Reset View */
};

/* ed_vp_state: what a menu check mark shows */
enum { ED_VS_ORTHO, ED_VS_AXES, ED_VS_GROUND, ED_VS_SPIN, ED_VS_FPS,
       ED_VS_LOD, ED_VS_BED, ED_VS_FIGURE };

ed_viewport *ed_vp_create(struct ed_app *a);    /* after XtRealizeWidget */
void ed_vp_destroy(ed_viewport *vp);
int  ed_vp_owns(ed_viewport *vp, Window w);
Window ed_vp_window(ed_viewport *vp);   /* its X window */
void ed_vp_event(ed_viewport *vp, XEvent *ev);
void ed_vp_resize(ed_viewport *vp);             /* drawing area resized */
void ed_vp_command(ed_viewport *vp, int cmd, int arg);
int  ed_vp_state(ed_viewport *vp, int what);
void ed_vp_cancel(ed_viewport *vp);     /* stop the tool (before a command) */
void ed_vp_escape(ed_viewport *vp);     /* Esc: also closes the group (in
                                           Select) and gives up Paste */
/* Edit > Paste (here 0: the Paste tool) or Paste in Place (1) */
void ed_vp_paste(ed_viewport *vp, int here);
/* Components > Place: an instance of set k on the cursor (the Paste
   tool, from its own clipboard) */
void ed_vp_place(ed_viewport *vp, int k);
/* Tools > 3D Text: the text as solids (doc/model.h, ed_md_text3d) hangs
   on the pointer, to place as a paste.  ED_G_OK, or why not. */
int  ed_vp_place_text(ed_viewport *vp, const char *text, double size,
                      double depth);
/* Tools > Drop to Bed (0) or Center on Bed (1) */
void ed_vp_bed(ed_viewport *vp, int center);

void ed_vp_tool(ed_viewport *vp, const struct ed_tool *t);
int  ed_vp_vcb(ed_viewport *vp, const char *text);  /* 1: the tool used it */
void ed_vp_key(ed_viewport *vp, int key);           /* ED_TK_* */
void ed_vp_undo(ed_viewport *vp, int redo);
void ed_vp_new(ed_viewport *vp);                    /* empty model */
/* File > Open: ed_vp_stop before the model is replaced (the tool lets
   go), ed_vp_opened after: cam is the saved view, or NULL to see it
   all.  ed_vp_camera: the view, for File > Save. */
void ed_vp_stop(ed_viewport *vp);
void ed_vp_opened(ed_viewport *vp, const ed_camera *cam);
void ed_vp_bedsize(ed_viewport *vp);  /* the app's bed size changed */
const ed_camera *ed_vp_camera(ed_viewport *vp);
void ed_vp_changed(ed_viewport *vp);   /* a command changed the model */
/* zoom to show these world points (the Solid Check's Zoom) */
void ed_vp_zoom_to(ed_viewport *vp, const ed_v3 *p, int n);

/* Spin for secs seconds, print the frame rate on stdout, quit. */
void ed_vp_fps_test(ed_viewport *vp, double secs);
/* The viewport and how it is drawn, in lines, for Debug > Graphics
   Info (gfxinfo.c). */
void ed_vp_gfx_info(ed_viewport *vp, ed_sbuf *sb);

/* The 3D mouse's state (ndof.h: Blender's axes, 1.0 a full push): the
   view moves by it until it is back at rest. */
void ed_vp_ndof(ed_viewport *vp, const double t[3], const double r[3]);

#endif
