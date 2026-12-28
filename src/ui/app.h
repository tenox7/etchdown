/*
 * app.h - the application object shared by the ui/ modules.
 */
#ifndef ED_APP_H
#define ED_APP_H

#include <X11/Intrinsic.h>
#include <Xm/Xm.h>
#include "ui/xmcompat.h"
#include "doc/model.h"
#include "geom/solid.h"
#include "io/pcheck.h"
#include "cmd/cmd.h"
#include "cmd/bind.h"
#include "infer/infer.h"
#include "tool/tool.h"
#include "ui/visual.h"

struct ed_viewport;

/* File words (files.c) */
enum { ED_FS_UNTITLED, ED_FS_TITLE, ED_FS_MODIFIED, ED_FS_ASK_SAVE,
       ED_FS_SAVE, ED_FS_DONT_SAVE, ED_FS_ASK_REPLACE, ED_FS_LONG_NAME,
       ED_FS_CANT_OPEN, ED_FS_CANT_SAVE, ED_FS_SKIPPED, ED_FS_NOTHING,
       ED_FS_SAVED, ED_FS_OPENED, ED_FS_EXPORTED, ED_FS_T_OPEN,
       ED_FS_T_SAVE, ED_FS_T_STL, ED_FS_T_OBJ, ED_FS_CLOSED, ED_FS_PC_ASK,
       ED_FS_RECOVER, ED_FS_RECOVER_YES, ED_FS_RECOVER_NO, ED_FS_RECOVERED,
       ED_FS_AS_FAIL, ED_FS_NOTHING_SEL, ED_FS_T_3MF, ED_FS_T_IMPORT,
       ED_FS_CANT_IMPORT, ED_FS_NO_TRIS, ED_FS_IMPORTED, ED_FS_PC_ANYWAY,
       ED_FS_PC_NOTHING, ED_FS_PC_SUM, ED_FS_T_IMPOBJ, ED_FS_T_IMP3MF,
       ED_FS_T_GLTF, ED_FS_ASK_MESH, ED_FS_MESH_YES, ED_FS_MESH_NO,
       ED_FS_IMPORTED_MESH,
       ED_FS_PC_KIND,                   /* one per ED_PC_*, with a %s */
       ED_FS_COUNT = ED_FS_PC_KIND + ED_PC_KINDS };

/* Solid Check words (inspect.c): first one per issue kind, by
   ED_SI_*, each with a %d */
enum { ED_SW_SOLID = ED_SI_KINDS, ED_SW_NOT, ED_SW_NOT1, ED_SW_EMPTY,
       ED_SW_FIXED, ED_SW_REFUSED, ED_SW_CANT_HOLE, ED_SW_CANT_SHARED,
       ED_SW_CANT_GROUP, ED_SW_CANT_TWIST, ED_SW_CANT_CROSS, ED_SW_NOFIX,
       ED_SW_UNTAGGED,
       ED_SW_COUNT };

/* the 3D mouse's notes on the status line, and Preferences' word for
   no device */
enum { ED_NH_ROT_OFF, ED_NH_ROT_ON, ED_NH_PAN_OFF, ED_NH_PAN_ON,
       ED_NH_DOM_ON, ED_NH_DOM_OFF, ED_NH_SPEED, ED_NH_NONE, ED_NH_FLY,
       ED_NH_MODEL, ED_NH_COUNT };

/* Application resources (app.c): user-visible strings and settings
   that an app-defaults file may change. */
