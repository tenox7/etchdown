/*
 * r_xgl.c - the model layer drawn by Sun's XGL (see r_ogl.h): the same
 * calls as r_ogl.c, for Solaris 2 and 7 on SPARC, where XGL drives the
 * boards Sun's OpenGL only draws on with the CPU: the GX family
 * (cgsix: GX, GXplus, TurboGX, TurboGXplus) and the SX (cgfourteen).
 * Built with ED_HAVE_XGL; with ED_HAVE_OGL too, r_gl2.c has both.
 *
 * XGL draws straight on the board (DGA).  A GX fills polygons and
 * draws lines itself, some 10 times as fast as the CPU can, but has no
 * depth buffer: XGL then keeps one in memory and compares on the CPU,
 * which is slower than r_soft.c.  So a frame is painted without one
 * where painter.c can put its faces in order: far ones first, each
 * with the edges that show on it, then the other lines cut to what
 * shows (as r_xwire.c's quick frames over X), all in the pixels'
 * coordinates through a 2D context.  Where it can't (faces that cross,
 * more than it takes) the frame goes through a 3D context with XGL's
 * depth buffer; so does Wireframe, without one.
 *
 * Both of these boards have 8 planes.  XGL would dither RGB colors
 * into a color cube there, on the CPU, pixel by pixel (some 10 times
 * slower): so the window is an indexed one, and its colors are the
 * cells r_soft.c draws with (ed_og_colors: xcolor.c's palette): of
 * the two that r_soft.c mixes for a color, the one it takes more of.
 * In a TrueColor window of 24 planes the colors are RGB.
 */
#include <stdlib.h>
#include <string.h>
#include "port/ed_port.h"
#if defined(ED_HAVE_OGL) && defined(ED_HAVE_XGL)
#define ED_GL2_AS 2             /* both: these are ed_o2_... (r_gl2.h) */
#include "render/r_gl2.h"
#endif
#include "render/r_ogl.h"

#ifdef ED_HAVE_XGL

#include <stdio.h>
#include "geom/gops.h"
#include "render/r_soft.h"
#include "render/glview.h"
#include "render/overlay.h"
#include "render/painter.h"
#include "render/scene.h"
/* (Sun's xgl.h stops the compiler without this: XGL is obsolete) */
#ifndef SUNXGL_WARNING_DISABLE
#define SUNXGL_WARNING_DISABLE
#endif
#include <xgl/xgl.h>

/* XGL loaded at run time (dl_xgl.h): from here on each of its names
   is a pointer, good once bound() said yes. */
#ifdef ED_DL
#include "render/dl_xgl.h"

static int bound(char *why, size_t n)
{
    static int state;           /* 1: loaded, -1: it can't be */
    static char err[200];

    if (state == 0)
        state = ed_dl_bind(dl_xg_libs, dl_xg_names, dl_xg_offs, &dl_xg,
                           err, sizeof err) ? 1 : -1;
    if (state < 0 && why != NULL)
        ed_strlcpy(why, err, n);
    return state > 0;
}

int ed_og_there(void)
{
    return ed_dl_there(dl_xg_libs);
}
#else

static int bound(char *why, size_t n)
{
    ED_UNUSED(why);
    ED_UNUSED(n);
    return 1;                   /* linked with it */
}

int ed_og_there(void)
{
    return 1;
}
#endif

int ed_og_load(char *why, size_t n)
{
    return bound(why, n);
}

void ed_og_prefer(int iris)
{
    ED_UNUSED(iris);
}

#define CHUNK  1024             /* edges between polls */
#define MAXV   255              /* corners of one simple polygon */
#define MAXCUT 64               /* pieces of one line (ed_pt_line) */
#define NSEEN  4096             /* colors of 4 bits a part */
#define REST_MS 400.0           /* no quick frame for so long: a rest */

enum { IDLE, BEGUN, DEPTH, PAINT };
enum { LP_DOT, LP_DASH, LP_OV_DOT, LP_OV_LONG, NLPAT };

struct ed_ogl {
    Display         *dpy;
    Window           win;
    Colormap         cmap;
    const ed_camera *cam;
    int              style;
    int              state;
    int              nfaces;    /* faces() calls this frame */
    int              among;     /* the eye is inside a solid: no culling */
    int              w, h;
    Xgl_object       ras;       /* the window */
    Xgl_object       c2;        /* pixels: the sky, painted frames, the
                                   overlays */
    Xgl_object       c3;        /* the world, with the depth buffer; NULL
                                   until a frame needs it */
    Xgl_object       vt;        /* ... its view transform */
    Xgl_object       lpat[NLPAT];
    Xgl_object       dots;      /* selected faces: a 32 x 4 stipple */
    int              zon;       /* c3 has its depth buffer on */
    int              nbuf;      /* the window's buffers: 2, or 1 */
    int              index;     /* colors are cells of cmap */
    ed_paint_fn      paint;     /* ... these (ed_og_colors) */
    void            *pctx;
    Xgl_usgn32       map[256];
    short            seen[NSEEN];   /* per color of 4 bits a part: its
                                       cell + 1; 0: not asked for yet */
    int              stip;      /* c2 fills through the dots now */
    /* a painted frame: kept until end() */
    ed_painter      *pnt;
    const ed_pbatch *qpb;       /* ed_og_quick() has put these in order */
    const ed_pbatch *pb, *sel;
    ed_lbatch        ql[ED_SCN_MAXB];
    int              nql;
    /* room for points */
    Xgl_pt_f2d      *p2;
    Xgl_pt_f3d      *p3;
    Xgl_pt_list     *pl;
    Xgl_color_facet *fc;
    int             *cnt;       /* points of each simple polygon */
    int              capp2, capp3, cappl, capfc;
    ed_v3           *pt;        /* one polygon's corners */
    int             *tri;       /* ... its triangles */
    int              cappt;
    double           t0;        /* (a test: when the frame began) */
    double           tq;        /* when ed_og_quick() was asked last */
    char             dev[48];   /* XGL's name of the board */
    Xgl_inquire      inq;
    char             name[96];
};

/* ---- XGL itself ---------------------------------------------------- */

static Xgl_sys_state xsys;      /* one a process */
static char          xerr[160]; /* what XGL said last */

/* XGL's errors come here, not on stderr */
static Xgl_sgn32 on_error(Xgl_sys_state s)
{
    Xgl_error_info e;

    memset(&e, 0, sizeof e);
    xgl_object_get(s, XGL_SYS_ST_ERROR_INFO, &e);
    ed_snprintf(xerr, sizeof xerr, "%s", e.msg != NULL ? e.msg : "an error");
    if (getenv("ETCHDOWN_XGLERR") != NULL)      /* (a test) */
        fprintf(stderr, "etchdown: XGL: %s (%s)\n", xerr,
                e.cur_op != NULL ? e.cur_op : "");
    return 1;
}

static int sys_open(char *why, size_t n)
{
    if (xsys != NULL)
        return 1;
    if (!bound(why, n))
        return 0;
    xsys = xgl_open(XGL_UNUSED);
    if (xsys == NULL) {
        if (why != NULL)
            ed_strlcpy(why, "XGL does not start", n);
        return 0;
    }
    xgl_object_set(xsys, XGL_SYS_ST_ERROR_NOTIFICATION_FUNCTION, on_error,
                   NULL);
    return 1;
}

