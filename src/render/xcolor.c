/* xcolor.c - colormap allocation for the viewport palette. */
#include <string.h>
#include "port/ed_port.h"
#include <X11/Xlib.h>
#include <X11/Xutil.h>
#include "render/xcolor.h"

/* UX_SPEC 4.1 "EtchDown Classic"; indexed by ED_COL_*. */
static const unsigned long rgb_of[ED_NCOL] = {
    0xC8DAEAUL,     /* sky, flat (8-bit) */
    0xB4AE9CUL,     /* ground */
    0x000000UL,     /* edges */
    0xCC0000UL,     /* red axis */
    0x00A000UL,     /* green axis */
    0x0000CCUL,     /* blue axis */
    0x0000FFUL,     /* selection */
    0x404040UL,     /* guides */
    0xFFFFFFUL,     /* white */
    0xFFFFE1UL,     /* tooltip */
    0xA4B2BBUL,     /* back face */
    0x00B0C0UL,     /* cyan: midpoint inference */
    0xD000D0UL,     /* magenta: parallel, other context */
    0xE0C000UL,     /* yellow: the origin */
    0x707070UL,     /* the printer bed's box */
    0x9C978AUL,     /* its grid: a little darker than the ground */
    0x9A8650UL,     /* the scale figure's lines: faint */
    0xF4DC78UL      /* ... and its fill, so 8-bit has its yellow */
};

#define SKY_TOP     0x9DBEDFUL
#define SKY_HORIZON 0xE3ECF3UL

static unsigned long mix(unsigned long a, unsigned long b, double t);

unsigned long ed_xc_sky_rgb(int band)
{
    return mix(SKY_TOP, SKY_HORIZON, (double)band / (ED_SKY_BANDS - 1));
}

unsigned long ed_xc_alloc(Display *dpy, Colormap cmap, unsigned long rgb,
                          unsigned long fallback)
{
    XColor c;

    c.red = (unsigned short)(((rgb >> 16) & 0xFF) * 257);
    c.green = (unsigned short)(((rgb >> 8) & 0xFF) * 257);
    c.blue = (unsigned short)((rgb & 0xFF) * 257);
    c.flags = DoRed | DoGreen | DoBlue;
    if (!XAllocColor(dpy, cmap, &c))
        return fallback;
    return c.pixel;
}

/* The cell of cmap nearest to rgb, for a full colormap.  The colormap
   is read once per ed_xc_palette() call. */
static unsigned long near_cell(ed_xpal *p, unsigned long rgb, int cmap_size)
{
    long r = (long)((rgb >> 16) & 0xFF) * 257;
    long g = (long)((rgb >> 8) & 0xFF) * 257;
    long b = (long)(rgb & 0xFF) * 257;
    double d, best = -1.0;
    unsigned long pix = 0;
    int i;

    if (cmap_size > 4096)
        cmap_size = 4096;
    if (p->qc == NULL) {
        p->nqc = cmap_size;
        p->qc = (XColor *)ed_malloc(p->nqc * sizeof *p->qc);
        for (i = 0; i < p->nqc; i++)
            p->qc[i].pixel = (unsigned long)i;
        XQueryColors(p->dpy, p->cmap, p->qc, p->nqc);
    }
    for (i = 0; i < p->nqc; i++) {
        d = (double)(p->qc[i].red - r) * (p->qc[i].red - r) +
            (double)(p->qc[i].green - g) * (p->qc[i].green - g) +
            (double)(p->qc[i].blue - b) * (p->qc[i].blue - b);
        if (best < 0.0 || d < best) {
            best = d;
            pix = p->qc[i].pixel;
        }
    }
    p->nearest++;
    return pix;
}

static unsigned long get(ed_xpal *p, unsigned long rgb, int cmap_size)
{
    XColor c;

    c.red = (unsigned short)(((rgb >> 16) & 0xFF) * 257);
    c.green = (unsigned short)(((rgb >> 8) & 0xFF) * 257);
    c.blue = (unsigned short)((rgb & 0xFF) * 257);
    c.flags = DoRed | DoGreen | DoBlue;
    if (XAllocColor(p->dpy, p->cmap, &c)) {
        if (p->ncells < (int)ED_COUNT(p->cells))
            p->cells[p->ncells++] = c.pixel;
        return c.pixel;
    }
    return near_cell(p, rgb, cmap_size);
}

