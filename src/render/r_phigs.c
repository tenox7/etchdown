/*
 * r_phigs.c - the model layer drawn by HP-PHIGS (see r_phigs.h).
 *
 * A frame is one PHIGS structure, made again for each frame: the sky,
 * then the faces and lines, posted to a double-buffered workstation on
 * the viewport window, then drawn.  Two structures take turns, so that
 * the one posted always holds a whole frame, to draw again.  The view:
 * as r_pex.c's (PHIGS and PEX share it), the camera's view matrix and
 * a mapping matrix that makes camera.c's projection, into an NPC box
 * as wide as 1 and as high as h / w, with depth growing toward the
 * eye.  View 1 draws the model; view 2 is the box itself, for the
 * sky.  A face is drawn behind its place by what it slopes, and the
 * lines a little nearer to the eye, the edges most (glview.h), so that
 * a face's own edges show on it.  Faces are culled and colored here
 * (r_soft.c's colors); PHIGS transforms, clips, fills and tests depth.
 */
#include <string.h>
#include <math.h>
#include "port/ed_port.h"
#include "render/r_phigs.h"

#ifndef ED_HAVE_PHIGS

VisualID ed_ph_visual(Display *dpy, int scr, int mindepth)
{
    ED_UNUSED(dpy);
    ED_UNUSED(scr);
    ED_UNUSED(mindepth);
    return 0;
}

ed_phigs *ed_ph_open(Display *dpy, Window win, Visual *vis, char *why,
                     size_t n)
{
    ED_UNUSED(dpy);
    ED_UNUSED(win);
    ED_UNUSED(vis);
    ed_strlcpy(why, "built without PHIGS", n);
    return NULL;
}

int ed_ph_load(char *why, size_t n)
{
    ed_strlcpy(why, "built without PHIGS", n);
    return 0;
}

int ed_ph_there(void)
{
    return 0;
}

const char *ed_ph_name(const ed_phigs *p)
{
    ED_UNUSED(p);
    return "";
}

void ed_ph_info(ed_phigs *p, ed_sbuf *b)
{
    ED_UNUSED(p);
    ED_UNUSED(b);
}

void ed_ph_begin(ed_phigs *p, const ed_camera *c, int style)
{
    ED_UNUSED(p);
    ED_UNUSED(c);
    ED_UNUSED(style);
}

void ed_ph_band(ed_phigs *p, int y0, int y1, unsigned long rgb)
{
    ED_UNUSED(p);
    ED_UNUSED(y0);
    ED_UNUSED(y1);
    ED_UNUSED(rgb);
}

void ed_ph_faces(ed_phigs *p, const ed_pbatch *pb)
{
    ED_UNUSED(p);
    ED_UNUSED(pb);
}

void ed_ph_polys(ed_phigs *p, const ed_pbatch *pb)
{
    ED_UNUSED(p);
    ED_UNUSED(pb);
}

int ed_ph_lines(ed_phigs *p, const ed_lbatch *lb, int (*poll)(void *),
                void *arg)
{
    ED_UNUSED(p);
    ED_UNUSED(lb);
    ED_UNUSED(poll);
    ED_UNUSED(arg);
    return 1;
}

void ed_ph_end(ed_phigs *p)
{
    ED_UNUSED(p);
}

void ed_ph_redraw(ed_phigs *p)
{
    ED_UNUSED(p);
}

void ed_ph_close(ed_phigs *p)
{
    ED_UNUSED(p);
}

#else /* ED_HAVE_PHIGS */

#include <stdio.h>
#include <stdlib.h>
#include <X11/Xutil.h>
#include <phigs.h>
#include "render/r_soft.h"
#include "render/glview.h"

/* HP-PHIGS loaded at run time (dl_phigs.h): from here on each PHIGS
   name is a pointer, good once bound() said yes. */
#ifdef ED_DL
#include "render/dl_phigs.h"

static int  dl_state;           /* 1: loaded, -1: it can't be */
static char dl_err[200];

int ed_ph_load(char *why, size_t n)
{
    if (dl_state == 0)
        dl_state = ed_dl_bind(dl_ph_libs, dl_ph_names, dl_ph_offs, &dl_ph,
                              dl_err, sizeof dl_err) ? 1 : -1;
    if (dl_state < 0 && why != NULL)
        ed_strlcpy(why, dl_err, n);
    return dl_state > 0;
}

int ed_ph_there(void)
{
    return ed_dl_there(dl_ph_libs);
}

static int bound(char *why, size_t n)
{
#ifdef ED_DL_EARLY
    if (dl_state == 0) {        /* too late, with the display open */
        if (why != NULL)
            ed_strlcpy(why, "PHIGS was not loaded at the start", n);
        return 0;
    }
#endif
    return ed_ph_load(why, n);
}
#else