/* What XGL says of window w: 0 if it can't draw there.  dev (48
   bytes): its name of the board. */
static int ask(Display *dpy, int scr, Window w, Xgl_inquire *q, char *dev)
{
    Xgl_X_window xw;
    Xgl_obj_desc od;
    Xgl_inquire *a;

    xw.X_display = dpy;
    xw.X_screen = scr;
    xw.X_window = (Xgl_usgn32)w;
    od.win_ras.type = XGL_WIN_X | XGL_WIN_X_PROTO_DEFAULT;
    od.win_ras.desc = &xw;
    XSync(dpy, False);
    a = xgl_inquire(xsys, &od);
    if (a == NULL)
        return 0;
    *q = *a;
    ed_strlcpy(dev, a->name != NULL ? a->name : "", 48);
    q->name = NULL;
    free(a);
    return dev[0] != '\0';
}

/* Does XGL draw in visual vi of screen scr: 0 no, 1 yes, 2 straight on
   the board (DGA).  Asked of a small window that is never shown. */
static int draws(Display *dpy, int scr, const XVisualInfo *vi)
{
    XSetWindowAttributes wa;
    Xgl_inquire q;
    Colormap cm;
    Window w;
    char dev[48];
    int ok;

    cm = vi->visual == DefaultVisual(dpy, scr) ? DefaultColormap(dpy, scr)
         : XCreateColormap(dpy, RootWindow(dpy, scr), vi->visual, AllocNone);
    wa.colormap = cm;
    wa.border_pixel = 0;
    w = XCreateWindow(dpy, RootWindow(dpy, scr), 0, 0, 16, 16, 0, vi->depth,
                      InputOutput, vi->visual, CWColormap | CWBorderPixel,
                      &wa);
    ok = ask(dpy, scr, w, &q, dev);
    if (ok && vi->class == PseudoColor)
        ok = q.indexed_color != XGL_INQ_NOT_SUPPORTED;
    else if (ok)
        ok = q.true_color == XGL_INQ_HARDWARE;
    if (ok && q.dga_flag)
        ok = 2;
    XDestroyWindow(dpy, w);
    if (cm != DefaultColormap(dpy, scr))
        XFreeColormap(dpy, cm);
    return ok;
}

/* The visual XGL draws in on screen scr: a TrueColor one of 24 planes
   if the board itself draws RGB there, else the default one if it is a
   PseudoColor one of 8 planes.  hard: only straight on the board, not
   through the X server (a display on another machine). */
VisualID ed_og_visual(Display *dpy, int scr, int hard)
{
    static Display *adpy;
    static VisualID aid;
    static int ascr, ahow;
    XVisualInfo tmpl, *vi;
    int n = 0, i, how;

    if (dpy != adpy || scr != ascr) {
        adpy = dpy;
        ascr = scr;
        aid = 0;
        ahow = 0;
        if (!sys_open(NULL, 0))
            return 0;
        tmpl.screen = scr;
        vi = XGetVisualInfo(dpy, VisualScreenMask, &tmpl, &n);
        for (i = 0; vi != NULL && i < n && aid == 0; i++)
            if (vi[i].class == TrueColor && vi[i].depth == 24 &&
                (how = draws(dpy, scr, &vi[i])) != 0) {
                aid = vi[i].visualid;
                ahow = how;
            }
        for (i = 0; vi != NULL && i < n && aid == 0; i++)
            if (vi[i].visual == DefaultVisual(dpy, scr) &&
                vi[i].class == PseudoColor && vi[i].depth == 8 &&
                (how = draws(dpy, scr, &vi[i])) != 0) {
                aid = vi[i].visualid;
                ahow = how;
            }
        if (vi != NULL)
            XFree((char *)vi);
    }
    return hard && ahow < 2 ? 0 : aid;
}

/* ---- colors -------------------------------------------------------- */

/* 0xRRGGBB as XGL takes it here: RGB, or (8 planes) one cell, of the
   two r_soft.c mixes for it the one it takes more of.  (Both, the
   second through a stipple of its 4 x 4 pattern, looked as the CPU's
   picture, but XGL fills through a stipple 10 times slower on a GX.) */
static void col(ed_ogl *g, unsigned long rgb, Xgl_color *c)
{
    ed_paint pt;
    ed_u32 other = 0;
    int i, n = 0, h;

    if (!g->index) {
        c->rgb.r = (float)((rgb >> 16) & 0xFFUL) / 255.0f;
        c->rgb.g = (float)((rgb >> 8) & 0xFFUL) / 255.0f;
        c->rgb.b = (float)(rgb & 0xFFUL) / 255.0f;
        return;
    }
    if (g->paint == NULL) {     /* (no palette yet: black or white) */
        c->index = (Xgl_usgn32)
            (((rgb >> 16) & 0xFFUL) + ((rgb >> 8) & 0xFFUL) > 255UL
             ? WhitePixel(g->dpy, DefaultScreen(g->dpy))
             : BlackPixel(g->dpy, DefaultScreen(g->dpy)));
        return;
    }
    /* The palette's answer takes longer than the fill, and a turning
       view has new shades in every frame: asked once for each color of
       4 bits a part (the middle of its 16), and kept until the view
       rests (ed_og_quick: r_soft.c's frames give the palette cells). */
    h = (int)(((rgb >> 12) & 0xF00UL) | ((rgb >> 8) & 0xF0UL) |
              ((rgb >> 4) & 0xFUL));
    if (g->seen[h] == 0) {
        g->paint(g->pctx, (rgb & 0xF0F0F0UL) | 0x080808UL, &pt);
        for (i = 1; i < 16; i++)
            if (pt.p[i] != pt.p[0]) {
                other = pt.p[i];
                n++;
            }
        g->seen[h] = (short)((n > 8 ? other : pt.p[0]) + 1);
    }
    c->index = (Xgl_usgn32)(g->seen[h] - 1);
}

/* c2 fills through the selected faces' dots from now on, or all over */
static void fill_by(ed_ogl *g, int dots)
{
    if (dots == g->stip || g->dots == NULL)
        return;
    g->stip = dots;
    if (dots)
        xgl_object_set(g->c2, XGL_CTX_SURF_FRONT_FILL_STYLE,
                       XGL_SURF_FILL_STIPPLE,
                       XGL_CTX_SURF_FRONT_FPAT, g->dots, NULL);
    else
        xgl_object_set(g->c2, XGL_CTX_SURF_FRONT_FILL_STYLE,
                       XGL_SURF_FILL_SOLID, NULL);
}

void ed_og_colors(ed_ogl *g, ed_paint_fn fn, void *ctx)
{
    g->paint = fn;
    g->pctx = ctx;
    memset(g->seen, 0, sizeof g->seen);
}

/* ---- open, close --------------------------------------------------- */

/* XGL's color table of the window: the cells of its X colormap as
   they are, cell for cell (XGL changes none: the colormap is ours) */