typedef struct {
    String hint_zwin;
    String path_model, path_group, path_sep;    /* the breadcrumb */
    String w_orbit, w_pan, w_zoom, w_spin, w_view, w_frame, w_edges;
    String hints[ED_HINT_COUNT];        /* per tool state */
    String tips[ED_INF_COUNT];          /* inference tooltips */
    String stips[ED_ST_COUNT];          /* shape tooltips */
    String iw[ED_IW_COUNT];             /* Entity Info words */
    String ask[ED_ASK_COUNT];           /* yes/no questions */
    String vl[ED_VL_COUNT];             /* Measurements labels */
    String undo_fmt, redo_fmt;          /* "Undo %s" */
    String undo_none, redo_none;
    String tip_font;
    String units;                       /* mm cm m in ft */
    String face_style;                  /* wireframe hiddenLine shaded */
    int    prec;                        /* display decimals */
    String model_ok, model_bad;         /* Debug > Validate */
    String fs[ED_FS_COUNT];             /* files.c */
    String sw[ED_SW_COUNT];             /* inspect.c */
    String obj_units;                   /* OBJ export: mm cm m in ft */
    String obj_up;                      /* y or z */
    String stl_format;                  /* binary or ascii */
    String density, density_name;       /* g/cm3 for a solid's mass */
    String bed;                         /* the printer bed: "X x Y x Z" mm */
    String printers;                    /* "Name: X x Y x Z; ..." */
    String printer_item;                /* "%s  (%s x %s x %s)" */
    String about_text;                  /* Help > About (mainwin.c) */
    String info_font;                   /* Debug > Graphics Info's */
    String mat_lib;                     /* "Name RRGGBB, ..." (matwin.c) */
    int    show_bed;                    /* View > Printer Bed at start */
    int    show_figure;                 /* View > Banana for Scale */
    int    wire_moving;                 /* ... Wireframe While Moving */
    int    speed_test;                  /* time the 3D drivers once */
    int    big_panels;                  /* panels sized from the screen */
    int    slide_moving;                /* ... Slide Picture to Pan, Zoom */
    int    wire_editing;                /* ... Wireframe While Editing */
    String use_pex;                     /* PEX draws faces: auto, true,
                                           false */
    String use_ogl;                     /* ... OpenGL: the same */
    String use_phigs;                   /* ... PHIGS: the same */
    int    autosave_min;                /* minutes; 0: no autosave */
    /* the 3D mouse (m3d.c, prefs.c) */
    String ndof_device;                 /* auto off spacenavd magellan
                                           xinput evdev */
    String ndof_path;                   /* socket, device name or file */
    String ndof_mode;                   /* object (the model) or fly */
    String ndof_tsens, ndof_rsens;      /* speeds; Blender's 4.0 */
    String ndof_dead;                   /* deadzone, 0 to 0.5 */
    String ndof_zoom;                   /* forward or up */
    String ndof_inv_pan, ndof_inv_rot;  /* axes turned: "xz" */
    int    ndof_center;                 /* orbit about what is in view */
    String ndof_hint[ED_NH_COUNT];      /* ED_NH_* */
} ed_res;

/* the 3D mouse's settings (m3d.c), as Blender has them */
typedef struct {
    int    way;             /* ED_NDOF_* (ndof.h) */
    char   path[256];
    int    fly;             /* 0: the cap moves the model (Blender's
                               Object mode), 1: the camera (Fly) */
    double tsens, rsens;    /* pan and zoom, rotation */
    double dead;            /* the cap is at rest below this */
    int    zoom_up;         /* up and down zooms, not forward and back */
    int    inv;             /* bits 0-2 pan x y z, 3-5 rotation x y z */
    int    center;          /* orbit about the model or what is in the
                               middle of the view, not the target */
    int    lock_rot, lock_pan, dominant;    /* toggled by its buttons */
    int    shift, ctrl;     /* its Shift and Ctrl buttons held */
} ed_m3d;



/* When OpenGL (r_ogl.h), PHIGS (r_phigs.h) or PEX (r_pex.h) draws the
   faces; OpenGL first, then PHIGS.  Auto: OpenGL where it has
   hardware; PHIGS and PEX on boards with 12 bits or more, where they
   may have hardware behind them (on 8-bit boards HP's PEX draws on the
   server's CPU, no faster than r_soft.c, and in a 3-3-2 TrueColor
   visual). */
enum { ED_HW_OFF, ED_HW_AUTO, ED_HW_ON };
#define ED_PEX_AUTO_DEPTH 12

