/*
 * r_pex.c - the model layer drawn by PEX 5.1 (see r_pex.h).
 *
 * The view: PEX's orientation matrix is the camera's view matrix, and
 * its mapping matrix makes the same projection as camera.c, into an NPC
 * box as wide as 1 and as high as h / w.  Depth in NPC grows toward the
 * eye.  All is drawn through view 1.  A face is drawn behind its place
 * by what it slopes, and the lines a little nearer to the eye, the
 * edges most (glview.h), so that a face's own edges show on it.  Faces
 * are culled and colored here (r_soft.c's colors); PEX transforms,
 * clips, fills and tests depth.
 */
#include <string.h>
#include <math.h>
#include "port/ed_port.h"
#include "render/r_pex.h"

#ifndef ED_HAVE_PEX

VisualID ed_px_visual(Display *dpy, int scr, int mindepth)
{
    ED_UNUSED(dpy);
    ED_UNUSED(scr);
    ED_UNUSED(mindepth);
    return 0;
}

ed_pex *ed_px_open(Display *dpy, Window win, Visual *vis, char *why,
                   size_t n)
{
    ED_UNUSED(dpy);
    ED_UNUSED(win);
    ED_UNUSED(vis);
    ed_strlcpy(why, "built without PEX", n);
    return NULL;
}

int ed_px_load(char *why, size_t n)
{
    ed_strlcpy(why, "built without PEX", n);
    return 0;
}

int ed_px_there(void)
{
    return 0;
}

const char *ed_px_name(const ed_pex *p)
{
    ED_UNUSED(p);
    return "";
}

void ed_px_info(ed_pex *p, ed_sbuf *b)
{
    ED_UNUSED(p);
    ED_UNUSED(b);
}

Drawable ed_px_target(const ed_pex *p)
{
    ED_UNUSED(p);
    return None;
}

void ed_px_begin(ed_pex *p, const ed_camera *c, int style)
{
    ED_UNUSED(p);
    ED_UNUSED(c);
    ED_UNUSED(style);
}

void ed_px_faces(ed_pex *p, const ed_pbatch *pb)
{
    ED_UNUSED(p);
    ED_UNUSED(pb);
}

void ed_px_polys(ed_pex *p, const ed_pbatch *pb)
{
    ED_UNUSED(p);
    ED_UNUSED(pb);
}

int ed_px_lines(ed_pex *p, const ed_lbatch *lb, int (*poll)(void *),
                void *arg)
{
    ED_UNUSED(p);
    ED_UNUSED(lb);
    ED_UNUSED(poll);
    ED_UNUSED(arg);
    return 1;
}

void ed_px_end(ed_pex *p)
{
    ED_UNUSED(p);
}

void ed_px_show(ed_pex *p)
{
    ED_UNUSED(p);
}

void ed_px_close(ed_pex *p)
{
    ED_UNUSED(p);
}

#else /* ED_HAVE_PEX */

#include <X11/Xutil.h>
#ifdef ED_DL
/* HP-UX 10.20 and 11.x: PEXlib.h makes most output calls macros that go
   through the library's own tables: the functions, for dl_pex.h */
#define HPPEX_PROCEDURES
#endif
#include <X11/PEX5/PEXlib.h>
#include <X11/extensions/multibuf.h>
#include "render/r_soft.h"
#include "render/glview.h"

/* PEXlib loaded at run time (dl_pex.h): from here on each PEX name is
   a pointer, good once bound() said yes. */
#ifdef ED_DL
#include "render/dl_pex.h"

static int  dl_state;           /* 1: loaded, -1: it can't be */
static char dl_err[200];

int ed_px_load(char *why, size_t n)
{
    if (dl_state == 0)
        dl_state = ed_dl_bind(dl_px_libs, dl_px_names, dl_px_offs, &dl_px,
                              dl_err, sizeof dl_err) ? 1 : -1;
    if (dl_state < 0 && why != NULL)
        ed_strlcpy(why, dl_err, n);
    return dl_state > 0;
}

int ed_px_there(void)
{
    return ed_dl_there(dl_px_libs);
}

static int bound(char *why, size_t n)
{
#ifdef ED_DL_EARLY
    if (dl_state == 0) {        /* too late, with the display open */
        if (why != NULL)
            ed_strlcpy(why, "PEX was not loaded at the start", n);
        return 0;
    }
#endif
    return ed_px_load(why, n);
}
#else

int ed_px_load(char *why, size_t n)
{
    ED_UNUSED(why);
    ED_UNUSED(n);
    return 1;                   /* linked with it */
}

int ed_px_there(void)
{
    return 1;
}
#endif

#define CHUNK 1024              /* edges per PEX request (and poll) */

enum { IDLE, BEGUN, DRAWING };

struct ed_pex {
    Display         *dpy;
    Window           win;
    Multibuffer      mb[2];     /* [back] is hidden: we draw there */
    int              back;
    PEXRenderer      rdr;
    PEXLookupTable   views;
    int              hatch;     /* a hatch style; 0: none */
    int              transp;    /* the server draws see-through faces */
    int              looked;    /* look(): looked; 2: could not look */
    int              fixc, fixr; /* copy column 1, row 1 to 0 (edge()) */
    GC               gc;        /* ... with this */
    int              w, h;      /* the renderer's NPC box is for */
    const ed_camera *cam;
    int              style;
    int              state;
    int              nfaces;    /* faces() calls this frame */
    int              among;     /* the eye is inside a solid: no culling */
    double           nz;        /* the near plane */
    ed_gvcut        *cut;
    ed_gvframe       fr;        /* depths, and what can't show */
    PEXCoord        *pt;        /* points of one polygon or edge chunk */
    int              cappt;
    PEXVertexRGB    *vc;        /* ... with colors (smooth faces) */
    int              capvc;
    PEXListOfVertex *lv;        /* its loops or edges */
    int              caplv;
    char             name[80];
};

