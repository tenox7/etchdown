/*
 * text3d.c - 3D Text: see text3d.h.
 *
 * A glyph is strokes on a grid: 0 .. 4 across, the base line at 0,
 * small letters 4 high, capitals 6, tails down to -2.  It is drawn
 * into a bitmap, U pixels a step, with a pen PEN pixels each way (an
 * octagon).  The outline of the lit pixels is followed, the lit side
 * on the left, and made simple: of the stairs along a slanted stroke
 * only the line through them stays (Douglas-Peucker).
 */
#include <math.h>
#include <stdlib.h>
#include <string.h>
#include "port/ed_port.h"
#include "geom/text3d.h"

#define U      10               /* pixels a grid step */
#define PEN    4                /* the pen reaches this far, pixels */
#define STEPS  6                /* a capital's height, grid steps */
#define BW     (8 * U)          /* the bitmap: a glyph and a margin */
#define BH     (11 * U)
#define OX     (2 * U)          /* the glyph's (0, 0) in it */
#define OY     (3 * U)
#define SPACE  2                /* between glyphs, grid steps */
#define SIMPLE 1.0              /* a corner nearer its line goes, pixels */
#define SMALL  8.0              /* a loop of less area goes, pixels^2 */

/* A glyph: its width in grid steps, and its strokes: each corner a
   digit (x) and a letter (y: a -2, c 0, g 4, i 6), a blank between
   strokes; a stroke of one corner is a dot. */
typedef struct {
    char        ch;
    int         w;
    const char *s;
} glyph;

