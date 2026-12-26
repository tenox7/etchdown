/*
 * r_soft.c - the software rasterizer (see r_soft.h).  "mod" is the model
 * layer, "out" the composed image.  Same geometry as r_xwire.c:
 * near-plane clipping, a guard band, even-odd polygon fill, the 4 x 4
 * dot stipple, dash patterns.
 *
 * Hidden Line and Shaded (PLAN Phase 5) are made to be fast on machines
 * with no 3D hardware and a slow floating point unit:
 *
 * - A depth buffer of 32-bit integers.  A face is filled scanline by
 *   scanline, even-odd over all its loops (holes need no triangles).
 *   Its depth comes from its plane, which is linear over the screen (as
 *   1/z in perspective, as -z in parallel): one integer add and compare
 *   per pixel.
 * - No floating point per pixel, per span or per scanline: a face's
 *   edges are walked in 16.16 fixed point (x and the depth on the edge
 *   step by an add a row), a line's depth likewise.  Floating point is
 *   left for the setup of a face (its plane) and of an edge.
 * - Nearly every face has two edges on each row: one walks down its
 *   left side, one down its right (fill_two).  Only the others, with
 *   holes or notches, sort the crossings of a row (fill_poly).
 * - The depth buffer is not cleared: each frame's depths lie above the
 *   last one's, until the numbers run out (every ZFRAMES frames).
 * - Each vertex is projected once a frame, however many faces and edges
 *   use it.
 * - Pixels in the display's own format, colors as 4 x 4 patterns
 *   (r_soft.h): no pass converts or dithers the picture afterwards.
 * - Faces turned to the eye first: the others then mostly fail the
 *   depth test and write nothing.  The far side of a closed solid
 *   (marked by msnap.c) is not drawn at all: half the faces of most
 *   models.
 * - Only what changed is drawn again.  The view is cut into 32 x 32
 *   tiles; a tile that a face or line touched is put back to the
 *   background (and its depth cleared) at the next frame, the others
 *   are left alone, and ed_sw_damage() names the tiles the caller must
 *   send to the display.  A model that covers a quarter of the view
 *   costs a quarter.
 * - While an edit goes on (Push/Pull, Move) the camera stands still and
 *   little changes: ed_backend.part() names a rectangle, and the frame
 *   is drawn in it alone, pixel for pixel what a whole frame shows
 *   there.
 *
 * Shaded faces are flat: white in front, blue-grey behind (UX_SPEC
 * 4.1), lit by one light from the upper left of the viewer.  Edges are
 * tested against the depth buffer with a pixel's slack: a line shows
 * where it is not behind every surface in the 3 x 3 pixels around it,
 * so a face's own edges show and the edges behind it do not.  An edge
 * in an inside corner is behind both its faces at every pixel center
 * around it, by what their depths change in a pixel: it gets that much
 * more slack (of the face that changes less), or it shows with gaps.
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <math.h>
#include "port/ed_port.h"
#include "render/r_soft.h"
#include "render/bsp.h"
#include "render/glview.h"
#include "render/scene.h"
#include "render/tiles.h"

/* The view's center in this picture's units: half a pixel past the
   camera's, so that pixel k is the one around the camera's k (as the
   wire lines, the marks and the pick round): a point at x lands in
   pixel floor(x + 0.5) for faces and edges alike. */
#define CX(c)  ((c)->w * 0.5 + 0.5)
#define CY(c)  ((c)->h * 0.5 + 0.5)

#define PGUARD 2000.0
#define GLYPH  4
#define TIP_W  6                /* tooltip box: pixels per character */
#define TIP_H  15

#define TSHIFT ED_TSHIFT        /* tiles of 32 x 32 pixels */
#define TSIZE  ED_TSIZE
#define ZMAX   268435456.0      /* 2^28 depth steps over the model */
#define ZEDGE  4096             /* an edge this far behind still shows */
#define ZSAME  2048             /* the same surface, drawn again */
#define ZSLACK 4194304.0        /* the most an edge between two faces
                                   gets on top of ZEDGE (see fsl) */
#define ZFRAMES 6               /* frames from one clear to the next, */
#define ZFRAME 268440000.0      /* each this far above the last */
#define ZLIM   1879048192.0     /* no depth is above this (7 * 2^28) */
#define ZSTEEP 67108864.0       /* a face steeper than this a pixel is
                                   nearly edge on: fill_poly() */
#define TREEMS 10.0             /* work on the tree of a new model, for a
                                   frame */
#define NPAINT 64               /* paints kept (a power of two) */

static const unsigned long rgb_of[ED_NCOL] = {
    0xC8DAEAUL, 0xB4AE9CUL, 0x000000UL, 0xCC0000UL, 0x00A000UL,
    0x0000CCUL, 0x0000FFUL, 0x404040UL, 0xFFFFFFUL, 0xFFFFE1UL,
    0xA4B2BBUL, 0x00B0C0UL, 0xD000D0UL, 0xE0C000UL, 0x707070UL,
    0x9C978AUL, 0x9A8650UL, 0xF4DC78UL
};

#define SKY_TOP     0x9DBEDFUL
#define SKY_HORIZON 0xE3ECF3UL
#define FACE_FRONT  0xFFFFFFUL
#define AMBIENT     ED_SW_AMBIENT  /* on a face turned from the light */

/* to the light, in view space (x right, y up, z away): upper left,
   from the viewer's side */
static const double light[3] = { -0.35, 0.55, -0.76 };

typedef struct {
    unsigned long rgb;
    int           used;
    int           even;         /* all of p[] are the same */
    ed_paint      pt;
    ed_u32        w[16];        /* the same for whole words: for each row
                                   4, which repeat along it */
} pslot;

#define RAMP  64                /* light levels of a smooth face */
#define RPAD  16                /* and the first and last again this often,
                                   so fill_two() needs no test */
#define NRAMP 16                /* ramps kept (a power of two) */

typedef struct {
    unsigned long key;          /* the base color, | 1 << 24 faded */
    int           used;
    ed_paint      pt[RAMP + 2 * RPAD];
} rslot;

#define VF_FRONT 1              /* in front of the eye: a pixel */
#define VF_NEAR  2              /* ... and inside the guard band */
#define VF_IN    4              /* ... and inside the view: vi holds it */

/* an edge of a polygon being filled: rows y0 .. y1; at the row being
   drawn its x (16.16) and the face's depth there, and their steps a row */
struct sedge {
    int    y0, y1;
    ed_i32 x, dx, z, dz;
};

/* one side of a face with two edges a row: the edge at the row being
   drawn, and how it goes on */
struct side {
    int    i, dir, left;    /* the corner it runs to; the way round the
                               loop; how many edges may still come */
    int    y0, y1;          /* its rows in the view */
    ed_i32 x, dx;
};

/* such a face, for the loops over its pixels */
struct two {
    const double *px;       /* its corners, and the first row below each */
    const int    *ry;
    int           n;
    struct side   a, b;
    int           y, y1, k;         /* rows; the column z and l are for */
    double        x0, x1;           /* its box, also when nothing shows: */
    int           r0, r1;           /* ... its rows r0 .. r1 - 1 */
    ed_u32        z, dzx, dzy;      /* depth, and its steps */
    ed_u32        l, dlx, dly;      /* smooth: light level, 16.16 */
};

typedef struct {
    ed_backend       b;
    ed_u32           head[4], tail[4];  /* masks of a word of 4 pixels of a
                                           byte: from pixel i on; before
                                           pixel i */
    int              w, h, bpp, stride;
    unsigned char   *own;               /* our memory for the model layer */
    unsigned char   *mod, *out, *cur;   /* cur: the layer drawn into */
    long             outsz;
    unsigned char   *rgb;               /* ed_sw_pixels */
    const ed_camera *cam;
    double          *cl[2];
    int              capcl;
    double          *px;                /* projected loop points, x y */
    int             *ry;                /* ... and the first row below */
    int              cappx;
    int             *lo;                /* loops of one polygon */
    int              caplo;

    ed_paint_fn      mkpaint;
    void            *pctx;
    pslot            pc[NPAINT];
    rslot            rc[NRAMP];         /* smooth faces' paints */
    int              mono, flat;
    const ed_paint  *rp;                /* the smooth face's ramp, */
    double           la, lb, lc;        /* its level over the screen */
    double           lw[3];             /* to the light, in the world */

    /* depth (Hidden Line, Shaded) */
    ed_i32          *zb;                /* larger is nearer; 0: nothing */
    int              depth;             /* this frame tests depth */
    int              style;
    int              xray, back;        /* X-ray, Back Edges */
    int              lback;             /* these lines show dashed where
                                           hidden (Back Edges) */
    double           wbase, wscale;     /* depth -> integer steps */
    double           zoff;              /* this frame's depths start here */
    int              zframe;            /* frames since the clear */
    int              zready;
    double          *vv;                /* this frame's vertices: 6 each */
    unsigned char   *vf;                /* ... VF_* */
    ed_i32          *vi;                /* ... pixel x, y and depth */
    int              capvv, vn;
    int              vready;            /* part() filled the table */
    int              among;             /* the eye is in a solid: its far
                                           side may show */
    const ed_v3     *vsrc;
    int             *fo;                /* per polygon: idx and llen offsets */
    double          *fpl;               /* ... and its plane */
    ed_i32          *fsl;               /* ... and how far its depth goes
                                   in a pixel and a half, if its front
                                   is drawn; else -1 */
    ed_i32           eslack;            /* the edge being drawn: more slack */
    int              noprune;           /* quick frames walk all the tree */
    int              nocull;            /* no face is culled (tests) */
    int              capfo, nfo;        /* nfo: this frame's polygons */
    struct sedge    *se;                /* the edges of one polygon */
    struct sedge   **so, **sa;          /* by first row; on this row */
    int              capse;

    /* the background, and what changed */
    int              hrz, ground;
    unsigned long   *bgrow, *bgnew;     /* each row's background color */
    int              tw, th;
    unsigned char   *td, *tu;           /* tiles: touched; to send; */
    unsigned char   *tz;                /* with depths since the clear */
    int              fresh;             /* draw everything again */

    /* where faces and lines draw: the view, or part()'s rectangle */
    int              cx0, cy0, cx1, cy1;
    int              part;              /* 2: the next frame, 1: this one */
    ed_camera        lcam;              /* the last frame's camera, */
    double           zlo, zhi;          /* its depth range, 1/z or -z, */
    int              nxv;               /* ... the banana in it */
    int              zwide;             /* leave room around the range: an
                                           edit has just outgrown it */

    /* quick frames: painted far ones first, without depths */
    ed_bsp          *bsp;
    int              quick;             /* the next frame is one; */
    int              q;                 /* this is, and waits for paint() */
    const ed_pbatch *qpb, *qsel;        /* its faces, the selected ones */
    ed_lbatch        ql[ED_SCN_MAXB];   /* ... and lines */
    int              nql;
    const pslot     *qslot;             /* the face's, for fill_poly(6) */
    pslot            qpen;              /* the model's edges' */
    unsigned long    penkey;
    int              penmesh;           /* there were edges */
    unsigned char   *pen;               /* per side of the faces (bsp.h):
                                           ... 0: no line, 1: an edge, */
    int              cappen;            /* ... 2 ..: a line of ql[0 ..] */
    int             *was, nwas, capwas; /* ... which are not edges, and
                                           what they were */
    int             *loose;             /* edges that are no side */
    int              nloose, caploose;
    ed_bline        *qb;                /* the lines for the tree; */
    int             *qof;               /* ... the batch of each */
    int              nqb, capqb;
    unsigned char   *qs;                /* per polygon: is it selected */
    int              capqs;
    unsigned long   *vst, vnow;         /* per vertex: the frame it was
                                           last worked out for */
    int              capvst;
} soft;

static void paint_all(soft *s);

/* ---- pixels -------------------------------------------------------- */

static const pslot *slot(soft *s, unsigned long rgb)
{
    pslot *e = &s->pc[(rgb ^ (rgb >> 7) ^ (rgb >> 15)) & (NPAINT - 1)];
    unsigned char *c;
    ed_u16 *h;
    int i, k;

    if (!e->used || e->rgb != rgb) {
        if (s->mkpaint != NULL)
            s->mkpaint(s->pctx, rgb, &e->pt);
        else
            for (i = 0; i < 16; i++)
                e->pt.p[i] = (ed_u32)rgb;
        e->even = 1;
        for (i = 0; i < 16; i++) {
            e->even &= e->pt.p[i] == e->pt.p[0];
            c = (unsigned char *)(void *)&e->w[i];
            h = (ed_u16 *)(void *)&e->w[i];
            if (s->bpp == 1)
                for (k = 0; k < 4; k++)
                    c[k] = (unsigned char)e->pt.p[(i & ~3) | k];
            else if (s->bpp == 2)
                for (k = 0; k < 2; k++)
                    h[k] = (ed_u16)e->pt.p[(i & ~3) | ((2 * i + k) & 3)];
            else
                e->w[i] = e->pt.p[i];
        }
        e->rgb = rgb;
        e->used = 1;
    }
    return e;
}

static const ed_paint *paint(soft *s, unsigned long rgb)
{
    return &slot(s, rgb)->pt;
}

/* Words o .. end - 1 of a row, o the first of 4: w again and again. */
static void fill_words(ed_u32 *o, const ed_u32 *end, const ed_u32 *w)
{
    ed_u32 a = w[0], b = w[1], c = w[2], d = w[3];

    for (; end - o >= 8; o += 8) {
        o[0] = a;
        o[1] = b;
        o[2] = c;
        o[3] = d;
        o[4] = a;
        o[5] = b;
        o[6] = c;
        o[7] = d;
    }
    for (; end - o >= 4; o += 4) {
        o[0] = a;
        o[1] = b;
        o[2] = c;
        o[3] = d;
    }
    if (o < end)
        *o++ = a;
    if (o < end)
        *o++ = b;
    if (o < end)
        *o = c;
}

static void store(const soft *s, unsigned char *q, ed_u32 v)
{
    if (s->bpp == 1)
        *q = (unsigned char)v;
    else if (s->bpp == 2)
        *(ed_u16 *)(void *)q = (ed_u16)v;
    else
        *(ed_u32 *)(void *)q = v;
}

/* the same, where a call a pixel is too much (x, y inside the view) */
#define PUT(s, x, y, pt) do { \
        ed_u32 v_ = (pt)->p[(((y) & 3) << 2) | ((x) & 3)]; \
        unsigned char *q_ = (s)->cur + (long)(y) * (s)->stride + \
                            (long)(x) * (s)->bpp; \
        if ((s)->bpp == 1) \
            *q_ = (unsigned char)v_; \
        else if ((s)->bpp == 2) \
            *(ed_u16 *)(void *)q_ = (ed_u16)v_; \
        else \
            *(ed_u32 *)(void *)q_ = v_; \
    } while (0)

static void put(soft *s, int x, int y, const ed_paint *pt)
{
    if (x < s->cx0 || y < s->cy0 || x >= s->cx1 || y >= s->cy1)
        return;
    store(s, s->cur + (long)y * s->stride + (long)x * s->bpp,
          pt->p[((y & 3) << 2) | (x & 3)]);
}

/* Pixels x0 .. x1 - 1 of row y, which starts at row; x1 > x0. */
static void span_fill(const soft *s, unsigned char *row, int y, int x0,
                      int x1, const pslot *e)
{
    const ed_u32 *pr = e->pt.p + ((y & 3) << 2);
    unsigned char *d = row + (long)x0 * s->bpp;
    int n;

    if ((s->stride & 3) == 0) {
        for (; (x0 & 3) && x0 < x1; x0++, d += s->bpp)
            store(s, d, pr[x0 & 3]);
        n = ((x1 - x0) >> 2) * s->bpp;  /* words; 4 pixels start at w */
        if (n > 0) {
            fill_words((ed_u32 *)(void *)d, (ed_u32 *)(void *)d + n,
                       e->w + ((y & 3) << 2));
            d += 4 * (long)n;
            x0 += (x1 - x0) & ~3;
        }
    }
    for (; x0 < x1; x0++, d += s->bpp)
        store(s, d, pr[x0 & 3]);
}

/* pixels x0 .. x1 - 1 of row y of layer base */
static void row_fill(soft *s, unsigned char *base, int y, int x0, int x1,
                     const pslot *e)
{
    if (x0 < 0)
        x0 = 0;
    if (x1 > s->w)
        x1 = s->w;
    if (x0 < x1 && y >= 0 && y < s->h)
        span_fill(s, base + (long)y * s->stride, y, x0, x1, e);
}

static void rect_fill(soft *s, int x0, int y0, int x1, int y1,
                      unsigned long rgb)
{
    const pslot *e = slot(s, rgb);
    int y;

    for (y = y0; y < y1; y++)
        row_fill(s, s->cur, y, x0, x1, e);
}

/* dash on-off lengths, as r_xwire.c */
static int dash_on(int dash, int k)
{
    int on, off;

    switch (dash) {
    case ED_DASH_DOT:
        on = 2, off = 3;
        break;
    case ED_DASH_LONG:
        on = 10, off = 4;
        break;
    case ED_DASH_SHORT:
        on = 4, off = 4;
        break;
    default:
        return 1;
    }
    return k % (on + off) < on;
}