int ed_ph_load(char *why, size_t n)
{
    ED_UNUSED(why);
    ED_UNUSED(n);
    return 1;                   /* linked with it */
}

int ed_ph_there(void)
{
    return 1;
}
#endif

#define WS      1               /* the workstation */
#define S_A     1               /* the two frame structures */
#define S_B     2
#define V_FACES 1               /* views: the model */
#define V_SKY   2               /* ... the NPC box: the sky */
#define CHUNK   1024            /* edges per element (and poll) */
#define NO_Z    (-1)            /* HLHSR identifier: no depth test */

enum { IDLE, BEGUN, DRAWING };

struct ed_phigs {
    Display         *dpy;
    Window           win;
    int              w, h;      /* the workstation's window size */
    int              open;      /* the workstation is open */
    int              wstype;    /* PWODDX, or PWODSX: one buffer */
    int              shown;     /* the structure posted to it, or 0 */
    int              next;      /* ... and the one a frame goes into */
    int              hatch;     /* a hatch style; 0: none */
    int              looked;    /* look(): looked; 2: could not look */
    int              fixc, fixr; /* copy column 1, row 1 to 0 (edge()) */
    GC               gc;        /* ... with this */
    const ed_camera *cam;
    int              style;
    int              state;
    int              nfaces;    /* faces() calls this frame */
    int              among;     /* the eye is inside a solid: no culling */
    double           nz;        /* the near plane */
    ed_gvcut        *cut;
    ed_gvframe       fr;        /* depths, and what can't show */
    int              convex;    /* the convexity flag set: 1, 0, -1 none */
    int              smooth;    /* the shading method set: by corners */
    Ppoint3         *pt;        /* points of one polygon or edge chunk */
    int              cappt;
    Prgb            *rgb;       /* ... their colors (smooth faces) */
    int              caprgb;
    Pvertex3_list   *vl;        /* its loops or edges */
    int              capvl;
};

static ed_phigs *ph_cur;        /* PHIGS draws in one window */

/* the class and depth of visual id; 0: not on the display */
static int vis_class(Display *dpy, VisualID id, int *depth)
{
    XVisualInfo tmpl, *vi;
    int n = 0, cls;

    tmpl.visualid = id;
    vi = XGetVisualInfo(dpy, VisualIDMask, &tmpl, &n);
    if (vi == NULL || n < 1)
        return 0;
    cls = vi->class;
    *depth = vi->depth;
    XFree((char *)vi);
    return cls;
}

VisualID ed_ph_visual(Display *dpy, int scr, int mindepth)
{
    XVisualInfo tmpl, *vi;
    VisualID id = 0;
    int n = 0, i, cls, depth, best = mindepth - 1;

    cls = vis_class(dpy, XVisualIDFromVisual(DefaultVisual(dpy, scr)),
                    &depth);
    if (cls == TrueColor || cls == DirectColor)
        return 0;
#ifdef ED_DL
    if (!bound(NULL, 0))
        return 0;
#endif
    tmpl.screen = scr;
    tmpl.class = TrueColor;
    vi = XGetVisualInfo(dpy, VisualScreenMask | VisualClassMask, &tmpl,
                        &n);
    for (i = 0; i < n; i++)
        if (vi[i].depth > best) {
            best = vi[i].depth;
            id = vi[i].visualid;
        }
    if (vi != NULL)
        XFree((char *)vi);
    return id;
}

/* the first hatch style PHIGS has; 0: none */
static int find_hatch(void)
{
    Pint_facs f;
    Pint hl[4], err = 0, nh = 0;
    int i, have = 0;

    memset(&f, 0, sizeof f);
    f.hatch_styles.ints = hl;
    pinq_int_facs(PWODDX, 4, 0, &err, &f, &nh);
    if (err != 0)
        return 0;
    for (i = 0; i < f.num_int_styles && i < 5; i++)
        if (f.int_styles[i] == PSTYLE_HATCH)
            have = 1;
    return have && f.hatch_styles.num_ints > 0 ? (int)hl[0] : 0;
}

/* Open the workstation on the window, as big as w x h.  0: PHIGS
   could not. */