static const glyph font[] = {
    { ' ', 2, "" },
    { '!', 2, "1i1e 1c" },
    { '"', 2, "0i0g 2i2g" },
    { '#', 4, "1c1i 3c3i 0e4e 0g4g" },
    { '$', 4, "4h3i1i0h0g1f3f4e4d3c1c0d 2b2j" },
    { '%', 4, "0c4i 0i 4c" },
    { '&', 4, "4c1h1i2i2h0e0d1c2c4e" },
    { '\'', 2, "1i1g" },
    { '(', 3, "2i1h1d2c" },
    { ')', 3, "1i2h2d1c" },
    { '*', 4, "2d2h 0e4g 0g4e" },
    { '+', 4, "2d2h 0f4f" },
    { ',', 2, "1d1c0b" },
    { '-', 4, "0f4f" },
    { '.', 2, "1c" },
    { '/', 4, "0c4i" },
    { '0', 4, "1c0d0h1i3i4h4d3c1c 1d3h" },
    { '1', 4, "1h2i2c 1c3c" },
    { '2', 4, "0h1i3i4h4g0c4c" },
    { '3', 4, "0h1i3i4h4g3f1f 3f4e4d3c1c0d" },
    { '4', 4, "3c3i0e4e" },
    { '5', 4, "4i0i0f3f4e4d3c1c0d" },
    { '6', 4, "3i1i0h0d1c3c4d4e3f0f" },
    { '7', 4, "0i4i1c" },
    { '8', 4, "1f0g0h1i3i4h4g3f1f0e0d1c3c4d4e3f" },
    { '9', 4, "1c3c4d4h3i1i0h0g1f4f" },
    { ':', 2, "1g 1d" },
    { ';', 2, "1g 1d1c0b" },
    { '<', 4, "4h0f4d" },
    { '=', 4, "0e4e 0g4g" },
    { '>', 4, "0h4f0d" },
    { '?', 4, "0h1i3i4h4g2f2e 2c" },
    { '@', 4, "4d3c1c0d0h1i3i4h4e2e2g4g" },
    { 'A', 4, "0c0g2i4g4c 0e4e" },
    { 'B', 4, "0c0i3i4h4g3f0f 3f4e4d3c0c" },
    { 'C', 4, "4h3i1i0h0d1c3c4d" },
    { 'D', 4, "0c0i3i4h4d3c0c" },
    { 'E', 4, "4c0c0i4i 0f3f" },
    { 'F', 4, "0c0i4i 0f3f" },
    { 'G', 4, "4h3i1i0h0d1c3c4d4f2f" },
    { 'H', 4, "0c0i 4c4i 0f4f" },
    { 'I', 4, "1c3c 2c2i 1i3i" },
    { 'J', 4, "0d1c3c4d4i" },
    { 'K', 4, "0c0i 4i0f4c" },
    { 'L', 4, "0i0c4c" },
    { 'M', 4, "0c0i2f4i4c" },
    { 'N', 4, "0c0i4c4i" },
    { 'O', 4, "1c0d0h1i3i4h4d3c1c" },
    { 'P', 4, "0c0i3i4h4g3f0f" },
    { 'Q', 4, "1c0d0h1i3i4h4d3c1c 2e4c" },
    { 'R', 4, "0c0i3i4h4g3f0f 2f4c" },
    { 'S', 4, "4h3i1i0h0g1f3f4e4d3c1c0d" },
    { 'T', 4, "0i4i 2i2c" },
    { 'U', 4, "0i0d1c3c4d4i" },
    { 'V', 4, "0i2c4i" },
    { 'W', 4, "0i1c2f3c4i" },
    { 'X', 4, "0c4i 0i4c" },
    { 'Y', 4, "0i2f4i 2f2c" },
    { 'Z', 4, "0i4i0c4c" },
    { '[', 3, "2i1i1c2c" },
    { '\\', 4, "0i4c" },
    { ']', 3, "1i2i2c1c" },
    { '^', 4, "0g2i4g" },
    { '_', 4, "0b4b" },
    { '`', 3, "1i2h" },
    { 'a', 4, "1g3g4f4c 4e1e0d1c3c4d" },
    { 'b', 4, "0i0c 0d1c3c4d4f3g1g0f" },
    { 'c', 4, "4f3g1g0f0d1c3c4d" },
    { 'd', 4, "4i4c 4d3c1c0d0f1g3g4f" },
    { 'e', 4, "0e4e4f3g1g0f0d1c3c4d" },
    { 'f', 3, "3i2i1h1c 0g3g" },
    { 'g', 4, "4g4b3a1a0b 4d3c1c0d0f1g3g4f" },
    { 'h', 4, "0i0c 0f1g3g4f4c" },
    { 'i', 2, "1g1c 1i" },
    { 'j', 2, "2g2b1a0a 2i" },
    { 'k', 3, "0i0c 3g0e3c" },
    { 'l', 2, "1i1c" },
    { 'm', 4, "0c0g 0f1g2f2c 2f3g4f4c" },
    { 'n', 4, "0c0g 0f1g3g4f4c" },
    { 'o', 4, "1c0d0f1g3g4f4d3c1c" },
    { 'p', 4, "0g0a 0f1g3g4f4d3c1c0d" },
    { 'q', 4, "4g4a 4f3g1g0f0d1c3c4d" },
    { 'r', 3, "0c0g 0f1g3g" },
    { 's', 4, "4f3g1g0f1e3e4d3c1c0d" },
    { 't', 3, "1i1d2c3c 0g3g" },
    { 'u', 4, "0g0d1c3c4d 4g4c" },
    { 'v', 4, "0g2c4g" },
    { 'w', 4, "0g1c2e3c4g" },
    { 'x', 4, "0c4g 0g4c" },
    { 'y', 4, "0g2c 4g1a" },
    { 'z', 4, "0g4g0c4c" },
    { '{', 3, "3i2i1h1g0f1e1d2c3c" },
    { '|', 2, "1b1j" },
    { '}', 3, "0i1i2h2g3f2e2d1c0c" },
    { '~', 4, "0f1g3e4f" }
};