static unsigned long mix(unsigned long a, unsigned long b, double t)
{
    unsigned long r = 0;
    int shift;
    double ca, cb;

    for (shift = 16; shift >= 0; shift -= 8) {
        ca = (double)((a >> shift) & 0xFF);
        cb = (double)((b >> shift) & 0xFF);
        r |= ((unsigned long)(ca + (cb - ca) * t + 0.5) & 0xFF) << shift;
    }
    return r;
}

void ed_xc_palette(ed_xpal *p, Display *dpy, Colormap cmap, int cls,
                   int depth, int cmap_size, int mono,
                   unsigned long black, unsigned long white)
{
    int i;

    p->dpy = dpy;
    p->cmap = cmap;
    p->nsky = 0;
    p->nearest = 0;
    p->ncells = 0;
    p->qc = NULL;
    p->nqc = 0;
    p->mono = mono || depth == 1 || cmap_size <= 2;
    p->cls = cls;
    p->depth = depth;
    p->cmap_size = cmap_size;
    p->black = black;
    p->white = white;
    p->lut = NULL;
    p->lix = NULL;
    p->mix = NULL;
    p->cq = NULL;
    p->ncq = p->capcq = p->nmat = 0;
    p->full = 0;
    p->all = NULL;
    p->nall = 0;
    p->shifts = 0;

    if (p->mono) {
        for (i = 0; i < ED_NCOL; i++)
            p->pix[i] = black;
        p->pix[ED_COL_SKY] = white;
        p->pix[ED_COL_GROUND] = white;
        p->pix[ED_COL_WHITE] = white;
        p->pix[ED_COL_TIP] = white;
        p->pix[ED_COL_BACKFACE] = white;
        return;
    }

    for (i = 0; i < ED_NCOL; i++)
        p->pix[i] = get(p, rgb_of[i], cmap_size);

    /* The gradient costs a cell per band: only where cells are free. */
    if ((cls == TrueColor || cls == DirectColor) && depth >= 15) {
        p->nsky = ED_SKY_BANDS;
        for (i = 0; i < ED_SKY_BANDS; i++)
            p->sky[i] = get(p, mix(SKY_TOP, SKY_HORIZON,
                                   (double)i / (ED_SKY_BANDS - 1)),
                            cmap_size);
    }
    ed_free(p->qc);
    p->qc = NULL;
}

void ed_xc_free(ed_xpal *p)
{
    if (p->ncells > 0)
        XFreeColors(p->dpy, p->cmap, p->cells, p->ncells, 0UL);
    p->ncells = 0;
    ed_free(p->lut);
    ed_free(p->lix);
    ed_free(p->mix);
    ed_free(p->cq);
    ed_free(p->all);
    p->lut = NULL;
    p->lix = NULL;
    p->mix = NULL;
    p->cq = NULL;
    p->all = NULL;
    p->ncq = p->capcq = p->nmat = p->nall = p->full = 0;
}

/* ---- images ---------------------------------------------------------- */

#define SHADES 10               /* levels in each face ramp */
#define MIXN   262144L          /* p->mix: 6 bits a channel */
#define MIX_NONE 255            /* ... no other color to mix with; */
#define MIX_ASK  254            /* ... not looked for yet */

static const int bayer[16] = {
    0, 8, 2, 10, 12, 4, 14, 6, 3, 11, 1, 9, 15, 7, 13, 5
};

/* how far apart two colors look: 8-bit channels, weighted */
static long cdist(long r, long g, long b, const XColor *c)
{
    long dr = r - (c->red >> 8), dg = g - (c->green >> 8);
    long db = b - (c->blue >> 8);

    return dr * dr * 3 + dg * dg * 4 + db * db * 2;
}

/* the LUT's 5-bit cell k as an 8-bit color */
#define KR(k) ((long)(((k) >> 10) & 31) * 8 + 4)
#define KG(k) ((long)(((k) >> 5) & 31) * 8 + 4)
#define KB(k) ((long)((k) & 31) * 8 + 4)