static int ws_open(ed_phigs *p, int w, int h)
{
    XWindowAttributes wa;
    Pview_rep3 vr;
    Plimit3 lim;
    Pws_st st;
    Pint conid = 0;
    Pfloat d;
    long mask;
    int i, j;

    if (!XGetWindowAttributes(p->dpy, p->win, &wa))
        return 0;
    mask = wa.your_event_mask;
    for (i = 0; i < 2; i++) {
        conid = 0;
        pescape_u5((const Pint *)(void *)p->dpy,
                   (const Pint *)(void *)(size_t)p->win, (void *)&conid);
        popen_ws(WS, (void *)(size_t)conid, p->wstype);
        pinq_ws_st(&st);
        if (st == PWS_ST_WSOP || p->wstype == PWODSX)
            break;
        p->wstype = PWODSX;     /* too few planes for two buffers */
    }
    if (st != PWS_ST_WSOP)
        return 0;
    /* the window's events stay ours */
    if (XGetWindowAttributes(p->dpy, p->win, &wa) &&
        wa.your_event_mask != mask)
        XSelectInput(p->dpy, p->win, mask);
    p->open = 1;
    p->shown = 0;
    p->w = w;
    p->h = h;
    /* nothing drawn but by predraw_all_structs() */
    pset_disp_upd_st(WS, PDEFER_WAIT, PMODE_NIVE);
    pset_hlhsr_mode(WS, -PHRZBF);
    lim.x_min = 0.0f;
    lim.x_max = 1.0f;
    lim.y_min = 0.0f;
    lim.y_max = (Pfloat)h / (Pfloat)w;
    lim.z_min = 0.0f;
    lim.z_max = 1.0f;
    memset(&vr, 0, sizeof vr);
    for (i = 0; i < 4; i++)
        for (j = 0; j < 4; j++)
            vr.ori_matrix[i][j] = vr.map_matrix[i][j] =
                (Pfloat)(i == j);
    vr.clip_limit = lim;
    vr.xy_clip = vr.back_clip = vr.front_clip = PIND_CLIP;
    pset_view_rep3(WS, V_SKY, &vr);
    /* The sides of the workstation window go to the CENTERS of the
       window's first and last pixels, so it is half a pixel smaller
       than the picture all around: a pixel of the camera is a pixel of
       the window then.  (With all of the picture in it the picture was
       w - 1 pixels wide; and fill areas, cut at the centers of the
       pixels at the sides, left the first and the last column and the
       top row black.) */
    d = 0.5f / (Pfloat)w;
    lim.x_min += d;
    lim.x_max -= d;
    lim.y_min += d;
    lim.y_max -= d;
    pset_ws_win3(WS, &lim);
    return 1;
}

static void ws_close(ed_phigs *p)
{
    if (p->open)
        pclose_ws(WS);
    p->open = 0;
}

static void free_ph(ed_phigs *p)
{
    if (p->gc != 0)
        XFreeGC(p->dpy, p->gc);
    ed_free(p->pt);
    ed_free(p->rgb);
    ed_free(p->vl);
    ed_gv_cut_free(p->cut);
    ed_gv_frame_free(&p->fr);
    ed_free(p);
}

ed_phigs *ed_ph_open(Display *dpy, Window win, Visual *vis, char *why,
                     size_t n)
{
    XWindowAttributes wa;
    Psys_st sys;
    int depth = 0;
    ed_phigs *p;

#ifdef ED_DL
    if (!bound(why, n))
        return NULL;
#endif
    if (ph_cur != NULL) {
        ed_strlcpy(why, "PHIGS draws in another view", n);
        return NULL;
    }
    if (vis_class(dpy, XVisualIDFromVisual(vis), &depth) != TrueColor) {
        ed_strlcpy(why, "the viewport is not TrueColor", n);
        return NULL;
    }
    if (!XGetWindowAttributes(dpy, win, &wa) || wa.width < 1 ||
        wa.height < 1) {
        ed_strlcpy(why, "no viewport window", n);
        return NULL;
    }
    pinq_sys_st(&sys);
    if (sys != PSYS_ST_PHOP)
        popen_phigs((const char *)stderr, 0);
    pinq_sys_st(&sys);
    if (sys != PSYS_ST_PHOP) {
        ed_strlcpy(why, "PHIGS did not start", n);
        return NULL;
    }
    p = (ed_phigs *)ed_calloc(1, sizeof *p);
    p->cut = ed_gv_cut_create();
    p->dpy = dpy;
    p->win = win;
    /* 8 planes make no two TrueColor buffers (HP-UX 9 Artist) */
    p->wstype = depth > 8 ? PWODDX : PWODSX;
    XSync(dpy, False);
    if (!ws_open(p, wa.width, wa.height)) {
        free_ph(p);
        pclose_phigs();
        ed_strlcpy(why, "PHIGS could not draw in the viewport", n);
        return NULL;
    }
    p->hatch = find_hatch();
    p->next = S_A;
    ph_cur = p;
    return p;
}

const char *ed_ph_name(const ed_phigs *p)
{
    ED_UNUSED(p);
    return "HP-PHIGS";
}

/* ---- Debug > Graphics Info ------------------------------------------ */

#define ROW "  %-24s "

/* a list of numbers: "0, 1" */
static void ints(ed_sbuf *b, const Pint *v, int n, int max)
{
    int i;

    for (i = 0; i < n && i < max; i++)
        ed_sb_printf(b, "%s%d", i > 0 ? ", " : "", (int)v[i]);
    if (n > max)
        ed_sb_add(b, ", ...");
    ed_sb_add(b, "\n");
}

