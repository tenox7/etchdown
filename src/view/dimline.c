/*
 * dimline.c - a dimension as lines (see dimline.h).
 *
 * The text: each glyph is drawn on a grid 4 wide and 6 high, UNIT
 * pixels a step, so its corners are whole pixels on the screen; a
 * corner's place in the world is where the eye's ray through that pixel
 * meets the dimension's plane (the plane of its ends and its offset).
 * Seen nearly edge on, that plane is of no use: the text then stands in
 * the plane through the line's middle that faces the eye.
 */
#include <math.h>
#include <string.h>
#include "port/ed_port.h"
#include "view/dimline.h"

#define UNIT     2.0            /* pixels a grid step */
#define ROWS     6              /* a glyph's height, grid steps */
#define SPACE    2              /* between glyphs */
#define TEXT_GAP 5.0            /* from the line to the text, pixels */
#define ARROW_L  9.0            /* an arrow head: long, half wide */
#define ARROW_W  3.0
#define EXT_GAP  3.0            /* from an end to its extension line */
#define EXT_OVER 5.0            /* ... which goes on past the line */
#define EDGE_ON  0.2            /* the plane's normal . the ray, least */
#define TINY     1e-12

/* A glyph: its width in grid steps, and its strokes: corners as two
   digits (x then y, y up), a blank between strokes. */
typedef struct {
    char        ch;
    int         w;
    const char *s;
} glyph;

static const glyph font[] = {
    { '0', 4, "103041453616050110" },
    { '1', 4, "152620 1030" },
    { '2', 4, "05163645440040" },
    { '3', 4, "0516364544334241301001 2333" },
    { '4', 4, "30360242" },
    { '5', 4, "460603334241301001" },
    { '6', 4, "36160501103041423303" },
    { '7', 4, "064620" },
    { '8', 4, "13040516364544331302011030414233" },
    { '9', 4, "10304145361605041343" },
    { '.', 1, "0010110100" },
    { '-', 3, "0333" },
    { '~', 4, "0314233243" },
    { '\'', 1, "0604" },
    { '"', 2, "0604 2624" },
    { 'm', 4, "0004 03142320 23344340" },
    { 'c', 4, "4334140301103041" },
    { 'R', 4, "00063645443303 2340" },
    { 'D', 4, "110204153544423111 0046" },   /* the diameter sign */
    { ' ', 2, "" }
};

static const glyph *find(char ch)
{
    size_t i;

    for (i = 0; i < sizeof font / sizeof font[0]; i++)
        if (font[i].ch == ch)
            return &font[i];
    return NULL;
}

int ed_dm_place(ed_v3 a, ed_v3 b, ed_v3 off, ed_v3 *a1, ed_v3 *b1)
{
    ed_v3 u = ed_v3_sub(b, a), o;
    double l2 = ed_v3_dot(u, u);

    if (l2 < TINY)
        return 0;
    o = ed_v3_sub(off, ed_v3_scale(u, ed_v3_dot(off, u) / l2));
    *a1 = ed_v3_add(a, o);
    *b1 = ed_v3_add(b, o);
    return 1;
}

/* mm to a pixel where p is; 0: p is not in front of the eye */
static double mm_px(const ed_camera *c, ed_v3 p)
{
    double z;

    if (c->ortho)
        return c->scale > 0.0 ? 1.0 / c->scale : 0.0;
    z = ed_v3_dot(ed_v3_sub(p, c->eye), c->fwd);
    return z > c->near_d && c->focal > 0.0 ? z / c->focal : 0.0;
}

/* from the eye to p, unit */
static ed_v3 toward(const ed_camera *c, ed_v3 p)
{
    /* (if, not ?: : IRIX 5's cc refuses ?: when one struct is const) */
    if (c->ortho)
        return c->fwd;
    return ed_v3_norm(ed_v3_sub(p, c->eye));
}

/* an arrow head at p, its point there, its body along u */
static void arrow(const ed_camera *c, ed_v3 p, ed_v3 u, ed_dm_fn fn,
                  void *ctx)
{
    ed_v3 w = ed_v3_cross(u, toward(c, p)), q;
    double k = mm_px(c, p), l = ed_v3_len(w);

    if (k <= 0.0 || l < 0.05)
        return;                 /* behind the eye, or seen end on */
    w = ed_v3_scale(w, ARROW_W * k / l);
    q = ed_v3_add(p, ed_v3_scale(u, ARROW_L * k));
    fn(ctx, p, ed_v3_add(q, w));
    fn(ctx, p, ed_v3_sub(q, w));
}

typedef struct {
    const ed_camera *c;
    ed_v3            n, p0;     /* the text's plane */
} tplane;

/* the place in the world of pixel (x, y) of the text; 0: none */
static int at(const tplane *t, double x, double y, ed_v3 *p)
{
    ed_v3 org, dir;
    double den, k;

    ed_cam_ray(t->c, x, y, &org, &dir);
    den = ed_v3_dot(t->n, dir);
    if (fabs(den) < TINY)
        return 0;
    k = ed_v3_dot(t->n, ed_v3_sub(t->p0, org)) / den;
    if (!t->c->ortho && k <= 0.0)
        return 0;
    *p = ed_v3_add(org, ed_v3_scale(dir, k));
    return 1;
}