/* candidate i of p->cq: every LUT cell it is nearer to takes it */
static void lut_take(ed_xpal *p, int i)
{
    const XColor *c = &p->cq[i];
    int k;

    memset(p->mix, MIX_ASK, MIXN);      /* pairs: to look for again */
    for (k = 0; k < 32768; k++)
        if (cdist(KR(k), KG(k), KB(k), c) <
            cdist(KR(k), KG(k), KB(k), &p->cq[p->lix[k]])) {
            p->lix[k] = (unsigned char)i;
            p->lut[k] = c->pixel;
        }
}

/* The pixels an image may use on an indexed visual: the palette, the
   sky, and ramps for faces in front and behind (lit, and faded), then
   for each 5-bit color the nearest of them. */
static void make_lut(ed_xpal *p)
{
    unsigned long cand[ED_NCOL + ED_SKY_BANDS + 64];
    long d, best;
    int n = 0, i, k, f;
    unsigned long base[2];

    base[0] = 0xFFFFFFUL;
    base[1] = rgb_of[ED_COL_BACKFACE];
    for (i = 0; i < ED_NCOL; i++)
        cand[n++] = p->pix[i];
    for (i = 0; i < p->nsky; i++)
        cand[n++] = p->sky[i];
    for (f = 0; f < 2; f++)
        for (i = 0; i < SHADES; i++) {
            /* as r_soft.c: AMBIENT 0.5 .. 1 of the base, and faded */
            cand[n++] = get(p, mix(0UL, base[f], 0.5 + 0.5 * i /
                                   (SHADES - 1)), p->cmap_size);
            if (i % 3 == 0)
                cand[n++] = get(p, mix(mix(0UL, base[f], 0.5 + 0.5 * i /
                                           (SHADES - 1)),
                                       rgb_of[ED_COL_SKY], 0.6),
                                p->cmap_size);
        }
    ed_free(p->qc);
    p->qc = NULL;
    p->capcq = n + ED_XC_MATCELLS;
    p->cq = (XColor *)ed_malloc((size_t)p->capcq * sizeof(XColor));
    for (i = 0; i < n; i++)
        p->cq[i].pixel = cand[i];
    XQueryColors(p->dpy, p->cmap, p->cq, n);
    p->ncq = n;
    p->lut = (unsigned long *)ed_malloc(32768 * sizeof(unsigned long));
    p->lix = (unsigned char *)ed_malloc(32768);
    p->mix = (unsigned char *)ed_malloc(MIXN);
    memset(p->mix, MIX_ASK, MIXN);
    for (k = 0; k < 32768; k++) {
        best = -1;
        for (i = 0; i < n; i++) {
            d = cdist(KR(k), KG(k), KB(k), &p->cq[i]);
            if (best < 0 || d < best) {
                best = d;
                p->lut[k] = p->cq[i].pixel;
                p->lix[k] = (unsigned char)i;
            }
        }
    }
}

#define FAR_OFF (9L * 12 * 12)          /* about 12 off in each channel */

/* the colormap's cell nearest to c (other clients' too), if it is
   nearer than d: into c; 0 if none */
static int other_cell(ed_xpal *p, XColor *c, long d)
{
    long r = c->red >> 8, g = c->green >> 8, b = c->blue >> 8, e;
    int i, best = -1;

    if (p->all == NULL) {
        p->nall = p->cmap_size > 256 ? 256 : p->cmap_size;
        p->all = (XColor *)ed_malloc((size_t)p->nall * sizeof(XColor));
        for (i = 0; i < p->nall; i++)
            p->all[i].pixel = (unsigned long)i;
        XQueryColors(p->dpy, p->cmap, p->all, p->nall);
    }
    for (i = 0; i < p->nall; i++) {
        e = cdist(r, g, b, &p->all[i]);
        if (e < d) {
            d = e;
            best = i;
        }
    }
    if (best < 0)
        return 0;
    *c = p->all[best];
    return 1;
}

/* rgb is far from every color the LUT has: a cell of its own, while
   there are cells (the color itself: a material's shades are then on
   one line, and a mix of two is a shade between them); once the
   colormap is full, the nearest of its cells, if that is nearer */