void ed_ph_info(ed_phigs *p, ed_sbuf *b)
{
    static const char *const cats[] = {
        "output", "input", "output and input", "metafile output",
        "metafile input"
    };
    Pws_cat cat = PCAT_OUT;
    Pdisp_space_size3 sz;
    Pcolr_facs cf;
    Pint_facs f;
    Pint_list il;
    Pupd_st us = PUPD_NOT_PEND;
    Pint v[16], err = 0, n = 0, a = 0, c = 0, d = 0, x = 0, y = 0;
    int t = p->wstype;

    ed_sb_add(b, "PHIGS\n");
    ed_sb_printf(b, ROW "%s\n", "Library", "HP-PHIGS");
    ed_sb_printf(b, ROW "%d (%s)\n", "Workstation Type", t,
                 t == PWODDX ? "X window, two buffers"
                             : "X window, one buffer");
    ed_sb_printf(b, ROW "0x%lx, %d x %d\n", "Window",
                 (unsigned long)p->win, p->w, p->h);
    pinq_ws_cat(t, &err, &cat);
    if (err == 0 && (int)cat >= 0 && (int)cat < 5)
        ed_sb_printf(b, ROW "%s\n", "Category", cats[(int)cat]);
    memset(&sz, 0, sizeof sz);
    err = 0;
    pinq_disp_space_size3(t, &err, &sz);
    if (err == 0) {
        ed_sb_printf(b, ROW "%d x %d x %d\n", "Display Space, Raster",
                     (int)sz.size_raster.size_x, (int)sz.size_raster.size_y,
                     (int)sz.size_raster.size_z);
        ed_sb_printf(b, ROW "%g x %g x %g %s\n", "Display Space, DC",
                     (double)sz.size_dc.size_x, (double)sz.size_dc.size_y,
                     (double)sz.size_dc.size_z,
                     sz.dc_units == PDC_METRES ? "m" : "(other units)");
    }
    memset(&cf, 0, sizeof cf);
    err = 0;
    pinq_colr_facs(t, &err, &cf);
    if (err == 0) {
        ed_sb_printf(b, ROW "%d (%s)\n", "Colours", (int)cf.num_colrs,
                     cf.colr_avail == PAVAIL_COLR ? "colour"
                                                  : "monochrome");
        ed_sb_printf(b, ROW "%d\n", "Predefined Colours",
                     (int)cf.num_pred_inds);
    }
    il.num_ints = 0;
    il.ints = v;
    err = 0;
    n = 0;
    pinq_hlhsr_mode_facs(t, 16, 0, &err, &il, &n);
    if (err == 0) {
        ed_sb_printf(b, ROW, "HLHSR Modes");
        ints(b, v, (int)il.num_ints, 16);
    }
    err = 0;
    pinq_hlhsr_mode(WS, &err, &us, &a, &c);
    if (err == 0)
        ed_sb_printf(b, ROW "%d (asked for %d; 1 is the Z buffer)\n",
                     "HLHSR Mode Now", (int)a, (int)c);
    err = 0;
    pinq_view_facs(t, &err, &d);
    if (err == 0)
        ed_sb_printf(b, ROW "%d\n", "Predefined Views", (int)d);
    err = 0;
    pinq_num_disp_pris(t, &err, &d);
    if (err == 0)
        ed_sb_printf(b, ROW "%d\n", "Display Priorities", (int)d);
    il.num_ints = 0;
    il.ints = v;
    err = 0;
    n = 0;
    pinq_light_source_facs(t, 16, 0, &err, &il, &n, &x, &y);
    if (err == 0) {
        ed_sb_printf(b, ROW "%d\n", "Max Lights", (int)x);
        ed_sb_printf(b, ROW, "Light Types");
        ints(b, v, (int)il.num_ints, 16);
    }
    memset(&f, 0, sizeof f);
    f.hatch_styles.ints = v;
    err = 0;
    n = 0;
    pinq_int_facs(t, 16, 0, &err, &f, &n);
    if (err == 0) {
        ed_sb_printf(b, ROW "%d\n", "Interior Styles",
                     (int)f.num_int_styles);
        ed_sb_printf(b, ROW "%d\n", "Hatch Styles", (int)n);
    }
    il.num_ints = 0;
    il.ints = v;
    err = 0;
    pinq_phigs_facs(16, 0, &err, &a, &c, &d, &il, &n, &x, &y);
    if (err == 0) {
        ed_sb_printf(b, ROW "%d\n", "Max Open Workstations", (int)a);
        ed_sb_printf(b, ROW "%d\n", "Max Open Archives", (int)c);
        ed_sb_printf(b, ROW "%d\n", "Names for Name Sets", (int)d);
    }
    ed_sb_add(b, "  EtchDown's use of it\n");
    ed_sb_printf(b, ROW "%s\n", "Frames into",
                 t == PWODDX ? "the hidden buffer, then shown"
                             : "the window (one buffer)");
    ed_sb_printf(b, ROW "%d\n", "Hatch Style", p->hatch);
    ed_sb_printf(b, ROW "%s\n", "Column 0, Row 0",
                 p->fixc || p->fixr ? "the depth test skips them: copied"
                 : p->looked == 1 ? "drawn" : "not looked at");
}