typedef struct ed_app {
    XtAppContext ctx;
    Display     *dpy;
    int          scr;
    ed_res       res;

    Widget       top;       /* application shell */
    Widget       mainw;     /* XmMainWindow */
    Widget       da;        /* XmDrawingArea that hosts the viewport */
    Widget       hint;      /* status bar: hint label */
    Widget       vcb;       /* status bar: Measurements box */
    Widget       vcb_label;
    int          vcb_user;  /* the box holds what the user typed */
    int          vcb_prog;  /* we are setting the box ourselves */

    ed_visinfo   vis;       /* viewport visual (may differ from default) */
    Colormap     cmap;      /* viewport colormap */
    struct ed_viewport *vp;

    ed_model     model;
    ed_model     clip;      /* the clipboard: Cut and Copy fill it */
    int          nclip;     /* entities in it */
    ed_model     place;     /* Components > Place: what Paste holds */
    int          placing;   /* the Paste tool holds place, not clip */
    const ed_tool *tool;
    int          show_hidden;   /* View > Hidden Geometry */
    int          no_sects;      /* View > Section Planes is off */
    int          no_cuts;       /* View > Section Cuts is off */
    int          face_style;    /* View > Face Style: ED_STYLE_* */
    int          xray, backedges;   /* ... X-ray, Back Edges */
    int          nav_wire;      /* ... Wireframe While Moving */
    int          nav_slide;     /* ... Slide Picture to Pan, Zoom */
    int          edit_wire;     /* ... Wireframe While Editing */
    ed_v3        bed;           /* the printer bed's size, mm; 0: none */
    ed_m3d       m3d;           /* the 3D mouse's settings */
    struct ed_ndof *ndof;       /* ... and the device, or NULL */
    ed_keymap    keys;          /* what keys and buttons do (keys.c) */

    /* command-line options */
    const char  *visual_req;
    const char  *prog;          /* argv[0], for the speed test */
    char       **argv0;         /* the command line as it came, for a
                                   start with a 3D library (speed.h) */
    int          argc0;
    const char  *dl;            /* -dl NAME: this is that start */
    int          early;         /* the driver whose library was loaded
                                   before the display opened; 0 none */
    int          speedtest;     /* -speedtest: test the drivers again */
    const char  *scene;     /* -scene name */
    int          spin;      /* -spin */
    double       fps_secs;  /* -fps N */
    int          mono;      /* -mono */
    int          big;       /* -bigpanels, or the bigPanels resource */
    int          pex;       /* -pex 2, -nopex 0, else -1; then
                               ED_HW_* from it and usePex */
    int          ogl;       /* -gl, -nogl: the same, and useOpenGL */
    int          phigs;     /* -phigs, -nophigs: and usePhigs */
    char         hw_vis[16];    /* the visual chosen for them */
    int          verbose;
    int          checks;    /* -validate: check the whole model each op */
    const char  *units;     /* -units */
    const char  *open;      /* a file named on the command line */
    char       **imports;   /* -import FILE (may be given again) */
    int          nimports;

    char         path[1024];    /* the model's file; "" untitled */
    long         saved;         /* ed_un_state when last saved */
    char         title[300];    /* what the title bar shows */

    int          quit;
} ed_app;

/* app.c */
int  ed_app_init(ed_app *a, int *argc, char **argv);
void ed_app_run(ed_app *a);
void ed_app_modal_event(ed_app *a, XEvent *ev, int ndof);
int  ed_app_panel_size(ed_app *a, Widget dlg, int wide);
void ed_app_close(ed_app *a);
void ed_app_hint(ed_app *a, const char *text);

/* m3d.c: the 3D mouse */
void ed_m3d_init(ed_app *a);            /* settings from resources */
void ed_m3d_open(ed_app *a);            /* (again) open the device */
void ed_m3d_close(ed_app *a);
int  ed_m3d_focused(ed_app *a);
void ed_m3d_fly(ed_app *a, int fly);    /* the camera, or the model */
/* its buttons' own actions: ED_M3_* */
enum { ED_M3_ROTATE, ED_M3_PANZOOM, ED_M3_DOMINANT, ED_M3_FASTER,
       ED_M3_SLOWER };
void ed_m3d_do(ed_app *a, int what);

/* keys.c: the key map at work (cmd/bind.h) */
void ed_keys_init(ed_app *a);           /* after the commands */
void ed_keys_install(ed_app *a);        /* on the main window */
void ed_keys_save(const ed_keymap *k, ed_sbuf *b);
void ed_keys_action_label(ed_app *a, int act, char *buf, size_t n);
int  ed_keys_mods(unsigned int state);
unsigned int ed_keys_alt(void);        /* the Alt keys' X modifier bits */
void ed_keys_of_event(XKeyEvent *ke, ed_combo *c);
int  ed_keys_find(ed_app *a, const ed_combo *c);
int  ed_keys_run(ed_app *a, int act);
int  ed_keys_ndof(ed_app *a, int nb);   /* 1: a binding took it */
int  ed_keys_button(ed_app *a, unsigned int button, unsigned int state);
const char *ed_keys_text(ed_app *a, const char *name, const char *def);
/* resource `name` ("key.undo") of class EtchDown.<cls>, or NULL */
const char *ed_keys_resource(ed_app *a, const char *name, const char *cls);
void ed_keys_capture(int on);           /* Capture waits for a 3D mouse */
int  ed_keys_captured(void);            /* ... button: it, or 0 */
int  ed_keys_capture_take(ed_app *a, int nb);   /* m3d.c: 1 if taken */

