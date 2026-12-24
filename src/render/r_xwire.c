/*
 * r_xwire.c - Xlib wireframe backend.
 *
 * Wireframe: the Pixmap "model" holds the model layer (sky, ground,
 * edges), drawn with X requests.  Only the tiles that had lines get
 * their sky and ground again, and only those and the ones with new lines
 * are copied.
 *
 * Hidden Line and Shaded: the software rasterizer (r_soft.c) draws the
 * model layer straight into an XImage in the display's pixel format (8,
 * 16 or 32 bits a pixel; else through XPutPixel), in shared memory
 * where the server has MIT-SHM.  That image is the model layer: no
 * Pixmap copy of it is kept.
 *
 * Quick frames (xw_quick(), while the view moves) of Hidden Line and
 * Shaded: with shared memory r_soft.c paints the faces in order, far
 * ones first, from a tree made once (bsp.c), so it needs no depth.
 * Without it (the display is another computer's) painter.c puts them in
 * order and the X server fills them in "model", as in Wireframe: a few
 * KB go over the network, not a picture.  One color a face.
 *
 * With PEX (ed_xw_use_pex): Hidden Line, Shaded and Monochrome are
 * drawn by the server's PEX in a hidden buffer of the window, which
 * compose() shows, with the overlays on it; X-ray and Back Edges stay
 * r_soft's.
 * With PHIGS (ed_xw_use_phigs), by PHIGS in the window itself, where
 * the picture stays: reading a window back is slow on HP's boards (240
 * ms for 800 x 560 on a VISUALIZE-FXE).  The overlays are drawn on it,
 * and PHIGS draws the frame again to take them away.
 *
 * With OpenGL (ed_xw_use_ogl), the same and Wireframe are drawn by
 * OpenGL in a window of its own (glw): a child of the viewport window
 * that covers it.  X never draws in that one (r_ogl.h says why): it
 * is mapped while OpenGL's picture shows, and unmapped while the
 * CPU's (X-ray, Back Edges) shows in the viewport window under it.
 * OpenGL draws the overlays on its frames itself.
 *
 * With overlay planes too (ed_xw_use_ovl): the overlays go into a window
 * of their own in them (overlay.c), whoever drew the picture.  A moving
 * overlay then touches no picture.
 *
 * The Pixmap "back" is made only when there are overlays, and holds
 * model layer + overlays.  The window shows one of the three (ON_*), so
 * an Expose is one copy and needs no redraw.
 *
 * Little is copied: only the rectangles that changed go to the window
 * (the rasterizer's tiles, the overlays' box before and now), so a
 * rubber band or a tooltip costs a small copy, not two of the whole
 * view, and a shaded frame goes from the shared image to the window in
 * one step.
 */
#include <math.h>
#include <stdlib.h>
#include <string.h>
#include "port/ed_port.h"
#include <X11/Xlib.h>
#include <X11/Xutil.h>
#ifdef ED_HAVE_XSHM
#include <sys/types.h>
#include <sys/ipc.h>
#include <sys/shm.h>
#include <X11/extensions/XShm.h>
#endif
#include "render/r_xwire.h"
#include "render/overlay.h"
#include "render/r_soft.h"
#include "render/r_pex.h"
#include "render/r_ogl.h"
#include "render/r_phigs.h"
#include "render/glview.h"
#include "render/tiles.h"
#include "render/painter.h"
#include "render/scene.h"

#define CHUNK 512               /* segments per XDrawSegments + poll */
#define PGUARD 2000.0           /* polygons clip to the view + this */
#define MAXR 48                 /* rectangles of one update */
#define MAXCL 200               /* ... of one clip list */

/* where pixels come from: nothing yet, the model Pixmap (Wireframe), the
   back Pixmap (with overlays), the rasterizer's image, the window itself
   (PHIGS, PEX; for OpenGL its own window, glw: win_compose()), the
   rasterizer's picture moved (xw_again()) */
enum { ON_NONE, ON_MODEL, ON_BACK, ON_IMAGE, ON_WIN, ON_MOVED };

/* a picture in the display's format */
typedef struct {
    XImage          *im;
    int              shm;       /* in memory the server shares */
#ifdef ED_HAVE_XSHM
    XShmSegmentInfo  si;
#endif
} ximage;

typedef struct {
    ed_backend       b;         /* first: the interface */
    Display         *dpy;
    Window           win;
    int              depth, w, h;
    Pixmap           model, back;
    int              show;      /* ON_*: what present() puts on the window */
    ed_pen           pen;
    GC               gc;        /* ... its GC */
    ed_xpal         *pal;
    const ed_camera *cam;
    const ed_bg     *bg;

    double          *pv;        /* per vertex: view x, y, depth */
    short           *ps;        /* per vertex: screen x, y */
    char            *in;        /* per vertex: in front and in the band */
    int              cap;
    const ed_v3     *pvof;      /* whose these are, of this frame */
    int              npv;
    XSegment         seg[CHUNK];

    unsigned char   *ink;       /* tiles of "model" with lines on them */
    unsigned char   *chg;       /* ... that changed since compose() */
    int              wok;       /* "model" has a sky and ground: */
    int              whrz, wground;     /* ... these */
    int              wide;      /* the pen's, for ink */
    const ed_pbatch *wpb;       /* Wireframe as a stand-in: the faces, */
    unsigned char   *far;       /* ... 1: turned away, on a closed solid */
    int              capfar;

    Pixmap           dots;      /* selected-face stipple */
    XFontStruct     *font;      /* tooltips; NULL: none */
    double          *cl[2];     /* polygon clipping buffers, 3 per point */
    int              capcl;
    XPoint          *pt;
    int              cappt;

    ed_backend      *sw;        /* the rasterizer: Hidden Line, Shaded */
    int              raster;    /* this frame's model layer is sw's */
    int              pending;   /* ... and not yet in "model" */
    int              half;      /* ... drawn at half size (navigation) */
    ed_camera        hcam;      /* the camera for that */
    ed_bg            hbg;
    ximage           pic;       /* the view */
    ximage           big;       /* ... stretched (xw_again()) */
    int              hrz, ground;       /* the background of pic */
    int              direct;    /* sw draws straight into pic */
    int              noshm;     /* no shared memory: do not try (again) */

    /* what changed, so that little is copied */
    int              mchg;      /* the model layer since compose(): 1 all
                                   of it (X drawing), 2 sw's damage, 3
                                   the tiles in chg */
    int              back_ok;   /* "back" is model + the overlays in ovb */
    int              ovb[4], have_ovb;
    int              onwin;     /* ON_*: what the window shows */
    int              backsrc;   /* ON_*: the model layer under "back" */
    int              nopart;    /* always draw and copy the whole view (a
                                   test) */
    int              full;      /* present(): the whole view */
    int              pr[4 * MAXR], npr;     /* else these rectangles */

    ed_pex          *px;        /* PEX, if it draws here (r_pex.h) */
    int              pexf;      /* this frame's model layer is PEX's */
    int              pend;      /* ... (or PHIGS's, OpenGL's) and not
                                   yet ended */
    int              winov;     /* overlays are drawn on the picture in
                                   the window (ON_WIN) */
    Drawable         mdst;      /* where begin() draws the sky */

    ed_ogl          *og;        /* OpenGL, if it draws here (r_ogl.h) */
    int              oglf;      /* this frame's model layer is OpenGL's */
    Window           glw;       /* ... its own window, over all of win */
    int              glup;      /* ... which is mapped */
    int              ogall;     /* a driver that paints (ed_og_paints)
                                   draws every frame: it was told to */
    int              hwq;       /* ... else quick frames only: the next
                                   frame is one of those */

    ed_phigs        *ph;        /* PHIGS, if it draws here (r_phigs.h) */
    int              phf;       /* this frame's model layer is PHIGS's */

    ed_ovwin        *ow;        /* the overlays' own window, if any */

    ed_painter      *pnt;       /* quick frames: the order of the faces */
    int              quick;     /* the next frame is one */
    int              paint;     /* this one is, and is not yet painted: */
    const ed_pbatch *qpb, *qsel;            /* ... the faces, the selected
                                               ones */
    ed_lbatch        ql[ED_SCN_MAXB];       /* ... the lines */
    int              nql;
    GC               egc;       /* ... the pen for edges */
    /* per tile of "model": a face covers it, so it needs no sky and
       ground first; the one pixel value it has all over, or NO_PIX, now
       and in the frame before (then it need not be copied) */
    unsigned char   *cov;
    unsigned long   *uni, *uni0;
    unsigned char   *lmk;       /* ... lines or dots are on it */
} xwire;

#define NO_PIX (~0UL)

static void set_pen(xwire *x, unsigned long pix, int dash, int width)
{
    ed_pen_set(&x->pen, pix, dash, width);
}

static void free_maps(xwire *x)
{
    if (x->model != None)
        XFreePixmap(x->dpy, x->model);
    if (x->back != None)
        XFreePixmap(x->dpy, x->back);
    x->model = x->back = None;
    x->show = x->onwin = ON_NONE;
    x->back_ok = x->have_ovb = 0;
    ed_free(x->ink);
    ed_free(x->chg);
    ed_free(x->cov);
    ed_free(x->lmk);
    ed_free(x->uni);
    ed_free(x->uni0);
    x->ink = x->chg = x->cov = x->lmk = NULL;
    x->uni = x->uni0 = NULL;
    x->wok = 0;
}

/* ---- the rasterizer's image ----------------------------------------- */