static Display          *init_dpy;
static PEXExtensionInfo *init_info;
static int               px_err;

static int trap(Display *dpy, XErrorEvent *ev)
{
    ED_UNUSED(dpy);
    ED_UNUSED(ev);
    px_err = 1;
    return 0;
}

/* PEX and MBX on dpy: PEX's description, or NULL */
static PEXExtensionInfo *pex_init(Display *dpy)
{
    PEXExtensionInfo *info = NULL;
    char err[256];
    int op, ev, er;

    if (dpy == init_dpy)
        return init_info;
#ifdef ED_DL
    if (!bound(NULL, 0))
        return NULL;
#endif
    if (!XQueryExtension(dpy, "X3D-PEX", &op, &ev, &er) ||
        !XmbufQueryExtension(dpy, &ev, &er))
        return NULL;
    if (PEXInitialize(dpy, &info, (int)sizeof err, err) != 0)
        return NULL;
    init_dpy = dpy;
    init_info = info;
    return info;
}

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

VisualID ed_px_visual(Display *dpy, int scr, int mindepth)
{
    PEXRenderingTarget *t = NULL;
    unsigned long n = 0, i;
    VisualID id = 0, vid;
    int cls, depth, best = mindepth - 1;

    cls = vis_class(dpy, XVisualIDFromVisual(DefaultVisual(dpy, scr)),
                    &depth);
    if (cls == TrueColor || cls == DirectColor || pex_init(dpy) == NULL)
        return 0;
    if (!PEXMatchRenderingTargets(dpy, RootWindow(dpy, scr), 0,
                                  PEXBufferDrawable, NULL, 64, &n, &t))
        return 0;
    for (i = 0; i < n; i++) {
        vid = XVisualIDFromVisual(t[i].visual);
        if (vis_class(dpy, vid, &depth) == TrueColor && depth > best) {
            best = depth;
            id = vid;
        }
    }
    if (t != NULL)
        XFree((char *)t);
    return id;
}

/* 1: PEX draws see-through faces here (HP's: a screen door, as
   r_soft.c's checkerboard) */
static int find_transp(Display *dpy, Drawable d)
{
    unsigned short id = PEXIDTransparencySupported;
    PEXImpDepConstant *v = NULL;
    int t = 0;

    if (!PEXGetImpDepConstants(dpy, d, 1, &id, &v))
        return 0;
    if (v != NULL) {
        t = v[0].integer != 0;
        XFree((char *)v);
    }
    return t;
}

/* the first hatch style PEX has here; 0: none */
static int find_hatch(Display *dpy, Drawable d)
{
    int et = PEXETHatchStyle, h = 0;
    unsigned long *cnt = NULL;
    PEXEnumTypeDesc *info = NULL;

    if (!PEXGetEnumTypeInfo(dpy, d, 1, &et, PEXETIndex, &cnt, &info))
        return 0;
    if (cnt != NULL && cnt[0] > 0 && info != NULL)
        h = info[0].index;
    PEXFreeEnumInfo(1, cnt, info);
    return h;
}

static void free_px(ed_pex *p)
{
    if (p->rdr != 0)
        PEXFreeRenderer(p->dpy, p->rdr);
    if (p->views != 0)
        PEXFreeLookupTable(p->dpy, p->views);
    if (p->gc != 0)
        XFreeGC(p->dpy, p->gc);
    if (p->mb[0] != 0)
        XmbufDestroyBuffers(p->dpy, p->win);
    ed_free(p->pt);
    ed_free(p->vc);
    ed_free(p->lv);
    ed_gv_cut_free(p->cut);
    ed_gv_frame_free(&p->fr);
    ed_free(p);
}

#define FEW_PLANES 12            /* below this depth: draws() looks */

/* Does PEX draw in the hidden buffer?  0: no.  1: yes, or it can't be
   told.  On a board with too few planes for it, HP's PEXlib prints "HP
   Graphics internal error 34: Not enough frame buffer planes" at the
   first PEXBeginRendering and goes on: no X error comes, nothing is
   drawn, and the viewport shows what was in the buffers.  So draw a
   white area on black and look; X's own white tells whether a look
   shows what is there. */