static void set_table(ed_ogl *g)
{
    static Xgl_color tab[256];      /* (static: off the stack) */
    static XColor xc[256];
    Xgl_color_list cl;
    Xgl_object cm = NULL;
    int i;

    for (i = 0; i < 256; i++) {
        xc[i].pixel = (unsigned long)i;
        g->map[i] = (Xgl_usgn32)i;
    }
    XQueryColors(g->dpy, g->cmap, xc, 256);
    for (i = 0; i < 256; i++) {
        tab[i].rgb.r = (float)xc[i].red / 65535.0f;
        tab[i].rgb.g = (float)xc[i].green / 65535.0f;
        tab[i].rgb.b = (float)xc[i].blue / 65535.0f;
    }
    cl.start_index = 0;
    cl.length = 256;
    cl.colors = tab;
    xgl_object_get(g->ras, XGL_DEV_COLOR_MAP, &cm);
    xgl_object_set(cm, XGL_CMAP_COLOR_TABLE_SIZE, 256,
                   XGL_CMAP_COLOR_TABLE, &cl,
                   XGL_CMAP_NAME, g->cmap, NULL);
    xgl_object_set(g->ras, XGL_WIN_RAS_PIXEL_MAPPING, g->map, NULL);
}

/* the line patterns, and the stipple of selected faces: dots at (0,0)
   and (2,2) of each 4 x 4 cell, as r_soft.c's */
static void patterns(ed_ogl *g)
{
    static float on[NLPAT][2] = {
        { 1.0f, 1.0f }, { 4.0f, 4.0f }, { 2.0f, 2.0f }, { 12.0f, 4.0f }
    };
    unsigned char *bits = NULL;
    int i;

    for (i = 0; i < NLPAT; i++)
        g->lpat[i] = xgl_object_create(xsys, XGL_LPAT, NULL,
                                       XGL_LPAT_DATA_SIZE, 2,
                                       XGL_LPAT_DATA, on[i], NULL);
    /* 32 wide: a row is 4 bytes however XGL pads rows */
    g->dots = xgl_object_create(xsys, XGL_MEM_RAS, NULL,
                                XGL_RAS_DEPTH, 1, XGL_RAS_WIDTH, 32,
                                XGL_RAS_HEIGHT, 4, NULL);
    if (g->dots != NULL)
        xgl_object_get(g->dots, XGL_MEM_RAS_IMAGE_BUFFER_ADDR, &bits);
    if (bits != NULL) {
        memset(bits, 0, 16);
        memset(bits, 0x88, 4);
        memset(bits + 8, 0x22, 4);
    } else if (g->dots != NULL) {
        xgl_object_destroy(g->dots);
        g->dots = NULL;
    }
}

ed_ogl *ed_og_open(Display *dpy, Window win, Visual *vis,
                   XFontStruct *font, char *why, size_t n)
{
    XWindowAttributes wa;
    Xgl_X_window xw;
    Xgl_obj_desc od;
    Xgl_usgn32 nbuf = 1;
    char *ver = NULL;
    ed_ogl *g;
    int scr;

    ED_UNUSED(font);            /* (the overlays' texts: not drawn yet) */
    if (!sys_open(why, n))
        return NULL;
    if (!XGetWindowAttributes(dpy, win, &wa)) {
        ed_strlcpy(why, "XGL could not draw in the viewport", n);
        return NULL;
    }
    scr = XScreenNumberOfScreen(wa.screen);
    g = (ed_ogl *)ed_calloc(1, sizeof *g);
    g->dpy = dpy;
    g->win = win;
    g->cmap = wa.colormap;
    g->index = vis->class == PseudoColor;
    if (!ask(dpy, scr, win, &g->inq, g->dev) ||
        (g->index ? wa.depth != 8 ||
                    g->inq.indexed_color == XGL_INQ_NOT_SUPPORTED
                  : vis->class != TrueColor && vis->class != DirectColor)) {
        ed_strlcpy(why, "XGL does not draw in this visual", n);
        ed_free(g);
        return NULL;
    }
    xw.X_display = dpy;
    xw.X_screen = scr;
    xw.X_window = (Xgl_usgn32)win;
    od.win_ras.type = XGL_WIN_X | XGL_WIN_X_PROTO_DEFAULT;
    od.win_ras.desc = &xw;
    xerr[0] = '\0';
    g->ras = xgl_object_create(xsys, XGL_WIN_RAS, &od,
                               XGL_DEV_COLOR_TYPE,
                               g->index ? XGL_COLOR_INDEX : XGL_COLOR_RGB,
                               XGL_WIN_RAS_BUFFERS_REQUESTED, 2, NULL);
    if (g->ras != NULL) {
        if (g->index)
            set_table(g);
        xgl_object_get(g->ras, XGL_WIN_RAS_BUFFERS_ALLOCATED, &nbuf);
        g->nbuf = (int)nbuf;
        g->c2 = xgl_object_create(xsys, XGL_2D_CTX, NULL,
                                  XGL_CTX_DEVICE, g->ras,
                                  XGL_CTX_DEFERRAL_MODE, XGL_DEFER_ASTI,
                                  XGL_CTX_VDC_MAP, XGL_VDC_MAP_DEVICE,
                                  XGL_CTX_SURF_FRONT_COLOR_SELECTOR,
                                  XGL_SURF_COLOR_FACET,
                                  XGL_CTX_NEW_FRAME_ACTION,
                                  XGL_CTX_NEW_FRAME_CLEAR, NULL);
    }
    if (g->c2 == NULL) {
        ed_snprintf(why, n, "XGL could not draw in the viewport%s%s",
                    xerr[0] != '\0' ? ": " : "", xerr);
        ed_og_close(g);
        return NULL;
    }
    patterns(g);
    xgl_object_get(xsys, XGL_SYS_ST_VERSION, &ver);
    ed_snprintf(g->name, sizeof g->name, "%.30s",
                ver != NULL ? ver : "XGL");
    /* ("XGL 3.3.1 patch 01:" and a new line) */
    g->name[strcspn(g->name, ":\r\n")] = '\0';
    ed_snprintf(g->name + strlen(g->name),
                sizeof g->name - strlen(g->name), " (%.40s)", g->dev);
    return g;
}

const char *ed_og_name(const ed_ogl *g)
{
    return g->name;
}

int ed_og_soft(const ed_ogl *g)
{
    return !g->inq.dga_flag;    /* through the X server */
}

int ed_og_paints(const ed_ogl *g)
{
    ED_UNUSED(g);
    return 1;
}

/* The order is made here, and kept for the frame's faces(). */
int ed_og_quick(ed_ogl *g, const ed_camera *c, const ed_pbatch *pb)
{
    double now = ed_time_ms();

    g->qpb = NULL;
    /* (more faces than painter.c takes: no work for nothing) */
    if (pb == NULL || pb->pl == NULL || pb->np > ED_PT_MAXF)
        return 0;
    /* the first one after a rest: r_soft.c's frames may have given
       the palette new cells */
    if (now - g->tq > REST_MS)
        memset(g->seen, 0, sizeof g->seen);
    g->tq = now;
    if (g->pnt == NULL)
        g->pnt = ed_pt_create();
    if (!ed_pt_order(g->pnt, c, pb))
        return 0;
    g->qpb = pb;
    return 1;
}