static void free_image(xwire *x, ximage *p)
{
    if (p->im == NULL)
        return;
#ifdef ED_HAVE_XSHM
    if (p->shm) {
        XShmDetach(x->dpy, &p->si);
        p->im->data = NULL;
        XDestroyImage(p->im);
        shmdt(p->si.shmaddr);
        p->im = NULL;
        p->shm = 0;
        return;
    }
#else
    ED_UNUSED(x);
#endif
    ed_free(p->im->data);
    p->im->data = NULL;
    XDestroyImage(p->im);
    p->im = NULL;
}

#ifdef ED_HAVE_XSHM
static int shm_failed;

static int shm_error(Display *dpy, XErrorEvent *ev)
{
    ED_UNUSED(dpy);
    ED_UNUSED(ev);
    shm_failed = 1;
    return 0;
}

/* The image in memory the server shares: nothing is sent, the server
   reads it.  0 if the server cannot (no MIT-SHM, another machine).
   Others may read it too: the server can run as another user (HP-UX:
   daemon). */
static int shm_image(xwire *x, ximage *p)
{
    XErrorHandler old;
    int major, minor;
    Bool pixmaps;

    if (x->noshm || !XShmQueryVersion(x->dpy, &major, &minor, &pixmaps))
        return 0;
    p->im = XShmCreateImage(x->dpy, x->pal->visual, (unsigned int)x->depth,
                             ZPixmap, NULL, &p->si, (unsigned int)x->w,
                             (unsigned int)x->h);
    if (p->im == NULL)
        return 0;
    p->si.shmid = shmget(IPC_PRIVATE, (size_t)p->im->bytes_per_line *
                         (size_t)p->im->height, IPC_CREAT | 0644);
    p->si.shmaddr = p->si.shmid < 0 ? (char *)-1 :
                    (char *)shmat(p->si.shmid, NULL, 0);
    if (p->si.shmaddr == (char *)-1) {
        if (p->si.shmid >= 0)
            shmctl(p->si.shmid, IPC_RMID, NULL);
        XDestroyImage(p->im);
        p->im = NULL;
        x->noshm = 1;
        return 0;
    }
    p->im->data = p->si.shmaddr;
    p->si.readOnly = True;
    XSync(x->dpy, False);
    shm_failed = 0;
    old = XSetErrorHandler(shm_error);
    XShmAttach(x->dpy, &p->si);
    XSync(x->dpy, False);
    XSetErrorHandler(old);
    /* gone when both sides let go of it, also after a crash */
    shmctl(p->si.shmid, IPC_RMID, NULL);
    if (shm_failed) {
        p->im->data = NULL;
        XDestroyImage(p->im);
        shmdt(p->si.shmaddr);
        p->im = NULL;
        x->noshm = 1;
        return 0;
    }
    p->shm = 1;
    return 1;
}
#endif

int ed_xw_shm(ed_backend *b)
{
    xwire *x = (xwire *)b;
#ifdef ED_HAVE_XSHM
    int major, minor;
    Bool pixmaps;

    if (x->pic.im != NULL)
        return x->pic.shm;
    return !x->noshm && XShmQueryVersion(x->dpy, &major, &minor, &pixmaps);
#else
    ED_UNUSED(x);
    return 0;
#endif
}

/* An image of the view's size.  0: none. */
static int new_image(xwire *x, ximage *p)
{
    if (p->im != NULL && p->im->width == x->w && p->im->height == x->h)
        return 1;
    free_image(x, p);
#ifdef ED_HAVE_XSHM
    /* shared memory holds the server's own byte order */
    if (shm_image(x, p) && p->im->bits_per_pixel > 8 &&
        ImageByteOrder(x->dpy) != (ed_host_big_endian() ? MSBFirst
                                                        : LSBFirst)) {
        free_image(x, p);
        x->noshm = 1;
    }
#endif
    if (p->im == NULL) {
        p->im = XCreateImage(x->dpy, x->pal->visual, (unsigned int)x->depth,
                             ZPixmap, 0, NULL, (unsigned int)x->w,
                             (unsigned int)x->h, 32, 0);
        if (p->im == NULL)
            return 0;
        p->im->data = (char *)ed_malloc((size_t)p->im->bytes_per_line *
                                        (size_t)x->h);
    }
    return 1;
}

/* Where whole pixels are stored, they are in the host's order: Xlib
   swaps them if the server wants the other one. */
static void host_order(ximage *p)
{
    if (!p->shm)
        p->im->byte_order = ed_host_big_endian() ? MSBFirst : LSBFirst;
}

/* The image for a view of this size, and the rasterizer's format. */
static void make_image(xwire *x)
{
    int bits;

    if (x->pic.im != NULL && x->pic.im->width == x->w &&
        x->pic.im->height == x->h)
        return;
    if (!new_image(x, &x->pic))
        return;
    bits = x->pic.im->bits_per_pixel;
    x->direct = (bits == 8 || bits == 16 || bits == 32) &&
                getenv("ETCHDOWN_NODIRECT") == NULL;      /* (a test) */
    if (x->direct)
        host_order(&x->pic);
    ed_sw_format(x->sw, x->direct ? bits / 8 : 4, ed_xc_paint, x->pal);
}

static void add_rect(xwire *x, int rx, int ry, int rw, int rh)
{
    if (rx < 0) {
        rw += rx;
        rx = 0;
    }
    if (ry < 0) {
        rh += ry;
        ry = 0;
    }
    if (rx + rw > x->w)
        rw = x->w - rx;
    if (ry + rh > x->h)
        rh = x->h - ry;
    if (rw <= 0 || rh <= 0 || x->full)
        return;
    if (x->npr >= MAXR) {
        x->full = 1;
        return;
    }
    x->pr[4 * x->npr] = rx;
    x->pr[4 * x->npr + 1] = ry;
    x->pr[4 * x->npr + 2] = rw;
    x->pr[4 * x->npr + 3] = rh;
    x->npr++;
}

/* Rectangle r of the rasterizer's picture into the image: as it is
   (pixels the image can't hold directly), or twice the size (drawn at
   half size while the view moves).  r becomes the image's rectangle. */
static void to_image(xwire *x, const unsigned char *src, int stride, int *r)
{
    XImage *im = x->pic.im;
    int z = x->half ? 2 : 1, bpp = x->direct ? im->bits_per_pixel / 8 : 0;
    int sx, sy, dx, dy, i, x1, y1;
    const unsigned char *q;
    char *d;
    unsigned long v;

    for (sy = r[1]; sy < r[1] + r[3]; sy++) {
        dy = sy * z;
        if (dy >= x->h)
            break;
        q = src + (long)sy * stride + (long)r[0] * (bpp ? bpp : 4);
        if (bpp) {
            d = im->data + (long)dy * im->bytes_per_line +
                (long)r[0] * z * bpp;
            for (sx = r[0]; sx < r[0] + r[2]; sx++, q += bpp)
                for (i = 0; i < z && sx * z + i < x->w; i++, d += bpp)
                    memcpy(d, q, (size_t)bpp);
        } else {
            for (sx = r[0]; sx < r[0] + r[2]; sx++, q += 4) {
                v = *(const ed_u32 *)(const void *)q;
                for (i = 0; i < z && sx * z + i < x->w; i++)
                    XPutPixel(im, sx * z + i, dy, v);
            }
        }
        if (z == 2 && dy + 1 < x->h) {  /* the row again */
            dx = r[0] * 2;
            x1 = (r[0] + r[2]) * 2 > x->w ? x->w : (r[0] + r[2]) * 2;
            if (bpp)
                memcpy(im->data + (long)(dy + 1) * im->bytes_per_line +
                       (long)dx * bpp,
                       im->data + (long)dy * im->bytes_per_line +
                       (long)dx * bpp, (size_t)(x1 - dx) * bpp);
            else
                for (i = dx; i < x1; i++)
                    XPutPixel(im, i, dy + 1, XGetPixel(im, i, dy));
        }
    }
    x1 = (r[0] + r[2]) * z > x->w ? x->w : (r[0] + r[2]) * z;
    y1 = (r[1] + r[3]) * z > x->h ? x->h : (r[1] + r[3]) * z;
    r[0] *= z;
    r[1] *= z;
    r[2] = x1 - r[0];
    r[3] = y1 - r[1];
}

/* What the rasterizer changed: into the image where it does not draw
   there itself, and its rectangles into pr. */
static void image_rects(xwire *x)
{
    const unsigned char *src;
    int r[4 * MAXR], n, i, stride, *q;

    if (x->pic.im == NULL)
        return;
    n = ed_sw_damage(x->sw, r, MAXR);
    src = ed_sw_data(x->sw, &stride);
    for (i = 0, q = r; i < n; i++, q += 4) {
        if (x->half || !x->direct)
            to_image(x, src, stride, q);
        add_rect(x, q[0], q[1], q[2], q[3]);
    }
}

/* w x h pixels of p from (sx, sy) on, to (dx, dy) of a drawable */
static void put(xwire *x, ximage *p, Drawable to, int sx, int sy, int dx,
                int dy, int w, int h)
{
    if (p->im == NULL || w <= 0 || h <= 0)
        return;
#ifdef ED_HAVE_XSHM
    if (p->shm) {
        XShmPutImage(x->dpy, to, x->gc, p->im, sx, sy, dx, dy,
                     (unsigned int)w, (unsigned int)h, False);
        return;
    }
#endif
    XPutImage(x->dpy, to, x->gc, p->im, sx, sy, dx, dy, (unsigned int)w,
              (unsigned int)h);
}

/* rectangle r from one of the ON_* to a drawable */
static void blit(xwire *x, int from, Drawable to, const int *r)
{
    if (r[2] <= 0 || r[3] <= 0)
        return;
    if (from == ON_IMAGE) {
        put(x, &x->pic, to, r[0], r[1], r[0], r[1], r[2], r[3]);
    } else if (from == ON_MODEL || from == ON_BACK) {
        XCopyArea(x->dpy, from == ON_BACK ? x->back : x->model, to, x->gc,
                  r[0], r[1], (unsigned int)r[2], (unsigned int)r[3], r[0],
                  r[1]);
    }
}