static int draws(ed_pex *p, Visual *vis)
{
    XWindowAttributes wa;
    XImage *im;
    PEXCoord pt[4];
    PEXColor c;
    GC gc;
    unsigned long white = vis->red_mask | vis->green_mask | vis->blue_mask;
    unsigned long got = 0;
    int x, y, ok;

    if (!XGetWindowAttributes(p->dpy, p->win, &wa) || wa.width < 8 ||
        wa.height < 8)
        return 1;
    x = wa.width / 2;
    y = wa.height / 2;
    gc = XCreateGC(p->dpy, p->mb[1], 0, NULL);
    XSetForeground(p->dpy, gc, 0UL);
    XFillRectangle(p->dpy, p->mb[1], gc, 0, 0, (unsigned)wa.width,
                   (unsigned)wa.height);
    /* view 0, as it is at first: x, y, z from 0 to 1 are the buffer */
    PEXBeginRendering(p->dpy, p->mb[1], p->rdr);
    PEXSetInteriorStyle(p->dpy, p->rdr, PEXOCRender, PEXInteriorStyleSolid);
    c.rgb.red = c.rgb.green = c.rgb.blue = 1.0f;
    PEXSetSurfaceColor(p->dpy, p->rdr, PEXOCRender, PEXColorTypeRGB, &c);
    pt[0].x = pt[3].x = pt[0].y = pt[1].y = 0.1f;
    pt[1].x = pt[2].x = pt[2].y = pt[3].y = 0.9f;
    pt[0].z = pt[1].z = pt[2].z = pt[3].z = 0.5f;
    PEXFillArea(p->dpy, p->rdr, PEXOCRender, PEXShapeConvex, True, 4, pt);
    PEXEndRendering(p->dpy, p->rdr, True);
    XSync(p->dpy, False);
    im = px_err ? NULL : XGetImage(p->dpy, p->mb[1], x, y, 1, 1, AllPlanes,
                                   ZPixmap);
    ok = im != NULL && !px_err;
    if (ok)
        got = XGetPixel(im, 0, 0);
    if (im != NULL)
        XDestroyImage(im);
    if (ok && got == 0UL) {
        /* black still: is that what a look gives for X's white too? */
        XSetForeground(p->dpy, gc, white);
        XFillRectangle(p->dpy, p->mb[1], gc, x, y, 1, 1);
        XSync(p->dpy, False);
        im = XGetImage(p->dpy, p->mb[1], x, y, 1, 1, AllPlanes, ZPixmap);
        ok = im != NULL && !px_err && XGetPixel(im, 0, 0) == white;
        if (im != NULL)
            XDestroyImage(im);
        ok = !ok;               /* white: the look is good, PEX is not */
    } else {
        ok = 1;
    }
    XSetForeground(p->dpy, gc, 0UL);
    XFillRectangle(p->dpy, p->mb[1], gc, 0, 0, (unsigned)wa.width,
                   (unsigned)wa.height);
    XFreeGC(p->dpy, gc);
    XSync(p->dpy, False);
    px_err = 0;                 /* an X error here: it can't be told */
    return ok;
}

ed_pex *ed_px_open(Display *dpy, Window win, Visual *vis, char *why,
                   size_t n)
{
    PEXExtensionInfo *info = pex_init(dpy);
    PEXRenderingTarget *t = NULL;
    PEXRendererAttributes ra;
    unsigned long nt = 0;
    int (*old)(Display *, XErrorEvent *);
    int depth = 0;
    ed_pex *p;

#ifdef ED_DL
    if (!bound(why, n))
        return NULL;
#endif
    if (info == NULL) {
        ed_strlcpy(why, "no PEX or no MBX on the display", n);
        return NULL;
    }
    if (vis_class(dpy, XVisualIDFromVisual(vis), &depth) != TrueColor) {
        ed_strlcpy(why, "the viewport is not TrueColor", n);
        return NULL;
    }
    if (!PEXMatchRenderingTargets(dpy, win, depth, PEXBufferDrawable, vis,
                                  1, &nt, &t) || nt < 1) {
        if (t != NULL)
            XFree((char *)t);
        ed_strlcpy(why, "PEX does not draw in this visual", n);
        return NULL;
    }
    XFree((char *)t);

    p = (ed_pex *)ed_calloc(1, sizeof *p);
    p->cut = ed_gv_cut_create();
    p->dpy = dpy;
    p->win = win;
    p->back = 1;
    XSync(dpy, False);
    px_err = 0;
    old = XSetErrorHandler(trap);
    if (XmbufCreateBuffers(dpy, win, 2, MultibufferUpdateActionUndefined,
                           MultibufferUpdateHintFrequent, p->mb) < 2)
        px_err = 1;
    if (!px_err) {
        p->views = PEXCreateLookupTable(dpy, win, PEXLUTView);
        memset(&ra, 0, sizeof ra);
        ra.view_table = p->views;
        ra.hlhsr_mode = PEXHLHSRZBuffer;
        ra.clear_image = False;         /* the sky is drawn first */
        ra.clear_z = True;
        p->rdr = PEXCreateRenderer(dpy, p->mb[1], PEXRAViewTable |
                                   PEXRAHLHSRMode | PEXRAClearImage |
                                   PEXRAClearZ, &ra);
        XSync(dpy, False);
    }
    if (!px_err) {
        p->hatch = find_hatch(dpy, p->mb[1]);
        p->transp = find_transp(dpy, p->mb[1]);
    }
    XSync(dpy, False);
    if (!px_err && depth < FEW_PLANES && !draws(p, vis))
        px_err = 2;
    XSetErrorHandler(old);
    if (px_err) {
        free_px(p);
        ed_strlcpy(why, px_err == 2 ? "PEX draws nothing in the viewport"
                                    : "PEX could not draw in the viewport",
                   n);
        return NULL;
    }
    ed_snprintf(p->name, sizeof p->name, "PEX %d.%d (%s)",
                (int)info->major_version, (int)info->minor_version,
                info->vendor_name != NULL ? info->vendor_name : "");
    return p;
}