static const glyph *find(char ch)
{
    size_t i;

    for (i = 0; i < sizeof font / sizeof font[0]; i++)
        if (font[i].ch == ch)
            return &font[i];
    return NULL;
}

/* ---- the pen --------------------------------------------------------- */

static unsigned char bm[BH][BW];

static void stamp(int cx, int cy)
{
    int dx, dy, x, y;

    for (dy = -PEN; dy <= PEN; dy++)
        for (dx = -PEN; dx <= PEN; dx++) {
            x = cx + dx;
            y = cy + dy;
            if (abs(dx) + abs(dy) <= PEN + PEN / 2 && x >= 0 && y >= 0 &&
                x < BW && y < BH)
                bm[y][x] = 1;
        }
}

static void draw(const glyph *g)
{
    const char *s = g->s;
    int x, y, px = 0, py = 0, pen = 0, i, n;

    memset(bm, 0, sizeof bm);
    for (; *s != '\0'; s++) {
        if (*s == ' ') {
            pen = 0;
            continue;
        }
        if (s[1] == '\0')
            break;
        x = OX + (s[0] - '0') * U;
        y = OY + (s[1] - 'c') * U;
        s++;
        if (!pen) {
            stamp(x, y);
        } else {
            n = ED_MAX(abs(x - px), abs(y - py));
            for (i = 1; i <= n; i++)
                stamp(px + (int)floor((double)(x - px) * i / n + 0.5),
                      py + (int)floor((double)(y - py) * i / n + 0.5));
        }
        px = x;
        py = y;
        pen = 1;
    }
}

/* ---- the outline ----------------------------------------------------- */

/* the ways out of each corner of the pixel grid, along the outline with
   the lit pixel on the left: bit 0 +x, 1 +y, 2 -x, 3 -y */
static unsigned char way[BH + 1][BW + 1], gone[BH + 1][BW + 1];

static int lit(int x, int y)
{
    return x >= 0 && y >= 0 && x < BW && y < BH && bm[y][x];
}

static void ways(void)
{
    int x, y;

    memset(way, 0, sizeof way);
    memset(gone, 0, sizeof gone);
    for (y = 0; y < BH; y++)
        for (x = 0; x < BW; x++) {
            if (!bm[y][x])
                continue;
            if (!lit(x, y - 1))
                way[y][x] |= 1;
            if (!lit(x + 1, y))
                way[y][x + 1] |= 2;
            if (!lit(x, y + 1))
                way[y + 1][x + 1] |= 4;
            if (!lit(x - 1, y))
                way[y + 1][x] |= 8;
        }
}

/* Of the closed line q[0 .. n - 1] (x, y pairs), from corner a to
   corner b (b may be past the end: it goes round), keep the corners
   farther than SIMPLE from the line of the corners kept so far. */
static void simple(const int *q, int n, int a, int b, unsigned char *keep,
                   int *stack)
{
    int top = 0, i, far;
    double ax, ay, bx, by, dx, dy, len, d, best;

    stack[top++] = a;
    stack[top++] = b;
    while (top > 0) {
        b = stack[--top];
        a = stack[--top];
        if (b - a < 2)
            continue;
        ax = q[2 * (a % n)];
        ay = q[2 * (a % n) + 1];
        bx = q[2 * (b % n)];
        by = q[2 * (b % n) + 1];
        dx = bx - ax;
        dy = by - ay;
        len = sqrt(dx * dx + dy * dy);
        best = SIMPLE;
        far = -1;
        for (i = a + 1; i < b; i++) {
            if (len > 0.0)
                d = fabs((q[2 * (i % n)] - ax) * dy -
                         (q[2 * (i % n) + 1] - ay) * dx) / len;
            else
                d = sqrt((q[2 * (i % n)] - ax) * (q[2 * (i % n)] - ax) +
                         (q[2 * (i % n) + 1] - ay) *
                         (q[2 * (i % n) + 1] - ay));
            if (d > best) {
                best = d;
                far = i;
            }
        }
        if (far < 0)
            continue;
        keep[far % n] = 1;
        stack[top++] = a;
        stack[top++] = far;
        stack[top++] = far;
        stack[top++] = b;
    }
}