/* The server has done all that was asked of OpenGL's window (it is
   mapped, or has its new size), and OpenGL draws all of it now: the
   Expose events that made are dropped, or it would be drawn twice. */
static void gl_seen(xwire *x)
{
    XEvent ev;

    XSync(x->dpy, False);
    while (XCheckWindowEvent(x->dpy, x->glw, ExposureMask, &ev))
        ;
}

static void no_uni(unsigned long *u, int n)
{
    while (n-- > 0)
        *u++ = NO_PIX;
}

static void xw_resize(ed_backend *b, int w, int h)
{
    xwire *x = (xwire *)b;

    if (w < 1)
        w = 1;
    if (h < 1)
        h = 1;
    if (x->model != None && w == x->w && h == x->h)
        return;
    free_maps(x);
    x->model = XCreatePixmap(x->dpy, x->win, (unsigned int)w,
                             (unsigned int)h, (unsigned int)x->depth);
    x->w = x->pen.w = w;
    x->h = x->pen.h = h;
    if (x->glw != None) {
        XResizeWindow(x->dpy, x->glw, (unsigned int)w, (unsigned int)h);
        gl_seen(x);             /* a frame of the new size comes now */
    }
    if (x->ow != NULL)
        ed_ow_resize(x->ow, w, h);
    x->cov = (unsigned char *)ed_calloc((size_t)ED_TILES(w) *
                                        (size_t)ED_TILES(h), 1);
    x->uni = (unsigned long *)ed_malloc((size_t)ED_TILES(w) *
                                        (size_t)ED_TILES(h) *
                                        sizeof(unsigned long));
    x->uni0 = (unsigned long *)ed_malloc((size_t)ED_TILES(w) *
                                         (size_t)ED_TILES(h) *
                                         sizeof(unsigned long));
    no_uni(x->uni, ED_TILES(w) * ED_TILES(h));
    x->lmk = (unsigned char *)ed_calloc((size_t)ED_TILES(w) *
                                        (size_t)ED_TILES(h), 1);
    x->ink = (unsigned char *)ed_calloc((size_t)ED_TILES(w) *
                                        (size_t)ED_TILES(h), 1);
    x->chg = (unsigned char *)ed_calloc((size_t)ED_TILES(w) *
                                        (size_t)ED_TILES(h), 1);
}

/* Does a frame of b's style go to OpenGL, PHIGS or PEX?  X-ray and
   hidden edges are r_soft's alone.  OpenGL draws Wireframe too: its
   window then stays up when the style changes. */
static int by_hw(const xwire *x, const ed_backend *b)
{
    if (b->xray || b->backedges || x->pal->mono)
        return 0;
    /* a driver that paints: the quick frames, r_soft.c the others */
    if (x->og != NULL && !x->ogall && ed_og_paints(x->og))
        return x->hwq;
    if (b->style == ED_STYLE_WIRE)
        return x->og != NULL;
    return x->og != NULL || x->ph != NULL || x->px != NULL;
}

/* OpenGL's window up (it covers the viewport window, where X draws) or
   down.  Up: before OpenGL draws, as it draws nothing in a window that
   is not on the screen.  Down: before X shows a picture. */
static void gl_up(xwire *x, int up)
{
    if (x->glw == None || x->glup == up)
        return;
    x->glup = up;
    if (!up) {
        XUnmapWindow(x->dpy, x->glw);
        return;
    }
    XMapWindow(x->dpy, x->glw);
    gl_seen(x);                 /* the frame comes now */
}

static int xw_part(ed_backend *b, const ed_camera *c, const ed_pbatch *pb,
                   const int *r)
{
    xwire *x = (xwire *)b;

    if (by_hw(x, b))
        return -1;
    if (b->style == ED_STYLE_WIRE || b->lod > 0 || x->half ||
        x->nopart || !x->raster || x->sw == NULL || x->pic.im == NULL ||
        x->pic.im->width != x->w || x->pic.im->height != x->h)
        return 0;
    x->sw->style = b->style;
    x->sw->xray = b->xray;
    x->sw->backedges = b->backedges;
    return x->sw->part(x->sw, c, pb, r);
}

/* Draw on "model" only in the tiles with lines (lines drawn there go
   away), and down to row y1; not where a face will cover it all. */
static void clip_ink(xwire *x, int y1)
{
    XRectangle xr[MAXCL];
    int r[4 * MAXCL], n, i, nt = ED_TILES(x->w) * ED_TILES(x->h);

    if (y1 > 0)
        ed_tile_box(x->ink, x->w, x->h, 0, 0, x->w - 1, y1 - 1);
    for (i = 0; i < nt; i++) {
        x->chg[i] |= x->ink[i];
        if (x->paint && x->cov[i])
            x->ink[i] = 0;
    }
    n = ed_tile_rects(x->ink, x->w, x->h, r, MAXCL);
    for (i = 0; i < n; i++) {
        xr[i].x = (short)r[4 * i];
        xr[i].y = (short)r[4 * i + 1];
        xr[i].width = (unsigned short)r[4 * i + 2];
        xr[i].height = (unsigned short)r[4 * i + 3];
    }
    XSetClipRectangles(x->dpy, x->gc, 0, 0, xr, n, Unsorted);
    memset(x->ink, 0, (size_t)nt);
}

static void covered(xwire *x);          /* quick frames, below */

static void fill(xwire *x, unsigned long pix, int y0, int y1)
{
    if (y0 < 0)
        y0 = 0;
    if (y1 > x->h)
        y1 = x->h;
    if (y1 <= y0)
        return;
    set_pen(x, pix, x->pen.g_dash, x->pen.g_width);
    XFillRectangle(x->dpy, x->mdst, x->gc, 0, y0, (unsigned int)x->w,
                   (unsigned int)(y1 - y0));
}

/* the sky and ground by OpenGL: the bands fill() makes, as RGB */
static void og_sky(xwire *x, const ed_bg *bg)
{
    int hrz, k, n = x->pal->nsky;
    unsigned long last = ed_sw_rgb(ED_COL_SKY);

    hrz = bg->horizon < -1.0 ? -1 : bg->horizon > x->h + 1.0 ? x->h + 1
                                                      : (int)bg->horizon;
    if (n == 0) {
        ed_og_band(x->og, 0, hrz, last);
    } else {
        for (k = 0; k < n; k++)
            ed_og_band(x->og, k == 0 ? 0 : hrz - (x->h * (n - k)) / n,
                       hrz - (x->h * (n - k - 1)) / n, ed_xc_sky_rgb(k));
        last = ed_xc_sky_rgb(n - 1);
    }
    ed_og_band(x->og, hrz < 0 ? 0 : hrz, x->h,
               bg->ground ? ed_sw_rgb(ED_COL_GROUND) : last);
}

/* the same by PHIGS */
static void ph_sky(xwire *x, const ed_bg *bg)
{
    int hrz, k, n = x->pal->nsky;
    unsigned long last = ed_sw_rgb(ED_COL_SKY);

    hrz = bg->horizon < -1.0 ? -1 : bg->horizon > x->h + 1.0 ? x->h + 1
                                                      : (int)bg->horizon;
    if (n == 0) {
        ed_ph_band(x->ph, 0, hrz, last);
    } else {
        for (k = 0; k < n; k++)
            ed_ph_band(x->ph, k == 0 ? 0 : hrz - (x->h * (n - k)) / n,
                       hrz - (x->h * (n - k - 1)) / n, ed_xc_sky_rgb(k));
        last = ed_xc_sky_rgb(n - 1);
    }
    ed_ph_band(x->ph, hrz < 0 ? 0 : hrz, x->h,
               bg->ground ? ed_sw_rgb(ED_COL_GROUND) : last);
}

/* Sky down to row hrz, then ground (or the sky's last band). */
static void sky(xwire *x, int hrz, int ground)
{
    const ed_xpal *p = x->pal;
    int k, n = p->nsky, y0, y1;

    if (n == 0) {
        fill(x, p->pix[ED_COL_SKY], 0, hrz);
    } else {
        /* the gradient spans one view height above the horizon */
        for (k = 0; k < n; k++) {
            y0 = k == 0 ? 0 : hrz - (x->h * (n - k)) / n;
            y1 = hrz - (x->h * (n - k - 1)) / n;
            fill(x, p->sky[k], y0, y1);
        }
    }
    if (ground)
        fill(x, p->pix[ED_COL_GROUND], hrz, x->h);
    else
        fill(x, n ? p->sky[n - 1] : p->pix[ED_COL_SKY], hrz, x->h);
}

static void band(XRectangle *r, int x0, int y0, int x1, int y1)
{
    r->x = (short)x0;
    r->y = (short)y0;
    r->width = (unsigned short)(x1 - x0);
    r->height = (unsigned short)(y1 - y0);
}

/* pic s times as large into big: the nearest pixels.  (x0, y0) to
   (x1, y1) of the view, the last two outside, is where it goes. */