void ed_og_close(ed_ogl *g)
{
    int i;

    if (g == NULL)
        return;
    if (g->c3 != NULL)
        xgl_object_destroy(g->c3);
    if (g->c2 != NULL)
        xgl_object_destroy(g->c2);
    if (g->ras != NULL)
        xgl_object_destroy(g->ras);
    for (i = 0; i < NLPAT; i++)
        if (g->lpat[i] != NULL)
            xgl_object_destroy(g->lpat[i]);
    if (g->dots != NULL)
        xgl_object_destroy(g->dots);
    ed_pt_free(g->pnt);
    ed_free(g->p2);
    ed_free(g->p3);
    ed_free(g->pl);
    ed_free(g->fc);
    ed_free(g->cnt);
    ed_free(g->pt);
    ed_free(g->tri);
    ed_free(g);
}

/* ---- Debug > Graphics Info ------------------------------------------ */

#define ROW "  %-24s "

static const char *level(Xgl_inq_support_level l)
{
    return l == XGL_INQ_HARDWARE ? "the board" :
           l == XGL_INQ_SOFTWARE ? "the CPU" : "No";
}

void ed_og_info(ed_ogl *g, ed_sbuf *b)
{
    const Xgl_inquire *q = &g->inq;
    char *ver = NULL;

    xgl_object_get(xsys, XGL_SYS_ST_VERSION, &ver);
    ed_sb_add(b, "Sun XGL\n");
    ed_sb_printf(b, ROW "%.60s\n", "Version", ver != NULL ? ver : "-");
    ed_sb_printf(b, ROW "%s\n", "Board", g->dev);
    ed_sb_printf(b, ROW "0x%lx, %d x %d\n", "Window",
                 (unsigned long)g->win, g->w, g->h);
    ed_sb_printf(b, ROW "%s\n", "Draws", q->dga_flag ? "on the board (DGA)"
                 : "through the X server");
    ed_sb_printf(b, ROW "%ld\n", "Planes", (long)q->depth);
    ed_sb_printf(b, ROW "%ld%s\n", "Buffers, at most",
                 (long)q->maximum_buffer,
                 q->db_buffer_is_copy ? ", shown by a copy" : "");
    ed_sb_printf(b, ROW "%s\n", "Indexed Color", level(q->indexed_color));
    ed_sb_printf(b, ROW "%s\n", "RGB Color", level(q->true_color));
    ed_sb_printf(b, ROW "%s\n", "Depth Buffer", level(q->hlhsr));
    ed_sb_printf(b, ROW "%s\n", "Two Buffers", level(q->double_buffer));
    ed_sb_printf(b, ROW "%s\n", "Shading", level(q->shading));
    ed_sb_printf(b, ROW "%s\n", "Lighting", level(q->lighting));
    ed_sb_printf(b, ROW "%s\n", "Depth Cueing", level(q->depth_cueing));
    ed_sb_printf(b, ROW "%s\n", "Smooth Lines", level(q->antialiasing));
    ed_sb_printf(b, ROW "%s\n", "See-through", level(q->transparency));
    ed_sb_printf(b, ROW "%s\n", "Picking", level(q->picking));
    ed_sb_add(b, "  EtchDown's use of it\n");
    ed_sb_printf(b, ROW "%d\n", "Buffers", g->nbuf);
    ed_sb_printf(b, ROW "%s\n", "Colors", g->index
                 ? "the colormap's cells, one a face" : "RGB");
    ed_sb_printf(b, ROW "%s\n", "Faces",
                 "painted in order; the depth buffer where they cross");
    ed_sb_printf(b, ROW "%s\n", "Lines over Faces",
                 "cut to what shows; an offset with the depth buffer");
}

/* ---- the frame ----------------------------------------------------- */

void ed_og_begin(ed_ogl *g, const ed_camera *c, int style)
{
    Xgl_color sky;

    g->cam = c;
    g->style = style;
    g->nfaces = 0;
    g->pb = g->sel = NULL;
    g->nql = 0;
    g->state = BEGUN;
    g->t0 = ed_time_ms();
    if (c->w != g->w || c->h != g->h) {
        XSync(g->dpy, False);
        xgl_window_raster_resize(g->ras);
        g->w = c->w;
        g->h = c->h;
    }
    col(g, ed_sw_rgb(ED_COL_SKY), &sky);
    xgl_object_set(g->c2, XGL_CTX_BACKGROUND_COLOR, &sky, NULL);
    xgl_context_new_frame(g->c2);
}

/* the sky and ground: rows of pixels */
void ed_og_band(ed_ogl *g, int y0, int y1, unsigned long rgb)
{
    Xgl_rect_list rl;
    Xgl_rect_i2d r;
    Xgl_color c;

    if (g->state != BEGUN || y1 <= y0)
        return;
    col(g, rgb, &c);
    r.corner_min.x = 0;
    r.corner_min.y = y0;
    r.corner_min.flag = 0;
    r.corner_max.x = g->cam->w;
    r.corner_max.y = y1;
    rl.num_rects = 1;
    rl.rect_type = XGL_MULTIRECT_I2D;
    rl.bbox = NULL;
    rl.rects.i2d = &r;
    fill_by(g, 0);
    xgl_object_set(g->c2, XGL_CTX_SURF_FRONT_COLOR_SELECTOR,
                   XGL_SURF_COLOR_CONTEXT,
                   XGL_CTX_SURF_FRONT_COLOR, &c, NULL);
    xgl_multirectangle(g->c2, &rl);
    xgl_object_set(g->c2, XGL_CTX_SURF_FRONT_COLOR_SELECTOR,
                   XGL_SURF_COLOR_FACET, NULL);
}

static void pen(ed_ogl *g, Xgl_object ctx, unsigned long rgb, int lp,
                int width)
{
    Xgl_color c;

    col(g, rgb, &c);
    if (lp >= 0 && g->lpat[lp] != NULL)
        xgl_object_set(ctx, XGL_CTX_LINE_COLOR, &c,
                       XGL_CTX_LINE_STYLE, XGL_LINE_PATTERNED,
                       XGL_CTX_LINE_PATTERN, g->lpat[lp],
                       XGL_CTX_LINE_WIDTH_SCALE_FACTOR,
                       (double)(width > 1 ? width : 1), NULL);
    else
        xgl_object_set(ctx, XGL_CTX_LINE_COLOR, &c,
                       XGL_CTX_LINE_STYLE, XGL_LINE_SOLID,
                       XGL_CTX_LINE_WIDTH_SCALE_FACTOR,
                       (double)(width > 1 ? width : 1), NULL);
}

/* a batch's dash as one of the model's line patterns; -1: solid */
static int model_dash(int dash)
{
    return dash == ED_DASH_SOLID ? -1 : dash == ED_DASH_DOT ? LP_DOT
                                                            : LP_DASH;
}

/* room for n more points after the at there are, and for n lists */
static void room2(ed_ogl *g, int at, int n)
{
    if (at + n > g->capp2) {
        g->capp2 = at + n + (at + n) / 2 + 64;
        g->p2 = (Xgl_pt_f2d *)ed_realloc(g->p2, (size_t)g->capp2 *
                                         sizeof *g->p2);
    }
}