/* keyspage.c: Preferences > Keys and Buttons */
struct ed_pages;
void ed_kp_build(ed_app *a, struct ed_pages *pg, Widget page);
void ed_kp_fill(ed_app *a);             /* the map in use into the page */
void ed_kp_apply(ed_app *a);            /* the page's map into use */

/* prefs.c: Edit > Preferences, and the settings file it writes */
void ed_prefs_load(ed_app *a);          /* before the resources are read */
void ed_prefs_show(ed_app *a);
/* a label string; Latin-1 superscripts become digits when the font is
   not ISO 8859-1 (HP VUE's hp-roman8) */
XmString ed_ui_xmstr(Widget w, const char *s);
void ed_app_vcb(ed_app *a, int label, const char *text);  /* tool output */
void ed_app_quit(ed_app *a);        /* from anywhere, also timers */
void ed_app_quit_cb(Widget w, XtPointer client, XtPointer call);

/* mainwin.c */
void ed_mainwin_create(ed_app *a);
void ed_menus_refresh(ed_app *a);   /* checks, sensitivity, undo label */
void ed_menu_text(const ed_cmd *c, char *buf, size_t n);   /* tooltips */
/* "File > Save As"; 0 if c is in no menu */
int  ed_menu_path(const ed_cmd *c, char *buf, size_t n);
void ed_menus_keys(ed_app *a);      /* the shortcuts shown, from a->keys */
int  ed_menu_posted(void);          /* a menu is up */
char *ed_xs_text(XmString xs);      /* its text, to XtFree; or NULL */
void ed_about(ed_app *a);
void ed_gfx_info(ed_app *a);        /* gfxinfo.c: Debug > Graphics Info */
void ed_entity_info(ed_app *a);     /* Window > Entity Info: show/hide */
int  ed_info_shown(ed_app *a);
int  ed_app_ask(ed_app *a, int what);   /* a modal yes/no: 1 yes */

/* printer.c: View > Printer's items, made into menu; the model's
   printer (or the default, for a model without one) in use: after New
   and Open */
void ed_printer_menu(ed_app *a, Widget menu);
void ed_printer_model(ed_app *a);

/* matwin.c: Window > Materials: show/hide */
void ed_materials(ed_app *a);
int  ed_materials_shown(ed_app *a);

/* tags.c: Window > Tags: show/hide */
void ed_text3d(ed_app *a);              /* Tools > 3D Text (textdlg.c) */
void ed_tags(ed_app *a);
int  ed_tags_shown(ed_app *a);
/* outln.c: Window > Outliner: show/hide */
void ed_outliner(ed_app *a);
int  ed_outliner_shown(ed_app *a);
/* comps.c: Window > Components: show/hide */
void ed_components(ed_app *a);
int  ed_components_shown(ed_app *a);
/* inspect.c: Window > Solid Check: show/hide */
void ed_inspector(ed_app *a);
int  ed_inspector_shown(ed_app *a);

/* files.c: File > New, Open, Save, Save As, Export, Quit */
void ed_file_new(ed_app *a);
void ed_file_open(ed_app *a);
/* the autosave (files.c): start the timer; the file goes at a normal
   end; at the start, offer back what a crash left (1: recovered) */
void ed_autosave_start(ed_app *a);
void ed_autosave_end(ed_app *a);
int  ed_file_recover(ed_app *a);
int  ed_file_open_path(ed_app *a, const char *path);   /* 1: opened */
int  ed_file_save(ed_app *a);           /* 1: saved */
int  ed_file_save_as(ed_app *a);
void ed_file_export(ed_app *a, int fmt);    /* 0 STL, 1 OBJ, 2 3MF,
                                               3 glTF */
void ed_file_import(ed_app *a, int fmt);    /* 0 STL, 1 OBJ, 2 3MF */
int  ed_file_import_path(ed_app *a, const char *path); /* 1: in */
void ed_file_print_check(ed_app *a);        /* Tools > Print Check */
int  ed_file_keep(ed_app *a);           /* before the model goes: 1 go on
                                           (saved, or the user lets the
                                           changes go) */
void ed_file_untitled(ed_app *a);       /* a new model: no file */
int  ed_file_modified(ed_app *a);
void ed_file_title(ed_app *a);          /* the title bar, if it changed */

/* cmdtab.c: the command table and the menu layout */
void ed_cmds_init(ed_app *a);
extern const char *const ed_menu_layout[];
extern const char *const ed_ctx_layout[];

/* mainwin.c: the context menu at the pointer of a button press */
void ed_ctx_menu(ed_app *a, XEvent *ev);
/* a button event in the viewport; 1: the menu that is up took it */
int  ed_menu_took(XEvent *ev);

#endif