const char *ed_px_name(const ed_pex *p)
{
    return p->name;
}

/* ---- Debug > Graphics Info ------------------------------------------ */

#define ROW "  %-24s "

void ed_px_info(ed_pex *p, ed_sbuf *b)
{
    static const struct {
        unsigned short id;
        int            yesno;
        const char    *name;
    } k[] = {
        { PEXIDDoubleBufferingSupported, 1, "Double Buffering" },
        { PEXIDTransparencySupported, 1, "Transparency" },
        { PEXIDDitheringSupported, 1, "Dithering" },
        { PEXIDBestColorApprox, 0, "Best Color Approx" },
        { PEXIDMaxNonAmbientLights, 0, "Max Lights" },
        { PEXIDMaxModelClipPlanes, 0, "Max Clip Planes" },
        { PEXIDMaxNameSetNames, 0, "Max Name Set Names" },
        { PEXIDMaxNURBOrder, 0, "Max NURB Order" },
        { PEXIDMaxTrimCurveOrder, 0, "Max Trim Curve Order" },
        { PEXIDMinLineWidth, 0, "Min Line Width" },
        { PEXIDNominalLineWidth, 0, "Nominal Line Width" },
        { PEXIDMaxLineWidth, 0, "Max Line Width" },
        { PEXIDNumSupportedLineWidths, 0, "Line Widths" },
        { PEXIDMaxEdgeWidth, 0, "Max Edge Width" },
        { PEXIDMaxMarkerSize, 0, "Max Marker Size" },
        { PEXIDMaxHitsEventSupported, 1, "Max Hits Event" }
    };
    static const struct {
        int         et;
        const char *name;
    } e[] = {
        { PEXETHLHSRMode, "HLHSR Modes" },
        { PEXETLightType, "Light Types" },
        { PEXETReflectionModel, "Reflection Models" },
        { PEXETSurfaceInterpMethod, "Surface Interp" },
        { PEXETInteriorStyle, "Interior Styles" },
        { PEXETHatchStyle, "Hatch Styles" },
        { PEXETLineType, "Line Types" },
        { PEXETColorType, "Color Types" },
        { PEXETColorApproxType, "Color Approx Types" },
        { PEXETRenderingColorModel, "Rendering Color Models" },
        { PEXETFloatFormat, "Float Formats" }
    };
    PEXExtensionInfo *info = pex_init(p->dpy);
    PEXRenderingTarget *t = NULL;
    PEXImpDepConstant *v;
    PEXEnumTypeDesc *d;
    unsigned long *cnt, nt = 0, j;
    int (*old)(Display *, XErrorEvent *);
    int i, et, depth;

    ed_sb_add(b, "PEX\n");
    if (info != NULL) {
        ed_sb_printf(b, ROW "%d.%d\n", "PEX Version",
                     (int)info->major_version, (int)info->minor_version);
        ed_sb_printf(b, ROW "%s\n", "Vendor",
                     info->vendor_name != NULL ? info->vendor_name : "");
        ed_sb_printf(b, ROW "%lu\n", "Release", info->release);
        /* the low 16 bits; none set: all of PEX */
        ed_sb_printf(b, ROW "%s%s%s%s\n", "Subset",
                     (info->subset_info & 0xffff) ==
                     PEXCompleteImplementation ? "complete" : "",
                     info->subset_info & PEXImmediateMode
                     ? "immediate mode; " : "",
                     info->subset_info & PEXWorkstationOnly
                     ? "PHIGS workstation; " : "",
                     info->subset_info & PEXStructureMode
                     ? "structure mode" : "");
        ed_sb_printf(b, ROW "%d, events from %d, errors from %d\n",
                     "Major Opcode", info->major_opcode, info->first_event,
                     info->first_error);
    }
    ed_sb_printf(b, ROW "0x%lx, %d x %d\n", "Window",
                 (unsigned long)p->win, p->w, p->h);
    ed_sb_add(b, "  EtchDown's use of it\n");
    ed_sb_printf(b, ROW "%s\n", "Frames into",
                 "a hidden buffer (Multi-Buffering), then shown");
    ed_sb_printf(b, ROW "%s\n", "Hidden Surfaces", "ZBuffer");
    ed_sb_printf(b, ROW "%s\n", "See-through Faces",
                 p->transp ? "PEX draws them" : "a hatch, or solid");
    ed_sb_printf(b, ROW "%d\n", "Hatch Style", p->hatch);
    ed_sb_printf(b, ROW "%s\n", "Column 0, Row 0",
                 p->fixc || p->fixr ? "the depth test skips them: copied"
                 : p->looked == 1 ? "drawn" : "not looked at");

    XSync(p->dpy, False);
    px_err = 0;
    old = XSetErrorHandler(trap);
    ed_sb_add(b, "  What this server's PEX has\n");
    for (i = 0; i < (int)(sizeof k / sizeof k[0]); i++) {
        unsigned short id = k[i].id;

        v = NULL;
        if (PEXGetImpDepConstants(p->dpy, p->mb[1], 1, &id, &v) &&
            v != NULL) {
            if (k[i].yesno)
                ed_sb_printf(b, ROW "%s\n", k[i].name,
                             v[0].integer != 0 ? "Yes" : "No");
            else
                ed_sb_printf(b, ROW "%lu\n", k[i].name, v[0].integer);
            XFree((char *)v);
        }
    }
    for (i = 0; i < (int)(sizeof e / sizeof e[0]); i++) {
        et = e[i].et;
        cnt = NULL;
        d = NULL;
        if (!PEXGetEnumTypeInfo(p->dpy, p->mb[1], 1, &et, PEXETMnemonic,
                                &cnt, &d))
            continue;
        ed_sb_printf(b, ROW, e[i].name);
        for (j = 0; cnt != NULL && d != NULL && j < cnt[0]; j++)
            ed_sb_printf(b, "%s%s", j > 0 ? ", " : "",
                         d[j].descriptor != NULL ? d[j].descriptor : "?");
        ed_sb_add(b, "\n");
        PEXFreeEnumInfo(1, cnt, d);
    }
    /* the visuals PEX draws in, into buffers as here */
    if (PEXMatchRenderingTargets(p->dpy, p->win, 0, PEXBufferDrawable,
                                 NULL, 32, &nt, &t) && t != NULL) {
        ed_sb_printf(b, ROW, "Draws in Visuals");
        for (j = 0; j < nt; j++) {
            depth = t[j].depth;
            ed_sb_printf(b, "%s0x%lx (%d-bit)", j > 0 ? ", " : "",
                         (unsigned long)XVisualIDFromVisual(t[j].visual),
                         depth);
        }
        ed_sb_add(b, "\n");
    }
    if (t != NULL)
        XFree((char *)t);
    XSync(p->dpy, False);
    XSetErrorHandler(old);
}