static void add_point(ed_t3 *o, double x, double y)
{
    if (o->np == o->capp) {
        o->capp = o->capp ? 2 * o->capp : 256;
        o->p = (ed_v3 *)ed_realloc(o->p, (size_t)o->capp * sizeof(ed_v3));
    }
    o->p[o->np++] = ed_v3_make(x, y, 0.0);
}

/* The outlines of the glyph in the bitmap, its (0, 0) at x0 (pixels):
   into o, k mm a pixel. */
static void trace(ed_t3 *o, double x0, double k)
{
    static const int dx[4] = { 1, 0, -1, 0 }, dy[4] = { 0, 1, 0, -1 };
    static const int turn[3] = { 1, 0, 3 };     /* left, on, right */
    int *q, *stack, n, x, y, d, sx, sy, i, j, t, nd, far, first;
    unsigned char *keep;
    double a2, dd, best;

    q = (int *)ed_malloc((size_t)(BW + 1) * (BH + 1) * 2 * sizeof(int));
    stack = (int *)ed_malloc((size_t)(BW + 1) * (BH + 1) * 4 *
                             sizeof(int));
    keep = (unsigned char *)ed_malloc((size_t)(BW + 1) * (BH + 1));
    for (sy = 0; sy <= BH; sy++)
        for (sx = 0; sx <= BW; sx++)
            for (d = 0; d < 4; d++) {
                if (!(way[sy][sx] & (1 << d)) || (gone[sy][sx] & (1 << d)))
                    continue;
                /* one loop: its corners */
                n = 0;
                x = sx;
                y = sy;
                nd = t = d;
                do {
                    if (n == 0 || nd != t) {
                        q[2 * n] = x;
                        q[2 * n + 1] = y;
                        n++;
                    }
                    t = nd;
                    gone[y][x] |= (unsigned char)(1 << t);
                    x += dx[t];
                    y += dy[t];
                    /* on: to the left first, so that two pixels that
                       touch at a corner only stay two loops */
                    for (nd = -1, i = 0; i < 3 && nd < 0; i++)
                        if (way[y][x] & (1 << ((t + turn[i]) % 4)))
                            nd = (t + turn[i]) % 4;
                } while (nd >= 0 && !(gone[y][x] & (1 << nd)));
                /* (the first corner, if the loop goes straight on
                   through it) */
                first = n > 2 && nd == d && t == d ? 1 : 0;
                for (a2 = 0.0, i = first; i < n; i++) {
                    j = i + 1 < n ? i + 1 : first;
                    a2 += (double)q[2 * i] * q[2 * j + 1] -
                          (double)q[2 * j] * q[2 * i + 1];
                }
                if (n - first < 4 || fabs(a2) < 2.0 * SMALL)
                    continue;
                if (first)
                    memmove(q, q + 2, (size_t)(n - 1) * 2 * sizeof(int));
                n -= first;
                /* simple: from the first corner to the one farthest
                   from it, and back */
                memset(keep, 0, (size_t)n);
                for (best = -1.0, far = 0, i = 1; i < n; i++) {
                    dd = (double)(q[2 * i] - q[0]) * (q[2 * i] - q[0]) +
                         (double)(q[2 * i + 1] - q[1]) *
                         (q[2 * i + 1] - q[1]);
                    if (dd > best) {
                        best = dd;
                        far = i;
                    }
                }
                keep[0] = keep[far] = 1;
                simple(q, n, 0, far, keep, stack);
                simple(q, n, far, n, keep, stack);
                for (j = 0, i = 0; i < n; i++)
                    j += keep[i];
                if (j < 3)
                    continue;
                for (i = 0; i < n; i++)
                    if (keep[i])
                        add_point(o, (x0 + q[2 * i] - OX) * k,
                                  (double)(q[2 * i + 1] - OY) * k);
                if (o->nl == o->capl) {
                    o->capl = o->capl ? 2 * o->capl : 64;
                    o->len = (int *)ed_realloc(o->len, (size_t)o->capl *
                                               sizeof(int));
                }
                o->len[o->nl++] = j;
            }
    ed_free(q);
    ed_free(stack);
    ed_free(keep);
}