static int stretch(xwire *x, double s, double ox, double oy, int x0, int y0,
                   int x1, int y1)
{
    int bpp = x->direct ? x->pic.im->bits_per_pixel / 8 : 0;
    int *col, i, y, sy, last = -1;
    const char *from;
    char *to = NULL, *prev;

    if (bpp == 0 || !new_image(x, &x->big))
        return 0;
    host_order(&x->big);
    col = (int *)ed_malloc((size_t)(x1 - x0) * sizeof(int));
    for (i = x0; i < x1; i++) {
        col[i - x0] = (int)((i + 0.5 - ox) / s);
        if (col[i - x0] >= x->w)
            col[i - x0] = x->w - 1;
    }
    for (y = y0; y < y1; y++) {
        sy = (int)((y + 0.5 - oy) / s);
        if (sy >= x->h)
            sy = x->h - 1;
        prev = to;
        to = x->big.im->data + (long)y * x->big.im->bytes_per_line +
             (long)x0 * bpp;
        if (sy == last) {
            memcpy(to, prev, (size_t)(x1 - x0) * (size_t)bpp);
            continue;
        }
        last = sy;
        from = x->pic.im->data + (long)sy * x->pic.im->bytes_per_line;
        if (bpp == 1) {
            for (i = 0; i < x1 - x0; i++)
                to[i] = from[col[i]];
        } else if (bpp == 2) {
            for (i = 0; i < x1 - x0; i++)
                ((ed_u16 *)(void *)to)[i] =
                    ((const ed_u16 *)(const void *)from)[col[i]];
        } else {
            for (i = 0; i < x1 - x0; i++)
                ((ed_u32 *)(void *)to)[i] =
                    ((const ed_u32 *)(const void *)from)[col[i]];
        }
    }
    ed_free(col);
    return 1;
}

static int xw_again(ed_backend *b, double s, double ox, double oy)
{
    xwire *x = (xwire *)b;
    XRectangle r[4];
    int x0, y0, x1, y1, dx, dy, n = 0;

    if (!x->raster || x->half || x->pending || x->pic.im == NULL ||
        x->pic.im->width != x->w || x->pic.im->height != x->h || s <= 0.0 ||
        fabs(ox) > 30000.0 || fabs(oy) > 30000.0)
        return 0;
    dx = (int)floor(ox + 0.5);
    dy = (int)floor(oy + 0.5);
    x0 = ED_MAX(dx, 0);
    y0 = ED_MAX(dy, 0);
    x1 = (int)ED_MIN(ox + s * x->w + 0.5, (double)x->w);
    y1 = (int)ED_MIN(oy + s * x->h + 0.5, (double)x->h);
    if (x0 >= x1 || y0 >= y1)
        return 0;
    gl_up(x, 0);
    if (fabs(s - 1.0) < 1e-6) {
        x1 = ED_MIN(dx + x->w, x->w);
        y1 = ED_MIN(dy + x->h, x->h);
        put(x, &x->pic, x->win, x0 - dx, y0 - dy, x0, y0, x1 - x0, y1 - y0);
    } else {
        if (!stretch(x, s, ox, oy, x0, y0, x1, y1))
            return 0;
        put(x, &x->big, x->win, x0, y0, x0, y0, x1 - x0, y1 - y0);
    }
    if (x->ow != NULL)
        ed_ow_show(x->ow, NULL, 0);
    /* above, below, left and right of it */
    if (y0 > 0)
        band(&r[n++], 0, 0, x->w, y0);
    if (y1 < x->h)
        band(&r[n++], 0, y1, x->w, x->h);
    if (x0 > 0)
        band(&r[n++], 0, y0, x0, y1);
    if (x1 < x->w)
        band(&r[n++], x1, y0, x->w, y1);
    if (n > 0) {
        XSetClipRectangles(x->dpy, x->gc, 0, 0, r, n, Unsorted);
        x->mdst = x->win;
        sky(x, (int)ED_MIN(ED_MAX(oy + s * x->hrz, -1.0), x->h + 1.0),
            x->ground);
        XSetClipMask(x->dpy, x->gc, None);
    }
    x->onwin = ON_MOVED;
    x->show = ON_NONE;
    XSync(x->dpy, False);
    return 1;
}

static void xw_begin(ed_backend *b, const ed_camera *c, const ed_bg *bg)
{
    xwire *x = (xwire *)b;
    int hrz, hw = by_hw(x, b), clip = 0;

    x->cam = c;
    x->bg = bg;
    x->pvof = NULL;
    x->wpb = NULL;
    x->paint = x->quick;
    x->quick = 0;
    x->hwq = 0;
    x->nql = 0;
    x->qsel = NULL;
    x->oglf = hw && x->og != NULL;
    x->phf = hw && !x->oglf && x->ph != NULL;
    x->pexf = hw && !x->oglf && !x->phf;
    x->raster = b->style != ED_STYLE_WIRE && !hw && !x->paint;
    x->mchg = x->raster ? 2 : 1;
    x->mdst = x->model;
    hrz = bg->horizon < -1.0 ? -1 : bg->horizon > x->h + 1.0 ? x->h + 1
                                                       : (int)bg->horizon;
    if (x->oglf) {
        gl_up(x, 1);
        ed_og_begin(x->og, c, b->style);
        og_sky(x, bg);
        x->pend = 1;
        return;
    }
    if (x->phf) {
        ed_ph_begin(x->ph, c, b->style);
        ph_sky(x, bg);
        x->pend = 1;
        return;
    }
    if (x->pexf) {
        ed_px_begin(x->px, c, b->style);    /* first: it ends a frame
                                               that stopped early */
        x->mdst = ed_px_target(x->px);
        x->pend = 1;
    }
    if (x->raster) {
        if (x->sw == NULL)
            x->sw = ed_sw_create(x->w, x->h);
        make_image(x);
        ed_sw_options(x->sw, x->pal->mono, x->pal->nsky == 0);
        x->sw->style = b->style;
        x->sw->xray = b->xray;
        x->sw->backedges = b->backedges;
        x->half = b->lod > 0 || getenv("ETCHDOWN_HALF") != NULL; /* (a test) */
        if (x->half) {
            /* while the view moves and frames are slow: a quarter of
               the pixels, each shown as four */
            x->hcam = *c;
            ed_cam_update(&x->hcam, (x->w + 1) / 2, (x->h + 1) / 2);
            x->hbg = *bg;
            x->hbg.horizon = bg->horizon * 0.5;
            x->sw->resize(x->sw, x->hcam.w, x->hcam.h);
            ed_sw_target(x->sw, NULL, 0);
            x->sw->begin(x->sw, &x->hcam, &x->hbg);
        } else {
            x->sw->resize(x->sw, x->w, x->h);
            if (x->direct && x->pic.im != NULL)
                ed_sw_target(x->sw, (unsigned char *)x->pic.im->data,
                             x->pic.im->bytes_per_line);
            else
                ed_sw_target(x->sw, NULL, 0);
            x->sw->begin(x->sw, c, bg);
        }
        x->hrz = hrz;
        x->ground = bg->ground;
        x->pending = 1;
        return;
    }
    if (x->paint)
        covered(x);
    else if (!x->pexf)
        no_uni(x->uni, ED_TILES(x->w) * ED_TILES(x->h));
    if (!x->pexf) {
        /* the rest has the right sky and ground from before */
        if (x->wok && x->wground == bg->ground && !x->nopart) {
            clip_ink(x, hrz == x->whrz ? 0 : ED_MAX(hrz, x->whrz));
            x->mchg = 3;
            clip = 1;
        } else {
            memset(x->ink, 0, (size_t)ED_TILES(x->w) *
                   (size_t)ED_TILES(x->h));
        }
        x->wok = 1;
        x->whrz = hrz;
        x->wground = bg->ground;
    }
    sky(x, hrz, bg->ground);
    if (clip)
        XSetClipMask(x->dpy, x->gc, None);
}

static void grow(xwire *x, int nv)
{
    if (nv <= x->cap)
        return;
    ed_free(x->pv);
    ed_free(x->ps);
    ed_free(x->in);
    x->cap = nv + nv / 2 + 64;
    x->pv = (double *)ed_malloc(x->cap * 3 * sizeof(double));
    x->ps = (short *)ed_malloc(x->cap * 2 * sizeof(short));
    x->in = (char *)ed_malloc(x->cap);
}

/* (within the guard bands) */
static short px(double v)
{
    return (short)((int)(v + 32768.5) - 32768);
}

/* ---- filled polygons ---------------------------------------------- */

static void clgrow(xwire *x, int n)
{
    if (n <= x->capcl)
        return;
    x->capcl = 2 * n + 16;
    ed_free(x->cl[0]);
    ed_free(x->cl[1]);
    x->cl[0] = (double *)ed_malloc((size_t)x->capcl * 3 * sizeof(double));
    x->cl[1] = (double *)ed_malloc((size_t)x->capcl * 3 * sizeof(double));
}

/* Sutherland-Hodgman against "coordinate k (side * value) >= lim" for
   points of 3 doubles.  Returns the new count. */
static int clip1(const double *in, int n, double *out, int max, int k,
                 double side, double lim)
{
    const double *a, *b;
    double da, db, t;
    int i, m = 0, j;

    for (i = 0; i < n; i++) {
        a = in + 3 * i;
        b = in + 3 * ((i + 1) % n);
        da = side * a[k] - lim;
        db = side * b[k] - lim;
        if (m >= max - 1)
            break;
        if (da >= 0.0) {
            for (j = 0; j < 3; j++)
                out[3 * m + j] = a[j];
            m++;
        }
        if ((da >= 0.0) != (db >= 0.0)) {
            t = da / (da - db);
            for (j = 0; j < 3; j++)
                out[3 * m + j] = a[j] + t * (b[j] - a[j]);
            m++;
        }
    }
    return m;
}

static void ptgrow(xwire *x, int n)
{
    if (n <= x->cappt)
        return;
    x->cappt = 2 * n + 64;
    x->pt = (XPoint *)ed_realloc(x->pt, (size_t)x->cappt * sizeof(XPoint));
}

/* One loop: clip to the near plane, project, clip to the guard band,
   append to x->pt (closed: the first point again).  Returns points. */