Drawable ed_px_target(const ed_pex *p)
{
    return p->mb[p->back];
}

void ed_px_close(ed_pex *p)
{
    if (p == NULL)
        return;
    if (p->state == DRAWING)
        PEXEndRendering(p->dpy, p->rdr, False);
    free_px(p);
}

/* ---- the view ------------------------------------------------------ */

/* The renderer's NPC box: the view's shape.  Its sides go to the
   CENTERS of the window's first and last pixels (PEX's device
   coordinates end at width - 1), so it is half a pixel smaller than
   the picture all around: a pixel of the camera is a pixel of the
   window then.  (With all of the picture in it the picture was w - 1
   pixels wide, and the faces, cut at the centers of the pixels at the
   sides, did not reach the last column.) */
static void set_size(ed_pex *p, int w, int h)
{
    PEXRendererAttributes ra;
    float d = 0.5f / (float)w;

    if (w == p->w && h == p->h)
        return;
    p->w = w;
    p->h = h;
    memset(&ra, 0, sizeof ra);
    ra.npc_subvolume.min.x = d;
    ra.npc_subvolume.min.y = d;
    ra.npc_subvolume.max.x = 1.0f - d;
    ra.npc_subvolume.max.y = (float)h / (float)w - d;
    ra.npc_subvolume.max.z = 1.0;
    PEXChangeRenderer(p->dpy, p->rdr, PEXRANPCSubVolume, &ra);
}

/* view 1, for depths nz .. fz (perspective: nz .. ed_gv_far()) */
static void set_view(ed_pex *p, double nz, double fz)
{
    const ed_camera *c = p->cam;
    PEXViewEntry ve;
    double m[4][4];
    int i, j;

    memset(&ve, 0, sizeof ve);
    ve.clip_flags = PEXClippingAll;
    ve.clip_limits.max.x = 1.0;
    ve.clip_limits.max.y = (float)c->h / (float)c->w;
    ve.clip_limits.max.z = 1.0;
    ed_gv_npc(c, nz, fz, m);
    for (i = 0; i < 4; i++)
        for (j = 0; j < 4; j++) {
            ve.orientation[i][j] = (float)c->view.m[i][j];
            ve.mapping[i][j] = (float)m[i][j];
        }
    PEXSetTableEntries(p->dpy, p->views, 1, 1, PEXLUTView,
                       (PEXPointer)&ve);
}

/* Start drawing, with a depth range that fits the first faces (pb, or
   NULL for none). */
static void start(ed_pex *p, const ed_pbatch *pb)
{
    const ed_camera *c = p->cam;
    double nz, fz;

    p->among = ed_gv_frame(&p->fr, c, pb, &nz, &fz);
    p->nz = nz;
    set_size(p, c->w, c->h);
    set_view(p, nz, fz);
    PEXBeginRendering(p->dpy, p->mb[p->back], p->rdr);
    PEXSetViewIndex(p->dpy, p->rdr, PEXOCRender, 1);
    PEXSetInteriorStyle(p->dpy, p->rdr, PEXOCRender, PEXInteriorStyleSolid);
    PEXSetReflectionModel(p->dpy, p->rdr, PEXOCRender,
                          PEXReflectionNone);
    PEXSetSurfaceInterpMethod(p->dpy, p->rdr, PEXOCRender,
                              PEXSurfaceInterpColor);
    p->state = DRAWING;
}

/* a pixel of the hidden buffer; 0 with *ok cleared if it can't be had */
static unsigned long pixel(ed_pex *p, int x, int y, int *ok)
{
    XImage *im;
    unsigned long v = 0;

    im = px_err ? NULL : XGetImage(p->dpy, p->mb[p->back], x, y, 1, 1,
                                   AllPlanes, ZPixmap);
    if (im == NULL || px_err)
        *ok = 0;
    else
        v = XGetPixel(im, 0, 0);
    if (im != NULL)
        XDestroyImage(im);
    return v;
}