static void room3(ed_ogl *g, int at, int n)
{
    if (at + n > g->capp3) {
        g->capp3 = at + n + (at + n) / 2 + 64;
        g->p3 = (Xgl_pt_f3d *)ed_realloc(g->p3, (size_t)g->capp3 *
                                         sizeof *g->p3);
    }
}

static void room_lists(ed_ogl *g, int n)
{
    if (n > g->cappl) {
        g->cappl = n + n / 2 + 64;
        g->pl = (Xgl_pt_list *)ed_realloc(g->pl, (size_t)g->cappl *
                                          sizeof *g->pl);
        g->cnt = (int *)ed_realloc(g->cnt, (size_t)g->cappl *
                                   sizeof *g->cnt);
    }
}

static void room_facets(ed_ogl *g, int n)
{
    if (n > g->capfc) {
        g->capfc = n + n / 2 + 64;
        g->fc = (Xgl_color_facet *)ed_realloc(g->fc, (size_t)g->capfc *
                                              sizeof *g->fc);
    }
}

/* ---- a frame with the depth buffer --------------------------------- */

/* The world's context, made when the first frame needs it: XGL's view
   is ed_gv_matrix()'s clip space as it is (rows of pixels from the
   top, depth away from the eye; XGL's matrices take row vectors, so
   the same 16 numbers).  Faces lie a little behind their place
   (XGL_3D_CTX_SURF_DC_OFFSET): the lines on them win. */
static int world(ed_ogl *g)
{
    static Xgl_bounds_d3d vdc = { -1.0, 1.0, -1.0, 1.0, -1.0, 1.0 };

    if (g->c3 != NULL)
        return 1;
    g->c3 = xgl_object_create(xsys, XGL_3D_CTX, NULL,
                              XGL_CTX_DEVICE, g->ras,
                              XGL_CTX_DEFERRAL_MODE, XGL_DEFER_ASTI,
                              XGL_CTX_VDC_ORIENTATION, XGL_Y_DOWN_Z_AWAY,
                              XGL_CTX_VDC_MAP, XGL_VDC_MAP_ALL,
                              XGL_CTX_VDC_WINDOW, &vdc,
                              XGL_CTX_VIEW_CLIP_BOUNDS, &vdc,
                              XGL_CTX_CLIP_PLANES,
                              XGL_CLIP_XMIN | XGL_CLIP_XMAX |
                              XGL_CLIP_YMIN | XGL_CLIP_YMAX |
                              XGL_CLIP_ZMIN | XGL_CLIP_ZMAX,
                              XGL_CTX_SURF_FRONT_COLOR_SELECTOR,
                              XGL_SURF_COLOR_FACET,
                              XGL_3D_CTX_SURF_FRONT_ILLUMINATION,
                              XGL_ILLUM_NONE,
                              XGL_3D_CTX_SURF_FACE_CULL, XGL_CULL_OFF,
                              XGL_3D_CTX_SURF_DC_OFFSET, TRUE,
                              XGL_CTX_NEW_FRAME_ACTION,
                              XGL_CTX_NEW_FRAME_HLHSR_ACTION, NULL);
    if (g->c3 == NULL)
        return 0;
    g->zon = 0;
    xgl_object_get(g->c3, XGL_CTX_VIEW_TRANS, &g->vt);
    return 1;
}

/* Start the 3D part, with a depth range that fits the first faces (pb,
   or NULL for none: then lines alone, and no depth buffer). */
static void start(ed_ogl *g, const ed_pbatch *pb)
{
    Xgl_matrix_f3d xm;
    double nz, fz, m[16];
    int i, z = pb != NULL;

    g->state = IDLE;
    if (!world(g))
        return;
    xgl_context_flush(g->c2, XGL_FLUSH_BUFFERS);
    g->among = ed_gv_range(g->cam, pb, &nz, &fz);
    ed_gv_matrix(g->cam, nz, fz, m);
    for (i = 0; i < 16; i++)
        xm[i / 4][i % 4] = (float)m[i];
    xgl_transform_write(g->vt, xm);
    if (z != g->zon) {
        xgl_object_set(g->c3, XGL_3D_CTX_HLHSR_MODE,
                       z ? XGL_HLHSR_Z_BUFFER : XGL_HLHSR_NONE, NULL);
        g->zon = z;
    }
    if (z)
        xgl_context_new_frame(g->c3);   /* the depth buffer alone */
    g->state = DEPTH;
}

/* The corners of a polygon of nl loops (from k0, indices from off0)
   in g->pt, with room in tri.  Returns how many. */
static int points(ed_ogl *g, const ed_pbatch *pb, int k0, int nl,
                  int off0)
{
    int l, nidx = 0, i;

    for (l = 0; l < nl; l++)
        nidx += pb->llen[k0 + l];
    if (nidx + 2 * nl > g->cappt) {
        g->cappt = nidx + 2 * nl + nidx / 2 + 64;
        ed_free(g->pt);
        ed_free(g->tri);
        g->pt = (ed_v3 *)ed_malloc((size_t)g->cappt * sizeof *g->pt);
        g->tri = (int *)ed_malloc((size_t)g->cappt * 3 * sizeof *g->tri);
    }
    for (i = 0; i < nidx; i++)
        g->pt[i] = pb->v[pb->idx[off0 + i]];
    return nidx;
}

static void put3(Xgl_pt_f3d *d, const ed_v3 *s)
{
    d->x = (float)s->x;
    d->y = (float)s->y;
    d->z = (float)s->z;
}

/* Polygon p of pb (loops from k0, indices from off0) as simple
   polygons after the np there are (nv points): itself if it is convex,
   else its triangles; each in color c. */
static void add_poly(ed_ogl *g, const ed_pbatch *pb, int p, int k0, int off0,
                     const double *wp, const Xgl_color *c, int *np, int *nv)
{
    int nl = pb->nloop[p], nidx, nt, i, j;

    nidx = points(g, pb, k0, nl, off0);
    if (nl == 1 && nidx <= MAXV &&
        ed_gv_convex(pb->v, pb->idx + off0, nidx, wp)) {
        room3(g, *nv, nidx);
        room_lists(g, *np + 1);
        room_facets(g, *np + 1);
        for (i = 0; i < nidx; i++)
            put3(&g->p3[*nv + i], &g->pt[i]);
        g->cnt[*np] = nidx;
        g->fc[*np].color = *c;
        *nv += nidx;
        *np += 1;
        return;
    }
    nt = ed_g_tri(g->pt, pb->llen + k0, nl,
                  ed_v3_make(wp[0], wp[1], wp[2]), g->tri);
    room3(g, *nv, 3 * nt);
    room_lists(g, *np + nt);
    room_facets(g, *np + nt);
    for (i = 0; i < nt; i++) {
        for (j = 0; j < 3; j++)
            put3(&g->p3[*nv + j], &g->pt[g->tri[3 * i + j]]);
        g->cnt[*np] = 3;
        g->fc[*np].color = *c;
        *nv += 3;
        *np += 1;
    }
}