static int loop_pts(xwire *x, const ed_pbatch *pb, const int *idx, int n,
                    int at)
{
    const ed_camera *c = x->cam;
    double *a, *b, *t, sx, sy;
    int i, m = n;

    clgrow(x, n * 8 + 32);
    a = x->cl[0];
    b = x->cl[1];
    for (i = 0; i < n; i++)
        ed_cam_to_view(c, pb->v[idx[i]], a + 3 * i);
    if (!c->ortho) {
        m = clip1(a, m, b, x->capcl, 2, 1.0, c->near_d);
        t = a;
        a = b;
        b = t;
    }
    for (i = 0; i < m; i++) {
        if (c->ortho) {
            sx = c->w * 0.5 + c->scale * a[3 * i];
            sy = c->h * 0.5 - c->scale * a[3 * i + 1];
        } else {
            sx = c->w * 0.5 + c->focal * a[3 * i] / a[3 * i + 2];
            sy = c->h * 0.5 - c->focal * a[3 * i + 1] / a[3 * i + 2];
        }
        a[3 * i] = sx;
        a[3 * i + 1] = sy;
    }
    m = clip1(a, m, b, x->capcl, 0, 1.0, -PGUARD);
    m = clip1(b, m, a, x->capcl, 0, -1.0, -(c->w + PGUARD));
    m = clip1(a, m, b, x->capcl, 1, 1.0, -PGUARD);
    m = clip1(b, m, a, x->capcl, 1, -1.0, -(c->h + PGUARD));
    if (m < 3)
        return 0;
    ptgrow(x, at + m + 2);
    for (i = 0; i < m; i++) {
        x->pt[at + i].x = px(a[3 * i]);
        x->pt[at + i].y = px(a[3 * i + 1]);
    }
    x->pt[at + m] = x->pt[at];
    return m + 1;
}

/* Wireframe as a stand-in for faces: the polygons that closed solids
   hide, for lines(). */
static void far_faces(xwire *x, const ed_pbatch *pb)
{
    const ed_camera *c = x->cam;
    const double *q;
    double z0, z1, away;
    int p;

    if (pb == NULL || pb->np <= 0 || pb->cls == NULL || pb->pl == NULL ||
        ed_gv_range(c, pb, &z0, &z1))
        return;
    if (pb->np > x->capfar) {
        x->capfar = pb->np + pb->np / 2;
        ed_free(x->far);
        x->far = (unsigned char *)ed_malloc((size_t)x->capfar);
    }
    for (p = 0, q = pb->pl; p < pb->np; p++, q += 4) {
        /* > 0: its back is to the eye */
        if (c->ortho)
            away = q[0] * c->fwd.x + q[1] * c->fwd.y + q[2] * c->fwd.z;
        else
            away = q[3] - q[0] * c->eye.x - q[1] * c->eye.y -
                   q[2] * c->eye.z;
        x->far[p] = (unsigned char)ed_gv_culled(pb->cls[p], away > 0.0, 0);
    }
    x->wpb = pb;
}

static void xw_faces(ed_backend *b, const ed_pbatch *pb)
{
    xwire *x = (xwire *)b;

    if (x->paint)
        return;                 /* xw_quick() has them */
    if (x->oglf && b->style == ED_STYLE_WIRE)
        return;
    if (x->oglf)
        ed_og_faces(x->og, pb);
    else if (x->phf)
        ed_ph_faces(x->ph, pb);
    else if (x->pexf)
        ed_px_faces(x->px, pb);
    else if (x->raster)
        x->sw->faces(x->sw, pb);
    else if (b->standin && x->wpb == NULL && !b->xray && !b->backedges)
        far_faces(x, pb);
}

static void xw_polys(ed_backend *b, const ed_pbatch *pb)
{
    xwire *x = (xwire *)b;
    int p, l, k = 0, off = 0, n, at, x0, y0, x1, y1;

    if (x->paint) {
        x->qsel = pb;
        return;
    }
    if (x->oglf) {
        ed_og_polys(x->og, pb);
        return;
    }
    if (x->phf) {
        ed_ph_polys(x->ph, pb);
        return;
    }
    if (x->pexf) {
        ed_px_polys(x->px, pb);
        return;
    }
    if (x->raster) {
        x->sw->polys(x->sw, pb);
        return;
    }
    if (pb == NULL || pb->np <= 0)
        return;
    set_pen(x, x->pal->pix[pb->color], ED_DASH_SOLID, 1);
    XSetStipple(x->dpy, x->gc, x->dots);
    XSetFillStyle(x->dpy, x->gc, FillStippled);
    for (p = 0; p < pb->np; p++) {
        /* every loop closed, and after each back to the very first point:
           with the even-odd rule the holes stay open and the bridges
           cancel */
        at = 0;
        for (l = 0; l < pb->nloop[p]; l++, k++) {
            n = loop_pts(x, pb, pb->idx + off, pb->llen[k], at);
            off += pb->llen[k];
            if (n > 0 && at > 0) {
                ptgrow(x, at + n + 1);
                x->pt[at + n++] = x->pt[0];
            }
            at += n;
        }
        if (at >= 4) {
            XFillPolygon(x->dpy, x->model, x->gc, x->pt, at, Complex,
                         CoordModeOrigin);
            x0 = y0 = 32767;
            x1 = y1 = -32767;
            for (n = 0; n < at; n++) {
                x0 = ED_MIN(x0, x->pt[n].x);
                y0 = ED_MIN(y0, x->pt[n].y);
                x1 = ED_MAX(x1, x->pt[n].x);
                y1 = ED_MAX(y1, x->pt[n].y);
            }
            ed_tile_box(x->ink, x->w, x->h, x0, y0, x1, y1);
        }
    }
    XSetFillStyle(x->dpy, x->gc, FillSolid);
}

static int flush(xwire *x, int n)
{
    const XSegment *s = x->seg;
    int i;

    if (n > 0)
        XDrawSegments(x->dpy, x->model, x->gc, x->seg, n);
    for (i = 0; i < n; i++, s++)
        ed_tile_line(x->ink, x->w, x->h, s->x1, s->y1, s->x2, s->y2,
                     x->wide);
    return !(x->b.interruptible && x->b.poll != NULL &&
             x->b.poll(x->b.poll_arg));
}

/* OpenGL, PHIGS or PEX drew lines.  Stopped (ok 0), what there is of
   the frame is never shown. */
static int hw_lines(xwire *x, int ok)
{
    if (!ok)
        x->pend = 0;
    return ok;
}

static int xw_lines(ed_backend *b, const ed_lbatch *lb)
{
    int (*poll)(void *) = b->interruptible ? b->poll : NULL;
    xwire *x = (xwire *)b;
    const ed_camera *c = x->cam;
    double *v, sx, sy, o[4];
    double xmin = -ED_CAM_GUARD, ymin = -ED_CAM_GUARD;
    double xmax = c->w + ED_CAM_GUARD, ymax = c->h + ED_CAM_GUARD;
    const int *ef = NULL;
    int i, a, z, first, n = 0;

    if (x->paint) {
        if (lb->ne > 0 && x->nql < ED_SCN_MAXB)
            x->ql[x->nql++] = *lb;
        return 1;
    }
    if (x->oglf)
        return hw_lines(x, ed_og_lines(x->og, lb, poll, b->poll_arg));
    if (x->phf)
        return hw_lines(x, ed_ph_lines(x->ph, lb, poll, b->poll_arg));
    if (x->pexf)
        return hw_lines(x, ed_px_lines(x->px, lb, poll, b->poll_arg));
    if (x->raster) {
        x->sw->lines(x->sw, lb);
        return !(b->interruptible && b->poll != NULL &&
                 b->poll(b->poll_arg));
    }
    if (lb->ne <= 0)
        return 1;
    set_pen(x, x->pal->pix[lb->color], lb->dash, lb->width);
    x->wide = lb->width > 1 ? lb->width / 2 + 1 : 1;
    if (x->wpb != NULL && lb->key != 0 && lb->key == x->wpb->key)
        ef = lb->ef;

    /* Transform each vertex once, however many edges use it
       (ARCHITECTURE 7.4), also those of the batches after this one. */
    first = x->pvof == lb->v ? x->npv : 0;
    if (lb->nv > x->cap) {
        grow(x, lb->nv);
        first = 0;
    }
    x->pvof = lb->v;
    x->npv = first > lb->nv ? first : lb->nv;
    for (i = first; i < lb->nv; i++) {
        v = x->pv + 3 * i;
        ed_cam_to_view(c, lb->v[i], v);
        x->in[i] = 0;
        if (c->ortho) {
            sx = c->w * 0.5 + c->scale * v[0];
            sy = c->h * 0.5 - c->scale * v[1];
        } else if (v[2] >= c->near_d) {
            sx = c->w * 0.5 + c->focal * v[0] / v[2];
            sy = c->h * 0.5 - c->focal * v[1] / v[2];
        } else {
            continue;
        }
        if (sx < xmin || sx > xmax || sy < ymin || sy > ymax)
            continue;
        x->in[i] = 1;
        x->ps[2 * i] = px(sx);
        x->ps[2 * i + 1] = px(sy);
    }

    for (i = 0; i < lb->ne; i++) {
        if (ef != NULL && ef[2 * i] >= 0 && ef[2 * i + 1] >= 0 &&
            x->far[ef[2 * i]] && x->far[ef[2 * i + 1]])
            continue;
        a = lb->e[2 * i];
        z = lb->e[2 * i + 1];
        if (x->in[a] && x->in[z]) {
            x->seg[n].x1 = x->ps[2 * a];
            x->seg[n].y1 = x->ps[2 * a + 1];
            x->seg[n].x2 = x->ps[2 * z];
            x->seg[n].y2 = x->ps[2 * z + 1];
        } else if (ed_cam_seg_view(c, x->pv + 3 * a, x->pv + 3 * z, o)) {
            x->seg[n].x1 = px(o[0]);
            x->seg[n].y1 = px(o[1]);
            x->seg[n].x2 = px(o[2]);
            x->seg[n].y2 = px(o[3]);
        } else {
            continue;
        }
        if (++n == CHUNK) {
            if (!flush(x, n))
                return 0;
            n = 0;
        }
    }
    return flush(x, n);
}