static void line(soft *s, int x0, int y0, int x1, int y1,
                 unsigned long rgb, int dash, int width)
{
    const ed_paint *pt = paint(s, rgb);
    int dx = x1 > x0 ? x1 - x0 : x0 - x1, dy = y1 > y0 ? y1 - y0 : y0 - y1;
    int sx = x0 < x1 ? 1 : -1, sy = y0 < y1 ? 1 : -1, err = dx - dy, e2;
    int k = 0, i, j, r0, r1;

    if (width < 1)
        width = 1;
    r0 = -(width - 1) / 2;
    r1 = r0 + width;
    for (;;) {
        if (dash_on(dash, k++))
            for (i = r0; i < r1; i++)
                for (j = r0; j < r1; j++)
                    put(s, x0 + i, y0 + j, pt);
        if (x0 == x1 && y0 == y1)
            break;
        e2 = 2 * err;
        if (e2 > -dy) {
            err -= dy;
            x0 += sx;
        }
        if (e2 < dx) {
            err += dx;
            y0 += sy;
        }
    }
}

static int ipx(double v)
{
    if (v < -30000.0)
        return -30000;
    if (v > 30000.0)
        return 30000;
    return (int)floor(v + 0.5);
}

static unsigned long mix(unsigned long a, unsigned long b, double t)
{
    unsigned long r = 0;
    int sh;
    double ca, cb;

    for (sh = 16; sh >= 0; sh -= 8) {
        ca = (double)((a >> sh) & 0xFF);
        cb = (double)((b >> sh) & 0xFF);
        r |= ((unsigned long)(ca + t * (cb - ca) + 0.5) & 0xFF) << sh;
    }
    return r;
}

/* ---- memory -------------------------------------------------------- */

static void release(soft *s)
{
    ed_free(s->own);
    ed_free(s->out);
    ed_free(s->rgb);
    ed_free(s->zb);
    ed_free(s->td);
    ed_free(s->tu);
    ed_free(s->tz);
    ed_free(s->bgrow);
    ed_free(s->bgnew);
    s->own = s->out = s->rgb = NULL;
    s->zb = NULL;
    s->td = s->tu = s->tz = NULL;
    s->bgrow = s->bgnew = NULL;
    s->outsz = 0;
}

/* draw in all of the view */
static void whole(soft *s)
{
    s->cx0 = s->cy0 = s->part = 0;
    s->cx1 = s->w;
    s->cy1 = s->h;
}

static void alloc(soft *s, int w, int h)
{
    release(s);
    s->w = w;
    s->h = h;
    s->stride = (w * s->bpp + 3) & ~3;
    s->own = (unsigned char *)ed_calloc((size_t)s->stride * h, 1);
    s->mod = s->cur = s->own;
    s->tw = (w + TSIZE - 1) >> TSHIFT;
    s->th = (h + TSIZE - 1) >> TSHIFT;
    s->td = (unsigned char *)ed_calloc((size_t)s->tw * s->th, 1);
    s->tu = (unsigned char *)ed_calloc((size_t)s->tw * s->th, 1);
    s->tz = (unsigned char *)ed_calloc((size_t)s->tw * s->th, 1);
    s->bgrow = (unsigned long *)ed_malloc((size_t)h * sizeof(unsigned long));
    s->bgnew = (unsigned long *)ed_malloc((size_t)h * sizeof(unsigned long));
    s->fresh = 1;
    whole(s);
}

static void sw_resize(ed_backend *b, int w, int h)
{
    soft *s = (soft *)b;

    if (w < 1)
        w = 1;
    if (h < 1)
        h = 1;
    if (s->own != NULL && w == s->w && h == s->h)
        return;
    alloc(s, w, h);
}

void ed_sw_format(ed_backend *b, int bpp, ed_paint_fn fn, void *ctx)
{
    soft *s = (soft *)b;

    if (fn == NULL || (bpp != 1 && bpp != 2))
        bpp = 4;
    s->mkpaint = fn;
    s->pctx = ctx;
    memset(s->pc, 0, sizeof s->pc);
    memset(s->rc, 0, sizeof s->rc);
    if (bpp != s->bpp) {
        s->bpp = bpp;
        alloc(s, s->w, s->h);
    }
    s->fresh = 1;
}

void ed_sw_options(ed_backend *b, int mono, int flat_sky)
{
    soft *s = (soft *)b;

    if (s->mono != mono || s->flat != flat_sky)
        s->fresh = 1;
    s->mono = mono;
    s->flat = flat_sky;
}

void ed_sw_target(ed_backend *b, unsigned char *mem, int stride)
{
    soft *s = (soft *)b;

    if (mem == NULL) {
        mem = s->own;
        stride = (s->w * s->bpp + 3) & ~3;
    }
    if (mem == s->mod && stride == s->stride)
        return;
    s->mod = s->cur = mem;
    s->stride = stride;
    s->fresh = 1;
}

const unsigned char *ed_sw_data(ed_backend *b, int *stride)
{
    soft *s = (soft *)b;

    *stride = s->stride;
    return s->mod;
}

/* ---- the background and the tiles ----------------------------------- */

static unsigned long bg_rgb(const soft *s, int y)
{
    double t;

    if (s->mono)
        return 0xFFFFFFUL;
    if (y >= s->hrz && s->ground)
        return rgb_of[ED_COL_GROUND];
    if (s->flat)
        return rgb_of[ED_COL_SKY];
    /* the gradient spans one view height above the horizon */
    t = 1.0 - (double)(s->hrz - y) / s->h;
    if (t < 0.0)
        t = 0.0;
    if (t > 1.0)
        t = 1.0;
    return mix(SKY_TOP, SKY_HORIZON, t);
}

/* pixels x0 .. x1, rows y0 .. y1 (inclusive, inside the view) changed */
static void touch(soft *s, int x0, int y0, int x1, int y1)
{
    int tx, ty;

    for (ty = y0 >> TSHIFT; ty <= y1 >> TSHIFT; ty++)
        for (tx = x0 >> TSHIFT; tx <= x1 >> TSHIFT; tx++)
            s->td[ty * s->tw + tx] = 1;
}

/* the depth buffer to 0 where it is not */
static void clear_depth(soft *s)
{
    int tx, ty, y, x0, x1, y1;

    for (ty = 0; ty < s->th; ty++) {
        y1 = (ty << TSHIFT) + TSIZE > s->h ? s->h : (ty << TSHIFT) + TSIZE;
        for (tx = 0; tx < s->tw; tx++) {
            if (!s->tz[ty * s->tw + tx])
                continue;
            x0 = tx << TSHIFT;
            for (; tx < s->tw && s->tz[ty * s->tw + tx]; tx++)
                s->tz[ty * s->tw + tx] = 0;
            x1 = tx << TSHIFT > s->w ? s->w : tx << TSHIFT;
            for (y = ty << TSHIFT; y < y1; y++)
                memset(s->zb + (long)y * s->w + x0, 0,
                       (size_t)(x1 - x0) * sizeof(ed_i32));
        }
    }
    s->zframe = 0;
}

/* part()'s rectangle back to the background, with nothing in it; its
   depths will be in the range of the rest */
static void begin_part(soft *s)
{
    int y, ty, tx;

    for (y = s->cy0; y < s->cy1; y++) {
        row_fill(s, s->mod, y, s->cx0, s->cx1, slot(s, s->bgrow[y]));
        memset(s->zb + (long)y * s->w + s->cx0, 0,
               (size_t)(s->cx1 - s->cx0) * sizeof(ed_i32));
    }
    for (ty = s->cy0 >> TSHIFT; ty <= (s->cy1 - 1) >> TSHIFT; ty++)
        for (tx = s->cx0 >> TSHIFT; tx <= (s->cx1 - 1) >> TSHIFT; tx++)
            s->tu[ty * s->tw + tx] = 1;
}

static void sw_begin(ed_backend *b, const ed_camera *c, const ed_bg *bg)
{
    soft *s = (soft *)b;
    int y, tx, ty, x0, x1, y1, depth = b->style != ED_STYLE_WIRE;
    long n = (long)s->tw * s->th;

    s->cam = c;
    s->cur = s->mod;
    s->lback = 0;
    s->zready = 0;
    s->nfo = 0;
    s->q = s->quick;
    s->quick = 0;
    s->qpb = s->qsel = NULL;
    s->nql = 0;
    if (s->part == 2) {                 /* part() was just called */
        s->part = 1;
        begin_part(s);
        return;
    }
    whole(s);
    s->vready = 0;
    if (!ed_cam_same(c, &s->lcam))
        s->zwide = 0;
    s->lcam = *c;
    if (depth != s->depth || b->style != s->style ||
        (depth && b->xray) != s->xray || (depth && b->backedges) != s->back)
        s->fresh = 1;
    s->depth = depth;
    s->style = b->style;
    s->xray = depth && b->xray;
    s->back = depth && b->backedges;
    s->vsrc = NULL;
    s->hrz = bg->horizon < -1.0 ? -1 : bg->horizon > s->h + 1.0 ? s->h + 1
                                                          : (int)bg->horizon;
    s->ground = bg->ground;
    for (y = 0; y < s->h; y++)
        s->bgnew[y] = bg_rgb(s, y);
    if (depth && s->zb == NULL) {
        s->zb = (ed_i32 *)ed_malloc((size_t)s->w * s->h * sizeof(ed_i32));
        s->fresh = 1;
    }

    if (!depth || s->fresh) {           /* everything */
        for (y = 0; y < s->h; y++) {
            row_fill(s, s->mod, y, 0, s->w, slot(s, s->bgnew[y]));
            s->bgrow[y] = s->bgnew[y];
        }
        if (depth)
            memset(s->zb, 0, (size_t)s->w * s->h * sizeof(ed_i32));
        s->zframe = 0;
        s->zoff = 0.0;
        memset(s->tz, 0, (size_t)n);
        memset(s->td, 0, (size_t)n);
        memset(s->tu, 1, (size_t)n);
        s->fresh = !depth;              /* after Wireframe: all again */
        return;
    }

    /* the tiles touched since the last frame, a run of them at a time:
       background.  Their depths stay: this frame's are all nearer. */
    for (ty = 0; ty < s->th; ty++) {
        y1 = (ty << TSHIFT) + TSIZE > s->h ? s->h : (ty << TSHIFT) + TSIZE;
        for (tx = 0; tx < s->tw; tx++) {
            if (!s->td[ty * s->tw + tx])
                continue;
            x0 = tx << TSHIFT;
            for (; tx < s->tw && s->td[ty * s->tw + tx]; tx++) {
                s->td[ty * s->tw + tx] = 0;
                s->tu[ty * s->tw + tx] = s->tz[ty * s->tw + tx] = 1;
            }
            x1 = tx << TSHIFT > s->w ? s->w : tx << TSHIFT;
            for (y = ty << TSHIFT; y < y1; y++)
                row_fill(s, s->mod, y, x0, x1, slot(s, s->bgnew[y]));
        }
    }
    if (!s->q && ++s->zframe >= ZFRAMES)
        clear_depth(s);
    s->zoff = s->zframe * ZFRAME;
    /* rows whose background changed: the horizon moved */
    for (y = 0; y < s->h; y++) {
        if (s->bgnew[y] == s->bgrow[y])
            continue;
        row_fill(s, s->mod, y, 0, s->w, slot(s, s->bgnew[y]));
        s->bgrow[y] = s->bgnew[y];
        memset(s->tu + (y >> TSHIFT) * s->tw, 1, (size_t)s->tw);
    }
}

int ed_sw_damage(ed_backend *b, int *r, int max)
{
    soft *s = (soft *)b;
    long i, nt = (long)s->tw * s->th;
    int n;

    if (s->q)
        paint_all(s);
    /* also the tiles this frame touched (they stay touched: the next
       frame puts them back) */
    for (i = 0; i < nt; i++)
        if (s->td[i] == 1) {
            s->td[i] = 2;
            s->tu[i] = 1;
        }
    n = ed_tile_rects(s->tu, s->w, s->h, r, max);
    memset(s->tu, 0, (size_t)nt);
    return n;
}

/* ---- vertices ------------------------------------------------------ */

/* One vertex: view x y z in q[0..2]; if it is in front of the eye, its
   pixel in q[3], q[4] and its depth (larger is nearer) in q[5].
   Returns 1 if it is in front. */
static int vcalc(const soft *s, ed_v3 p, double *q)
{
    const ed_camera *c = s->cam;

    ed_cam_to_view(c, p, q);
    if (c->ortho) {
        q[3] = CX(c) + c->scale * q[0];
        q[4] = CY(c) - c->scale * q[1];
        q[5] = -q[2];
        return 1;
    }
    if (q[2] < c->near_d)
        return 0;
    q[5] = 1.0 / q[2];
    q[3] = CX(c) + c->focal * q[0] * q[5];
    q[4] = CY(c) - c->focal * q[1] * q[5];
    return 1;
}

/* a depth, in the buffer's steps (not yet an integer) */
static double zsteps(const soft *s, double w)
{
    return (w - s->wbase) * s->wscale + 1.0;
}

/* ... and as one, in this frame's range */
static ed_i32 zfix(const soft *s, double v)
{
    if (v < 1.0)
        v = 1.0;
    else if (v > ZMAX + 1.0)
        v = ZMAX + 1.0;
    return (ed_i32)(v + s->zoff);
}

/* room for a table of nv vertices */
static void vgrow(soft *s, int nv)
{
    if (nv <= s->capvv)
        return;
    s->capvv = nv + nv / 2 + 64;
    ed_free(s->vv);
    ed_free(s->vf);
    ed_free(s->vi);
    s->vv = (double *)ed_malloc((size_t)s->capvv * 6 * sizeof(double));
    s->vf = (unsigned char *)ed_malloc((size_t)s->capvv);
    s->vi = (ed_i32 *)ed_malloc((size_t)s->capvv * 3 * sizeof(ed_i32));
}

/* Which of the view's sides (a pixel more) and its near plane the
   view-space point q is outside of: a bit for each.  The sides are
   planes through the eye, so this holds behind the eye too. */
static int outside(const ed_camera *c, const double *q, double tx,
                   double ty)
{
    int o = 0;

    if (q[2] < c->near_d)
        o |= 1;
    if (q[0] < -q[2] * tx)
        o |= 2;
    if (q[0] > q[2] * tx)
        o |= 4;
    if (q[1] < -q[2] * ty)
        o |= 8;
    if (q[1] > q[2] * ty)
        o |= 16;
    return o;
}

/* in[0 .. n - 1] (x y z each) cut at the plane p . (x, y, z, 1) >= 0.
   Returns the points in out; -1: more than max. */