/* the np simple polygons that add_poly() made, in one call */
static void send_polys(ed_ogl *g, int np)
{
    Xgl_facet_list fl;
    int i, at = 0;

    if (np <= 0)
        return;
    for (i = 0; i < np; i++) {
        g->pl[i].pt_type = XGL_PT_F3D;
        g->pl[i].bbox = NULL;
        g->pl[i].num_pts = (Xgl_usgn32)g->cnt[i];
        g->pl[i].num_data_values = 0;
        g->pl[i].pts.f3d = g->p3 + at;
        at += g->cnt[i];
    }
    fl.facet_type = XGL_FACET_COLOR;
    fl.num_facets = (Xgl_usgn32)np;
    fl.facets.color_facets = g->fc;
    xgl_multi_simple_polygon(g->c3, XGL_FACET_FLAG_SHAPE_CONVEX, &fl, NULL,
                             (Xgl_usgn32)np, g->pl);
}

/* through the dots: selected faces, and the scale figure's */
static void stipple(ed_ogl *g, Xgl_object ctx, int on)
{
    if (g->dots == NULL)
        return;
    if (on)
        xgl_object_set(ctx, XGL_CTX_SURF_FRONT_FILL_STYLE,
                       XGL_SURF_FILL_STIPPLE,
                       XGL_CTX_SURF_FRONT_FPAT, g->dots, NULL);
    else
        xgl_object_set(ctx, XGL_CTX_SURF_FRONT_FILL_STYLE,
                       XGL_SURF_FILL_SOLID, NULL);
}

static void depth_faces(ed_ogl *g, const ed_pbatch *pb, int first)
{
    const ed_camera *c = g->cam;
    const unsigned long *mr;
    Xgl_color xc;
    double wp[4], pl[4];
    int p, l, k = 0, off = 0, k0, off0, back, cls, np = 0, nv = 0;

    for (p = 0; p < pb->np; p++) {
        k0 = k;
        off0 = off;
        for (l = 0; l < pb->nloop[p]; l++, k++)
            off += pb->llen[k];
        if (!ed_gv_plane(c, pb, p, k0, off0, wp, pl))
            continue;
        if (first) {
            back = ed_gv_back(c, pl);
            cls = pb->cls != NULL ? pb->cls[p] : 0;
            if (ed_gv_culled(cls, back, g->among))
                continue;       /* the far side of a solid */
            mr = pb->mrgb != NULL ? pb->mrgb + 2 * p : NULL;
            col(g, ed_sw_face_rgb(pl, back, cls, g->style, mr), &xc);
        } else {
            col(g, g->style == ED_STYLE_HIDDEN || pb->rgb == NULL
                   ? 0xFFFFFFUL : pb->rgb[p], &xc);
        }
        add_poly(g, pb, p, k0, off0, wp, &xc, &np, &nv);
    }
    if (!first) {
        /* the scale figure: see-through, no depth written */
        stipple(g, g->c3, 1);
        xgl_object_set(g->c3, XGL_3D_CTX_Z_BUFFER_WRITE_MASK, 0, NULL);
    }
    send_polys(g, np);
    if (!first) {
        xgl_object_set(g->c3, XGL_3D_CTX_Z_BUFFER_WRITE_MASK, ~0UL, NULL);
        stipple(g, g->c3, 0);
    }
}

void ed_og_faces(ed_ogl *g, const ed_pbatch *pb)
{
    int first, ord, trace = getenv("ETCHDOWN_XGLERR") != NULL;

    if (pb == NULL)
        return;
    first = g->nfaces++ == 0;
    if (g->state == BEGUN && first) {
        if (g->pnt == NULL)
            g->pnt = ed_pt_create();
        /* A quick frame: in the order ed_og_quick() made.  Another
           one is painted only if its faces do not cross (2: they do,
           and the picture would be wrong there). */
        g->t0 = ed_time_ms();
        if (g->qpb == pb)
            ord = 1;
        else
            ord = getenv("ETCHDOWN_XGLDEPTH") != NULL ||    /* (a test) */
                  pb->pl == NULL ? -1 : ed_pt_order(g->pnt, g->cam, pb);
        if (trace)
            fprintf(stderr, "etchdown: XGL: %d faces, %s, order %d "
                    "(%.1f ms)\n", pb->np, g->qpb == pb ? "quick" : "whole",
                    ord, ed_time_ms() - g->t0);
        g->qpb = NULL;
        if (ord == 1) {
            g->pb = pb;
            g->state = PAINT;
            return;
        }
        start(g, pb);
    }
    if (g->state == DEPTH && g->zon)
        depth_faces(g, pb, first);
    /* (a painted frame has no scale figure yet) */
}

/* Selected faces: dots in their color, on the faces. */
void ed_og_polys(ed_ogl *g, const ed_pbatch *pb)
{
    Xgl_color xc;
    double wp[4], pl[4];
    int p, l, k = 0, off = 0, k0, off0, np = 0, nv = 0;

    if (pb == NULL || pb->np <= 0)
        return;
    if (g->state == PAINT) {
        g->sel = pb;
        return;
    }
    if (g->state != DEPTH || !g->zon)
        return;
    col(g, ed_sw_rgb(pb->color), &xc);
    for (p = 0; p < pb->np; p++) {
        k0 = k;
        off0 = off;
        for (l = 0; l < pb->nloop[p]; l++, k++)
            off += pb->llen[k];
        if (ed_gv_plane(g->cam, pb, p, k0, off0, wp, pl))
            add_poly(g, pb, p, k0, off0, wp, &xc, &np, &nv);
    }
    /* in the faces' place, where they have written the depth: no
       offset now, and they pass the comparison (less or equal) */
    stipple(g, g->c3, 1);
    send_polys(g, np);
    stipple(g, g->c3, 0);
}

/* ---- lines --------------------------------------------------------- */

/* the edges at .. at + n - 1 of lb, as lines of two points */
static void send_edges(ed_ogl *g, const ed_lbatch *lb, int at, int n)
{
    int i;

    room3(g, 0, 2 * n);
    room_lists(g, n);
    for (i = 0; i < n; i++) {
        put3(&g->p3[2 * i], &lb->v[lb->e[2 * (at + i)]]);
        put3(&g->p3[2 * i + 1], &lb->v[lb->e[2 * (at + i) + 1]]);
        g->pl[i].pt_type = XGL_PT_F3D;
        g->pl[i].bbox = NULL;
        g->pl[i].num_pts = 2;
        g->pl[i].num_data_values = 0;
        g->pl[i].pts.f3d = g->p3 + 2 * i;
    }
    xgl_multipolyline(g->c3, NULL, (Xgl_usgn32)n, g->pl);
}