void ed_t3_free(ed_t3 *o)
{
    ed_free(o->p);
    ed_free(o->len);
    memset(o, 0, sizeof *o);
}

void ed_t3_loops(const char *text, double size, ed_t3 *o)
{
    const glyph *g;
    double k = size / (double)(STEPS * U), x0 = 0.0;

    o->np = o->nl = 0;
    if (text == NULL || !(size > 0.0))
        return;
    for (; *text != '\0'; text++) {
        g = find(*text);
        if (g == NULL)
            g = find('?');
        if (g->s[0] != '\0') {
            draw(g);
            ways();
            trace(o, x0, k);
        }
        x0 += (double)((g->w + SPACE) * U);
    }
}

/* ---- the solids ------------------------------------------------------ */

int ed_g_text3d(ed_eset *s, const char *text, double size, double depth)
{
    ed_t3 o;
    ed_gopt opt;
    ed_hvec kill, keep;
    ed_v3 q;
    int i, l, at, in, rc = ED_G_OK, nf;

    if (!(size > 0.0) || !(depth >= 0.0))
        return ED_G_SHORT;
    memset(&o, 0, sizeof o);
    memset(&kill, 0, sizeof kill);
    memset(&keep, 0, sizeof keep);
    ed_t3_loops(text, size, &o);
    if (o.nl == 0) {
        ed_t3_free(&o);
        return ED_G_SHORT;
    }
    opt.eye = ed_v3_make(0.0, 0.0, 1.0e6);
    opt.has_eye = 1;
    for (at = 0, l = 0; l < o.nl && rc == ED_G_OK; at += o.len[l], l++)
        if (ed_g_poly(s, o.p + at, o.len[l], 1, NULL, &opt, &nf) ==
            ED_G_FAIL)
            rc = ED_G_FAIL;
    /* a face in an odd number of loops is a letter's; the others are
       the holes in the letters */
    for (i = 1; rc == ED_G_OK && i < ED_GN(s, ED_GF); i++) {
        if (!ed_g_alive(s, ED_GF, (ed_h)i) ||
            !ed_g_fsample(s, (ed_h)i, &q))
            continue;
        for (in = 0, at = 0, l = 0; l < o.nl; at += o.len[l], l++)
            in ^= ed_g_pin(o.p + at, o.len[l], 2, q) != 0;
        ed_hv_push(in ? &keep : &kill, (ed_h)i);
    }
    if (rc == ED_G_OK && kill.n > 0)
        ed_g_kfaces(s, kill.a, kill.n);
    /* flat text shows its front upward */
    for (i = 0; rc == ED_G_OK && depth <= 0.0 && i < keep.n; i++)
        if (ED_GFP(s, keep.a[i])->pl.n.z < 0.0)
            ed_g_flip(s, keep.a[i]);
    for (i = 0; rc == ED_G_OK && depth > 0.0 && i < keep.n; i++)
        if (ed_g_pushpull(s, keep.a[i],
                          ED_GFP(s, keep.a[i])->pl.n.z > 0.0 ? depth :
                          -depth, 0, &opt, NULL) != ED_G_OK)
            rc = ED_G_FAIL;
    if (rc == ED_G_OK && keep.n == 0)
        rc = ED_G_SHORT;
    ed_hv_free(&kill);
    ed_hv_free(&keep);
    ed_t3_free(&o);
    return rc;
}