/* Does the depth test leave the window's first column or its top row
   out (fixc, fixr)?  HP's software z-buffer (HP-UX 9, the 712's 8-bit
   board) does, for faces, though the NPC box takes them in: the same
   face without the depth test, and lines with it, are drawn there.
   So fill all of the box with the test, and look; where it is left
   out, edge() copies the next column or row into it after each frame.
   Done at the first frame: the window shows by then.  w x h: the
   view. */
static void look(ed_pex *p, int w, int h)
{
    XGCValues gv;
    PEXViewEntry ve;
    PEXCoord pt[4];
    PEXColor c;
    Drawable d = p->mb[p->back];
    unsigned long mid, c0, c1, r0, r1;
    int (*old)(Display *, XErrorEvent *);
    int i, ok = 1;
    float top = (float)h / (float)w;

    if (w < 8 || h < 8)
        return;                 /* the next frame */
    p->looked = 2;
    gv.graphics_exposures = False;
    if (p->gc == 0)
        p->gc = XCreateGC(p->dpy, d, GCGraphicsExposures, &gv);
    set_size(p, w, h);
    memset(&ve, 0, sizeof ve);
    ve.clip_flags = PEXClippingAll;
    ve.clip_limits.max.x = 1.0f;
    ve.clip_limits.max.y = top;
    ve.clip_limits.max.z = 1.0f;
    for (i = 0; i < 4; i++)
        ve.orientation[i][i] = ve.mapping[i][i] = 1.0f;
    XSync(p->dpy, False);
    px_err = 0;
    old = XSetErrorHandler(trap);
    PEXSetTableEntries(p->dpy, p->views, 1, 1, PEXLUTView,
                       (PEXPointer)&ve);
    XSetForeground(p->dpy, p->gc, 0UL);
    XFillRectangle(p->dpy, d, p->gc, 0, 0, (unsigned)w, (unsigned)h);
    PEXBeginRendering(p->dpy, d, p->rdr);
    PEXSetViewIndex(p->dpy, p->rdr, PEXOCRender, 1);
    PEXSetInteriorStyle(p->dpy, p->rdr, PEXOCRender, PEXInteriorStyleSolid);
    c.rgb.red = c.rgb.green = c.rgb.blue = 1.0f;
    PEXSetSurfaceColor(p->dpy, p->rdr, PEXOCRender, PEXColorTypeRGB, &c);
    pt[0].x = pt[3].x = pt[0].y = pt[1].y = -0.25f;
    pt[1].x = pt[2].x = 1.25f;
    pt[2].y = pt[3].y = top + 0.25f;
    pt[0].z = pt[1].z = pt[2].z = pt[3].z = 0.5f;
    PEXFillArea(p->dpy, p->rdr, PEXOCRender, PEXShapeConvex, True, 4, pt);
    PEXEndRendering(p->dpy, p->rdr, True);
    XSync(p->dpy, False);
    mid = pixel(p, w / 2, h / 2, &ok);
    c0 = pixel(p, 0, h / 2, &ok);
    c1 = pixel(p, 1, h / 2, &ok);
    r0 = pixel(p, w / 2, 0, &ok);
    r1 = pixel(p, w / 2, 1, &ok);
    XSetErrorHandler(old);
    px_err = 0;
    if (!ok || mid == 0UL)
        return;
    p->looked = 1;
    p->fixc = c1 == mid && c0 != mid;
    p->fixr = r1 == mid && r0 != mid;
}

/* after a frame: what look() found left out, from the next column and
   row */
static void edge(ed_pex *p)
{
    Drawable d = p->mb[p->back];

    if (p->fixc)
        XCopyArea(p->dpy, d, d, p->gc, 1, 0, 1, (unsigned)p->h, 0, 0);
    if (p->fixr)
        XCopyArea(p->dpy, d, d, p->gc, 0, 1, (unsigned)p->w, 1, 0, 0);
}

void ed_px_begin(ed_pex *p, const ed_camera *c, int style)
{
    if (p->state == DRAWING)
        PEXEndRendering(p->dpy, p->rdr, False);
    if (!p->looked)
        look(p, c->w, c->h);    /* before the sky goes in */
    p->cam = c;
    p->style = style;
    p->nfaces = 0;
    p->state = BEGUN;
}

void ed_px_end(ed_pex *p)
{
    if (p->state == DRAWING) {
        PEXEndRendering(p->dpy, p->rdr, True);
        edge(p);
    }
    p->state = IDLE;
}

void ed_px_show(ed_pex *p)
{
    XmbufDisplayBuffers(p->dpy, 1, &p->mb[p->back], 0, 0);
    p->back = 1 - p->back;
}

/* ---- faces --------------------------------------------------------- */

static void rgbf(unsigned long rgb, PEXColorRGB *out)
{
    out->red = (float)((rgb >> 16) & 0xFF) / 255.0f;
    out->green = (float)((rgb >> 8) & 0xFF) / 255.0f;
    out->blue = (float)(rgb & 0xFF) / 255.0f;
}