static int clip_at(const double *in, int n, double *out, int max,
                   const double p[4])
{
    const double *a, *b;
    double da, db, t;
    int i, m = 0, j;

    for (i = 0; i < n; i++) {
        a = in + 3 * i;
        b = in + 3 * ((i + 1) % n);
        da = p[0] * a[0] + p[1] * a[1] + p[2] * a[2] + p[3];
        db = p[0] * b[0] + p[1] * b[1] + p[2] * b[2] + p[3];
        if (m >= max - 1)
            return -1;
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

static void clgrow(soft *s, int n);

/* Perspective, after the vertices are worked out: the least depth of
   what the view shows of pb's faces.  The corners in the view; and of
   each face that leaves the view its outer loop, cut at the view's
   sides and at the near plane (a hole only takes away).  1e300: nothing
   of them shows. */
static double near_shown(soft *s, const ed_pbatch *pb)
{
    const ed_camera *c = s->cam;
    double pl[5][4], tx, ty, z = 1e300, *a, *b, *t;
    const double *q;
    const int *idx;
    int p, l, i, j, n, m, k = 0, off = 0, o, all, any;

    tx = (0.5 * c->w + 1.0) / c->focal;
    ty = (0.5 * c->h + 1.0) / c->focal;
    memset(pl, 0, sizeof pl);
    pl[0][2] = 1.0;
    pl[0][3] = -c->near_d;
    pl[1][0] = 1.0;
    pl[2][0] = -1.0;
    pl[1][2] = pl[2][2] = tx;
    pl[3][1] = 1.0;
    pl[4][1] = -1.0;
    pl[3][2] = pl[4][2] = ty;
    for (i = 0, q = s->vv; i < pb->nv; i++, q += 6)
        if (q[2] < z && !outside(c, q, tx, ty))
            z = q[2];
    for (p = 0; p < pb->np; p++) {
        n = pb->llen[k];
        idx = pb->idx + off;
        for (l = 0; l < pb->nloop[p]; l++)
            off += pb->llen[k++];
        for (i = 0, all = 31, any = 0; i < n; i++) {
            o = outside(c, s->vv + 6 * idx[i], tx, ty);
            all &= o;
            any |= o;
        }
        if (all != 0 || any == 0)
            continue;           /* not in the view; or all of it is */
        clgrow(s, 2 * n + 32);
        a = s->cl[0];
        b = s->cl[1];
        for (i = 0; i < n; i++)
            memcpy(a + 3 * i, s->vv + 6 * idx[i], 3 * sizeof(double));
        for (j = 0, m = n; j < 5 && m > 0; j++) {
            m = clip_at(a, m, b, s->capcl, pl[j]);
            t = a;
            a = b;
            b = t;
        }
        if (m < 0)
            return c->near_d;   /* (too many corners: the old way) */
        for (i = 0; i < m; i++)
            if (a[3 * i + 2] < z)
                z = a[3 * i + 2];
    }
    return z;
}

/* All of pb's vertices (NULL: none) worked out once for this frame,
   however many faces and edges use a vertex; the depth range of the
   picture from them and from its points xv in front of the eye (what a
   later faces() call draws).  keep: the last frame's range stays;
   returns 0 if it does not hold them. */
static int view_all(soft *s, const ed_pbatch *pb, int keep)
{
    const ed_camera *c = s->cam;
    const ed_v3 *v = pb != NULL ? pb->v : NULL;
    const ed_v3 *x = pb != NULL ? pb->xv : NULL;
    double zmin = 1e300, zmax = -1e300, w0, w1, pad, *q, t[6];
    double gx = c->w + PGUARD, gy = c->h + PGUARD, xm = c->w - 1.0;
    double ym = c->h - 1.0, tx, ty;
    int nv = pb != NULL ? pb->nv : 0, nx = pb != NULL ? pb->nxv : 0;
    int i, among, least = 0, all;

    vgrow(s, nv);
    for (i = 0, q = s->vv; i < nv; i++, q += 6) {
        s->vf[i] = (unsigned char)vcalc(s, v[i], q);
        if (q[2] < zmin) {
            zmin = q[2];
            least = i;
        }
        if (q[2] > zmax)
            zmax = q[2];
    }
    s->vsrc = v;
    s->vn = nv;
    if (nv == 0)
        zmin = zmax = c->ortho ? 0.0 : c->dist;
    among = !c->ortho && zmin < c->near_d && ed_gv_inside(c, pb);
    if (keep && among != s->among)
        return 0;
    s->among = among;
    tx = (0.5 * c->w + 1.0) / c->focal;
    ty = (0.5 * c->h + 1.0) / c->focal;
    /* Perspective, and the nearest vertex is not in the view (the eye
       is in a large model, or near one): the range starts at the
       nearest thing the view shows.  From the nearest vertex, or the
       near plane, it has too few steps for what is far away, and edges
       behind a wall showed through it. */
    if (!c->ortho && nv > 0 && outside(c, s->vv + 6 * least, tx, ty)) {
        zmin = near_shown(s, pb);
        if (zmin > zmax)
            zmin = zmax > c->near_d ? zmax : c->dist;
    }
    /* the points: all, where some of them may show */
    for (i = 0, all = 31; i < nx && !c->ortho; i++) {
        ed_cam_to_view(c, x[i], t);
        all &= outside(c, t, tx, ty);
    }
    for (i = 0; i < nx; i++)
        if (vcalc(s, x[i], t) && (c->ortho || t[2] >= c->near_d)) {
            if (t[2] < zmin && (c->ortho || all == 0))
                zmin = t[2];
            if (t[2] > zmax)
                zmax = t[2];
        }
    if (c->ortho) {
        w0 = -zmax;
        w1 = -zmin;
    } else {
        if (zmin < c->near_d)
            zmin = c->near_d;
        if (zmax < zmin)
            zmax = zmin;
        w0 = 1.0 / zmax;
        w1 = 1.0 / zmin;
    }
    if (keep) {
        if (w0 < s->zlo || w1 > s->zhi)
            return 0;
    } else {
        pad = (w1 - w0) * (s->zwide ? 0.3 : 0.01) + fabs(w1) * 1e-9 + 1e-30;
        s->wbase = w0 - pad;
        s->wscale = ZMAX / (w1 - w0 + 2.0 * pad);
        s->zlo = w0 - 0.99 * pad;
        s->zhi = w1 + 0.99 * pad;
    }
    /* the pixel and depth of each as whole numbers: an edge between two
       vertices in the view then needs no floating point */
    for (i = 0, q = s->vv; i < nv; i++, q += 6) {
        if (!s->vf[i])
            continue;
        if (q[3] >= -PGUARD && q[3] <= gx && q[4] >= -PGUARD && q[4] <= gy)
            s->vf[i] |= VF_NEAR;
        if (q[3] >= 0.0 && q[3] <= xm && q[4] >= 0.0 && q[4] <= ym) {
            s->vf[i] |= VF_IN;
            s->vi[3 * i] = (ed_i32)q[3];
            s->vi[3 * i + 1] = (ed_i32)q[4];
            s->vi[3 * i + 2] = zfix(s, zsteps(s, q[5]));
        }
    }
    return 1;
}

/* The next frame is the last one again but for rectangle r (x0 y0 x1 y1,
   the last two outside it): draw there alone.  0: it can't be (another
   camera or style, or a depth range that does not hold the model). */
static int sw_part(ed_backend *b, const ed_camera *c, const ed_pbatch *pb,
                   const int *r)
{
    soft *s = (soft *)b;
    int x0 = r[0], y0 = r[1], x1 = r[2], y1 = r[3];

    whole(s);
    if (!s->depth || s->fresh || s->zb == NULL || b->style != s->style ||
        (b->xray != 0) != s->xray || (b->backedges != 0) != s->back ||
        !ed_cam_same(c, &s->lcam) || s->nfo == 0 || pb->np <= 0 ||
        (pb->nxv > 0) != s->nxv)
        return 0;
    s->cam = c;
    if (!view_all(s, pb, 1)) {
        s->zwide = 1;
        return 0;
    }
    x0 = x0 < 0 ? 0 : x0;
    y0 = y0 < 0 ? 0 : y0;
    x1 = x1 > s->w ? s->w : x1;
    y1 = y1 > s->h ? s->h : y1;
    if (x0 >= x1 || y0 >= y1)
        x0 = y0 = 0, x1 = y1 = 1;       /* nothing shows: one pixel */
    s->cx0 = x0;
    s->cy0 = y0;
    s->cx1 = x1;
    s->cy1 = y1;
    s->vready = 1;
    s->part = 2;                        /* 1 from begin() on */
    return 1;
}

/* vertex i of v: from this frame's table, else worked out into tmp;
   *fl gets its VF_FRONT and VF_NEAR */
static const double *vget(soft *s, const ed_v3 *v, int i, double *tmp,
                          int *fl)
{
    const ed_camera *c = s->cam;

    if (v == s->vsrc && i < s->vn) {
        *fl = s->vf[i];
        return s->vv + 6 * i;
    }
    *fl = vcalc(s, v[i], tmp);
    if (*fl && tmp[3] >= -PGUARD && tmp[3] <= c->w + PGUARD &&
        tmp[4] >= -PGUARD && tmp[4] <= c->h + PGUARD)
        *fl |= VF_NEAR;
    return tmp;
}

/* ---- polygons ------------------------------------------------------ */

static void clgrow(soft *s, int n)
{
    if (n <= s->capcl)
        return;
    s->capcl = 2 * n + 16;
    ed_free(s->cl[0]);
    ed_free(s->cl[1]);
    s->cl[0] = (double *)ed_malloc((size_t)s->capcl * 3 * sizeof(double));
    s->cl[1] = (double *)ed_malloc((size_t)s->capcl * 3 * sizeof(double));
}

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

static void pxgrow(soft *s, int n)
{
    if (n <= s->cappx)
        return;
    s->cappx = 2 * n + 64;
    s->px = (double *)ed_realloc(s->px, (size_t)s->cappx * 2 *
                                 sizeof(double));
    ed_free(s->ry);
    s->ry = (int *)ed_malloc((size_t)s->cappx * sizeof(int));
}

/* One loop as pixels, appended to s->px.  Returns points.  Nearly
   always its vertices are in front of the eye and near the view: their
   pixels are in the table.  Else it is clipped here. */
static int loop_pts(soft *s, const ed_pbatch *pb, const int *idx, int n,
                    int at)
{
    const ed_camera *c = s->cam;
    const double *q;
    double *a, *b, *t, tmp[6], gx = c->w + PGUARD, gy = c->h + PGUARD;
    int i, m = n, front;

    pxgrow(s, at + n);
    i = 0;
    if (pb->v == s->vsrc)
        for (a = s->px + 2 * at; i < n && (s->vf[idx[i]] & VF_NEAR);
             i++, a += 2) {
            q = s->vv + 6 * idx[i];
            a[0] = q[3];
            a[1] = q[4];
        }
    for (; i < n; i++) {
        q = vget(s, pb->v, idx[i], tmp, &front);
        if (!(front & VF_NEAR))
            break;
        s->px[2 * (at + i)] = q[3];
        s->px[2 * (at + i) + 1] = q[4];
    }
    if (i == n)
        return n >= 3 ? n : 0;

    clgrow(s, n * 8 + 32);
    a = s->cl[0];
    b = s->cl[1];
    for (i = 0; i < n; i++) {
        q = vget(s, pb->v, idx[i], tmp, &front);
        a[3 * i] = q[0];
        a[3 * i + 1] = q[1];
        a[3 * i + 2] = q[2];
    }
    if (!c->ortho) {
        m = clip1(a, m, b, s->capcl, 2, 1.0, c->near_d);
        t = a;
        a = b;
        b = t;
    }
    for (i = 0; i < m; i++) {
        double sx, sy;

        if (c->ortho) {
            sx = CX(c) + c->scale * a[3 * i];
            sy = CY(c) - c->scale * a[3 * i + 1];
        } else {
            sx = CX(c) + c->focal * a[3 * i] / a[3 * i + 2];
            sy = CY(c) - c->focal * a[3 * i + 1] / a[3 * i + 2];
        }
        a[3 * i] = sx;
        a[3 * i + 1] = sy;
    }
    m = clip1(a, m, b, s->capcl, 0, 1.0, -PGUARD);
    m = clip1(b, m, a, s->capcl, 0, -1.0, -gx);
    m = clip1(a, m, b, s->capcl, 1, 1.0, -PGUARD);
    m = clip1(b, m, a, s->capcl, 1, -1.0, -gy);
    if (m < 3)
        return 0;
    pxgrow(s, at + m);
    for (i = 0; i < m; i++) {
        s->px[2 * (at + i)] = a[3 * i];
        s->px[2 * (at + i) + 1] = a[3 * i + 1];
    }
    return m;
}

/* ---- depth ----------------------------------------------------------- */

/* v as a whole number, kept inside +- lim */
static ed_i32 ifix(double v, double lim)
{
    return (ed_i32)(v > lim ? lim : v < -lim ? -lim : v);
}

/* the smallest whole number not below v (|v| far inside an int) */
static int iceil(double v)
{
    int i = (int)v;

    return (double)i < v ? i + 1 : i;
}

/* A face's plane in view space (unit n, out of the face's front; then d:
   n.p = d), from its outer loop (Newell).  0 if it has no area. */
static int face_plane(soft *s, const ed_pbatch *pb, const int *idx, int n,
                      double pl[4])
{
    const double *a, *b;
    double ta[6], tb[6], len;
    int i, f;

    pl[0] = pl[1] = pl[2] = 0.0;
    for (i = 0; i < n; i++) {
        a = vget(s, pb->v, idx[i], ta, &f);
        b = vget(s, pb->v, idx[(i + 1) % n], tb, &f);
        pl[0] += (a[1] - b[1]) * (a[2] + b[2]);
        pl[1] += (a[2] - b[2]) * (a[0] + b[0]);
        pl[2] += (a[0] - b[0]) * (a[1] + b[1]);
    }
    len = sqrt(pl[0] * pl[0] + pl[1] * pl[1] + pl[2] * pl[2]);
    if (len <= 0.0)
        return 0;
    /* view space is mirrored (z points away from the viewer): the loop
       turns the other way there, so Newell's sum points inward */
    for (i = 0; i < 3; i++)
        pl[i] /= -len;
    a = vget(s, pb->v, idx[0], ta, &f);
    pl[3] = pl[0] * a[0] + pl[1] * a[1] + pl[2] * a[2];
    return 1;
}

/* 1: the eye sees the face's back */
static int is_back(const soft *s, const double pl[4])
{
    return s->cam->ortho ? pl[2] > 0.0 : pl[3] > 0.0;
}

/* The plane's depth over the screen: w = A x + B y + C at a pixel's
   center (x, y); larger is nearer.  0 if the face is seen edge on. */
static int screen_depth(const soft *s, const double pl[4], double abc[3])
{
    const ed_camera *c = s->cam;
    double cx = CX(c), cy = CY(c), f, d;

    if (c->ortho) {
        f = c->scale;
        d = pl[2];
        if (fabs(d) < 1e-9)
            return 0;
        abc[0] = pl[0] / (f * d);
        abc[1] = -pl[1] / (f * d);
        abc[2] = (-pl[0] * cx / f + pl[1] * cy / f - pl[3]) / d;
        return 1;
    }
    f = c->focal;
    d = pl[3];
    if (fabs(d) < 1e-9)
        return 0;
    abc[0] = pl[0] / (f * d);
    abc[1] = -pl[1] / (f * d);
    abc[2] = (pl[2] - pl[0] * cx / f + pl[1] * cy / f) / d;
    return 1;
}

/* A face's plane in view space from its plane in the world (the view
   only turns and moves: three dot products). */
static void view_plane(const soft *s, const double *wp, double pl[4])
{
    const ed_camera *c = s->cam;

    pl[0] = wp[0] * c->right.x + wp[1] * c->right.y + wp[2] * c->right.z;
    pl[1] = wp[0] * c->up.x + wp[1] * c->up.y + wp[2] * c->up.z;
    pl[2] = wp[0] * c->fwd.x + wp[1] * c->fwd.y + wp[2] * c->fwd.z;
    pl[3] = wp[3] - (wp[0] * c->eye.x + wp[1] * c->eye.y +
                     wp[2] * c->eye.z);
}

/* which way the light is, in the world */
static void world_light(soft *s)
{
    const ed_camera *c = s->cam;

    s->lw[0] = light[0] * c->right.x + light[1] * c->up.x +
               light[2] * c->fwd.x;
    s->lw[1] = light[0] * c->right.y + light[1] * c->up.y +
               light[2] * c->fwd.y;
    s->lw[2] = light[0] * c->right.z + light[1] * c->up.z +
               light[2] * c->fwd.z;
}

/* base lit by light_k (AMBIENT .. 1), faded if cls says so */
static unsigned long lit(unsigned long base, double light_k, int cls)
{
    unsigned long sky = rgb_of[ED_COL_SKY];
    int ki = (int)(256.0 * light_k + 0.5);
    int r = (int)((base >> 16) & 0xFF) * ki >> 8;
    int g = (int)((base >> 8) & 0xFF) * ki >> 8;
    int b = (int)(base & 0xFF) * ki >> 8;

    if (r > 255)
        r = 255;
    if (g > 255)
        g = 255;
    if (b > 255)
        b = 255;
    if (cls & ED_FC_FADED) {            /* 0.6 of the way to the sky */
        r = (r * (256 - ED_SW_FADE) +
             (int)((sky >> 16) & 0xFF) * ED_SW_FADE) >> 8;
        g = (g * (256 - ED_SW_FADE) +
             (int)((sky >> 8) & 0xFF) * ED_SW_FADE) >> 8;
        b = (b * (256 - ED_SW_FADE) + (int)(sky & 0xFF) * ED_SW_FADE) >> 8;
    }
    return ((unsigned long)r << 16) | ((unsigned long)g << 8) |
           (unsigned long)b;
}

/* the light on a side whose normal (view space) is n */
static double light_on(const double n[3], int back)
{
    double k = n[0] * light[0] + n[1] * light[1] + n[2] * light[2];

    if (back)
        k = -k;
    return AMBIENT + (1.0 - AMBIENT) * (k > 0.0 ? k : 0.0);
}

/* the color a face shows on the side the eye sees, its material's
   there (mrgb: front and back; NULL the defaults) */
static unsigned long side_base(int back, int style,
                               const unsigned long *mrgb)
{
    if (mrgb != NULL && style == ED_STYLE_SHADED)
        return mrgb[back ? 1 : 0];      /* Monochrome: the defaults */
    return back ? rgb_of[ED_COL_BACKFACE] : FACE_FRONT;
}

/* The flat color of a face: which side the eye sees, its material's
   color there, and the light. */
static unsigned long face_color(const double pl[4], int back, int cls,
                                int style, const unsigned long *mrgb)
{
    if (style == ED_STYLE_HIDDEN)
        return lit(0xFFFFFFUL, 1.0, cls);
    return lit(side_base(back, style, mrgb), light_on(pl, back), cls);
}

/* The colors for backends that draw the same pictures another way
   (r_pex.c): see r_soft.h. */
unsigned long ed_sw_rgb(int col)
{
    return col >= 0 && col < ED_NCOL ? rgb_of[col] : 0UL;
}

unsigned long ed_sw_face_rgb(const double pl[4], int back, int cls,
                             int style, const unsigned long *mrgb)
{
    return face_color(pl, back, cls, style, mrgb);
}

unsigned long ed_sw_corner_rgb(const double n[3], int back, int cls,
                               int style, const unsigned long *mrgb)
{
    return lit(side_base(back, style, mrgb), light_on(n, back), cls);
}

void ed_sw_light(double l[3])
{
    l[0] = light[0];
    l[1] = light[1];
    l[2] = light[2];
}

unsigned long ed_sw_base(int back, int style, const unsigned long *mrgb)
{
    return side_base(back, style, mrgb);
}

/* The paints of a smooth face of color base, from the least light
   (AMBIENT) to the most, in RAMP levels */
static const ed_paint *ramp(soft *s, unsigned long base, int cls)
{
    unsigned long key = (base & 0xFFFFFFUL) |
                        ((cls & ED_FC_FADED) ? 1UL << 24 : 0UL);
    rslot *e = &s->rc[(key ^ (key >> 9) ^ (key >> 17)) & (NRAMP - 1)];
    unsigned long rgb;
    int i, j, k;

    if (!e->used || e->key != key) {
        /* A display of few colors makes the colors it is asked for,
           while it has room, and mixes those it has (xcolor.c).  So
           ask first, the lightest, then from the darkest up: the paints
           made after that have every color of the ramp to mix. */
        for (i = -1 - RAMP; i < RAMP; i++) {
            k = i == -1 - RAMP ? RAMP - 1 : i < 0 ? i + RAMP : i;
            if (i < 0 && s->mkpaint == NULL)
                continue;
            rgb = lit(base, AMBIENT + (1.0 - AMBIENT) * k / (RAMP - 1),
                      cls);
            if (s->mkpaint != NULL)
                s->mkpaint(s->pctx, rgb, &e->pt[RPAD + k]);
            else
                for (j = 0; j < 16; j++)
                    e->pt[RPAD + k].p[j] = (ed_u32)rgb;
        }
        for (i = 0; i < RPAD; i++) {
            e->pt[i] = e->pt[RPAD];
            e->pt[RPAD + RAMP + i] = e->pt[RPAD + RAMP - 1];
        }
        e->key = key;
        e->used = 1;
    }
    return e->pt + RPAD;
}

/* One span of a face: pixels k0 .. k1 of the row whose depths start at
   zrow and whose pixels start at row, from depth zi by dz a pixel:
   drawn where it is nearer.  The inner loop of Shaded. */
static void span(int bpp, ed_i32 *zrow, unsigned char *row, int k0, int k1,
                 ed_i32 zi, ed_i32 dz, const ed_u32 *pr)
{
    ed_i32 *zp = zrow + k0;
    int k;

    if (bpp == 1) {
        unsigned char *p = row + k0, c[4];

        c[0] = (unsigned char)pr[0];
        c[1] = (unsigned char)pr[1];
        c[2] = (unsigned char)pr[2];
        c[3] = (unsigned char)pr[3];
        for (k = k0; k <= k1; k++, zp++, p++, zi += dz)
            if (zi > *zp) {
                *zp = zi;
                *p = c[k & 3];
            }
    } else if (bpp == 2) {
        ed_u16 *p = (ed_u16 *)(void *)row + k0;

        for (k = k0; k <= k1; k++, zp++, p++, zi += dz)
            if (zi > *zp) {
                *zp = zi;
                *p = (ed_u16)pr[k & 3];
            }
    } else {
        ed_u32 *p = (ed_u32 *)(void *)row + k0;

        for (k = k0; k <= k1; k++, zp++, p++, zi += dz)
            if (zi > *zp) {
                *zp = zi;
                *p = pr[k & 3];
            }
    }
}

/* The edges of loops lo[0..nl-1] (start, count) of s->px, for the rows
   inside the view, into s->se; with abc (the face's depth over the
   screen, in the buffer's steps), the depth along them.
   An edge always runs from its upper end, whichever way its loop goes:
   two faces that share it then get the very same pixels on it, and no
   gap between them.  Returns how many; the rows they span in *ya, *yb. */
static int edges(soft *s, const int *lo, int nl, const double *abc,
                 int *ya, int *yb)
{
    struct sedge *e;
    const double *a, *b, *t;
    double slope, xs;
    int l, i, n = 0, r0, r1, gap;

    for (l = 0; l < nl; l++)
        n += lo[2 * l + 1];
    if (n > s->capse) {
        s->capse = n + 32;
        ed_free(s->se);
        ed_free(s->so);
        ed_free(s->sa);
        s->se = (struct sedge *)ed_malloc((size_t)s->capse *
                                          sizeof(struct sedge));
        s->so = (struct sedge **)ed_malloc((size_t)s->capse *
                                           sizeof(struct sedge *));
        s->sa = (struct sedge **)ed_malloc((size_t)s->capse *
                                           sizeof(struct sedge *));
    }
    n = 0;
    *ya = s->h;
    *yb = -1;
    for (l = 0; l < nl; l++)
        for (i = 0; i < lo[2 * l + 1]; i++) {
            a = s->px + 2 * (lo[2 * l] + i);
            b = s->px + 2 * (lo[2 * l] + (i + 1) % lo[2 * l + 1]);
            if (a[1] > b[1]) {
                t = a;
                a = b;
                b = t;
            }
            /* the rows whose centers lie in [a.y, b.y) */
            r0 = iceil(a[1] - 0.5);
            r1 = iceil(b[1] - 0.5) - 1;
            if (r0 < 0)
                r0 = 0;
            if (r1 > s->h - 1)
                r1 = s->h - 1;
            if (r0 > r1)
                continue;
            if (r1 < s->cy0 || r0 >= s->cy1)
                continue;
            e = &s->se[n++];
            slope = (b[0] - a[0]) / (b[1] - a[1]);
            xs = a[0] + (r0 + 0.5 - a[1]) * slope;
            e->y0 = r0;
            e->y1 = r1;
            e->x = ifix(xs * 65536.0, 1073741824.0);
            e->dx = ifix(slope * 65536.0, 1073741824.0);
            if (abc != NULL) {          /* abc: depth in the buffer's steps */
                e->z = ifix(abc[0] * xs + abc[1] * (r0 + 0.5) + abc[2],
                            ZLIM);
                e->dz = ifix(abc[0] * slope + abc[1], ZMAX);
            } else {
                e->z = e->dz = 0;
            }
            if (r0 < s->cy0) {          /* on to the rectangle's top */
                e->x += (ed_i32)((ed_u32)(s->cy0 - r0) * (ed_u32)e->dx);
                e->z += (ed_i32)((ed_u32)(s->cy0 - r0) * (ed_u32)e->dz);
                e->y0 = r0 = s->cy0;
            }
            if (r1 >= s->cy1)
                e->y1 = r1 = s->cy1 - 1;
            if (r0 < *ya)
                *ya = r0;
            if (r1 > *yb)
                *yb = r1;
        }
    /* by their first row */
    for (i = 0; i < n; i++)
        s->so[i] = s->se + i;
    for (gap = n / 2; gap > 0; gap /= 2)
        for (i = gap; i < n; i++) {
            e = s->so[i];
            for (l = i; l >= gap && s->so[l - gap]->y0 > e->y0; l -= gap)
                s->so[l] = s->so[l - gap];
            s->so[l] = e;
        }
    return n;
}

/* v modulo 2^32, as fill_two() counts */
static ed_u32 wrap(double v)
{
    if (v >= 2147483648.0 || v < -2147483648.0) {
        v -= floor(v / 4294967296.0 + 0.5) * 4294967296.0;
        if (v >= 2147483648.0)
            v = -2147483648.0;
    }
    return (ed_u32)(ed_i32)v;
}

/* Fill loops lo[0..nl-1] (start, count) of s->px, even-odd.  mode 0: a
   face, drawn where it is nearer; 1: the selection stipple, on its dots
   ((0,0) and (2,2) of each 4 x 4 cell), where the face is the surface
   shown; 2: the stipple with no depth (Wireframe); 3: see-through, every
   other pixel (a checkerboard) where it is nearer, no depth written. */
static void fill_poly(soft *s, const int *lo, int nl, const ed_paint *pt,
                      const double *abc, int mode)
{
    struct sedge *e;
    ed_i32 xs[256], zs[256], dz = 0, x, z, zi, df, m, ad, f, *zp;
    ed_u32 zr = 0, dzy = 0;
    int yy, i, j, n, k, kmin, kmax, ya, yb, ph, ne, na = 0, nx = 0, steep = 0;
    int bx0 = s->w, bx1 = -1, by0 = s->h, by1 = -1;
    double sabc[3];
    ed_i32 *zrow;
    unsigned char *prow;

    if (abc != NULL) {                  /* the plane in depth steps */
        sabc[0] = abc[0] * s->wscale;
        sabc[1] = abc[1] * s->wscale;
        sabc[2] = zsteps(s, abc[2]) + s->zoff;
        dz = ifix(sabc[0] < 0.0 ? sabc[0] - 0.5 : sabc[0] + 0.5, ZMAX);
        steep = sabc[0] > ZSTEEP || sabc[0] < -ZSTEEP || sabc[1] > ZSTEEP ||
                sabc[1] < -ZSTEEP;
    }
    ne = edges(s, lo, nl, steep ? sabc : NULL, &ya, &yb);
    if (ne == 0)
        return;
    ad = dz < 0 ? -dz : dz;
    if (abc != NULL && !steep) {
        /* as fill_two(): whole steps, modulo 2^32, from pixel (0, 0); an
           edge's own depth is for the faces that are nearly edge on */
        dzy = (ed_u32)ifix(sabc[1] < 0.0 ? sabc[1] - 0.5 : sabc[1] + 0.5,
                           ZMAX);
        zr = wrap(0.5 * sabc[0] + 0.5 * sabc[1] + sabc[2]) +
             (ed_u32)ya * dzy;
    }
    zrow = s->zb != NULL ? s->zb + (long)ya * s->w : NULL;
    prow = s->cur + (long)ya * s->stride;
    for (yy = ya; yy <= yb; yy++, prow += s->stride) {
        if (yy > ya) {
            zr += dzy;
            if (zrow != NULL)
                zrow += s->w;
        }
        /* the crossings of this row, sorted; each edge on to the next */
        while (nx < ne && s->so[nx]->y0 <= yy)
            s->sa[na++] = s->so[nx++];
        n = 0;
        for (i = k = 0; i < na; i++) {
            e = s->sa[i];
            if (yy > e->y1)
                continue;
            s->sa[k++] = e;
            x = e->x;
            z = e->z;
            e->x += e->dx;
            e->z += e->dz;
            if (n >= 256)
                continue;
            for (j = n; j > 0 && xs[j - 1] > x; j--) {
                xs[j] = xs[j - 1];
                zs[j] = zs[j - 1];
            }
            xs[j] = x;
            zs[j] = z;
            n++;
        }
        na = k;
        if ((mode == 1 || mode == 2) && (yy & 1))
            continue;
        for (i = 0; i + 1 < n; i += 2) {
            /* the pixels whose centers lie in [xs[i], xs[i + 1]) */
            if (xs[i + 1] <= 32768)
                continue;
            kmin = xs[i] <= 32768 ? 0 : (int)((xs[i] + 32767) >> 16);
            kmax = (int)((xs[i + 1] + 32767) >> 16) - 1;
            if (kmin < s->cx0)
                kmin = s->cx0;
            if (kmax > s->cx1 - 1)
                kmax = s->cx1 - 1;
            if (kmin > kmax)
                continue;
            /* the depth at the first pixel */
            df = ((ed_i32)kmin << 16) + 32768 - xs[i];
            if (!steep) {
                zi = (ed_i32)(zr + (ed_u32)kmin * (ed_u32)dz);
            } else if (df >= 0 && df < 65536) {
                f = df >> 1;
                m = f * (ad >> 15) + ((f * (ad & 0x7FFF)) >> 15);
                zi = zs[i] + (dz < 0 ? -m : m);
            } else {                    /* the crossing is off the view */
                zi = ifix((double)zs[i] + (double)df * dz / 65536.0,
                          ZLIM);
            }
            if (mode == 6) {
                span_fill(s, prow, yy, kmin, kmax + 1, s->qslot);
            } else if (mode == 0) {
                span(s->bpp, zrow, prow, kmin, kmax, zi, dz,
                     pt->p + ((yy & 3) << 2));
            } else if (mode == 5) {
                /* smooth: the light level of each pixel from the plane
                   fitted to the corners' (s->la, lb, lc), in 24.8 */
                double lv = s->la * (kmin + 0.5) + s->lb * (yy + 0.5) +
                            s->lc;
                ed_i32 li, ld = (ed_i32)(s->la * 256.0);

                if (lv < -65536.0)
                    lv = -65536.0;
                else if (lv > 65536.0)
                    lv = 65536.0;
                li = (ed_i32)(lv * 256.0) + 128;
                for (k = kmin, zp = zrow + k; k <= kmax;
                     k++, zp++, zi += dz, li += ld)
                    if (zi > *zp) {
                        *zp = zi;
                        j = li < 0 ? 0 : (int)(li >> 8);
                        if (j > RAMP - 1)
                            j = RAMP - 1;
                        store(s, prow + (long)k * s->bpp,
                              s->rp[j].p[((yy & 3) << 2) | (k & 3)]);
                    }
            } else if (mode == 3 || mode == 4) {
                /* the paint's columns at half speed: every cell of a
                   dither shows, not only the half on the checkerboard;
                   4 (X-ray) keeps the depth of what it draws */
                k = kmin + ((kmin + yy) & 1);
                zi += (k - kmin) * dz;
                for (zp = zrow + k; k <= kmax; k += 2, zp += 2,
                     zi += 2 * dz)
                    if (zi > *zp) {
                        if (mode == 4)
                            *zp = zi;
                        store(s, prow + (long)k * s->bpp,
                              pt->p[((yy & 3) << 2) | ((k >> 1) & 3)]);
                    }
            } else {
                ph = (yy & 3) == 0 ? 0 : 2;
                k = kmin + ((ph - kmin) & 3);
                zi += (k - kmin) * dz;
                zp = zrow != NULL && mode != 2 ? zrow + k : NULL;
                for (; k <= kmax; k += 4, zi += 4 * dz) {
                    if (mode == 2 || zi + ZSAME >= *zp)
                        PUT(s, k, yy, pt);
                    if (zp != NULL)
                        zp += 4;
                }
            }
            if (kmin < bx0)
                bx0 = kmin;
            if (kmax > bx1)
                bx1 = kmax;
            if (yy < by0)
                by0 = yy;
            by1 = yy;
        }
    }
    if (mode != 2 && bx1 >= bx0 && by1 >= by0)
        touch(s, bx0, by0, bx1, by1);
}

/* ---- faces with two edges a row ------------------------------------- */

/* The next edge of side c of face f that has rows in the view, from its
   first row there.  0: there is none.  An edge runs from its upper end
   and gets the numbers edges() gives it: faces that share it share its
   pixels. */
static int side_next(const struct two *f, struct side *c)
{
    const double *a, *b;
    double slope;
    int i, r0;

    while (c->left > 0) {
        i = c->i;
        c->i += c->dir;
        if (c->i < 0)
            c->i = f->n - 1;
        else if (c->i == f->n)
            c->i = 0;
        c->left--;
        r0 = f->ry[i];
        c->y1 = f->ry[c->i] - 1;
        if (r0 > c->y1 || c->y1 < 0)
            continue;
        if (r0 < 0)
            r0 = 0;
        a = f->px + 2 * i;
        b = f->px + 2 * c->i;
        slope = (b[0] - a[0]) / (b[1] - a[1]);
        c->x = ifix((a[0] + (r0 + 0.5 - a[1]) * slope) * 65536.0,
                    1073741824.0);
        c->dx = ifix(slope * 65536.0, 1073741824.0);
        c->y0 = r0;
        return 1;
    }
    return 0;
}

/* The rows of face f, for pixels of type T, flat (pt: the paint) or
   smooth (pt: the ramp from its first RPAD).  Depth and light are sums
   of whole steps from pixel to pixel and row to row, modulo 2^32: right
   where the face is, whatever they pass on the way there. */
#define TWO_ROWS(NAME, T) \
static void NAME(soft *s, struct two *f, const ed_u32 *pt, int smooth) \
{ \
    ed_i32 *zrow = s->zb + (long)f->y * s->w, *zp, zi, dz, li, dl; \
    unsigned char *prow = s->cur + (long)f->y * s->stride; \
    ed_u32 z = f->z, l = f->l, pz = 0, pl = 0; \
    const ed_u32 *pr; \
    T *p, p0, p1, p2, p3; \
    int y = f->y, k, kk = f->k, dk, pk = 0, m, w = s->w; \
    int cx0 = s->cx0, cx1 = s->cx1; \
    \
    dz = (ed_i32)f->dzx; \
    dl = (ed_i32)f->dlx; \
    for (;;) { \
        if (f->a.x <= f->b.x) { \
            k = (int)((f->a.x + 32767) >> 16); \
            m = (int)((f->b.x + 32767) >> 16); \
        } else { \
            k = (int)((f->b.x + 32767) >> 16); \
            m = (int)((f->a.x + 32767) >> 16); \
        } \
        if (k < cx0) \
            k = cx0; \
        if (m > cx1) \
            m = cx1; \
        dk = k - kk; \
        if (dk != 0) {              /* to this row's first pixel */ \
            if (dk != pk) { \
                pk = dk; \
                pz = (ed_u32)dk * f->dzx; \
                pl = (ed_u32)dk * f->dlx; \
            } \
            z += pz; \
            l += pl; \
            kk = k; \
        } \
        m -= k; \
        if (m > 0) { \
            zp = zrow + k; \
            p = (T *)(void *)prow + k; \
            zi = (ed_i32)z; \
            pr = pt + ((y & 3) << 2); \
            if (smooth) { \
                li = (ed_i32)l; \
                do { \
                    if (zi > *zp) { \
                        *zp = zi; \
                        *p = (T)pr[((li >> 12) & ~15) | (k & 3)]; \
                    } \
                    zi += dz; \
                    li += dl; \
                    zp++; \
                    p++; \
                    k++; \
                } while (--m > 0); \
            } else { \
                if (m > 7) { \
                    for (; k & 3; k++, m--, zp++, p++, zi += dz) \
                        if (zi > *zp) { \
                            *zp = zi; \
                            *p = (T)pr[k & 3]; \
                        } \
                    p0 = (T)pr[0]; \
                    p1 = (T)pr[1]; \
                    p2 = (T)pr[2]; \
                    p3 = (T)pr[3]; \
                    for (; m > 3; m -= 4, zp += 4, p += 4) { \
                        if (zi > zp[0]) { \
                            zp[0] = zi; \
                            p[0] = p0; \
                        } \
                        zi += dz; \
                        if (zi > zp[1]) { \
                            zp[1] = zi; \
                            p[1] = p1; \
                        } \
                        zi += dz; \
                        if (zi > zp[2]) { \
                            zp[2] = zi; \
                            p[2] = p2; \
                        } \
                        zi += dz; \
                        if (zi > zp[3]) { \
                            zp[3] = zi; \
                            p[3] = p3; \
                        } \
                        zi += dz; \
                    } \
                } \
                for (; m > 0; k++, m--, zp++, p++, zi += dz) \
                    if (zi > *zp) { \
                        *zp = zi; \
                        *p = (T)pr[k & 3]; \
                    } \
            } \
        } \
        if (++y > f->y1) \
            return; \
        zrow += w; \
        prow += s->stride; \
        z += f->dzy; \
        l += f->dly; \
        if (y <= f->a.y1) \
            f->a.x += f->a.dx; \
        else if (!side_next(f, &f->a)) \
            return; \
        if (y <= f->b.y1) \
            f->b.x += f->b.dx; \
        else if (!side_next(f, &f->b)) \
            return; \
    } \
}

TWO_ROWS(two_rows1, unsigned char)
TWO_ROWS(two_rows2, ed_u16)
TWO_ROWS(two_rows4, ed_u32)

/* What loops s->lo[0 .. 2 nl - 1] of s->px are to the view: 0 nothing
   to draw there, 1 fill_poly's, 2 fill_two's: one loop that goes down
   once and up once, so every row has two edges.  f is made ready for
   fill_two, with the columns it can touch in kr. */
static int face_shape(soft *s, int nl, struct two *f, int *kr)
{
    const double *q;
    double x0, x1;
    int n, i, r, first, top, y0, y1, sg, last = 0, sg0 = 0, turns = 0;

    if (nl <= 0)
        return 0;
    for (i = 0, n = 0; i < nl; i++)
        n += s->lo[2 * i + 1];
    q = s->px + 2 * s->lo[0];
    f->px = q;
    f->ry = s->ry;
    f->n = n;
    x0 = x1 = q[0];
    first = r = y0 = y1 = iceil(q[1] - 0.5);
    s->ry[0] = r;
    top = 0;
    for (i = 1, q += 2; i < n; i++, q += 2) {
        if (q[0] < x0)
            x0 = q[0];
        else if (q[0] > x1)
            x1 = q[0];
        s->ry[i] = iceil(q[1] - 0.5);
        if (s->ry[i] != r) {
            sg = s->ry[i] > r ? 1 : -1;
            r = s->ry[i];
            if (sg != last) {
                turns++;
                last = sg;
                if (sg0 == 0)
                    sg0 = sg;
            }
            if (r < y0) {
                y0 = r;
                top = i;
            } else if (r > y1) {
                y1 = r;
            }
        }
    }
    f->x0 = x0;
    f->x1 = x1;
    f->r0 = y0;
    f->r1 = y1;
    if (y0 >= y1 || y1 <= s->cy0 || y0 >= s->cy1 || x1 <= s->cx0 ||
        x0 >= s->cx1)
        return 0;
    if (first != r) {                   /* back to the first corner */
        sg = first > r ? 1 : -1;
        if (sg != last) {
            turns++;
            last = sg;
        }
    }
    if (last != sg0)
        turns++;
    if (nl > 1 || turns > 3)
        return 1;
    f->y = y0 < 0 ? 0 : y0;
    f->y1 = y1 > s->cy1 ? s->cy1 - 1 : y1 - 1;
    f->a.i = f->b.i = top;
    f->a.dir = 1;
    f->b.dir = -1;
    f->a.left = f->b.left = n;
    kr[0] = x0 < s->cx0 + 1.0 ? s->cx0 : (int)x0 - 1;
    kr[1] = x1 >= s->cx1 - 1.0 ? s->cx1 - 1 : (int)x1 + 1;
    return 2;
}

/* side c on to row y, from the first row of its edge.  0: it ends
   before that. */
static int side_to(const struct two *f, struct side *c, int y)
{
    while (c->y1 < y)
        if (!side_next(f, c))
            return 0;
    if (y > c->y0)
        c->x += (ed_i32)((ed_u32)(y - c->y0) * (ed_u32)c->dx);
    return 1;
}

/* Fill face f, as fill_poly()'s mode 0, or 5 (smooth).  0: not this way
   (nearly edge on, or its light too steep), nothing is drawn. */
static int fill_two(soft *s, struct two *f, const int *kr,
                    const ed_paint *pt, const double *abc, int smooth)
{
    const ed_u32 *pr = pt->p;
    const double *q;
    double a = abc[0] * s->wscale, b = abc[1] * s->wscale, l;
    int i;

    if (a > ZSTEEP || a < -ZSTEEP || b > ZSTEEP || b < -ZSTEEP)
        return 0;
    f->l = f->dlx = f->dly = 0;
    if (smooth) {
        for (i = 0, q = f->px; i < f->n; i++, q += 2) {
            l = s->la * q[0] + s->lb * q[1] + s->lc;
            if (l < 1.0 - RPAD || l > RAMP + RPAD - 2.0)
                return 0;
        }
        pr = pt[-RPAD].p;
    }
    if (!side_next(f, &f->a) || !side_next(f, &f->b))
        return 1;
    f->k = (int)(((f->a.x < f->b.x ? f->a.x : f->b.x) + 32767) >> 16);
    if (f->k < 0)
        f->k = 0;
    f->dzx = (ed_u32)(ed_i32)(a < 0.0 ? a - 0.5 : a + 0.5);
    f->dzy = (ed_u32)(ed_i32)(b < 0.0 ? b - 0.5 : b + 0.5);
    f->z = wrap(a * (f->k + 0.5) + b * (f->y + 0.5) + zsteps(s, abc[2]) +
                s->zoff);
    if (smooth) {
        f->dlx = (ed_u32)(ed_i32)(s->la * 65536.0);
        f->dly = (ed_u32)(ed_i32)(s->lb * 65536.0);
        f->l = wrap((s->la * (f->k + 0.5) + s->lb * (f->y + 0.5) + s->lc +
                     0.5 + RPAD) * 65536.0);
    }
    if (f->y < s->cy0) {                /* on to the rectangle's top */
        if (!side_to(f, &f->a, s->cy0) || !side_to(f, &f->b, s->cy0))
            return 1;
        f->z += (ed_u32)(s->cy0 - f->y) * f->dzy;
        f->l += (ed_u32)(s->cy0 - f->y) * f->dly;
        f->y = s->cy0;
    }
    touch(s, kr[0], f->y, kr[1], f->y1);
    if (s->bpp == 1)
        two_rows1(s, f, pr, smooth);
    else if (s->bpp == 2)
        two_rows2(s, f, pr, smooth);
    else
        two_rows4(s, f, pr, smooth);
    return 1;
}

/* Polygon p (its first index at idx[off], nidx of them) is smooth:
   the light level (0 .. RAMP - 1) at its corners, from their normals,
   on its back or front, fitted by a plane over the screen into s->la,
   lb, lc (least squares).  0 if a corner is behind the eye. */
static int smooth_fit(soft *s, const ed_pbatch *pb, int off, int nidx,
                      int back)
{
    double tmp[6], *xs, sx = 0, sy = 0, sl = 0, mx, my, ml;
    double xx = 0, xy = 0, yy = 0, xl = 0, yl = 0, dx, dy, dl, det;
    const double *n, *q;
    int j, fl;

    if (nidx < 1)
        return 0;
    clgrow(s, nidx);                    /* x y level each, in cl[0] */
    xs = s->cl[0];
    for (j = 0; j < nidx; j++) {
        q = vget(s, pb->v, pb->idx[off + j], tmp, &fl);
        if (!(fl & VF_FRONT))
            return 0;
        n = pb->vn + 3 * (off + j);
        dl = n[0] * s->lw[0] + n[1] * s->lw[1] + n[2] * s->lw[2];
        if (back)
            dl = -dl;
        xs[3 * j] = q[3];
        xs[3 * j + 1] = q[4];
        xs[3 * j + 2] = dl > 0.0 ? dl * (RAMP - 1) : 0.0;
        sx += q[3];
        sy += q[4];
        sl += xs[3 * j + 2];
    }
    mx = sx / nidx;
    my = sy / nidx;
    ml = sl / nidx;
    for (j = 0; j < nidx; j++) {
        dx = xs[3 * j] - mx;
        dy = xs[3 * j + 1] - my;
        dl = xs[3 * j + 2] - ml;
        xx += dx * dx;
        xy += dx * dy;
        yy += dy * dy;
        xl += dx * dl;
        yl += dy * dl;
    }
    det = xx * yy - xy * xy;
    if (nidx < 3 || det <= 1e-9 * (xx + yy) * (xx + yy)) {
        s->la = s->lb = 0.0;
    } else {
        s->la = (xl * yy - yl * xy) / det;
        s->lb = (yl * xx - xl * xy) / det;
    }
    /* steeper than 16 levels a pixel: a sliver; keep the sums small */
    if (s->la > 16.0 || s->la < -16.0 || s->lb > 16.0 || s->lb < -16.0)
        s->la = s->lb = 0.0;
    s->lc = ml - s->la * mx - s->lb * my;
    return 1;
}

/* the loops of the polygon whose first loop length is llen[k] and whose
   first index is idx[off], as pixels in s->px: s->lo gets (start, count)
   of each.  Returns how many. */
static int poly_loops(soft *s, const ed_pbatch *pb, int p, int k, int off)
{
    int l, n, m, at = 0, nl = 0;

    if (pb->nloop[p] > s->caplo) {
        s->caplo = pb->nloop[p] + 16;
        ed_free(s->lo);
        s->lo = (int *)ed_malloc((size_t)s->caplo * 2 * sizeof(int));
    }
    for (l = 0; l < pb->nloop[p]; l++, k++) {
        n = pb->llen[k];
        m = loop_pts(s, pb, pb->idx + off, n, at);
        off += n;
        if (m >= 3) {
            s->lo[2 * nl] = at;
            s->lo[2 * nl + 1] = m;
            nl++;
            at += m;
        }
    }
    return nl;
}

/* A later faces() batch of the frame (the scale figure): see-through,
   in the first batch's depth range, each polygon in its own flat color
   (white in Hidden Line), and nothing of the first batch's data
   changed. */
static void more_faces(soft *s, const ed_pbatch *pb)
{
    double pl[4], abc[3];
    unsigned long rgb;
    int p, l, k = 0, off = 0, nl, k0, off0;

    for (p = 0; p < pb->np; p++) {
        k0 = k;
        off0 = off;
        for (l = 0; l < pb->nloop[p]; l++, k++)
            off += pb->llen[k];
        if (!face_plane(s, pb, pb->idx + off0, pb->llen[k0], pl) ||
            !screen_depth(s, pl, abc))
            continue;
        nl = poly_loops(s, pb, p, k0, off0);
        if (nl <= 0)
            continue;
        rgb = s->style == ED_STYLE_HIDDEN || pb->rgb == NULL ? FACE_FRONT
                                                             : pb->rgb[p];
        fill_poly(s, s->lo, nl, paint(s, rgb), abc, 3);
    }
}

static void sw_faces(ed_backend *b, const ed_pbatch *pb)
{
    soft *s = (soft *)b;
    double abc[3], *pl, sl;
    const unsigned long *mr;
    const ed_paint *pt;
    struct two f;
    int p, l, k = 0, off = 0, nl, pass, *fo, cls, back, nidx, shape, kr[2];

    if (!s->depth || pb == NULL)
        return;
    if (s->q) {
        if (s->qpb == NULL)
            s->qpb = pb;
        return;
    }
    if (s->zready) {
        more_faces(s, pb);
        return;
    }
    if (!s->vready) {
        view_all(s, pb, 0);
        s->nxv = pb->nxv > 0;
    }
    s->zready = 1;
    if (pb->np <= 0)
        return;
    if (pb->np > s->capfo) {
        s->capfo = pb->np + pb->np / 2 + 64;
        ed_free(s->fo);
        ed_free(s->fpl);
        ed_free(s->fsl);
        s->fo = (int *)ed_malloc((size_t)s->capfo * 3 * sizeof(int));
        s->fpl = (double *)ed_malloc((size_t)s->capfo * 4 * sizeof(double));
        s->fsl = (ed_i32 *)ed_malloc((size_t)s->capfo * sizeof(ed_i32));
    }
    /* per polygon: where its loops start, its plane, and which side
       the eye sees (2: not drawn, no area; 3: not drawn, the far side
       of a solid) */
    s->nfo = pb->np;
    world_light(s);
    for (p = 0, fo = s->fo, pl = s->fpl; p < pb->np; p++, fo += 3, pl += 4) {
        fo[0] = k;
        fo[1] = off;
        s->fsl[p] = -1;
        for (l = 0; l < pb->nloop[p]; l++, k++)
            off += pb->llen[k];
        if (pb->pl != NULL)
            view_plane(s, pb->pl + 4 * p, pl);
        else if (!face_plane(s, pb, pb->idx + fo[1], pb->llen[fo[0]], pl)) {
            fo[2] = 2;
            continue;
        }
        back = is_back(s, pl);
        cls = pb->cls != NULL ? pb->cls[p] : 0;
        fo[2] = !s->among && !s->xray && !s->nocull &&
                (cls & (back ? ED_FC_CULLB : ED_FC_CULLF)) ? 3 : back;
    }
    /* the faces turned to the eye, then the others: most of those are
       hidden, and fail the depth test without a write */
    for (pass = 0; pass < 2; pass++)
        for (p = 0, fo = s->fo, pl = s->fpl; p < pb->np;
             p++, fo += 3, pl += 4) {
            if (fo[2] != pass || !screen_depth(s, pl, abc))
                continue;
            if (pass == 0) {
                sl = 1.5 * (fabs(abc[0]) + fabs(abc[1])) * s->wscale;
                s->fsl[p] = (ed_i32)(sl < ZSLACK ? sl : ZSLACK);
            }
            nl = poly_loops(s, pb, p, fo[0], fo[1]);
            shape = face_shape(s, nl, &f, kr);
            if (shape == 0)
                continue;
            cls = pb->cls != NULL ? pb->cls[p] : 0;
            mr = pb->mrgb != NULL ? pb->mrgb + 2 * p : NULL;
            for (l = 0, nidx = 0; l < pb->nloop[p]; l++)
                nidx += pb->llen[fo[0] + l];
            if ((cls & ED_FC_SMOOTH) && pb->vn != NULL && !s->xray &&
                (b->style == ED_STYLE_SHADED || b->style == ED_STYLE_MONO)
                && smooth_fit(s, pb, fo[1], nidx, pass)) {
                s->rp = ramp(s, side_base(pass, b->style, mr), cls);
                if (shape != 2 || !fill_two(s, &f, kr, s->rp, abc, 1))
                    fill_poly(s, s->lo, nl, s->rp, abc, 5);
            } else {
                pt = paint(s, face_color(pl, pass, cls, b->style, mr));
                if (s->xray)
                    fill_poly(s, s->lo, nl, pt, abc, 4);
                else if (shape != 2 || !fill_two(s, &f, kr, pt, abc, 0))
                    fill_poly(s, s->lo, nl, pt, abc, 0);
            }
        }
}

static void sw_polys(ed_backend *b, const ed_pbatch *pb)
{
    soft *s = (soft *)b;
    double pl[4], abc[3];
    int p, l, k = 0, off = 0, nl, k0, off0;

    if (pb == NULL || pb->np <= 0)
        return;
    if (s->q) {
        s->qsel = pb;
        return;
    }
    for (p = 0; p < pb->np; p++) {
        k0 = k;
        off0 = off;
        for (l = 0; l < pb->nloop[p]; l++, k++)
            off += pb->llen[k];
        nl = poly_loops(s, pb, p, k0, off0);
        if (nl > 0 && !s->depth)
            fill_poly(s, s->lo, nl, paint(s, rgb_of[pb->color]), NULL, 2);
        else if (nl > 0 && s->zready &&
                 face_plane(s, pb, pb->idx + off0, pb->llen[k0], pl) &&
                 screen_depth(s, pl, abc))
            fill_poly(s, s->lo, nl, paint(s, rgb_of[pb->color]), abc, 1);
    }
}

#define LEAST(a, b, c) ((a) < (b) ? (a) < (c) ? (a) : (c) \
                                 : (b) < (c) ? (b) : (c))

/* 1: at (x, y) a line of depth zi is behind every surface in the 3 x 3
   pixels around */
static int behind(const soft *s, int x, int y, ed_i32 zi)
{
    const ed_i32 *zp = s->zb + (long)y * s->w + x;
    int i, j;

    zi += ZEDGE + s->eslack;
    if (zi >= *zp)
        return 0;                       /* the usual case: one read */
    if (x > 0 && y > 0 && x < s->w - 1 && y < s->h - 1) {
        zp -= s->w + 1;
        for (j = 0; j < 3; j++, zp += s->w)
            if (zi >= zp[0] || zi >= zp[1] || zi >= zp[2])
                return 0;
        return 1;
    }
    for (j = -1; j <= 1; j++)
        for (i = -1; i <= 1; i++) {
            if (x + i < 0 || y + j < 0 || x + i >= s->w || y + j >= s->h)
                continue;
            if (zi >= s->zb[(long)(y + j) * s->w + x + i])
                return 0;
        }
    return 1;
}

/* A line's pixels, r more on each side, and part()'s rectangle: 0 none
   of it is there, 1 some, 2 all. */
static int in_part(const soft *s, int ix, int iy, int ix1, int iy1, int r)
{
    int x0 = (ix < ix1 ? ix : ix1) - r, x1 = (ix < ix1 ? ix1 : ix) + r;
    int y0 = (iy < iy1 ? iy : iy1) - r, y1 = (iy < iy1 ? iy1 : iy) + r;

    if (x1 < s->cx0 || x0 >= s->cx1 || y1 < s->cy0 || y0 >= s->cy1)
        return 0;
    return x0 >= s->cx0 && x1 < s->cx1 && y0 >= s->cy0 && y1 < s->cy1 ? 2 : 1;
}

/* Pixels (ix, iy) to (ix1, iy1), each shown where it is not behind
   every surface around it.  The depth, in whole numbers: steps ka .. kb
   go from zka to zkb; before them it is zc0, after them zc1.  No
   multiply in the loop: the pixel, its depth and its tile are kept as
   pointers that step along. */
static void zrun(soft *s, int ix, int iy, int ix1, int iy1, int ka, int kb,
                 ed_i32 zc0, ed_i32 zc1, ed_i32 zka, ed_i32 zkb,
                 const ed_paint *pt, int dash, int width)
{
    int adx = ix1 > ix ? ix1 - ix : ix - ix1;
    int ady = iy1 > iy ? iy1 - iy : iy - iy1;
    int sx = ix1 > ix ? 1 : -1, sy = iy1 > iy ? 1 : -1;
    int steps = adx > ady ? adx : ady, k, i, j, r0, r1, e = 0;
    int n2, zq = 0, zr = 0, ze = 0, zs = 1, bpp = s->bpp;
    int tx = -1, ty = -1, zstep, cut = 0;
    long pdx = (long)sx * bpp, pdy = (long)sy * s->stride;
    long zdy = (long)sy * s->w;
    ed_i32 zi = 0, zt;
    const ed_i32 *zp = s->zb + (long)iy * s->w + ix;
    unsigned char *pp = s->cur + (long)iy * s->stride + (long)ix * bpp;
    unsigned char *tp = s->td;
    ed_u32 v;

    if (kb > steps)
        kb = steps;
    n2 = kb - ka;
    if (n2 > 0) {
        zq = zkb - zka;
        zs = zq < 0 ? -1 : 1;
        zq = zq < 0 ? -zq : zq;
        zr = zq % n2;
        zq = zq / n2;
    }
    zstep = zs * zq;
    if (width < 1)
        width = 1;
    r0 = -(width - 1) / 2;
    r1 = r0 + width;
    if (s->part) {
        cut = in_part(s, ix, iy, ix1, iy1, width > 1 ? r1 : 0);
        if (cut == 0)
            return;
        cut = cut == 1 && width == 1;
    }
    for (k = 0; k <= steps; k++) {
        if (k < ka) {
            zi = zc0;
        } else if (k > kb) {
            zi = zc1;
        } else if (k == ka) {
            zi = zka;
        } else {
            zi += zstep;
            ze += zr;
            if (ze >= n2) {
                zi += zs;
                ze -= n2;
            }
        }
        zt = zi + ZEDGE + s->eslack;
        if ((dash == ED_DASH_SOLID || dash_on(dash, k)) &&
            (!cut || (ix >= s->cx0 && ix < s->cx1 && iy >= s->cy0 &&
                      iy < s->cy1)) &&
            (s->xray || zt >= *zp || !behind(s, ix, iy, zi) ||
             (s->lback && dash_on(ED_DASH_SHORT, k)))) {
            if ((ix >> TSHIFT) != tx || (iy >> TSHIFT) != ty) {
                tx = ix >> TSHIFT;      /* another tile */
                ty = iy >> TSHIFT;
                tp = s->td + ty * s->tw + tx;
            }
            if (width == 1) {
                v = pt->p[((iy & 3) << 2) | (ix & 3)];
                if (bpp == 1)
                    *pp = (unsigned char)v;
                else if (bpp == 2)
                    *(ed_u16 *)(void *)pp = (ed_u16)v;
                else
                    *(ed_u32 *)(void *)pp = v;
                *tp = 1;
            } else {
                for (i = r0; i < r1; i++)
                    for (j = r0; j < r1; j++)
                        put(s, ix + i, iy + j, pt);
                touch(s, ix + r0 < 0 ? 0 : ix + r0, iy + r0 < 0 ? 0 : iy + r0,
                      ix + r1 >= s->w ? s->w - 1 : ix + r1,
                      iy + r1 >= s->h ? s->h - 1 : iy + r1);
            }
        }
        /* the next pixel */
        if (adx >= ady) {
            ix += sx;
            zp += sx;
            pp += pdx;
            e += ady;
            if (2 * e >= adx && adx > 0) {
                iy += sy;
                zp += zdy;
                pp += pdy;
                e -= adx;
            }
        } else {
            iy += sy;
            zp += zdy;
            pp += pdy;
            e += adx;
            if (2 * e >= ady) {
                ix += sx;
                zp += sx;
                pp += pdx;
                e -= ady;
            }
        }
    }
}

/* The thin solid lines of zrun() that stay off the view's border: the
   same pixels.  zp and pp are at its first; a step along the longer side
   (maj pixels) adds za and pa, one to the side zb and pb. */
static void zthin(soft *s, int ix, int iy, int ix1, int iy1, ed_i32 z0,
                  ed_i32 z1, const ed_paint *pt)
{
    int adx = ix1 > ix ? ix1 - ix : ix - ix1;
    int ady = iy1 > iy ? iy1 - iy : iy - iy1;
    int sx = ix1 > ix ? 1 : -1, sy = iy1 > iy ? 1 : -1, flat = adx >= ady;
    int maj = flat ? adx : ady, mnr = flat ? ady : adx, e = 0, left = maj;
    int bpp = s->bpp, run, seen = 0, ta, tb, zq = 0, zr = 0, zs = 1, ze = 0;
    long za, zb, pa, pb;
    const ed_i32 *zp = s->zb + (long)iy * s->w + ix;
    unsigned char *pp = s->cur + (long)iy * s->stride + (long)ix * bpp;
    unsigned char *tp = s->td + (iy >> TSHIFT) * s->tw + (ix >> TSHIFT);
    ed_i32 zi = z0 + ZEDGE + s->eslack, zd = z1 - z0;
    ed_i32 c0 = 0, c1 = 0, c2 = 0;
    int a = flat ? ix : iy, b = flat ? iy : ix;
    int sa = flat ? sx : sy, sb = flat ? sy : sx;
    ed_u32 v;

    za = flat ? sx : (long)sy * s->w;
    zb = flat ? (long)sy * s->w : sx;
    pa = flat ? (long)sx * bpp : (long)sy * s->stride;
    pb = flat ? (long)sy * s->stride : (long)sx * bpp;
    ta = flat ? sx : sy * s->tw;
    tb = flat ? sy * s->tw : sx;
    if (maj > 0) {
        if (zd < 0) {
            zd = -zd;
            zs = -1;
        }
        zr = (int)(zd % maj);
        zq = zs * (int)(zd / maj);
    }
    e = -maj;                           /* twice the error, less maj */
    maj *= 2;
    mnr *= 2;
    for (;;) {
        /* as far as this tile goes */
        run = sa > 0 ? TSIZE - (a & (TSIZE - 1)) : (a & (TSIZE - 1)) + 1;
        if (run > left + 1)
            run = left + 1;
        left -= run;
        do {
            if (zi < *zp) {
                /* the least of the 3 x 3 around: a column of 3 at a time,
                   two of them known from the last pixel */
                if (seen) {
                    c0 = c1;
                    c1 = c2;
                } else {
                    c0 = LEAST(zp[-za - zb], zp[-za], zp[-za + zb]);
                    c1 = LEAST(zp[-zb], zp[0], zp[zb]);
                    seen = 1;
                }
                c2 = LEAST(zp[za - zb], zp[za], zp[za + zb]);
                if (zi < c0 && zi < c1 && zi < c2)
                    goto next;
            } else {
                seen = 0;
            }
            v = flat ? pt->p[((b & 3) << 2) | (a & 3)]
                     : pt->p[((a & 3) << 2) | (b & 3)];
            if (bpp == 1)
                *pp = (unsigned char)v;
            else if (bpp == 2)
                *(ed_u16 *)(void *)pp = (ed_u16)v;
            else
                *(ed_u32 *)(void *)pp = v;
            *tp = 1;
next:
            a += sa;
            zp += za;
            pp += pa;
            zi += zq;
            ze += zr;
            if (2 * ze >= maj && maj > 0) {
                zi += zs;
                ze -= maj / 2;
            }
            e += mnr;
            if (e >= 0 && maj > 0) {
                e -= maj;
                if (((b ^ (b + sb)) & ~(TSIZE - 1)) != 0)
                    tp += tb;
                b += sb;
                zp += zb;
                pp += pb;
                seen = 0;
            }
        } while (--run > 0);
        if (left < 0)
            return;
        tp += ta;
    }
}

/* A line from (x0, y0) at depth w0 to (x1, y1) at w1: cut to the view,
   then zrun.  (Edges between two vertices in the view skip this: see
   sw_lines.) */
static void zline(soft *s, double x0, double y0, double w0, double x1,
                  double y1, double w1, const ed_paint *pt, int dash,
                  int width)
{
    double xm = s->w - 1.0, ym = s->h - 1.0, t0 = 0.0, t1 = 1.0;
    double dx = x1 - x0, dy = y1 - y0, p[4], q[4], t, u, za, zb, zd;
    int i, ix, iy, ix1, iy1, adx, ady, steps, ka, kb;
    ed_i32 zc0, zc1, zka, zkb;

    if (x0 < 0.0 || x0 > xm || y0 < 0.0 || y0 > ym || x1 < 0.0 ||
        x1 > xm || y1 < 0.0 || y1 > ym) {
        p[0] = -dx; q[0] = x0;
        p[1] = dx;  q[1] = xm - x0;
        p[2] = -dy; q[2] = y0;
        p[3] = dy;  q[3] = ym - y0;
        for (i = 0; i < 4; i++) {
            if (p[i] == 0.0) {
                if (q[i] < 0.0)
                    return;
                continue;
            }
            t = q[i] / p[i];
            if (p[i] < 0.0) {
                if (t > t1)
                    return;
                if (t > t0)
                    t0 = t;
            } else {
                if (t < t0)
                    return;
                if (t < t1)
                    t1 = t;
            }
        }
    }
    /* pixel k spans k .. k + 1, as for faces (centers at k + 0.5):
       else the line and a face's border differ by half a pixel, and the
       face shows past the line at each step */
    ix = (int)(x0 + t0 * dx);
    iy = (int)(y0 + t0 * dy);
    ix1 = (int)(x0 + t1 * dx);
    iy1 = (int)(y0 + t1 * dy);
    ix = ix < 0 ? 0 : ix >= s->w ? s->w - 1 : ix;
    iy = iy < 0 ? 0 : iy >= s->h ? s->h - 1 : iy;
    ix1 = ix1 < 0 ? 0 : ix1 >= s->w ? s->w - 1 : ix1;
    iy1 = iy1 < 0 ? 0 : iy1 >= s->h ? s->h - 1 : iy1;
    adx = ix1 > ix ? ix1 - ix : ix - ix1;
    ady = iy1 > iy ? iy1 - iy : iy - iy1;
    steps = adx > ady ? adx : ady;

    /* Steps ka .. kb are inside the picture's depth range (all of them
       for the model's edges); before and after (an axis, a guide), the
       depth stays at the range's end. */
    za = zsteps(s, w0 + t0 * (w1 - w0));
    zb = zsteps(s, w0 + t1 * (w1 - w0));
    zc0 = zka = zfix(s, za);
    zc1 = zkb = zfix(s, zb);
    ka = 0;
    kb = steps;
    if (steps > 0 && (za < 1.0 || za > ZMAX + 1.0 || zb < 1.0 ||
                      zb > ZMAX + 1.0)) {
        zd = (zb - za) / steps;
        if (zd == 0.0) {
            kb = -1;
        } else {
            t = (1.0 - za) / zd;
            u = (ZMAX + 1.0 - za) / zd;
            if (t > u) {
                double tmp = t;

                t = u;
                u = tmp;
            }
            ka = t <= 0.0 ? 0 : t >= steps ? steps + 1 : iceil(t);
            kb = u >= steps ? steps : u < 0.0 ? -1 : (int)u;
            if (ka <= kb) {
                zka = zfix(s, za + ka * zd);
                zkb = zfix(s, za + kb * zd);
            }
        }
    }
    zrun(s, ix, iy, ix1, iy1, ka, kb, zc0, zc1, zka, zkb, pt, dash, width);
}

/* an edge between two vertices (vcalc's six numbers each), depth tested */
static void depth_edge(soft *s, const double *a, int fa, const double *b,
                       int fb, const ed_paint *pt, int dash, int width)
{
    const ed_camera *c = s->cam;
    double m[3], t, w;
    int i;

    if (fa && fb) {
        zline(s, a[3], a[4], a[5], b[3], b[4], b[5], pt, dash, width);
        return;
    }
    if (!fa && !fb)
        return;
    /* one end behind the eye: cut at the near plane */
    t = (c->near_d - a[2]) / (b[2] - a[2]);
    for (i = 0; i < 3; i++)
        m[i] = a[i] + t * (b[i] - a[i]);
    w = 1.0 / m[2];
    m[0] = CX(c) + c->focal * m[0] * w;
    m[1] = CY(c) - c->focal * m[1] * w;
    if (fa)
        zline(s, a[3], a[4], a[5], m[0], m[1], w, pt, dash, width);
    else
        zline(s, m[0], m[1], w, b[3], b[4], b[5], pt, dash, width);
}

static int sw_lines(ed_backend *b, const ed_lbatch *lb)
{
    soft *s = (soft *)b;
    const ed_camera *c = s->cam;
    const ed_paint *pt;
    const double *pa, *pb;
    const ed_i32 *za, *zb;
    double va[6], vb[6], o[4];
    int i, fa, fb, ia, ib, thin;

    if (lb->ne <= 0)
        return 1;
    if (s->q) {
        if (s->nql < ED_SCN_MAXB)
            s->ql[s->nql++] = *lb;
        return 1;
    }
    if (s->depth) {
        if (!s->zready) {               /* no faces: any range */
            view_all(s, NULL, 0);
            s->zready = 1;
        }
        pt = paint(s, rgb_of[lb->color]);
        s->lback = s->back && lb->dash == ED_DASH_SOLID &&
                   (lb->color == ED_COL_EDGE || lb->color == ED_COL_SELECT);
        thin = lb->width <= 1 && lb->dash == ED_DASH_SOLID && !s->xray &&
               !s->lback;
        for (i = 0; i < lb->ne; i++) {
            /* between two faces on the far side of a solid: hidden;
               between two whose fronts show: the slack of an inside
               corner */
            s->eslack = 0;
            if (lb->ef != NULL && s->nfo > 0 && !s->xray && !s->lback) {
                ia = lb->ef[2 * i];
                ib = lb->ef[2 * i + 1];
                if (ia >= 0 && ib >= 0 && ia < s->nfo && ib < s->nfo) {
                    if (s->fo[3 * ia + 2] == 3 && s->fo[3 * ib + 2] == 3)
                        continue;
                    if (s->fsl[ia] >= 0 && s->fsl[ib] >= 0)
                        s->eslack = s->fsl[ia] < s->fsl[ib] ? s->fsl[ia]
                                                            : s->fsl[ib];
                }
            }
            ia = lb->e[2 * i];
            ib = lb->e[2 * i + 1];
            if (lb->v == s->vsrc && ia < s->vn && ib < s->vn &&
                (s->vf[ia] & s->vf[ib] & VF_IN)) {
                /* both ends in the view: whole numbers only */
                za = s->vi + 3 * ia;
                zb = s->vi + 3 * ib;
                if (thin && za[0] > 0 && za[1] > 0 && zb[0] > 0 &&
                    zb[1] > 0 && za[0] < s->w - 1 && za[1] < s->h - 1 &&
                    zb[0] < s->w - 1 && zb[1] < s->h - 1 &&
                    (!s->part ||
                     in_part(s, za[0], za[1], zb[0], zb[1], 0) == 2))
                    zthin(s, za[0], za[1], zb[0], zb[1], za[2], zb[2], pt);
                else
                    zrun(s, za[0], za[1], zb[0], zb[1], 0, 32767, za[2],
                         zb[2], za[2], zb[2], pt, lb->dash, lb->width);
                continue;
            }
            pa = vget(s, lb->v, ia, va, &fa);
            pb = vget(s, lb->v, ib, vb, &fb);
            depth_edge(s, pa, fa & VF_FRONT, pb, fb & VF_FRONT, pt, lb->dash,
                       lb->width);
        }
        s->eslack = 0;
        return 1;
    }
    for (i = 0; i < lb->ne; i++) {
        ed_cam_to_view(c, lb->v[lb->e[2 * i]], va);
        ed_cam_to_view(c, lb->v[lb->e[2 * i + 1]], vb);
        if (ed_cam_seg_view(c, va, vb, o))
            line(s, ipx(o[0]), ipx(o[1]), ipx(o[2]), ipx(o[3]),
                 rgb_of[lb->color], lb->dash, lb->width);
    }
    return 1;
}

/* ---- quick frames --------------------------------------------------- */

/* While the view moves: the faces from the tree in bsp.c, far ones
   first, each with its edges, so nothing needs a depth.  That is what
   takes the time on a machine with slow memory. */

/* Vertices idx[0 .. n - 1] of the tree, where this frame has not had
   them: as view_all(), but for the depth. */
static void tree_verts(soft *s, const int *idx, int n)
{
    const ed_camera *c = s->cam;
    const ed_v3 *v = s->vsrc;
    double x, y, z, *q, k;
    double xm = c->w - 1.0, ym = c->h - 1.0;
    double ex = c->eye.x, ey = c->eye.y, ez = c->eye.z;
    int i, fl;

    for (; n > 0; n--) {
        i = *idx++;
        if (s->vst[i] == s->vnow)
            continue;
        s->vst[i] = s->vnow;
        q = s->vv + 6 * i;
        x = v[i].x - ex;
        y = v[i].y - ey;
        z = v[i].z - ez;
        q[0] = x * c->right.x + y * c->right.y + z * c->right.z;
        q[1] = x * c->up.x + y * c->up.y + z * c->up.z;
        q[2] = x * c->fwd.x + y * c->fwd.y + z * c->fwd.z;
        if (c->ortho) {
            k = c->scale;
        } else if (q[2] < c->near_d) {
            s->vf[i] = 0;
            continue;
        } else {
            k = c->focal / q[2];
        }
        q[3] = x = CX(c) + k * q[0];
        q[4] = y = CY(c) - k * q[1];
        fl = VF_FRONT;
        if (x >= 0.0 && x <= xm && y >= 0.0 && y <= ym) {
            fl |= VF_NEAR | VF_IN;
            s->vi[3 * i] = (ed_i32)x;
            s->vi[3 * i + 1] = (ed_i32)y;
        } else if (x >= -PGUARD && x <= c->w + PGUARD && y >= -PGUARD &&
                   y <= c->h + PGUARD) {
            fl |= VF_NEAR;
        }
        s->vf[i] = (unsigned char)fl;
    }
}

/* The rows of face f in one paint, over what is there. */
static void flat_rows(soft *s, struct two *f, const pslot *e)
{
    unsigned char *prow = s->cur + (long)f->y * s->stride;
    ed_u32 *o, *end, w, m;
    ed_i32 l, r;
    int y = f->y, k, n, cx0 = s->cx0, cx1 = s->cx1;

    for (;;) {
        l = f->a.x;
        r = f->b.x;
        if (l > r) {
            l = r;
            r = f->a.x;
        }
        k = (int)((l + 32767) >> 16);
        n = (int)((r + 32767) >> 16);
        if (k < cx0)
            k = cx0;
        if (n > cx1)
            n = cx1;
        if (k >= n) {
            ;
        } else if (s->bpp == 1) {
            /* whole words, and the pixels of a word at both ends */
            w = e->w[(y & 3) << 2];
            o = (ed_u32 *)(void *)prow + (k >> 2);
            end = (ed_u32 *)(void *)prow + (n >> 2);
            if (o == end) {
                m = s->head[k & 3] & s->tail[n & 3];
                *o = (*o & ~m) | (w & m);
            } else {
                if (k & 3) {
                    m = s->head[k & 3];
                    *o = (*o & ~m) | (w & m);
                    o++;
                }
                for (; end - o >= 8; o += 8)
                    o[0] = o[1] = o[2] = o[3] = o[4] = o[5] = o[6] = o[7] =
                        w;
                while (o < end)
                    *o++ = w;
                if (n & 3) {
                    m = s->tail[n & 3];
                    *o = (*o & ~m) | (w & m);
                }
            }
        } else {
            span_fill(s, prow, y, k, n, e);
        }
        if (++y > f->y1)
            return;
        prow += s->stride;
        if (y <= f->a.y1)
            f->a.x += f->a.dx;
        else if (!side_next(f, &f->a))
            return;
        if (y <= f->b.y1)
            f->b.x += f->b.dx;
        else if (!side_next(f, &f->b))
            return;
    }
}

/* steps k0 .. k1 of the thin or wide line from pixel (ix, iy) to (ix1,
   iy1), which are in the view: zrun()'s pixels, without a depth */
static void run(soft *s, int ix, int iy, int ix1, int iy1, int k0, int k1,
                const ed_paint *pt, int dash, int width)
{
    int adx = ix1 > ix ? ix1 - ix : ix - ix1;
    int ady = iy1 > iy ? iy1 - iy : iy - iy1;
    int sx = ix1 > ix ? 1 : -1, sy = iy1 > iy ? 1 : -1, flat = adx >= ady;
    int maj = flat ? adx : ady, mnr = flat ? ady : adx, bpp = s->bpp;
    int k, n, e, i, j, r0, r1;
    long pa, pb;
    unsigned char *pp;
    ed_u32 v;

    if (k0 < 0)
        k0 = 0;
    if (k1 > maj)
        k1 = maj;
    if (k0 > k1)
        return;
    n = maj > 0 ? (2 * k0 * mnr + maj) / (2 * maj) : 0;
    e = k0 * mnr - n * maj;
    ix += sx * (flat ? k0 : n);
    iy += sy * (flat ? n : k0);
    if (width > 1) {
        r0 = -(width - 1) / 2;
        r1 = r0 + width;
        for (k = k0; k <= k1; k++) {
            if (dash_on(dash, k))
                for (i = r0; i < r1; i++)
                    for (j = r0; j < r1; j++)
                        put(s, ix + i, iy + j, pt);
            e += mnr;
            n = 2 * e >= maj && maj > 0;
            if (n)
                e -= maj;
            ix += flat || n ? sx : 0;
            iy += !flat || n ? sy : 0;
        }
        return;
    }
    pp = s->cur + (long)iy * s->stride + (long)ix * bpp;
    pa = flat ? (long)sx * bpp : (long)sy * s->stride;
    pb = flat ? (long)sy * s->stride : (long)sx * bpp;
    if (bpp == 1 && dash == ED_DASH_SOLID) {
        e = 2 * e - maj;
        maj *= 2;
        mnr *= 2;
        for (i = 1; i < 16 && pt->p[i] == pt->p[0]; i++)
            ;
        for (k = k1 - k0; i == 16 && k >= 0; k--) {
            *pp = (unsigned char)pt->p[0];
            pp += pa;
            e += mnr;
            if (e >= 0) {
                e -= maj;
                pp += pb;
            }
        }
        for (; k >= 0 && i < 16; k--) {
            *pp = (unsigned char)pt->p[((iy & 3) << 2) | (ix & 3)];
            pp += pa;
            if (flat)
                ix += sx;
            else
                iy += sy;
            e += mnr;
            if (e >= 0) {
                e -= maj;
                pp += pb;
                if (flat)
                    iy += sy;
                else
                    ix += sx;
            }
        }
        return;
    }
    for (k = k0; k <= k1; k++) {
        if (dash_on(dash, k)) {
            v = pt->p[((iy & 3) << 2) | (ix & 3)];
            if (bpp == 1)
                *pp = (unsigned char)v;
            else if (bpp == 2)
                *(ed_u16 *)(void *)pp = (ed_u16)v;
            else
                *(ed_u32 *)(void *)pp = v;
        }
        e += mnr;
        pp += pa;
        n = 2 * e >= maj && maj > 0;
        if (n) {
            e -= maj;
            pp += pb;
        }
        ix += flat || n ? sx : 0;
        iy += !flat || n ? sy : 0;
    }
}

/* a thin solid line between two pixels in the view: run()'s pixels */
static void thin(soft *s, int ix, int iy, int ix1, int iy1, const pslot *sl)
{
    int sx = 1, dx = ix1 - ix, dy = iy1 - iy, maj, mnr, e, k;
    long sy = s->stride, pa, pb;
    unsigned char *pp, c;

    if (s->bpp != 1 || !sl->even) {
        run(s, ix, iy, ix1, iy1, 0, 32767, &sl->pt, ED_DASH_SOLID, 1);
        return;
    }
    pp = s->cur + (long)iy * s->stride + ix;
    c = (unsigned char)sl->pt.p[0];
    if (dx < 0) {
        dx = -dx;
        sx = -1;
    }
    if (dy < 0) {
        dy = -dy;
        sy = -sy;
    }
    pb = sy + sx;
    if (dx >= dy) {
        maj = dx;
        mnr = dy;
        pa = sx;
    } else {
        maj = dy;
        mnr = dx;
        pa = sy;
    }
    e = -maj;
    k = maj;
    maj += maj;
    mnr += mnr;
    *pp = c;
    for (; k > 0; k--) {
        e += mnr;
        if (e >= 0) {
            e -= maj;
            pp += pb;
        } else {
            pp += pa;
        }
        *pp = c;
    }
}

/* a point between a and b (view x y z each) on the screen */
static void on_screen(const ed_camera *c, const double *a, const double *b,
                      double t, double *o)
{
    double k = c->scale;

    if (!c->ortho)
        k = c->focal / (a[2] + t * (b[2] - a[2]));
    o[0] = CX(c) + k * (a[0] + t * (b[0] - a[0]));
    o[1] = CY(c) - k * (a[1] + t * (b[1] - a[1]));
}

/* The part t0 .. t1 of the line from a to b (view x y z each): the
   pixels that the whole line has there. */
static void flat_line(soft *s, const double *a, const double *b, double t0,
                      double t1, const ed_lbatch *lb)
{
    const ed_camera *c = s->cam;
    const ed_paint *pt = paint(s, rgb_of[lb->color]);
    double e[2], f[2], o[2], t, l0 = 0.0, l1 = 1.0, p, q, dx, dy;
    double w = s->w - 1.0, h = s->h - 1.0;
    int i, j, x[2], y[2], maj, k[2], wide = lb->width > 1 ? lb->width : 1;

    if (!c->ortho && (a[2] < c->near_d || b[2] < c->near_d)) {
        if (a[2] < c->near_d && b[2] < c->near_d)
            return;
        t = (c->near_d - a[2]) / (b[2] - a[2]);
        if (a[2] < c->near_d)
            l0 = t;
        else
            l1 = t;
        if (t1 <= l0 || t0 >= l1)
            return;
    }
    on_screen(c, a, b, l0, e);
    on_screen(c, a, b, l1, f);
    dx = f[0] - e[0];
    dy = f[1] - e[1];
    /* t0 and t1 along the line on the screen */
    for (i = 0; i < 2; i++) {
        t = i ? t1 : t0;
        if (t <= l0) {
            t = 0.0;
        } else if (t >= l1) {
            t = 1.0;
        } else {
            on_screen(c, a, b, t, o);
            if (fabs(dx) >= fabs(dy))
                t = dx != 0.0 ? (o[0] - e[0]) / dx : 0.0;
            else
                t = (o[1] - e[1]) / dy;
        }
        if (i)
            t1 = t;
        else
            t0 = t;
    }
    l0 = 0.0;
    l1 = 1.0;
    if (e[0] < 0.0 || e[0] > w || e[1] < 0.0 || e[1] > h || f[0] < 0.0 ||
        f[0] > w || f[1] < 0.0 || f[1] > h)
        for (i = 0; i < 4; i++) {
            p = i == 0 ? -dx : i == 1 ? dx : i == 2 ? -dy : dy;
            q = i == 0 ? e[0] : i == 1 ? w - e[0] : i == 2 ? e[1] : h - e[1];
            if (p == 0.0) {
                if (q < 0.0)
                    return;
                continue;
            }
            t = q / p;
            if (p < 0.0)
                l0 = t > l0 ? t : l0;
            else
                l1 = t < l1 ? t : l1;
        }
    if (l0 > l1 || t1 < l0 || t0 > l1)
        return;
    for (i = 0; i < 2; i++) {
        t = i ? l1 : l0;
        x[i] = (int)(e[0] + t * dx);
        y[i] = (int)(e[1] + t * dy);
        x[i] = x[i] < 0 ? 0 : x[i] >= s->w ? s->w - 1 : x[i];
        y[i] = y[i] < 0 ? 0 : y[i] >= s->h ? s->h - 1 : y[i];
    }
    i = x[1] > x[0] ? x[1] - x[0] : x[0] - x[1];
    j = y[1] > y[0] ? y[1] - y[0] : y[0] - y[1];
    maj = i > j ? i : j;
    k[0] = t0 <= l0 ? 0 : (int)((t0 - l0) / (l1 - l0) * maj + 0.5);
    k[1] = t1 >= l1 ? maj : (int)((t1 - l0) / (l1 - l0) * maj + 0.5);
    run(s, x[0], y[0], x[1], y[1], k[0], k[1], pt, lb->dash, wide);
    ed_tile_line(s->td, s->w, s->h, x[0], y[0], x[1], y[1], wide);
}

/* the paint of polygon f, flat */
static const pslot *face_slot(soft *s, int f, int back)
{
    const ed_pbatch *pb = s->qpb;
    const double *wp = pb->pl + 4 * f;
    const unsigned long *mr = pb->mrgb != NULL ? pb->mrgb + 2 * f : NULL;
    int cls = pb->cls != NULL ? pb->cls[f] : 0;
    double k;

    if (s->style == ED_STYLE_HIDDEN)
        return slot(s, lit(0xFFFFFFUL, 1.0, cls));
    k = wp[0] * s->lw[0] + wp[1] * s->lw[1] + wp[2] * s->lw[2];
    if (back)
        k = -k;
    return slot(s, lit(side_base(back, s->style, mr),
                       AMBIENT + (1.0 - AMBIENT) * (k > 0.0 ? k : 0.0),
                       cls));
}

/* Piece p's face.  0: it is not in the view, nor are its edges. */
static int piece_face(soft *s, const ed_bpiece *p)
{
    const ed_bsp *t = s->bsp;
    const int *idx = t->idx + p->i0;
    const pslot *e;
    ed_pbatch tp;
    struct two f;
    int l, n, m, nl = 0, at = 0, kr[2], shape, x0, x1, y0, y1;

    tp.v = t->v;
    if (p->nl > s->caplo) {
        s->caplo = p->nl + 16;
        ed_free(s->lo);
        s->lo = (int *)ed_malloc((size_t)s->caplo * 2 * sizeof(int));
    }
    for (l = 0; l < p->nl; l++) {
        n = t->llen[p->l0 + l];
        tree_verts(s, idx, n);
        m = loop_pts(s, &tp, idx, n, at);
        idx += n;
        if (m >= 3) {
            s->lo[2 * nl] = at;
            s->lo[2 * nl + 1] = m;
            nl++;
            at += m;
        }
    }
    if (nl == 0)
        return 0;
    shape = face_shape(s, nl, &f, kr);
    if (f.x1 < 0.0 || f.x0 >= s->w || f.r1 < 0 || f.r0 > s->h)
        return 0;
    /* (edges go a pixel beyond the face) */
    x0 = f.x0 < 1.0 ? 0 : (int)f.x0 - 1;
    x1 = f.x1 >= s->w - 2.0 ? s->w - 1 : (int)f.x1 + 1;
    y0 = f.r0 < 1 ? 0 : f.r0 - 1;
    y1 = f.r1 >= s->h ? s->h - 1 : f.r1;
    touch(s, x0, y0 < s->h ? y0 : s->h - 1, x1, y1);
    if (shape == 0)
        return 1;
    e = face_slot(s, p->f, t->back[p->f]);
    if (shape == 2 && (s->stride & 3) == 0) {
        if (side_next(&f, &f.a) && side_next(&f, &f.b))
            flat_rows(s, &f, e);
    } else {
        s->qslot = e;
        fill_poly(s, s->lo, nl, &e->pt, NULL, 6);
    }
    if (s->qsel != NULL && s->qs[p->f])
        fill_poly(s, s->lo, nl, paint(s, rgb_of[s->qsel->color]), NULL, 2);
    return 1;
}

/* ... and the lines on its sides, but for those that a face painted
   later has, too. */
static void piece_edges(soft *s, const ed_bpiece *p, int place,
                        const ed_lbatch *mesh)
{
    const ed_bsp *t = s->bsp;
    const int *idx = t->idx + p->i0, *sd = t->side + p->i0;
    const ed_i32 *a, *b;
    const ed_lbatch *lb;
    int l, i, j, n, pen, mate;

    for (l = 0; l < p->nl; l++, idx += n, sd += n) {
        n = t->llen[p->l0 + l];
        for (i = 0; i < n; i++) {
            if (sd[i] < 0 || (pen = s->pen[sd[i]]) == 0)
                continue;
            mate = t->mate[sd[i]];
            if (mate >= 0 && mate != p->f && t->first[mate] > place)
                continue;
            j = i + 1 < n ? idx[i + 1] : idx[0];
            lb = pen == 1 ? mesh : &s->ql[pen - 2];
            if ((s->vf[idx[i]] & s->vf[j] & VF_IN) && lb->width <= 1 &&
                lb->dash == ED_DASH_SOLID) {
                a = s->vi + 3 * idx[i];
                b = s->vi + 3 * j;
                thin(s, (int)a[0], (int)a[1], (int)b[0], (int)b[1],
                     pen == 1 ? &s->qpen : slot(s, rgb_of[lb->color]));
            } else {
                flat_line(s, s->vv + 6 * idx[i], s->vv + 6 * j, 0.0, 1.0,
                          lb);
            }
        }
    }
}

/* A line of batch k between vertices a and b of the model: is it on its
   faces' sides?  Then they have it, until paint_all() ends. */
static int on_side(soft *s, int k, int a, int b)
{
    const ed_bsp *t = s->bsp;
    int o = k < 250 ? ed_bsp_side(t, s->qpb, a, b) : -1;

    if (o < 0)
        return 0;
    for (; o >= 0; o = t->twin[o]) {
        if (s->nwas + 2 > s->capwas) {
            s->capwas = 2 * s->capwas + 256;
            s->was = (int *)ed_realloc(s->was, (size_t)s->capwas *
                                       sizeof(int));
        }
        s->was[s->nwas++] = o;
        s->was[s->nwas++] = s->pen[o];
        s->pen[o] = (unsigned char)(k + 2);
    }
    return 1;
}

/* the model's edges: on a side, or loose */
static void edge_pens(soft *s, const ed_lbatch *mesh)
{
    ed_bsp *t = s->bsp;
    int e, o;

    if (s->penkey == s->qpb->key && s->penmesh == (mesh != NULL))
        return;
    s->penkey = s->qpb->key;
    s->penmesh = mesh != NULL;
    ed_bsp_sides(t, s->qpb);
    if (t->nside > s->cappen || s->pen == NULL) {
        s->cappen = t->nside + t->nside / 2 + 64;
        ed_free(s->pen);
        s->pen = (unsigned char *)ed_malloc((size_t)s->cappen);
    }
    memset(s->pen, 0, (size_t)t->nside);
    s->nloose = 0;
    for (e = 0; mesh != NULL && e < mesh->ne; e++) {
        o = ed_bsp_side(t, s->qpb, mesh->e[2 * e], mesh->e[2 * e + 1]);
        if (o < 0) {
            if (s->nloose >= s->caploose) {
                s->caploose = 2 * s->caploose + 64;
                s->loose = (int *)ed_realloc(s->loose, (size_t)s->caploose *
                                             sizeof(int));
            }
            s->loose[s->nloose++] = e;
        }
        for (; o >= 0; o = t->twin[o])
            s->pen[o] = 1;
    }
}

static void tree_line(soft *s, int i, double t0, double t1)
{
    double a[3], b[3];

    ed_cam_to_view(s->cam, s->qb[i].a, a);
    ed_cam_to_view(s->cam, s->qb[i].b, b);
    flat_line(s, a, b, t0, t1, &s->ql[s->qof[i]]);
}

static void add_line(soft *s, int k, int e, int over)
{
    const ed_lbatch *lb = &s->ql[k];

    if (s->nqb >= s->capqb) {
        s->capqb = 2 * s->capqb + 128;
        s->qb = (ed_bline *)ed_realloc(s->qb, (size_t)s->capqb *
                                       sizeof(ed_bline));
        s->qof = (int *)ed_realloc(s->qof, (size_t)s->capqb * sizeof(int));
    }
    s->qb[s->nqb].a = lb->v[lb->e[2 * e]];
    s->qb[s->nqb].b = lb->v[lb->e[2 * e + 1]];
    s->qb[s->nqb].over = over;
    s->qof[s->nqb++] = k;
}

/* which polygons of the frame are the selected ones, into qs */
static void mark_selected(soft *s)
{
    const ed_pbatch *a = s->qpb, *b = s->qsel;
    int p, f, l, k = 0, off = 0, m, o, n;

    if (a->np > s->capqs) {
        s->capqs = a->np + 64;
        ed_free(s->qs);
        s->qs = (unsigned char *)ed_malloc((size_t)s->capqs);
    }
    memset(s->qs, 0, (size_t)a->np);
    for (p = 0; p < b->np; p++) {
        n = b->llen[k];
        for (f = 0, m = 0, o = 0; f < a->np; f++) {
            if (a->llen[m] == n && a->idx[o] == b->idx[off] &&
                memcmp(a->idx + o, b->idx + off,
                       (size_t)n * sizeof(int)) == 0)
                s->qs[f] = 1;
            for (l = 0; l < a->nloop[f]; l++)
                o += a->llen[m++];
        }
        for (l = 0; l < b->nloop[p]; l++)
            off += b->llen[k++];
    }
}

/* Paint the frame. */
static void paint_all(soft *s)
{
    const ed_pbatch *pb = s->qpb;
    const ed_camera *c = s->cam;
    const ed_lbatch *lb, *mesh = NULL;
    ed_bsp *t = s->bsp;
    const ed_bitem *it;
    ed_v3 a, b;
    double z0, z1;
    int i, e, k = -1, among, nflat, above, bed;

    s->q = 0;
    if (pb == NULL)
        return;
    for (i = 0; i < s->nql && mesh == NULL; i++)
        if (s->ql[i].key != 0 && s->ql[i].key == pb->key) {
            mesh = &s->ql[i];
            k = i;
        }
    if (mesh != NULL)
        s->qpen = *slot(s, rgb_of[mesh->color]);
    edge_pens(s, mesh);
    s->nwas = 0;
    if (s->qsel != NULL && s->qsel->np > 0 && s->qsel->v == pb->v)
        mark_selected(s);
    else
        s->qsel = NULL;
    /* lines on the bed's plane, with nothing of the model below it, need
       no place among the faces: they are beyond all of them or, seen
       from below, before them */
    above = c->ortho ? c->fwd.z <= 0.0 : c->eye.z >= 0.0;
    bed = t->lo.z >= -1e-3 && !(above && t->floor);
    s->nqb = 0;
    for (i = 0; i < (mesh != NULL ? k : s->nql); i++) {
        lb = &s->ql[i];
        for (e = 0; e < lb->ne && bed; e++) {
            a = lb->v[lb->e[2 * e]];
            b = lb->v[lb->e[2 * e + 1]];
            if (fabs(a.z) < 1e-3 && fabs(b.z) < 1e-3)
                add_line(s, i, e, 0);
        }
    }
    nflat = s->nqb;
    for (i = 0; i < s->nql; i++) {
        lb = &s->ql[i];
        if (lb == mesh) {
            for (e = 0; e < s->nloose; e++)
                add_line(s, i, s->loose[e], 1);
            continue;
        }
        for (e = 0; e < lb->ne; e++) {
            if (lb->v == pb->v &&
                on_side(s, i, lb->e[2 * e], lb->e[2 * e + 1]))
                continue;
            a = lb->v[lb->e[2 * e]];
            b = lb->v[lb->e[2 * e + 1]];
            if (bed && (mesh == NULL || i < k) && fabs(a.z) < 1e-3 &&
                fabs(b.z) < 1e-3)
                continue;
            add_line(s, i, e, mesh != NULL && i > k);
        }
    }
    /* is the eye in a solid?  The faces' box tells when it is not. */
    among = 0;
    for (i = 0; i < 8 && !c->ortho; i++) {
        a.x = i & 1 ? t->hi.x : t->lo.x;
        a.y = i & 2 ? t->hi.y : t->lo.y;
        a.z = i & 4 ? t->hi.z : t->lo.z;
        among |= ed_v3_dot(ed_v3_sub(a, c->eye), c->fwd) <
                 c->near_d * 1.001;
    }
    if (among)
        among = ed_gv_range(c, pb, &z0, &z1);
    t->noprune = s->noprune;
    ed_bsp_order(t, c, pb, among || s->nocull, s->qb + nflat,
                 s->nqb - nflat);

    vgrow(s, t->nv);
    if (t->nv > s->capvst) {
        s->capvst = s->capvv;
        ed_free(s->vst);
        s->vst = (unsigned long *)ed_calloc((size_t)s->capvst,
                                            sizeof(unsigned long));
        s->vnow = 0;
    }
    s->vnow++;
    world_light(s);
    s->vsrc = t->v;
    s->vn = t->nv;
    for (i = 0; above && i < nflat; i++)
        tree_line(s, i, 0.0, 1.0);
    for (i = 0, it = t->it; i < t->nit; i++, it++)
        if (it->kind == ED_BI_LINE)
            tree_line(s, nflat + t->fr[it->i].line, t->fr[it->i].t0,
                      t->fr[it->i].t1);
        else if (it->kind == ED_BI_EDGES || piece_face(s, &t->pc[it->i])) {
            if (it->kind != ED_BI_FILL)
                piece_edges(s, &t->pc[it->i], i, mesh);
        }
    for (i = 0; !above && i < nflat; i++)
        tree_line(s, i, 0.0, 1.0);
    while (s->nwas > 0) {
        s->nwas -= 2;
        s->pen[s->was[s->nwas]] = (unsigned char)s->was[s->nwas + 1];
    }
    s->vsrc = NULL;
}

/* a little more of the tree for pb, then of its sides: 1 ready, 0 not
   yet, -1 it can't be made */
static int tree_for(soft *s, const ed_pbatch *pb)
{
    int r, had;

    if (s->bsp == NULL) {
        s->bsp = ed_bsp_create();
        if (getenv("ETCHDOWN_NOPRUNE") != NULL)
            s->noprune = 1;
    }
    had = s->bsp->state == 1 && s->bsp->key == pb->key;
    r = ed_bsp_build(s->bsp, pb, TREEMS);
    if (r <= 0 || s->bsp->skey == pb->key)
        return r;
    if (!had)
        return 0;
    ed_bsp_sides(s->bsp, pb);
    return 1;
}

static int sw_prep(ed_backend *b, const ed_pbatch *pb)
{
    return tree_for((soft *)b, pb) == 0;
}

/* The next frame is wanted fast: is there a tree for its faces? */
static int sw_quick(ed_backend *b, const ed_camera *c, const ed_pbatch *pb)
{
    soft *s = (soft *)b;
    int r;

    ED_UNUSED(c);
    s->quick = 0;
    if (b->style == ED_STYLE_WIRE || b->xray || b->backedges)
        return 0;
    r = tree_for(s, pb);
    s->quick = r > 0;
    return r > 0 ? 1 : r == 0 ? -1 : 0;
}

/* ---- overlays ------------------------------------------------------ */

static void glyph(soft *s, const ed_oitem *o)
{
    ed_paint fg = *paint(s, rgb_of[o->color]);
    ed_paint ink = *paint(s, rgb_of[ED_COL_EDGE]);
    unsigned long inkc = rgb_of[ED_COL_EDGE];
    int r = GLYPH, cx = o->x0, cy = o->y0, x, y, d;

    switch (o->shape) {
    case ED_GL_SQUARE:
        rect_fill(s, cx - r, cy - r, cx + r + 1, cy + r + 1,
                  rgb_of[o->color]);
        line(s, cx - r, cy - r, cx + r, cy - r, inkc, 0, 1);
        line(s, cx + r, cy - r, cx + r, cy + r, inkc, 0, 1);
        line(s, cx + r, cy + r, cx - r, cy + r, inkc, 0, 1);
        line(s, cx - r, cy + r, cx - r, cy - r, inkc, 0, 1);
        break;
    case ED_GL_DIAMOND:
        for (y = -r - 1; y <= r + 1; y++)
            for (x = -r - 1; x <= r + 1; x++) {
                d = (x < 0 ? -x : x) + (y < 0 ? -y : y);
                if (d <= r + 1)
                    put(s, cx + x, cy + y, d == r + 1 ? &ink : &fg);
            }
        break;
    case ED_GL_CROSS:
        line(s, cx - r, cy - r, cx + r, cy + r, rgb_of[o->color], 0, 2);
        line(s, cx - r, cy + r, cx + r, cy - r, rgb_of[o->color], 0, 2);
        break;
    default:
        for (y = -r - 1; y <= r + 1; y++)
            for (x = -r - 1; x <= r + 1; x++) {
                d = x * x + y * y;
                if (d <= r * r)
                    put(s, cx + x, cy + y, &fg);
                else if (d <= (r + 1) * (r + 1))
                    put(s, cx + x, cy + y, &ink);
            }
        break;
    }
}

/* a tooltip box: no font here, so a box as wide as the text would be */
static void tip(soft *s, const ed_oitem *o)
{
    int tw, bx = o->x0, by = o->y0;

    if (o->text == NULL || o->text[0] == '\0')
        return;
    tw = (int)strlen(o->text) * TIP_W + 6;
    if (bx + tw > s->w)
        bx = s->w - tw - 1;
    if (by + TIP_H > s->h)
        by = s->h - TIP_H - 1;
    rect_fill(s, bx, by, bx + tw, by + TIP_H, rgb_of[ED_COL_TIP]);
    line(s, bx, by, bx + tw, by, rgb_of[ED_COL_EDGE], 0, 1);
    line(s, bx + tw, by, bx + tw, by + TIP_H, rgb_of[ED_COL_EDGE], 0, 1);
    line(s, bx + tw, by + TIP_H, bx, by + TIP_H, rgb_of[ED_COL_EDGE], 0, 1);
    line(s, bx, by + TIP_H, bx, by, rgb_of[ED_COL_EDGE], 0, 1);
    /* grey bars where the words would be */
    rect_fill(s, bx + 3, by + 6, bx + tw - 3, by + 9, rgb_of[ED_COL_GUIDE]);
}

static void sw_compose(ed_backend *b, const ed_oitem *o, int n)
{
    soft *s = (soft *)b;
    long sz = (long)s->stride * s->h;
    int i, x0, y0, x1, y1;
    unsigned long rgb;

    if (s->q)
        paint_all(s);
    if (s->out == NULL || s->outsz != sz) {
        ed_free(s->out);
        s->out = (unsigned char *)ed_malloc((size_t)sz);
        s->outsz = sz;
    }
    memcpy(s->out, s->mod, (size_t)sz);
    s->cur = s->out;
    whole(s);                           /* the overlays go anywhere */
    for (i = 0; i < n; i++) {
        rgb = rgb_of[o[i].color];
        switch (o[i].kind) {
        case ED_OV_GLYPH:
            glyph(s, &o[i]);
            break;
        case ED_OV_TEXT:
            tip(s, &o[i]);
            break;
        case ED_OV_RECT:
            x0 = o[i].x0 < o[i].x1 ? o[i].x0 : o[i].x1;
            y0 = o[i].y0 < o[i].y1 ? o[i].y0 : o[i].y1;
            x1 = o[i].x0 < o[i].x1 ? o[i].x1 : o[i].x0;
            y1 = o[i].y0 < o[i].y1 ? o[i].y1 : o[i].y0;
            line(s, x0, y0, x1, y0, rgb, o[i].dash, o[i].width);
            line(s, x1, y0, x1, y1, rgb, o[i].dash, o[i].width);
            line(s, x1, y1, x0, y1, rgb, o[i].dash, o[i].width);
            line(s, x0, y1, x0, y0, rgb, o[i].dash, o[i].width);
            break;
        default:
            line(s, o[i].x0, o[i].y0, o[i].x1, o[i].y1, rgb, o[i].dash,
                 o[i].width);
            break;
        }
    }
    s->cur = s->mod;
}

static void sw_present(ed_backend *b)
{
    ED_UNUSED(b);
}

static void sw_expose(ed_backend *b, int x, int y, int w, int h)
{
    ED_UNUSED(b);
    ED_UNUSED(x);
    ED_UNUSED(y);
    ED_UNUSED(w);
    ED_UNUSED(h);
}

static void sw_close(ed_backend *b)
{
    soft *s = (soft *)b;

    release(s);
    ed_free(s->cl[0]);
    ed_free(s->cl[1]);
    ed_free(s->px);
    ed_free(s->lo);
    ed_free(s->vv);
    ed_free(s->vf);
    ed_free(s->vi);
    ed_free(s->fo);
    ed_free(s->fpl);
    ed_free(s->fsl);
    ed_free(s->se);
    ed_free(s->so);
    ed_free(s->sa);
    ed_free(s->ry);
    ed_bsp_free(s->bsp);
    ed_free(s->qb);
    ed_free(s->qof);
    ed_free(s->qs);
    ed_free(s->pen);
    ed_free(s->was);
    ed_free(s->loose);
    ed_free(s->vst);
    ed_free(s);
}

ed_backend *ed_sw_create(int w, int h)
{
    soft *s = (soft *)ed_calloc(1, sizeof *s);

    int i, k;

    for (i = 0; i < 4; i++)
        for (k = 0; k < 4; k++) {
            ((unsigned char *)(void *)&s->head[i])[k] = k >= i ? 255 : 0;
            ((unsigned char *)(void *)&s->tail[i])[k] = k < i ? 255 : 0;
        }
    s->b.name = "soft";
    s->b.resize = sw_resize;
    s->b.part = sw_part;
    s->b.quick = sw_quick;
    s->b.prep = sw_prep;
    s->b.begin = sw_begin;
    s->b.faces = sw_faces;
    s->b.polys = sw_polys;
    s->b.lines = sw_lines;
    s->b.compose = sw_compose;
    s->b.present = sw_present;
    s->b.expose = sw_expose;
    s->b.close = sw_close;
    s->bpp = 4;
    sw_resize(&s->b, w, h);
    return &s->b;
}

const unsigned char *ed_sw_pixels(ed_backend *b, int *w, int *h)
{
    soft *s = (soft *)b;
    const unsigned char *src = s->out != NULL ? s->out : s->mod;
    unsigned char *d;
    ed_u32 v;
    int x, y;

    *w = s->w;
    *h = s->h;
    if (s->rgb == NULL)
        s->rgb = (unsigned char *)ed_calloc((size_t)s->w * s->h, 3);
    if (s->bpp != 4)
        return s->rgb;                  /* not the default format */
    for (y = 0, d = s->rgb; y < s->h; y++)
        for (x = 0; x < s->w; x++, d += 3) {
            v = ((const ed_u32 *)(const void *)(src + (long)y * s->stride))
                [x];
            d[0] = (unsigned char)((v >> 16) & 0xFF);
            d[1] = (unsigned char)((v >> 8) & 0xFF);
            d[2] = (unsigned char)(v & 0xFF);
        }
    return s->rgb;
}

void ed_sw_prune(ed_backend *b, int on)
{
    ((soft *)b)->noprune = !on;
}

void ed_sw_cull(ed_backend *b, int on)
{
    ((soft *)b)->nocull = !on;
}

int ed_sw_pruned(ed_backend *b)
{
    soft *s = (soft *)b;

    return s->bsp != NULL ? s->bsp->pruned : 0;
}

int ed_sw_write_ppm(ed_backend *b, const char *path)
{
    const unsigned char *rgb;
    FILE *f = fopen(path, "wb");
    size_t n;
    int w, h;

    if (f == NULL)
        return 0;
    rgb = ed_sw_pixels(b, &w, &h);
    n = (size_t)w * h * 3;
    fprintf(f, "P6\n%d %d\n255\n", w, h);
    if (fwrite(rgb, 1, n, f) != n) {
        fclose(f);
        return 0;
    }
    return fclose(f) == 0;
}