/* ---- quick frames ------------------------------------------------- */

/* pixel k spans k .. k + 1, as in r_soft.c; X has its center at k */
static short pxf(double v)
{
    return px(v - 0.5);
}

/* the one pixel value nearest to rgb */
static unsigned long flat_pix(xwire *x, unsigned long rgb)
{
    ed_paint p;

    ed_xc_paint(x->pal, rgb, &p);
    return (unsigned long)p.p[1];       /* the dither's middle */
}

static unsigned long face_pix(xwire *x, const ed_pface *d)
{
    const ed_pbatch *pb = x->qpb;
    const unsigned long *mr = pb->mrgb != NULL ? pb->mrgb + 2 * d->f : NULL;
    int cls = pb->cls != NULL ? pb->cls[d->f] : 0;

    return flat_pix(x, ed_sw_face_rgb(d->pl, d->back, cls, x->b.style, mr));
}

/* d's points into x->pt, its loops joined: every loop closed, and after
   each back to the very first point (see xw_polys()).  Returns how many;
   *shape: for XFillPolygon. */
static int face_pts(xwire *x, const ed_pface *d, int *shape)
{
    const double *q;
    XPoint *t;
    long cr;
    int l, i, n, at = 0, left = 0, right = 0;

    ptgrow(x, d->nq + 2 * d->nl + 1);
    for (l = d->l0; l < d->l0 + d->nl; l++) {
        q = ed_pt_loop(x->pnt, l, &n);
        if (n == 0)
            continue;
        t = x->pt + at;
        for (i = 0; i < n; i++) {
            t[i].x = pxf(q[2 * i]);
            t[i].y = pxf(q[2 * i + 1]);
        }
        t[n] = t[0];
        at += n + 1;
        if (t != x->pt)
            x->pt[at++] = x->pt[0];
    }
    *shape = Complex;
    if (d->nl == 1 && at >= 4) {
        /* turns one way only: the server's fast case */
        t = x->pt;
        n = at - 1;
        for (i = 0; i < n; i++) {
            const XPoint *a = t + i, *b = t + (i + 1) % n;
            const XPoint *c = t + (i + 2) % n;

            cr = (long)(b->x - a->x) * (c->y - b->y) -
                 (long)(b->y - a->y) * (c->x - b->x);
            left |= cr < 0;
            right |= cr > 0;
        }
        if (!left || !right)
            *shape = Convex;
    }
    return at;
}

/* is face f one of the selected ones? */
static int picked(const xwire *x, int f)
{
    const ed_pbatch *s = x->qsel;
    const int *idx;
    int p, l, n, k = 0, off = 0;

    if (s == NULL || s->np <= 0 || s->v != x->qpb->v)
        return 0;
    idx = ed_pt_corners(x->pnt, f, &n);
    for (p = 0; p < s->np; p++) {
        if (s->llen[k] == n &&
            memcmp(s->idx + off, idx, (size_t)n * sizeof(int)) == 0)
            return 1;
        for (l = 0; l < s->nloop[p]; l++, k++)
            off += s->llen[k];
    }
    return 0;
}

/* The tiles a box (x0 y0 x1 y1) touches: first and last in t[0..1]
   across, t[2..3] down.  0: none. */
static int box_tiles(const xwire *x, const double *box, int *t)
{
    t[0] = box[0] < 1.0 ? 0 : ((int)box[0] - 1) >> ED_TSHIFT;
    t[2] = box[1] < 1.0 ? 0 : ((int)box[1] - 1) >> ED_TSHIFT;
    t[1] = (box[2] > x->w - 2.0 ? x->w - 1 : (int)box[2] + 1) >> ED_TSHIFT;
    t[3] = (box[3] > x->h - 2.0 ? x->h - 1 : (int)box[3] + 1) >> ED_TSHIFT;
    return box[2] >= -1.0 && box[3] >= -1.0 && box[0] <= x->w &&
           box[1] <= x->h;
}

/* What the faces make of each tile: cov and uni (before the lines). */
static void covered(xwire *x)
{
    const ed_pface *d;
    const double *q, *a, *b;
    unsigned long *u, pix;
    double lo, hi, y0, y1, nx, ny, e, turn;
    int tw = ED_TILES(x->w), k, i, n, r, c, t[4], c0, c1;

    u = x->uni0;
    x->uni0 = x->uni;
    x->uni = u;
    no_uni(u, tw * ED_TILES(x->h));
    memset(x->cov, 0, (size_t)tw * (size_t)ED_TILES(x->h));
    for (k = 0; k < ed_pt_count(x->pnt); k++) {
        d = ed_pt_face(x->pnt, k);
        if (!box_tiles(x, d->box, t))
            continue;
        for (r = t[2]; r <= t[3]; r++)
            no_uni(u + r * tw + t[0], t[1] - t[0] + 1);
        if (d->nl != 1 || d->box[2] - d->box[0] < ED_TSIZE ||
            d->box[3] - d->box[1] < ED_TSIZE)
            continue;
        q = ed_pt_loop(x->pnt, d->l0, &n);
        for (i = 0, turn = 0.0; i < n; i++) {
            a = q + 2 * i;
            b = q + 2 * ((i + 1) % n);
            turn += a[0] * b[1] - a[1] * b[0];
        }
        pix = face_pix(x, d);
        for (r = t[2]; r <= t[3]; r++) {
            /* inside every side, with a pixel to spare, all over the
               row's height: from lo to hi.  (Right for convex faces; of
               another one this is a part, if there is any.) */
            y0 = r << ED_TSHIFT;
            y1 = y0 + ED_TSIZE;
            lo = -1.0;
            hi = x->w + ED_TSIZE;
            for (i = 0; i < n && lo < hi; i++) {
                a = q + 2 * i;
                b = q + 2 * ((i + 1) % n);
                nx = turn > 0.0 ? a[1] - b[1] : b[1] - a[1];
                ny = turn > 0.0 ? b[0] - a[0] : a[0] - b[0];
                e = nx * a[0] + ny * a[1] + fabs(nx) + fabs(ny) -
                    ny * (ny > 0.0 ? y0 : y1);
                if (nx > 1e-9)
                    lo = ED_MAX(lo, e / nx);
                else if (nx < -1e-9)
                    hi = ED_MIN(hi, e / nx);
                else if (e > 0.0)
                    hi = lo;
            }
            if (lo >= hi)
                continue;
            c0 = lo <= 0.0 ? 0 : ((int)lo + ED_TSIZE) >> ED_TSHIFT;
            c1 = hi >= x->w ? tw : (int)hi >> ED_TSHIFT;
            for (c = c0; c < c1; c++) {
                x->cov[r * tw + c] = 1;
                u[r * tw + c] = pix;
            }
        }
    }
}

static void paint_face(xwire *x, const ed_pface *d)
{
    int n, shape;

    n = face_pts(x, d, &shape);
    if (n < 4)
        return;
    ed_tile_box(x->ink, x->w, x->h, (int)ED_MAX(d->box[0] - 1.0, -9.0),
                (int)ED_MAX(d->box[1] - 1.0, -9.0),
                (int)ED_MIN(d->box[2] + 1.0, x->w + 9.0),
                (int)ED_MIN(d->box[3] + 1.0, x->h + 9.0));
    set_pen(x, face_pix(x, d), ED_DASH_SOLID, 1);
    XFillPolygon(x->dpy, x->model, x->gc, x->pt, n, shape,
                 CoordModeOrigin);
    if (picked(x, d->f)) {
        set_pen(x, x->pal->pix[ED_COL_SELECT], ED_DASH_SOLID, 1);
        XSetStipple(x->dpy, x->gc, x->dots);
        XSetFillStyle(x->dpy, x->gc, FillStippled);
        XFillPolygon(x->dpy, x->model, x->gc, x->pt, n, shape,
                     CoordModeOrigin);
        XSetFillStyle(x->dpy, x->gc, FillSolid);
        ed_tile_box(x->lmk, x->w, x->h, (int)ED_MAX(d->box[0], 0.0),
                    (int)ED_MAX(d->box[1], 0.0),
                    (int)ED_MIN(d->box[2], (double)x->w),
                    (int)ED_MIN(d->box[3], (double)x->h));
    }
}

/* n segments of x->seg with pen gc, and their tiles */
static void segments(xwire *x, GC gc, int n)
{
    const XSegment *s = x->seg;
    int i;

    if (n <= 0)
        return;
    XDrawSegments(x->dpy, x->model, gc, x->seg, n);
    for (i = 0; i < n; i++, s++)
        ed_tile_line(x->lmk, x->w, x->h, s->x1, s->y1, s->x2, s->y2,
                     x->wide);
}

static int add_seg(xwire *x, GC gc, int n, const double *o)
{
    XSegment *s = &x->seg[n];

    s->x1 = pxf(o[0]);
    s->y1 = pxf(o[1]);
    s->x2 = pxf(o[2]);
    s->y2 = pxf(o[3]);
    if (++n < CHUNK)
        return n;
    segments(x, gc, n);
    return 0;
}

/* The faces, each with the edges that show on it, then the other lines
   where no face hides them. */