static void grow(ed_pex *p, int npt, int nlv, int color)
{
    if (color && npt > p->capvc) {
        p->capvc = npt + npt / 2 + 64;
        ed_free(p->vc);
        p->vc = (PEXVertexRGB *)ed_malloc((size_t)p->capvc *
                                          sizeof *p->vc);
    } else if (!color && npt > p->cappt) {
        p->cappt = npt + npt / 2 + 64;
        ed_free(p->pt);
        p->pt = (PEXCoord *)ed_malloc((size_t)p->cappt * sizeof *p->pt);
    }
    if (nlv > p->caplv) {
        p->caplv = nlv + nlv / 2 + 16;
        ed_free(p->lv);
        p->lv = (PEXListOfVertex *)ed_malloc((size_t)p->caplv *
                                             sizeof *p->lv);
    }
}

/* Send polygon p (loops from k0, indices from off0, planes wp and pl):
   with facet color fc, or (fc NULL) a color at each corner from the
   normals vn, or (both NULL) the current surface color.  hatch: it is
   hatching on a face. */
static void send_poly(ed_pex *px, const ed_pbatch *pb, int p, int k0,
                      int off0, const double *wp, const double *pl,
                      int hatch, PEXFacetData *fc, int smooth,
                      const unsigned long *mr, int back, int cls)
{
    const ed_camera *c = px->cam;
    const ed_pbatch *cut;
    PEXFacetData none;
    double n[3], push;
    const double *vn;
    int nl = pb->nloop[p], l, i, cnt, at = 0, nidx = 0, shape;

    if (ed_gv_nearer(&px->fr, pb->v, pb->idx + off0, pb->llen[k0])) {
        cut = ed_gv_cut(px->cut, c, px->nz, pb, p, k0, off0, smooth);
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
    grow(px, nidx, nl, smooth);
    push = ed_gv_push(&px->fr, pl, pb->v, pb->idx + off0, pb->llen[k0]);
    if (hatch)
        push = ed_gv_hatch(&px->fr, push);
    for (l = 0; l < nl; l++) {
        cnt = pb->llen[k0 + l];
        px->lv[l].count = (unsigned long)cnt;
        if (!smooth) {
            px->lv[l].vertices.no_data = px->pt + at;
            ed_gv_pushn(&px->fr, push, pb->v, pb->idx + off0 + at, cnt,
                        &px->pt[at].x, sizeof px->pt[0]);
            at += cnt;
            continue;
        }
        px->lv[l].vertices.rgb = px->vc + at;
        ed_gv_pushn(&px->fr, push, pb->v, pb->idx + off0 + at, cnt,
                    &px->vc[at].point.x, sizeof px->vc[0]);
        for (i = 0; i < cnt; i++, at++) {
            vn = pb->vn + 3 * (off0 + at);
            n[0] = vn[0] * c->right.x + vn[1] * c->right.y +
                   vn[2] * c->right.z;
            n[1] = vn[0] * c->up.x + vn[1] * c->up.y + vn[2] * c->up.z;
            n[2] = vn[0] * c->fwd.x + vn[1] * c->fwd.y + vn[2] * c->fwd.z;
            rgbf(ed_sw_corner_rgb(n, back, cls, px->style, mr),
                 &px->vc[at].rgb);
        }
    }
    shape = nl == 1 && ed_gv_shape(&px->fr, pb, p, pb->idx + off0, nidx, wp)
            ? PEXShapeConvex : PEXShapeNonConvex;
    memset(&none, 0, sizeof none);
    PEXFillAreaSetWithData(px->dpy, px->rdr, PEXOCRender, shape, True,
                           nl > 1 ? PEXContourNested : PEXContourDisjoint,
                           fc != NULL ? PEXGAColor : PEXGANone,
                           smooth ? PEXGAColor : PEXGANone,
                           PEXColorTypeRGB, (unsigned int)nl,
                           fc != NULL ? fc : &none, px->lv);
}

/* see-through faces from here on: 0.5 of the light passes, or none */
static void see_through(ed_pex *px, double t)
{
    PEXReflectionAttributes ra;

    memset(&ra, 0, sizeof ra);
    ra.ambient = ra.diffuse = 1.0f;
    ra.transmission = (float)t;
    ra.specular_color.type = PEXColorTypeRGB;
    PEXSetReflectionAttributes(px->dpy, px->rdr, PEXOCRender, &ra);
}

/* the scale figure (a later faces() of the frame): see-through, else
   hatched; each polygon in its own color, so the model shows through */
static void more_faces(ed_pex *px, const ed_pbatch *pb)
{
    PEXFacetData fc;
    double wp[4], pl[4];
    int p, l, k = 0, off = 0, k0, off0;

    if (px->transp) {
        see_through(px, 0.5);
    } else if (px->hatch != 0) {
        PEXSetInteriorStyle(px->dpy, px->rdr, PEXOCRender,
                            PEXInteriorStyleHatch);
        PEXSetInteriorStyleIndex(px->dpy, px->rdr, PEXOCRender,
                                 px->hatch);
    } else {
        return;
    }
    for (p = 0; p < pb->np; p++) {
        k0 = k;
        off0 = off;
        for (l = 0; l < pb->nloop[p]; l++, k++)
            off += pb->llen[k];
        if (!ed_gv_plane(px->cam, pb, p, k0, off0, wp, pl))
            continue;
        rgbf(px->style == ED_STYLE_HIDDEN || pb->rgb == NULL ? 0xFFFFFFUL
                                                             : pb->rgb[p],
             &fc.rgb);
        send_poly(px, pb, p, k0, off0, wp, pl, 0, &fc, 0, NULL, 0, 0);
    }
    if (px->transp)
        see_through(px, 0.0);
    else
        PEXSetInteriorStyle(px->dpy, px->rdr, PEXOCRender,
                            PEXInteriorStyleSolid);
}

void ed_px_faces(ed_pex *px, const ed_pbatch *pb)
{
    const ed_camera *c;
    const unsigned long *mr;
    PEXFacetData fc;
    double wp[4], pl[4];
    int p, l, k = 0, off = 0, k0, off0, back, cls, smooth;

    if (pb == NULL)
        return;
    if (px->state == BEGUN)
        start(px, pb);
    if (px->state != DRAWING)
        return;
    if (px->nfaces++ > 0) {
        more_faces(px, pb);
        return;
    }
    c = px->cam;
    for (p = 0; p < pb->np; p++) {
        k0 = k;
        off0 = off;
        for (l = 0; l < pb->nloop[p]; l++, k++)
            off += pb->llen[k];
        if (!ed_gv_plane(c, pb, p, k0, off0, wp, pl))
            continue;
        back = c->ortho ? pl[2] > 0.0 : pl[3] > 0.0;
        cls = pb->cls != NULL ? pb->cls[p] : 0;
        if (!px->among && (cls & (back ? ED_FC_CULLB : ED_FC_CULLF))) {
            ed_gv_hide(&px->fr, p);
            continue;       /* the far side of a solid */
        }
        if (ed_gv_outside(&px->fr, pb->v, pb->idx + off0, pb->llen[k0]))
            continue;
        mr = pb->mrgb != NULL ? pb->mrgb + 2 * p : NULL;
        smooth = (cls & ED_FC_SMOOTH) && pb->vn != NULL &&
                 (px->style == ED_STYLE_SHADED ||
                  px->style == ED_STYLE_MONO);
        if (!smooth)
            rgbf(ed_sw_face_rgb(pl, back, cls, px->style, mr), &fc.rgb);
        send_poly(px, pb, p, k0, off0, wp, pl, 0, smooth ? NULL : &fc,
                  smooth, mr, back, cls);
    }
}

/* Selected faces: hatched in their color, on the faces. */
void ed_px_polys(ed_pex *px, const ed_pbatch *pb)
{
    PEXColor col;
    double wp[4], pl[4];
    int p, l, k = 0, off = 0, k0, off0;

    if (pb == NULL || pb->np <= 0 || px->hatch == 0)
        return;
    if (px->state == BEGUN)
        start(px, NULL);
    if (px->state != DRAWING)
        return;
    PEXSetInteriorStyle(px->dpy, px->rdr, PEXOCRender,
                        PEXInteriorStyleHatch);
    PEXSetInteriorStyleIndex(px->dpy, px->rdr, PEXOCRender, px->hatch);
    rgbf(ed_sw_rgb(pb->color), &col.rgb);
    PEXSetSurfaceColor(px->dpy, px->rdr, PEXOCRender, PEXColorTypeRGB,
                       &col);
    for (p = 0; p < pb->np; p++) {
        k0 = k;
        off0 = off;
        for (l = 0; l < pb->nloop[p]; l++, k++)
            off += pb->llen[k];
        if (ed_gv_plane(px->cam, pb, p, k0, off0, wp, pl))
            send_poly(px, pb, p, k0, off0, wp, pl, 1, NULL, 0, NULL, 0, 0);
    }
    PEXSetInteriorStyle(px->dpy, px->rdr, PEXOCRender,
                        PEXInteriorStyleSolid);
}

/* ---- lines --------------------------------------------------------- */

int ed_px_lines(ed_pex *px, const ed_lbatch *lb, int (*poll)(void *),
                void *arg)
{
    PEXColor col;
    int n, at, type, level = ed_gv_level(lb->color);

    if (lb->ne <= 0)
        return 1;
    if (px->state == BEGUN)
        start(px, NULL);
    if (px->state != DRAWING)
        return 1;
    rgbf(ed_sw_rgb(lb->color), &col.rgb);
    PEXSetLineColor(px->dpy, px->rdr, PEXOCRender, PEXColorTypeRGB, &col);
    type = lb->dash == ED_DASH_DOT ? PEXLineTypeDotted
           : lb->dash == ED_DASH_SOLID ? PEXLineTypeSolid
           : PEXLineTypeDashed;
    PEXSetLineType(px->dpy, px->rdr, PEXOCRender, type);
    PEXSetLineWidth(px->dpy, px->rdr, PEXOCRender,
                    lb->width > 1 ? (double)lb->width : 1.0);
    grow(px, 2 * CHUNK, CHUNK, 0);
    for (at = 0; at < lb->ne; ) {
        /* the next CHUNK edges that can show */
        for (n = 0; n < CHUNK && at < lb->ne; at++) {
            if (!ed_gv_edge(&px->fr, lb, at, level, &px->pt[2 * n].x))
                continue;
            px->lv[n].count = 2;
            px->lv[n].vertices.no_data = px->pt + 2 * n;
            n++;
        }
        if (n > 0)
            PEXPolylineSetWithData(px->dpy, px->rdr, PEXOCRender,
                                   PEXGANone, PEXColorTypeRGB,
                                   (unsigned int)n, px->lv);
        if (poll != NULL && poll(arg))
            return 0;
    }
    return 1;
}

#endif /* ED_HAVE_PEX */