void ed_ph_close(ed_phigs *p)
{
    if (p == NULL)
        return;
    if (p->state != IDLE)
        pclose_struct();
    ws_close(p);
    pdel_struct(S_A);
    pdel_struct(S_B);
    pclose_phigs();
    if (ph_cur == p)
        ph_cur = NULL;
    free_ph(p);
}

/* ---- the view ------------------------------------------------------ */

/* The workstation for a w x h window: opened again when the size
   changes.  0: it could not be. */
static int set_size(ed_phigs *p, int w, int h)
{
    if (p->open && w == p->w && h == p->h)
        return 1;
    ws_close(p);
    return ws_open(p, w, h);
}

/* view V_FACES, for depths nz .. fz (perspective: nz ..
   ed_gv_far()) */
static void set_view(ed_phigs *p, double nz, double fz)
{
    const ed_camera *c = p->cam;
    Pview_rep3 vr;
    double m[4][4];
    int i, j;

    memset(&vr, 0, sizeof vr);
    vr.clip_limit.x_max = 1.0f;
    vr.clip_limit.y_max = (Pfloat)c->h / (Pfloat)c->w;
    vr.clip_limit.z_max = 1.0f;
    vr.xy_clip = vr.back_clip = vr.front_clip = PIND_CLIP;
    ed_gv_npc(c, nz, fz, m);
    for (i = 0; i < 4; i++)
        for (j = 0; j < 4; j++) {
            vr.ori_matrix[i][j] = (Pfloat)c->view.m[i][j];
            vr.map_matrix[i][j] = (Pfloat)m[i][j];
        }
    pset_view_rep3(WS, V_FACES, &vr);
}

static void rgbf(unsigned long rgb, Prgb *out)
{
    out->red = (Pfloat)((rgb >> 16) & 0xFF) / 255.0f;
    out->green = (Pfloat)((rgb >> 8) & 0xFF) / 255.0f;
    out->blue = (Pfloat)(rgb & 0xFF) / 255.0f;
}

static void int_colr(unsigned long rgb)
{
    Pgcolr g;

    memset(&g, 0, sizeof g);
    g.colr_type = PMODEL_RGB;
    rgbf(rgb, &g.colr_value.colr_rep.rgb);
    pset_int_colr(&g);
}

static int ph_err;

static int trap(Display *dpy, XErrorEvent *ev)
{
    ED_UNUSED(dpy);
    ED_UNUSED(ev);
    ph_err = 1;
    return 0;
}

/* a pixel of the window; 0 with *ok cleared if it can't be had */
static unsigned long pixel(ed_phigs *p, int x, int y, int *ok)
{
    XImage *im;
    unsigned long v = 0;

    im = ph_err ? NULL : XGetImage(p->dpy, p->win, x, y, 1, 1, AllPlanes,
                                   ZPixmap);
    if (im == NULL || ph_err)
        *ok = 0;
    else
        v = XGetPixel(im, 0, 0);
    if (im != NULL)
        XDestroyImage(im);
    return v;
}

/* Does the depth test leave the window's first column or its top row
   out (fixc, fixr)?  HP's software z-buffer (HP-UX 9, the 712's 8-bit
   board) does, for faces, though the workstation window takes them in:
   the same face without the depth test is drawn there.  So fill all of
   it with the test, and look; where it is left out, edge() copies the
   next column or row into it after each frame.  Done at the first
   frame that has the window on the screen. */