int ed_og_lines(ed_ogl *g, const ed_lbatch *lb, int (*poll)(void *),
                void *arg)
{
    int n, at, stop = 0;

    if (lb->ne <= 0)
        return 1;
    if (g->state == PAINT) {
        if (g->nql < ED_SCN_MAXB)
            g->ql[g->nql++] = *lb;
        return 1;
    }
    if (g->state == BEGUN)
        start(g, NULL);
    if (g->state != DEPTH)
        return 1;
    /* no depth written: of lines in one place (an edge on a line of the
       grid) the last one wins */
    if (g->zon)
        xgl_object_set(g->c3, XGL_3D_CTX_Z_BUFFER_WRITE_MASK, 0, NULL);
    pen(g, g->c3, ed_sw_rgb(lb->color), model_dash(lb->dash), lb->width);
    for (at = 0; at < lb->ne && !stop; at += n) {
        n = lb->ne - at < CHUNK ? lb->ne - at : CHUNK;
        send_edges(g, lb, at, n);
        stop = poll != NULL && poll(arg);
    }
    if (g->zon)
        xgl_object_set(g->c3, XGL_3D_CTX_Z_BUFFER_WRITE_MASK, ~0UL, NULL);
    return !stop;
}

/* ---- a painted frame ------------------------------------------------ */

/* n lines of two points each from g->p2, with the pen there is */
static void send_segs(ed_ogl *g, int n)
{
    int i;

    if (n <= 0)
        return;
    room_lists(g, n);
    for (i = 0; i < n; i++) {
        g->pl[i].pt_type = XGL_PT_F2D;
        g->pl[i].bbox = NULL;
        g->pl[i].num_pts = 2;
        g->pl[i].num_data_values = 0;
        g->pl[i].pts.f2d = g->p2 + 2 * i;
    }
    xgl_multipolyline(g->c2, NULL, (Xgl_usgn32)n, g->pl);
}

/* one more: x0 y0 x1 y1 of o, after the n there are */
static int add_seg(ed_ogl *g, int n, const double *o)
{
    room2(g, 2 * n, 2);
    g->p2[2 * n].x = (float)o[0];
    g->p2[2 * n].y = (float)o[1];
    g->p2[2 * n + 1].x = (float)o[2];
    g->p2[2 * n + 1].y = (float)o[3];
    if (++n < CHUNK)
        return n;
    send_segs(g, n);
    return 0;
}

/* is face f one of the selected ones?  (as r_xwire.c's) */
static int picked(const ed_ogl *g, int f)
{
    const ed_pbatch *s = g->sel;
    const int *idx;
    int p, l, n, k = 0, off = 0;

    if (s == NULL || s->np <= 0 || s->v != g->pb->v)
        return 0;
    idx = ed_pt_corners(g->pnt, f, &n);
    for (p = 0; p < s->np; p++) {
        if (s->llen[k] == n &&
            memcmp(s->idx + off, idx, (size_t)n * sizeof(int)) == 0)
            return 1;
        for (l = 0; l < s->nloop[p]; l++, k++)
            off += s->llen[k];
    }
    return 0;
}

/* face d, all its loops as one polygon, in color c: all over, or
   (dots) through the selected faces' dots */
static void paint_face(ed_ogl *g, const ed_pface *d, const Xgl_color *c,
                       int dots)
{
    Xgl_facet fct;
    const double *q;
    int l, i, n, nl = 0, at = 0;

    room2(g, 0, d->nq + 1);
    room_lists(g, d->nl);
    for (l = d->l0; l < d->l0 + d->nl; l++) {
        q = ed_pt_loop(g->pnt, l, &n);
        if (n < 3)
            continue;
        room2(g, at, n);
        for (i = 0; i < n; i++) {
            g->p2[at + i].x = (float)q[2 * i];
            g->p2[at + i].y = (float)q[2 * i + 1];
        }
        g->cnt[nl++] = n;
        at += n;
    }
    if (nl == 0)
        return;
    for (l = 0, at = 0; l < nl; l++) {
        g->pl[l].pt_type = XGL_PT_F2D;
        g->pl[l].bbox = NULL;
        g->pl[l].num_pts = (Xgl_usgn32)g->cnt[l];
        g->pl[l].num_data_values = 0;
        g->pl[l].pts.f2d = g->p2 + at;
        at += g->cnt[l];
    }
    if (dots && g->dots == NULL)
        return;
    fill_by(g, dots);
    fct.color_facet.color = *c;
    xgl_polygon(g->c2, XGL_FACET_COLOR, &fct, NULL, (Xgl_usgn32)nl, g->pl);
}

/* The faces, each with the edges that show on it, then the other lines
   where no face hides them (as r_xwire.c's paint_all()). */
static void paint(ed_ogl *g)
{
    const ed_pbatch *pb = g->pb;
    const ed_lbatch *lb, *mesh = NULL;
    const ed_pface *d;
    const unsigned long *mr;
    Xgl_color fc, sel;
    double o[4 * MAXCUT];
    int i, j, k, e, n, m, np, under, cls;

    for (i = 0; i < g->nql && mesh == NULL; i++)
        if (g->ql[i].key != 0 && g->ql[i].key == pb->key)
            mesh = &g->ql[i];
    if (mesh != NULL)
        ed_pt_edges(g->pnt, mesh);
    col(g, ed_sw_rgb(ED_COL_SELECT), &sel);
    pen(g, g->c2, ed_sw_rgb(ED_COL_EDGE), -1, 1);
    np = ed_pt_count(g->pnt);
    for (k = 0; k < np; k++) {
        d = ed_pt_face(g->pnt, k);
        mr = pb->mrgb != NULL ? pb->mrgb + 2 * d->f : NULL;
        cls = pb->cls != NULL ? pb->cls[d->f] : 0;
        col(g, ed_sw_face_rgb(d->pl, d->back, cls, g->style, mr), &fc);
        paint_face(g, d, &fc, 0);
        if (picked(g, d->f))
            paint_face(g, d, &sel, 1);
        n = 0;
        if (mesh != NULL)
            for (e = ed_pt_edge1(g->pnt, k); e >= 0;
                 e = ed_pt_next(g->pnt, e))
                if (ed_pt_seg(g->pnt, mesh->e[2 * e], mesh->e[2 * e + 1],
                              o))
                    n = add_seg(g, n, o);
        send_segs(g, n);
    }
    /* in the order they came: what comes before the model's edges is
       drawn over by them (under) */
    for (i = 0, under = 1; i < g->nql; i++) {
        lb = &g->ql[i];
        pen(g, g->c2, ed_sw_rgb(lb->color), model_dash(lb->dash),
            lb->width);
        n = 0;
        if (lb == mesh) {
            under = 0;
            for (e = ed_pt_edge1(g->pnt, np); e >= 0;
                 e = ed_pt_next(g->pnt, e)) {
                m = ed_pt_line(g->pnt, lb->v[lb->e[2 * e]],
                               lb->v[lb->e[2 * e + 1]], 0, o, MAXCUT);
                for (j = 0; j < m; j++)
                    n = add_seg(g, n, o + 4 * j);
            }
        } else {
            for (e = 0; e < lb->ne; e++) {
                m = ed_pt_line(g->pnt, lb->v[lb->e[2 * e]],
                               lb->v[lb->e[2 * e + 1]], under, o, MAXCUT);
                for (j = 0; j < m; j++)
                    n = add_seg(g, n, o + 4 * j);
            }
        }
        send_segs(g, n);
    }
}

/* ---- the overlays -------------------------------------------------- */