static void paint_all(xwire *x)
{
    const ed_lbatch *lb, *mesh = NULL;
    double o[4 * 64];
    int i, j, k, e, n, m, np, under;

    for (i = 0; i < x->nql && mesh == NULL; i++)
        if (x->ql[i].key != 0 && x->ql[i].key == x->qpb->key)
            mesh = &x->ql[i];
    if (x->egc == NULL) {
        x->egc = XCreateGC(x->dpy, x->win, 0, NULL);
        XSetForeground(x->dpy, x->egc, x->pal->pix[ED_COL_EDGE]);
    }
    if (mesh != NULL)
        ed_pt_edges(x->pnt, mesh);
    x->wide = 1;
    np = ed_pt_count(x->pnt);
    for (k = 0; k < np; k++) {
        paint_face(x, ed_pt_face(x->pnt, k));
        n = 0;
        if (mesh != NULL)
            for (e = ed_pt_edge1(x->pnt, k); e >= 0;
                 e = ed_pt_next(x->pnt, e))
                if (ed_pt_seg(x->pnt, mesh->e[2 * e], mesh->e[2 * e + 1],
                              o))
                    n = add_seg(x, x->egc, n, o);
        segments(x, x->egc, n);
    }
    /* in the order they came: what comes before the model's edges is
       drawn over by them (under) */
    for (i = 0, under = 1; i < x->nql; i++) {
        lb = &x->ql[i];
        set_pen(x, x->pal->pix[lb->color], lb->dash, lb->width);
        x->wide = lb->width > 1 ? lb->width / 2 + 1 : 1;
        n = 0;
        if (lb == mesh) {
            under = 0;
            for (e = ed_pt_edge1(x->pnt, np); e >= 0;
                 e = ed_pt_next(x->pnt, e)) {
                m = ed_pt_line(x->pnt, lb->v[lb->e[2 * e]],
                               lb->v[lb->e[2 * e + 1]], 0, o, 64);
                for (j = 0; j < m; j++)
                    n = add_seg(x, x->gc, n, o + 4 * j);
            }
        } else {
            for (e = 0; e < lb->ne; e++) {
                m = ed_pt_line(x->pnt, lb->v[lb->e[2 * e]],
                               lb->v[lb->e[2 * e + 1]], under, o, 64);
                for (j = 0; j < m; j++)
                    n = add_seg(x, x->gc, n, o + 4 * j);
            }
        }
        segments(x, x->gc, n);
    }
    for (i = 0, n = ED_TILES(x->w) * ED_TILES(x->h); i < n; i++)
        if (x->lmk[i]) {
            x->ink[i] = 1;
            x->uni[i] = NO_PIX;
            x->lmk[i] = 0;
        }
}

/* Quick frames: by the CPU, in order, without depth (r_soft.c), where
   the server takes a picture from shared memory.  Else a picture would
   be long on its way, and the server fills the polygons itself. */
static int xw_quick(ed_backend *b, const ed_camera *c, const ed_pbatch *pb)
{
    xwire *x = (xwire *)b;
    int r;

    x->quick = 0;
    x->hwq = 0;
    if (b->style == ED_STYLE_WIRE || b->xray || b->backedges ||
        x->pal->mono)
        return 0;
    /* a driver that paints on the board (ed_og_paints): its frame,
       also where it draws the others too */
    if (x->og != NULL && ed_og_paints(x->og) && ed_og_quick(x->og, c, pb)) {
        x->hwq = 1;
        return 1;
    }
    if (by_hw(x, b))
        return 0;
    if (x->sw != NULL && ed_xw_shm(b)) {
        x->sw->style = b->style;
        x->sw->xray = x->sw->backedges = 0;
        r = x->sw->quick(x->sw, c, pb);
        if (r != 0)
            return r;
    }
    if (x->pnt == NULL)
        x->pnt = ed_pt_create();
    if (!ed_pt_order(x->pnt, c, pb))
        return 0;
    x->qpb = pb;
    x->quick = 1;
    return 1;
}

static int xw_prep(ed_backend *b, const ed_pbatch *pb)
{
    xwire *x = (xwire *)b;

    if (x->pal->mono || by_hw(x, b) || x->sw == NULL || !ed_xw_shm(b))
        return 0;
    return x->sw->prep(x->sw, pb);
}

/* ---- composing ----------------------------------------------------- */

/* compose() when PHIGS, PEX or OpenGL shows its frames in a window:
   show the new one, with the overlays on it (n 0 where they have a
   window of their own).  To take old overlays away, PHIGS draws its
   frame again; the others need a new frame (see r_pex.h).  OpenGL
   draws its overlays itself, before the frame shows: for new ones it
   needs a new frame too. */
static void win_compose(xwire *x, const ed_oitem *o, int n)
{
    int drawn = 0;

    if (x->pend) {
        if (x->phf) {
            ed_ph_end(x->ph);
        } else if (x->pexf) {
            ed_px_end(x->px);
            /* before the buffer shows: they don't blink */
            ed_ov_draw(&x->pen, ed_px_target(x->px), o, n);
            drawn = 1;
            ed_px_show(x->px);
        } else {
            ed_og_end(x->og, o, n);
            drawn = 1;
        }
    } else if (x->onwin == ON_WIN && x->phf) {
        if (x->winov)
            ed_ph_redraw(x->ph);
    } else if (x->onwin != ON_WIN || x->winov || (x->oglf && n > 0)) {
        x->b.redo = 1;
        return;
    }
    x->pend = 0;
    x->mchg = 0;
    x->winov = n > 0;
    if (n > 0 && !drawn)
        ed_ov_draw(&x->pen, x->win, o, n);
    x->onwin = x->show = ON_WIN;
    x->back_ok = x->have_ovb = 0;
    x->npr = 0;
    x->full = 0;
}

static void xw_compose(ed_backend *b, const ed_oitem *o, int n)
{
    xwire *x = (xwire *)b;
    int i, n0, nb[4], all[4], src, painted = x->paint;

    if (painted) {
        paint_all(x);
        x->paint = 0;
    }
    if (x->ow != NULL) {
        ed_ow_show(x->ow, o, n);
        n = 0;                  /* none on the picture */
    }
    if (x->phf || x->pexf || x->oglf) {
        win_compose(x, o, n);
        return;
    }
    all[0] = all[1] = 0;
    all[2] = x->w;
    all[3] = x->h;
    x->npr = 0;
    x->full = x->mchg == 1 || x->nopart;
    if (x->mchg == 3) {
        n0 = ED_TILES(x->w) * ED_TILES(x->h);
        for (i = 0; i < n0; i++) {
            x->chg[i] |= x->ink[i];
            if (painted && x->uni[i] != NO_PIX && x->uni[i] == x->uni0[i])
                x->chg[i] = 0;          /* as it was */
        }
        if (!x->full) {
            x->npr = ed_tile_rects(x->chg, x->w, x->h, x->pr, MAXR - 2);
            if (x->npr == 1 && x->pr[2] == x->w && x->pr[3] == x->h)
                x->full = 1;
        }
        memset(x->chg, 0, (size_t)n0);
    }
    if (x->raster && x->pending) {
        image_rects(x);             /* what changed, into pr */
        x->pending = 0;
    }
    x->mchg = 0;
    src = x->raster ? ON_IMAGE : ON_MODEL;      /* the model layer */

    if (n <= 0) {
        /* the window may still show overlays: their box again */
        if (x->onwin != src) {
            if (x->onwin == ON_BACK && x->back_ok && x->backsrc == src &&
                x->have_ovb)
                add_rect(x, x->ovb[0], x->ovb[1], x->ovb[2], x->ovb[3]);
            else
                x->full = 1;
        }
        x->back_ok = x->have_ovb = 0;
        x->show = src;
        return;
    }
    if (x->back == None) {
        x->back = XCreatePixmap(x->dpy, x->win, (unsigned int)x->w,
                                (unsigned int)x->h, (unsigned int)x->depth);
        x->back_ok = 0;
    }
    ed_ov_box(&x->pen, o, n, nb);
    if (!x->back_ok || x->full || x->backsrc != src) {
        blit(x, src, x->back, all);
        x->back_ok = 0;
    } else {
        /* only where the model changed and where the overlays were */
        for (i = 0; i < x->npr; i++)
            blit(x, src, x->back, x->pr + 4 * i);
        if (x->have_ovb)
            blit(x, src, x->back, x->ovb);
    }
    x->backsrc = src;
    ed_ov_draw(&x->pen, x->back, o, n);
    if (x->onwin != ON_BACK || !x->back_ok) {
        x->full = 1;
    } else {
        if (x->have_ovb)
            add_rect(x, x->ovb[0], x->ovb[1], x->ovb[2], x->ovb[3]);
        add_rect(x, nb[0], nb[1], nb[2], nb[3]);
    }
    memcpy(x->ovb, nb, sizeof nb);
    x->have_ovb = 1;
    x->back_ok = 1;
    x->show = ON_BACK;
}

static void xw_present(ed_backend *b)
{
    xwire *x = (xwire *)b;
    int i, all[4];

    all[0] = all[1] = 0;
    all[2] = x->w;
    all[3] = x->h;
    if (x->show != ON_NONE) {
        if (x->show != ON_WIN)
            gl_up(x, 0);        /* X's picture, in the window under it */
        if (x->full || x->onwin != x->show)
            blit(x, x->show, x->win, all);
        else
            for (i = 0; i < x->npr; i++)
                blit(x, x->show, x->win, x->pr + 4 * i);
        x->onwin = x->show;
    }
    x->npr = 0;
    x->full = 0;
    /* Wait for the server: never queue frames faster than it draws,
       which matters on slow framebuffers and remote displays. */
    XSync(x->dpy, False);
}