static void look(ed_phigs *p)
{
    XWindowAttributes wa;
    XGCValues gv;
    Ppoint3 q[4];
    Ppoint_list3 pl;
    unsigned long mid, c0, c1, r0, r1;
    int (*old)(Display *, XErrorEvent *);
    int ok = 1, w = p->w, h = p->h;

    if (!XGetWindowAttributes(p->dpy, p->win, &wa) ||
        wa.map_state != IsViewable || w < 8 || h < 8)
        return;                 /* the next frame */
    p->looked = 2;
    popen_struct(p->next);
    pempty_struct(p->next);
    pset_view_ind(V_SKY);
    pset_hlhsr_id(0);
    pset_int_style(PSTYLE_SOLID);
    int_colr(0xFFFFFFUL);
    q[0].x = q[3].x = q[0].y = q[1].y = -0.25f;
    q[1].x = q[2].x = 1.25f;
    q[2].y = q[3].y = (Pfloat)h / (Pfloat)w + 0.25f;
    q[0].z = q[1].z = q[2].z = q[3].z = 0.5f;
    pl.num_points = 4;
    pl.points = q;
    pfill_area3(&pl);
    pclose_struct();
    if (p->shown != 0)
        punpost_struct(WS, p->shown);
    ppost_struct(WS, p->next, 1.0f);
    predraw_all_structs(WS, PFLAG_ALWAYS);
    XSync(p->dpy, False);
    ph_err = 0;
    old = XSetErrorHandler(trap);
    mid = pixel(p, w / 2, h / 2, &ok);
    c0 = pixel(p, 0, h / 2, &ok);
    c1 = pixel(p, 1, h / 2, &ok);
    r0 = pixel(p, w / 2, 0, &ok);
    r1 = pixel(p, w / 2, 1, &ok);
    XSetErrorHandler(old);
    punpost_struct(WS, p->next);
    if (p->shown != 0)
        ppost_struct(WS, p->shown, 1.0f);
    if (!ok || mid == 0UL)
        return;
    p->looked = 1;
    p->fixc = c1 == mid && c0 != mid;
    p->fixr = r1 == mid && r0 != mid;
    gv.graphics_exposures = False;
    if ((p->fixc || p->fixr) && p->gc == 0)
        p->gc = XCreateGC(p->dpy, p->win, GCGraphicsExposures, &gv);
}

/* after predraw_all_structs(): what look() found left out, from the
   next column and row */
static void edge(ed_phigs *p)
{
    if (p->gc == 0)
        return;
    if (p->fixc)
        XCopyArea(p->dpy, p->win, p->win, p->gc, 1, 0, 1, (unsigned)p->h,
                  0, 0);
    if (p->fixr)
        XCopyArea(p->dpy, p->win, p->win, p->gc, 0, 1, (unsigned)p->w, 1,
                  0, 0);
}

void ed_ph_begin(ed_phigs *p, const ed_camera *c, int style)
{
    if (p->state != IDLE)
        pclose_struct();        /* a frame that stopped early */
    p->state = IDLE;
    if (!set_size(p, c->w, c->h))
        return;                 /* nothing is drawn */
    if (!p->looked)
        look(p);
    p->cam = c;
    p->style = style;
    p->nfaces = 0;
    p->convex = -1;
    p->smooth = 0;
    popen_struct(p->next);
    pempty_struct(p->next);
    pset_view_ind(V_SKY);
    pset_hlhsr_id(NO_Z);
    pset_int_style(PSTYLE_SOLID);
    pset_int_shad_method(PINT_SHAD_METHOD_NONE);
    p->state = BEGUN;
}

void ed_ph_band(ed_phigs *p, int y0, int y1, unsigned long rgb)
{
    Ppoint3 q[4];
    Ppoint_list3 pl;
    Pfloat a, b;

    if (p->state != BEGUN || y1 <= y0)
        return;
    /* NPC y goes up from the window's bottom row */
    a = (Pfloat)(p->h - y1) / (Pfloat)p->w;
    b = (Pfloat)(p->h - y0) / (Pfloat)p->w;
    q[0].x = q[3].x = 0.0f;
    q[1].x = q[2].x = 1.0f;
    q[0].y = q[1].y = a;
    q[2].y = q[3].y = b;
    q[0].z = q[1].z = q[2].z = q[3].z = 0.0f;
    pl.num_points = 4;
    pl.points = q;
    int_colr(rgb);
    pfill_area3(&pl);
}

/* Start the 3D part, with a depth range that fits the first faces (pb,
   or NULL for none). */
static void start(ed_phigs *p, const ed_pbatch *pb)
{
    double nz, fz;

    p->among = ed_gv_frame(&p->fr, p->cam, pb, &nz, &fz);
    p->nz = nz;
    set_view(p, nz, fz);
    pset_view_ind(V_FACES);
    pset_hlhsr_id(0);
    p->state = DRAWING;
}

void ed_ph_end(ed_phigs *p)
{
    if (p->state == IDLE)
        return;
    pclose_struct();
    p->state = IDLE;
    if (p->shown != 0)
        punpost_struct(WS, p->shown);
    ppost_struct(WS, p->next, 1.0f);
    p->shown = p->next;
    p->next = p->next == S_A ? S_B : S_A;
    predraw_all_structs(WS, PFLAG_ALWAYS);
    edge(p);
}

void ed_ph_redraw(ed_phigs *p)
{
    if (p->open && p->shown != 0) {
        predraw_all_structs(WS, PFLAG_ALWAYS);
        edge(p);
    }
}

/* ---- faces --------------------------------------------------------- */