static void ov_pen(ed_ogl *g, int color, int dash, int width)
{
    pen(g, g->c2, ed_sw_rgb(color),
        dash == ED_DASH_SOLID ? -1 : dash == ED_DASH_LONG ? LP_OV_LONG
        : dash == ED_DASH_SHORT ? LP_DASH : LP_OV_DOT, width);
}

/* the n points x y of q joined, and back to the first if closed */
static void ov_path(ed_ogl *g, const float *q, int n, int closed)
{
    Xgl_pt_list l;
    int i;

    room2(g, 0, n + 1);
    for (i = 0; i < n; i++) {
        g->p2[i].x = q[2 * i];
        g->p2[i].y = q[2 * i + 1];
    }
    if (closed)
        g->p2[n] = g->p2[0];
    l.pt_type = XGL_PT_F2D;
    l.bbox = NULL;
    l.num_pts = (Xgl_usgn32)(closed ? n + 1 : n);
    l.num_data_values = 0;
    l.pts.f2d = g->p2;
    xgl_multipolyline(g->c2, NULL, 1, &l);
}

/* n corners q about (cx, cy): filled in color, with an outline in the
   edges' color */
static void ov_shape(ed_ogl *g, int color, int cx, int cy, const float *q,
                     int n)
{
    Xgl_pt_list l;
    Xgl_facet fct;
    float p[24];
    int i;

    for (i = 0; i < n; i++) {
        p[2 * i] = (float)cx + q[2 * i];
        p[2 * i + 1] = (float)cy + q[2 * i + 1];
    }
    room2(g, 0, n + 1);
    for (i = 0; i < n; i++) {
        g->p2[i].x = p[2 * i];
        g->p2[i].y = p[2 * i + 1];
    }
    l.pt_type = XGL_PT_F2D;
    l.bbox = NULL;
    l.num_pts = (Xgl_usgn32)n;
    l.num_data_values = 0;
    l.pts.f2d = g->p2;
    col(g, ed_sw_rgb(color), &fct.color_facet.color);
    fill_by(g, 0);
    xgl_polygon(g->c2, XGL_FACET_COLOR, &fct, NULL, 1, &l);
    ov_pen(g, ED_COL_EDGE, ED_DASH_SOLID, 1);
    ov_path(g, p, n, 1);
}

static void ov_glyph(ed_ogl *g, const ed_oitem *o)
{
    static const float round[24] = {        /* a circle of radius 1 */
        1.0f, 0.0f, 0.866f, 0.5f, 0.5f, 0.866f, 0.0f, 1.0f, -0.5f, 0.866f,
        -0.866f, 0.5f, -1.0f, 0.0f, -0.866f, -0.5f, -0.5f, -0.866f,
        0.0f, -1.0f, 0.5f, -0.866f, 0.866f, -0.5f
    };
    float q[24], r = (float)ED_OV_RADIUS;
    int i;

    switch (o->shape) {
    case ED_GL_SQUARE:
        q[0] = q[6] = q[1] = q[3] = -r;
        q[2] = q[4] = q[5] = q[7] = r;
        ov_shape(g, o->color, o->x0, o->y0, q, 4);
        break;
    case ED_GL_DIAMOND:
        q[0] = q[4] = q[3] = q[7] = 0.0f;
        q[1] = q[6] = -r - 1.0f;
        q[2] = q[5] = r + 1.0f;
        ov_shape(g, o->color, o->x0, o->y0, q, 4);
        break;
    case ED_GL_CROSS:
        ov_pen(g, o->color, ED_DASH_SOLID, 2);
        q[0] = (float)o->x0 - r;
        q[1] = (float)o->y0 - r;
        q[2] = (float)o->x0 + r;
        q[3] = (float)o->y0 + r;
        ov_path(g, q, 2, 0);
        q[1] = (float)o->y0 + r;
        q[3] = (float)o->y0 - r;
        ov_path(g, q, 2, 0);
        break;
    default:
        for (i = 0; i < 24; i++)
            q[i] = round[i] * r;
        ov_shape(g, o->color, o->x0, o->y0, q, 12);
        break;
    }
}

/* o[0 .. n-1] on the frame, as ed_ov_draw() draws them with X (no
   texts yet) */
static void overlays(ed_ogl *g, const ed_oitem *o, int n)
{
    float q[8];
    int i;

    for (i = 0; i < n; i++) {
        if (o[i].kind == ED_OV_GLYPH) {
            ov_glyph(g, &o[i]);
            continue;
        }
        if (o[i].kind == ED_OV_TEXT)
            continue;
        ov_pen(g, o[i].color, o[i].dash, o[i].width);
        q[0] = (float)o[i].x0;
        q[1] = (float)o[i].y0;
        q[2] = (float)o[i].x1;
        q[3] = (float)o[i].y1;
        if (o[i].kind != ED_OV_RECT) {
            ov_path(g, q, 2, 0);
            continue;
        }
        q[3] = q[1];
        q[4] = q[2];
        q[5] = (float)o[i].y1;
        q[6] = q[0];
        q[7] = q[5];
        ov_path(g, q, 4, 1);
    }
}

/* ---- the picture --------------------------------------------------- */

void ed_og_end(ed_ogl *g, const ed_oitem *o, int n)
{
    if (g->state == IDLE)
        return;
    if (getenv("ETCHDOWN_XGLERR") != NULL)      /* (a test) */
        fprintf(stderr, "etchdown: XGL: %s, %.1f ms to end()\n",
                g->state == PAINT ? "painted" : "depth buffer",
                ed_time_ms() - g->t0);
    if (g->state == PAINT)
        paint(g);
    else if (g->state == DEPTH)
        xgl_context_flush(g->c3, XGL_FLUSH_BUFFERS);
    if (n > 0)
        overlays(g, o, n);
    if (getenv("ETCHDOWN_XGLERR") != NULL) {
        xgl_context_flush(g->c2, XGL_FLUSH_SYNCHRONIZE);
        fprintf(stderr, "etchdown: XGL: %.1f ms drawn\n",
                ed_time_ms() - g->t0);
    }
    g->state = IDLE;
    g->pb = g->sel = NULL;
    g->nql = 0;
    if (g->nbuf > 1) {
        /* show it: the buffers switch, nothing is cleared */
        xgl_object_set(g->c2, XGL_CTX_NEW_FRAME_ACTION,
                       XGL_CTX_NEW_FRAME_SWITCH_BUFFER, NULL);
        xgl_context_new_frame(g->c2);
        xgl_object_set(g->c2, XGL_CTX_NEW_FRAME_ACTION,
                       XGL_CTX_NEW_FRAME_CLEAR, NULL);
    }
    xgl_context_flush(g->c2, XGL_FLUSH_BUFFERS);
}

int ed_og_read(ed_ogl *g, int x, int y, int w, int h, unsigned char *rgb)
{
    ED_UNUSED(g);
    ED_UNUSED(x);
    ED_UNUSED(y);
    ED_UNUSED(w);
    ED_UNUSED(h);
    ED_UNUSED(rgb);
    return 0;
}

#else /* no XGL: r_ogl.c or r_igl.c has these calls */

extern int ed_xg_none;

#endif