static void xw_expose(ed_backend *b, int ex, int ey, int ew, int eh)
{
    xwire *x = (xwire *)b;
    int r[4];

    r[0] = ex < 0 ? 0 : ex;
    r[1] = ey < 0 ? 0 : ey;
    r[2] = ex + ew > x->w ? x->w - r[0] : ex + ew - r[0];
    r[3] = ey + eh > x->h ? x->h - r[1] : ey + eh - r[1];
    blit(x, x->onwin, x->win, r);
    if (x->onwin == ON_WIN || x->onwin == ON_MOVED)
        b->stale = 1;       /* OpenGL, PHIGS and PEX drew nothing where
                               their window was covered */
}

static void xw_close(ed_backend *b)
{
    xwire *x = (xwire *)b;

    free_maps(x);
    free_image(x, &x->pic);
    free_image(x, &x->big);
    if (x->sw != NULL)
        x->sw->close(x->sw);
    ed_px_close(x->px);
    ed_og_close(x->og);
    if (x->glw != None)
        XDestroyWindow(x->dpy, x->glw);
    ed_ph_close(x->ph);
    ed_ow_close(x->ow);
    XFreePixmap(x->dpy, x->dots);
    ed_pen_close(&x->pen);
    if (x->pen.font != NULL)
        XFreeFont(x->dpy, x->pen.font);
    if (x->egc != NULL)
        XFreeGC(x->dpy, x->egc);
    ed_pt_free(x->pnt);
    ed_free(x->cl[0]);
    ed_free(x->cl[1]);
    ed_free(x->pt);
    ed_free(x->pv);
    ed_free(x->ps);
    ed_free(x->in);
    ed_free(x->far);
    ed_free(x);
}

int ed_xw_use_pex(ed_backend *b, char *why, size_t n)
{
    xwire *x = (xwire *)b;

    if (x->px == NULL)
        x->px = ed_px_open(x->dpy, x->win, x->pal->visual, why, n);
    return x->px != NULL;
}

const char *ed_xw_pex(ed_backend *b)
{
    xwire *x = (xwire *)b;

    return x->px != NULL ? ed_px_name(x->px) : NULL;
}

/* OpenGL's own window: a child of the viewport window, of its visual
   and over all of it, under the overlays' window.  Nothing is its
   background, so mapping it clears nothing; its Expose events are for
   ed_xw_glwin()'s caller, the pointer's and the keys' go on to the
   viewport window. */
static void gl_window(xwire *x)
{
    XSetWindowAttributes wa;

    wa.background_pixmap = None;
    wa.border_pixel = 0;
    wa.event_mask = ExposureMask;
    x->glw = XCreateWindow(x->dpy, x->win, 0, 0, (unsigned int)x->w,
                           (unsigned int)x->h, 0, CopyFromParent,
                           InputOutput, CopyFromParent, CWBackPixmap |
                           CWBorderPixel | CWEventMask, &wa);
    XLowerWindow(x->dpy, x->glw);
    /* (its first Expose event is kept: it asks for the first frame, as
       the viewport window under it gets none) */
    XMapWindow(x->dpy, x->glw);
    XSync(x->dpy, False);
    x->glup = 1;
}

int ed_xw_use_ogl(ed_backend *b, int hard, char *why, size_t n)
{
    xwire *x = (xwire *)b;
    int soft;

    if (x->og == NULL) {
        gl_window(x);
        x->og = ed_og_open(x->dpy, x->glw, x->pal->visual, x->pen.font,
                           why, n);
    }
    x->ogall = !hard;
    /* (a driver that draws the quick frames only: no new cells then,
       r_soft.c's frames bring them) */
    if (x->og != NULL)
        ed_og_colors(x->og, x->ogall ? ed_xc_paint : ed_xc_near, x->pal);
    soft = x->og != NULL ? ed_og_soft(x->og) : 0;
    if (hard && soft != 0 && !(hard == 2 && soft == 2)) {
        ed_snprintf(why, n, "%s draws on the CPU", ed_og_name(x->og));
        ed_og_close(x->og);
        x->og = NULL;
    }
    if (x->og == NULL && x->glw != None) {
        XDestroyWindow(x->dpy, x->glw);
        x->glw = None;
        x->glup = 0;
    }
    return x->og != NULL;
}

Window ed_xw_glwin(ed_backend *b)
{
    xwire *x = (xwire *)b;

    return x->glw;
}

int ed_xw_ogl_read(ed_backend *b, int x0, int y0, int w, int h,
                   unsigned char *rgb)
{
    xwire *x = (xwire *)b;

    return x->og != NULL && x->glup && ed_og_read(x->og, x0, y0, w, h, rgb);
}

const char *ed_xw_ogl(ed_backend *b)
{
    xwire *x = (xwire *)b;

    return x->og != NULL ? ed_og_name(x->og) : NULL;
}

int ed_xw_use_phigs(ed_backend *b, char *why, size_t n)
{
    xwire *x = (xwire *)b;

    if (x->ph == NULL)
        x->ph = ed_ph_open(x->dpy, x->win, x->pal->visual, why, n);
    return x->ph != NULL;
}

const char *ed_xw_phigs(ed_backend *b)
{
    xwire *x = (xwire *)b;

    return x->ph != NULL ? ed_ph_name(x->ph) : NULL;
}

Window ed_xw_use_ovl(ed_backend *b, const ed_ovvis *v)
{
    xwire *x = (xwire *)b;

    if (x->ow == NULL && (x->ph != NULL || x->px != NULL || x->og != NULL))
        x->ow = ed_ow_open(x->dpy, x->win, v, x->pen.font, x->w, x->h);
    return ed_xw_ovl(b);
}

Window ed_xw_ovl(ed_backend *b)
{
    xwire *x = (xwire *)b;

    return x->ow != NULL ? ed_ow_window(x->ow) : None;
}

void ed_xw_info(ed_backend *b, ed_sbuf *sb)
{
    static const char row[] = "  %-24s ";
    xwire *x = (xwire *)b;
    const char *hw = x->og != NULL ? ed_og_name(x->og) :
                     x->ph != NULL ? ed_ph_name(x->ph) :
                     x->px != NULL ? ed_px_name(x->px) : NULL;

    ed_sb_add(sb, "Drawing\n");
    ed_sb_printf(sb, row, "Faces");
    ed_sb_printf(sb, "%s\n", hw != NULL ? hw : "the CPU");
    ed_sb_printf(sb, row, "Lines");
    ed_sb_printf(sb, "%s\n", hw != NULL ? hw : "X");
    ed_sb_printf(sb, row, "X-ray, Back Edges");
    ed_sb_add(sb, "the CPU\n");
    ed_sb_printf(sb, row, "CPU Pictures to X by");
    ed_sb_printf(sb, "%s\n", ed_xw_shm(b) ? "MIT-SHM (shared memory)"
                                           : "XPutImage");
    if (x->glw != None) {
        ed_sb_printf(sb, row, "3D Window");
        ed_sb_printf(sb, "0x%lx, a child of the viewport's\n",
                     (unsigned long)x->glw);
    }
    ed_sb_printf(sb, row, "Guides, Rubber Bands");
    if (x->ow != NULL)
        ed_sb_printf(sb, "overlay planes, window 0x%lx\n",
                     (unsigned long)ed_ow_window(x->ow));
    else if (x->og != NULL)
        ed_sb_add(sb, "drawn on each frame by the 3D library\n");
    else
        ed_sb_add(sb, "X, over the picture\n");
    ed_sb_add(sb, "\n");
    if (x->og != NULL)
        ed_og_info(x->og, sb);
    if (x->ph != NULL)
        ed_ph_info(x->ph, sb);
    if (x->px != NULL)
        ed_px_info(x->px, sb);
}

void ed_xw_ovl_expose(ed_backend *b, int x0, int y0, int w, int h)
{
    xwire *x = (xwire *)b;

    if (x->ow != NULL)
        ed_ow_expose(x->ow, x0, y0, w, h);
}

ed_backend *ed_xw_create(Display *dpy, Window win, int depth,
                         ed_xpal *pal, int w, int h, const char *font)
{
    /* a sparse dot pattern, 4 x 4: selected faces (UX_SPEC 4.1) */
    static char dots[4] = { 0x01, 0x00, 0x04, 0x00 };
    xwire *x = (xwire *)ed_calloc(1, sizeof *x);
    XFontStruct *f = NULL;

    x->b.name = "xwire";
    x->b.resize = xw_resize;
    x->b.part = xw_part;
    x->b.again = xw_again;
    x->b.quick = xw_quick;
    x->b.prep = xw_prep;
    x->b.begin = xw_begin;
    x->b.faces = xw_faces;
    x->b.polys = xw_polys;
    x->b.lines = xw_lines;
    x->b.compose = xw_compose;
    x->b.present = xw_present;
    x->b.expose = xw_expose;
    x->b.close = xw_close;

    x->dpy = dpy;
    x->win = win;
    x->depth = depth;
    x->pal = pal;
    x->model = x->back = None;
    x->show = x->onwin = ON_NONE;
    x->noshm = getenv("ETCHDOWN_NOSHM") != NULL;
    x->nopart = getenv("ETCHDOWN_FULLCOPY") != NULL;
    if (font != NULL)
        f = XLoadQueryFont(dpy, font);
    if (f == NULL)
        f = XLoadQueryFont(dpy, "fixed");
    ed_pen_open(&x->pen, dpy, win, pal->pix, f);
    x->gc = x->pen.gc;
    x->dots = XCreateBitmapFromData(dpy, win, dots, 4, 4);
    xw_resize(&x->b, w, h);
    return &x->b;
}