static void grow(ed_phigs *p, int npt, int nvl, int color)
{
    if (npt > p->cappt) {
        p->cappt = npt + npt / 2 + 64;
        ed_free(p->pt);
        p->pt = (Ppoint3 *)ed_malloc((size_t)p->cappt * sizeof *p->pt);
    }
    if (color && npt > p->caprgb) {
        p->caprgb = npt + npt / 2 + 64;
        ed_free(p->rgb);
        p->rgb = (Prgb *)ed_malloc((size_t)p->caprgb * sizeof *p->rgb);
    }
    if (nvl > p->capvl) {
        p->capvl = nvl + nvl / 2 + 16;
        ed_free(p->vl);
        p->vl = (Pvertex3_list *)ed_malloc((size_t)p->capvl *
                                           sizeof *p->vl);
    }
}

/* Send polygon p (loops from k0, indices from off0, planes wp and pl):
   with facet color fc, or (fc NULL) a color at each corner from the
   normals vn, or (both NULL) the current interior color.  hatch: it
   is hatching on a face. */
static void send_poly(ed_phigs *ph, const ed_pbatch *pb, int p, int k0,
                      int off0, const double *wp, const double *pl,
                      int hatch, const Prgb *fc, int smooth,
                      const unsigned long *mr, int back, int cls)
{
    Pfacet fd;
    Pcolrv fv;
    Pvertex3_set vs;
    const ed_pbatch *cut;
    double push;
    int nl = pb->nloop[p], l, i, cnt, at = 0, nidx = 0, cv;

    if (ed_gv_nearer(&ph->fr, pb->v, pb->idx + off0, pb->llen[k0])) {
        cut = ed_gv_cut(ph->cut, ph->cam, ph->nz, pb, p, k0, off0, smooth);
        if (cut == NULL)
            return;
        if (cut != pb) {
            pb = cut;
            k0 = off0 = 0;
            nl = pb->nloop[0];
        }
    }
    for (l = 0; l < nl; l++)
        nidx += pb->llen[k0 + l];
    grow(ph, nidx, nl, smooth);
    push = ed_gv_push(&ph->fr, pl, pb->v, pb->idx + off0, pb->llen[k0]);
    if (hatch)
        push = ed_gv_hatch(&ph->fr, push);
    for (l = 0; l < nl; l++) {
        cnt = pb->llen[k0 + l];
        memset(&ph->vl[l], 0, sizeof ph->vl[l]);
        ph->vl[l].num_vertices = cnt;
        ph->vl[l].vertex_points = ph->pt + at;
        if (smooth)
            ph->vl[l].vertex_colrvs.colr_reps.rgb = ph->rgb + at;
        ed_gv_pushn(&ph->fr, push, pb->v, pb->idx + off0 + at, cnt,
                    &ph->pt[at].x, sizeof ph->pt[0]);
        if (!smooth) {
            at += cnt;
            continue;
        }
        for (i = 0; i < cnt; i++, at++)
            rgbf(ed_gv_corner(ph->cam, pb->vn + 3 * (off0 + at), back,
                              cls, ph->style, mr), &ph->rgb[at]);
    }
    if (smooth != ph->smooth) {
        pset_int_shad_method(smooth ? PINT_SHAD_METHOD_COLR
                                    : PINT_SHAD_METHOD_NONE);
        ph->smooth = smooth;
    }
    cv = nl == 1 && ed_gv_shape(&ph->fr, pb, p, pb->idx + off0, nidx, wp);
    if (cv != ph->convex) {
        pgse_u4(cv ? PCNVX : PNCNVX);
        ph->convex = cv;
    }
    memset(&fd, 0, sizeof fd);
    if (fc != NULL) {
        memset(&fv, 0, sizeof fv);
        fv.colr_rep.rgb = *fc;
        fd.facet_colrv = &fv;
    }
    vs.num_lists = nl;
    vs.vertices = ph->vl;
    pfill_area_set3_data(PMODEL_RGB, &fd, NULL, &vs);
}

/* the scale figure (a later faces() of the frame): see-through, else
   hatched; each polygon in its own color, so the model shows through */
static void more_faces(ed_phigs *ph, const ed_pbatch *pb)
{
    Prgb fc;
    double wp[4], pl[4];
    int p, l, k = 0, off = 0, k0, off0;

    pgse_u6(0.5f);
    for (p = 0; p < pb->np; p++) {
        k0 = k;
        off0 = off;
        for (l = 0; l < pb->nloop[p]; l++, k++)
            off += pb->llen[k];
        if (!ed_gv_plane(ph->cam, pb, p, k0, off0, wp, pl))
            continue;
        rgbf(ph->style == ED_STYLE_HIDDEN || pb->rgb == NULL ? 0xFFFFFFUL
                                                             : pb->rgb[p],
             &fc);
        send_poly(ph, pb, p, k0, off0, wp, pl, 0, &fc, 0, NULL, 0, 0);
    }
    pgse_u6(0.0f);
}