static void lut_grow(ed_xpal *p, long r, long g, long b)
{
    XColor c;
    long d;
    int i;

    if (p->nmat >= ED_XC_MATCELLS || p->ncq >= p->capcq || p->ncq >= 254)
        return;
    d = cdist(r, g, b, &p->cq[p->lix[((r >> 3) << 10) | ((g >> 3) << 5) |
                                     (b >> 3)]]);
    if (d <= FAR_OFF)
        return;
    c.red = (unsigned short)(r * 257);
    c.green = (unsigned short)(g * 257);
    c.blue = (unsigned short)(b * 257);
    c.flags = DoRed | DoGreen | DoBlue;
    if (!p->full && XAllocColor(p->dpy, p->cmap, &c)) {
        if (p->ncells < (int)ED_COUNT(p->cells))
            p->cells[p->ncells++] = c.pixel;
    } else {
        p->full = 1;
        c.red = (unsigned short)(r * 257);
        c.green = (unsigned short)(g * 257);
        c.blue = (unsigned short)(b * 257);
        if (!other_cell(p, &c, d))
            return;
    }
    p->nmat++;
    i = p->ncq++;
    p->cq[i] = c;
    lut_take(p, i);
}

/* the 8-bit color value v in n bits: n < 8 drops low bits, n > 8 (a
   30-bit visual has 10) copies the high ones down, so 255 is all ones */
static unsigned long widen(int v, int n)
{
    if (n <= 8)
        return (unsigned long)v >> (8 - n);
    if (n >= 16)
        return (unsigned long)v << (n - 8);
    return (unsigned long)v << (n - 8) | (unsigned long)v >> (16 - n);
}

static int low_bit(unsigned long m, int *bits)
{
    int s = 0, n = 0;

    if (m == 0) {
        *bits = 0;
        return 0;
    }
    while (!(m & 1UL)) {
        m >>= 1;
        s++;
    }
    while (m & 1UL) {
        m >>= 1;
        n++;
    }
    *bits = n;
    return s;
}

#define MIX_SPAN (9L * 64 * 64) /* two colors to mix: at most about 64
                                   apart in each channel */
#define MIX_WIDE 0.05           /* of two pairs, the one this much
                                   nearer for what it is wider */

/* The color to mix with a (p->cq[ia]) for a color at r g b: the one
   whose line from a passes nearest.  MIX_NONE: a alone is nearer. */
static int other_end(const ed_xpal *p, int ia, long r, long g, long b)
{
    const XColor *a = &p->cq[ia], *c;
    double v[3], w[3], vv, wv, ww, t, e, best = 0.0;
    int i, m = MIX_NONE;

    w[0] = (double)(r - (a->red >> 8));
    w[1] = (double)(g - (a->green >> 8));
    w[2] = (double)(b - (a->blue >> 8));
    ww = 3.0 * w[0] * w[0] + 4.0 * w[1] * w[1] + 2.0 * w[2] * w[2];
    for (i = 0, c = p->cq; i < p->ncq && ww > 0.0; i++, c++) {
        v[0] = (double)(c->red >> 8) - (double)(a->red >> 8);
        v[1] = (double)(c->green >> 8) - (double)(a->green >> 8);
        v[2] = (double)(c->blue >> 8) - (double)(a->blue >> 8);
        vv = 3.0 * v[0] * v[0] + 4.0 * v[1] * v[1] + 2.0 * v[2] * v[2];
        wv = 3.0 * w[0] * v[0] + 4.0 * w[1] * v[1] + 2.0 * w[2] * v[2];
        if (vv <= 0.0 || vv > (double)MIX_SPAN || wv <= 0.0)
            continue;
        t = wv / vv;
        if (t > 1.0)
            t = 1.0;
        e = ww - 2.0 * t * wv + t * t * vv;
        if (e >= ww)
            continue;
        e += MIX_WIDE * vv;
        if (m == MIX_NONE || e < best) {
            best = e;
            m = i;
        }
    }
    return m;
}

/* Color r g b as a pattern of two of the colors the LUT has: n of the
   16 pixels are *hi, the others *lo; the darker one is lo, so that the
   patterns of a shade ramp go on from one to the next.  The nearest
   color alone (n 0) where it is the color, or nothing is across.
   Which two: kept for each color of 6 bits a channel (p->mix), so a
   moving model, whose every face has a new color in every frame, costs
   a look in two tables. */