static int width(const char *text)
{
    const glyph *g;
    int w = 0;

    for (; *text != '\0'; text++)
        if ((g = find(*text)) != NULL)
            w += g->w + SPACE;
    return w > 0 ? w - SPACE : 0;
}

/* text, its lower left corner at pixel (x, y) */
static void strokes(const tplane *t, const char *text, double x, double y,
                    ed_dm_fn fn, void *ctx)
{
    const glyph *g;
    const char *s;
    ed_v3 p, q;
    int pen;

    p = t->p0;
    for (; *text != '\0'; text++) {
        if ((g = find(*text)) == NULL)
            continue;
        /* pen: the stroke has a corner before this one, at p */
        for (s = g->s, pen = 0; s[0] != '\0'; ) {
            if (s[0] == ' ' || s[1] == '\0') {
                pen = 0;
                s++;
                continue;
            }
            q = p;
            if (!at(t, x + UNIT * (s[0] - '0'), y - UNIT * (s[1] - '0'),
                    &p)) {
                pen = 0;
            } else {
                if (pen)
                    fn(ctx, q, p);
                pen = 1;
            }
            s += 2;
        }
        x += UNIT * (g->w + SPACE);
    }
}

void ed_dm_lines(const ed_camera *c, ed_v3 a, ed_v3 b, ed_v3 off,
                 const char *text, int one, ed_dm_fn fn, void *ctx)
{
    ed_v3 a1, b1, u, o, on, m, org, dir;
    tplane t;
    double ol, k, ax, ay, bx, by, mx, my, qx, qy, dx, dy, l, w, h, d;

    if (!ed_dm_place(a, b, off, &a1, &b1))
        return;
    u = ed_v3_norm(ed_v3_sub(b, a));
    o = ed_v3_sub(a1, a);
    ol = ed_v3_len(o);
    on = o;
    if (ol > 0.0)
        on = ed_v3_scale(o, 1.0 / ol);
    /* the extension lines: from near each end to a little past the
       dimension line */
    if (ol > 0.0) {
        k = mm_px(c, a1);
        fn(ctx, ed_v3_add(a, ed_v3_scale(on, ED_MIN(EXT_GAP * k,
                                                    0.5 * ol))),
           ed_v3_add(a1, ed_v3_scale(on, EXT_OVER * k)));
        k = mm_px(c, b1);
        fn(ctx, ed_v3_add(b, ed_v3_scale(on, ED_MIN(EXT_GAP * k,
                                                    0.5 * ol))),
           ed_v3_add(b1, ed_v3_scale(on, EXT_OVER * k)));
    }
    fn(ctx, a1, b1);
    if (!one)
        arrow(c, a1, u, fn, ctx);
    arrow(c, b1, ed_v3_scale(u, -1.0), fn, ctx);
    if (text == NULL || text[0] == '\0')
        return;

    /* the text: beside the line's middle, on the side away from the
       two ends, or above */
    m = ed_v3_scale(ed_v3_add(a1, b1), 0.5);
    k = mm_px(c, m);
    if (k <= 0.0 || !ed_cam_project(c, a1, &ax, &ay) ||
        !ed_cam_project(c, b1, &bx, &by) ||
        !ed_cam_project(c, m, &mx, &my))
        return;
    l = hypot(bx - ax, by - ay);
    if (l < 1.0)
        return;                 /* seen end on */
    dx = -(by - ay) / l;
    dy = (bx - ax) / l;
    if (ol > 0.0 &&
        ed_cam_project(c, ed_v3_add(m, ed_v3_scale(on, 16.0 * k)), &qx,
                       &qy) && fabs(dx * (qx - mx) + dy * (qy - my)) > 0.5) {
        if (dx * (qx - mx) + dy * (qy - my) < 0.0) {
            dx = -dx;
            dy = -dy;
        }
    } else if (dy > 0.0 || (dy == 0.0 && dx < 0.0)) {
        dx = -dx;               /* (y runs down the screen) */
        dy = -dy;
    }
    w = UNIT * width(text);
    h = UNIT * ROWS;
    d = 0.5 * (fabs(dx) * w + fabs(dy) * h) + TEXT_GAP;
    mx = floor(mx + dx * d + 0.5);
    my = floor(my + dy * d + 0.5);

    t.c = c;
    t.n = c->fwd;
    t.p0 = m;
    ed_cam_ray(c, mx, my, &org, &dir);
    if (ol > 0.0 &&
        fabs(ed_v3_dot(ed_v3_cross(u, on), dir)) >= EDGE_ON)
        t.n = ed_v3_cross(u, on);
    strokes(&t, text, mx - floor(0.5 * w), my + floor(0.5 * h), fn, ctx);
}