void ed_ph_faces(ed_phigs *ph, const ed_pbatch *pb)
{
    const ed_camera *c;
    const unsigned long *mr;
    Prgb fc;
    double wp[4], pl[4];
    int p, l, k = 0, off = 0, k0, off0, back, cls, smooth;

    if (pb == NULL)
        return;
    if (ph->state == BEGUN)
        start(ph, pb);
    if (ph->state != DRAWING)
        return;
    if (ph->nfaces++ > 0) {
        more_faces(ph, pb);
        return;
    }
    c = ph->cam;
    for (p = 0; p < pb->np; p++) {
        k0 = k;
        off0 = off;
        for (l = 0; l < pb->nloop[p]; l++, k++)
            off += pb->llen[k];
        if (!ed_gv_plane(c, pb, p, k0, off0, wp, pl))
            continue;
        back = ed_gv_back(c, pl);
        cls = pb->cls != NULL ? pb->cls[p] : 0;
        if (ed_gv_culled(cls, back, ph->among)) {
            ed_gv_hide(&ph->fr, p);
            continue;       /* the far side of a solid */
        }
        if (ed_gv_outside(&ph->fr, pb->v, pb->idx + off0, pb->llen[k0]))
            continue;
        mr = pb->mrgb != NULL ? pb->mrgb + 2 * p : NULL;
        smooth = (cls & ED_FC_SMOOTH) && pb->vn != NULL &&
                 (ph->style == ED_STYLE_SHADED ||
                  ph->style == ED_STYLE_MONO);
        if (!smooth)
            rgbf(ed_sw_face_rgb(pl, back, cls, ph->style, mr), &fc);
        send_poly(ph, pb, p, k0, off0, wp, pl, 0, smooth ? NULL : &fc,
                  smooth, mr, back, cls);
    }
}

/* Selected faces: hatched in their color, on the faces. */
void ed_ph_polys(ed_phigs *ph, const ed_pbatch *pb)
{
    double wp[4], pl[4];
    int p, l, k = 0, off = 0, k0, off0;

    if (pb == NULL || pb->np <= 0 || ph->hatch == 0)
        return;
    if (ph->state == BEGUN)
        start(ph, NULL);
    if (ph->state != DRAWING)
        return;
    pset_int_style(PSTYLE_HATCH);
    pset_int_style_ind(ph->hatch);
    int_colr(ed_sw_rgb(pb->color));
    for (p = 0; p < pb->np; p++) {
        k0 = k;
        off0 = off;
        for (l = 0; l < pb->nloop[p]; l++, k++)
            off += pb->llen[k];
        if (ed_gv_plane(ph->cam, pb, p, k0, off0, wp, pl))
            send_poly(ph, pb, p, k0, off0, wp, pl, 1, NULL, 0, NULL, 0, 0);
    }
    pset_int_style(PSTYLE_SOLID);
}

/* ---- lines --------------------------------------------------------- */

int ed_ph_lines(ed_phigs *ph, const ed_lbatch *lb, int (*poll)(void *),
                void *arg)
{
    Pgcolr g;
    Pvertex3_set vs;
    int n, at, level = ed_gv_level(lb->color);

    if (lb->ne <= 0)
        return 1;
    if (ph->state == BEGUN)
        start(ph, NULL);
    if (ph->state != DRAWING)
        return 1;
    memset(&g, 0, sizeof g);
    g.colr_type = PMODEL_RGB;
    rgbf(ed_sw_rgb(lb->color), &g.colr_value.colr_rep.rgb);
    pset_line_colr(&g);
    pset_linetype(lb->dash == ED_DASH_DOT ? PLINE_DOT
                  : lb->dash == ED_DASH_SOLID ? PLINE_SOLID : PLINE_DASH);
    pset_linewidth(lb->width > 1 ? (Pfloat)lb->width : 1.0f);
    grow(ph, 2 * CHUNK, CHUNK, 0);
    for (at = 0; at < lb->ne; ) {
        /* the next CHUNK edges that can show */
        for (n = 0; n < CHUNK && at < lb->ne; at++) {
            if (!ed_gv_edge(&ph->fr, lb, at, level, &ph->pt[2 * n].x))
                continue;
            memset(&ph->vl[n], 0, sizeof ph->vl[n]);
            ph->vl[n].num_vertices = 2;
            ph->vl[n].vertex_points = ph->pt + 2 * n;
            n++;
        }
        if (n > 0) {
            vs.num_lists = n;
            vs.vertices = ph->vl;
            ppolyline_set3_colr(PMODEL_RGB, &vs);
        }
        if (poll != NULL && poll(arg))
            return 0;
    }
    return 1;
}

#endif /* ED_HAVE_PHIGS */