static int two_colors(ed_xpal *p, int r, int g, int b, unsigned long *lo,
                      unsigned long *hi)
{
    const XColor *a, *m;
    double v[3], vv, wv;
    long d;
    int k = ((r >> 2) << 12) | ((g >> 2) << 6) | (b >> 2), ia, n;

    ia = p->lix[((r >> 3) << 10) | ((g >> 3) << 5) | (b >> 3)];
    a = &p->cq[ia];
    *lo = *hi = a->pixel;
    if (p->mix[k] == MIX_ASK)
        p->mix[k] = (unsigned char)other_end(p, ia, (long)(r & ~3) + 2,
                                             (long)(g & ~3) + 2,
                                             (long)(b & ~3) + 2);
    if (p->mix[k] == MIX_NONE)
        return 0;
    m = &p->cq[p->mix[k]];
    v[0] = (double)(m->red >> 8) - (double)(a->red >> 8);
    v[1] = (double)(m->green >> 8) - (double)(a->green >> 8);
    v[2] = (double)(m->blue >> 8) - (double)(a->blue >> 8);
    vv = 3.0 * v[0] * v[0] + 4.0 * v[1] * v[1] + 2.0 * v[2] * v[2];
    wv = 3.0 * (r - (int)(a->red >> 8)) * v[0] +
         4.0 * (g - (int)(a->green >> 8)) * v[1] +
         2.0 * (b - (int)(a->blue >> 8)) * v[2];
    n = vv > 0.0 && wv > 0.0 ? (int)(16.0 * wv / vv + 0.5) : 0;
    if (n <= 0)
        return 0;
    if (n > 16)
        n = 16;
    d = 3L * (m->red >> 8) + 6L * (m->green >> 8) + (m->blue >> 8) -
        3L * (a->red >> 8) - 6L * (a->green >> 8) - (a->blue >> 8);
    if (d > 0 || (d == 0 && m->pixel > a->pixel)) {
        *hi = m->pixel;
        return n;
    }
    *lo = m->pixel;
    return 16 - n;
}

/* grow: a color far from all the cells there are gets one of its own */
static void paint(ed_xpal *p, unsigned long rgb, ed_paint *out, int grow)
{
    int r = (int)((rgb >> 16) & 0xFF), g = (int)((rgb >> 8) & 0xFF);
    int b = (int)(rgb & 0xFF), i, n;
    unsigned long pix, lo, hi;

    if (p->mono) {
        for (i = 0; i < 16; i++)
            out->p[i] = (ed_u32)((r * 3 + g * 6 + b) / 10 <
                                 bayer[i] * 16 + 8 ? p->black : p->white);
        return;
    }
    if (p->cls == TrueColor || p->cls == DirectColor) {
        if (!p->shifts && p->visual != NULL) {
            p->rs = low_bit(p->visual->red_mask, &p->rn);
            p->gs = low_bit(p->visual->green_mask, &p->gn);
            p->bs = low_bit(p->visual->blue_mask, &p->bn);
            p->shifts = 1;
        }
        pix = widen(r, p->rn) << p->rs | widen(g, p->gn) << p->gs |
              widen(b, p->bn) << p->bs;
        for (i = 0; i < 16; i++)
            out->p[i] = (ed_u32)pix;
        return;
    }
    if (p->lut == NULL)
        make_lut(p);
    if (grow)
        lut_grow(p, r, g, b);
    /* An ordered dither of the two colors it lies between.  (Moving the
       color by the dither and taking the nearest, as before, mixed only
       colors about 16 apart: a material's shades are farther apart,
       and a smooth face had a band for each.) */
    n = two_colors(p, r, g, b, &lo, &hi);
    for (i = 0; i < 16; i++)
        out->p[i] = (ed_u32)(bayer[i] < n ? hi : lo);
}

void ed_xc_paint(void *ctx, unsigned long rgb, ed_paint *out)
{
    paint((ed_xpal *)ctx, rgb, out, 1);
}

void ed_xc_near(void *ctx, unsigned long rgb, ed_paint *out)
{
    paint((ed_xpal *)ctx, rgb, out, 0);
}
