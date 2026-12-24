/*
 * arcs.c - two more Arc tools (UX_SPEC 8).
 *
 * Arc: click the center, click where the arc starts (the radius), then
 * where it ends: the arc goes round the center the way the pointer
 * went.  The Measurements box takes the radius, then the angle.
 *
 * 3 Point Arc: click the start, a point the arc goes through, and the
 * end.  The box takes the distance to the next point.
 *
 * Both lie in the face under the first point, else in the axis plane
 * facing the camera (arrow keys choose it before the first click).
 * "16s" sets the segments.  Typed right after an arc, a value redoes
 * that arc.
 */
#include <math.h>
#include "port/ed_port.h"
#include "tool/tool.h"

#define ED_MAXSEG 999
#define FULL (2.0 * ED_PI - 0.02)       /* the most an arc goes round */
#define SNAP ED_DEG(15.0)               /* the angle keeps to these ... */
#define NEAR ED_DEG(1.5)                /* ... when it is this near one */

static int three;               /* the tool: 0 Arc, 1 3 Point Arc */
static int st;                  /* points given: 0 .. 2 */
static ed_v3 q[2];              /* Arc: the center, the start;
                                   3 Point Arc: the start, the second */
static ed_plane pl;
static double sweep;            /* Arc: the angle, about pl.n */
static int nseg = 12;
static ed_inf cur;
static ed_ilock lock;
static int lx, ly, have;
static int axis = -1;
static int done, done_pos, d_three;     /* the arc just made: */
static ed_v3 d_o, d_x, d_y;             /* its center and axes, */
static double d_r, d_sweep;             /* its radius, its angle */

/* the circle through a, b and e in the plane: 0 if they lie in a line */
static int circle3(ed_v3 a, ed_v3 b, ed_v3 e, ed_v3 n, ed_v3 *o)
{
    ed_v3 u = ed_v3_sub(b, a), v = ed_v3_sub(e, a);
    double d = 2.0 * ed_v3_dot(ed_v3_cross(u, v), n);
    double uu = ed_v3_dot(u, u), vv = ed_v3_dot(v, v);

    if (fabs(d) < 1e-9 * (uu + vv) || uu + vv <= 0.0)
        return 0;
    *o = ed_v3_add(a, ed_v3_scale(ed_v3_sub(
             ed_v3_scale(ed_v3_cross(v, n), uu),
             ed_v3_scale(ed_v3_cross(u, n), vv)), 1.0 / d));
    return 1;
}

/* The arc as it is now, with the pointer's point p as its last: its
   center o, its axes x (to the start) and y, its radius and its angle
   about pl.n.  0: there is none yet. */
static int arc_now(ed_tctx *c, ed_v3 p, ed_v3 *o, ed_v3 *x, ed_v3 *y,
                   double *r, double *sw)
{
    double tb, te;

    if (st != 2)
        return 0;
    if (!three) {
        *o = q[0];
        *sw = sweep;
    } else if (!circle3(q[0], q[1], p, pl.n, o)) {
        return 0;
    }
    *r = ed_v3_dist(three ? q[0] : q[1], *o);
    if (*r < c->m->as->tol)
        return 0;
    *x = ed_v3_scale(ed_v3_sub(three ? q[0] : q[1], *o), 1.0 / *r);
    *y = ed_v3_cross(pl.n, *x);
    if (three) {
        /* from the start through the second point to the end */
        tb = atan2(ed_v3_dot(ed_v3_sub(q[1], *o), *y),
                   ed_v3_dot(ed_v3_sub(q[1], *o), *x));
        te = atan2(ed_v3_dot(ed_v3_sub(p, *o), *y),
                   ed_v3_dot(ed_v3_sub(p, *o), *x));
        if (tb < 0.0)
            tb += 2.0 * ED_PI;
        if (te < 0.0)
            te += 2.0 * ED_PI;
        *sw = tb < te ? te : te - 2.0 * ED_PI;
    }
    return fabs(*sw) * *r >= c->m->as->tol;
}

/* nseg + 1 points of an arc, and its curve */
static void arc_pts(ed_v3 o, ed_v3 x, ed_v3 y, double r, double sw,
                    ed_v3 *pts, ed_gcurve *u)
{
    double t;
    int i;

    for (i = 0; i <= nseg; i++) {
        t = sw * i / nseg;
        pts[i] = ed_v3_add(o, ed_v3_scale(ed_v3_add(ed_v3_scale(x, cos(t)),
                                                    ed_v3_scale(y, sin(t))),
                                          r));
    }
    u->c = o;
    u->n = ed_v3_cross(x, sw < 0.0 ? ed_v3_scale(y, -1.0) : y);
    u->x = x;
    u->r = r;
    u->a = fabs(sw);
    u->kind = ED_CU_ARC;
    u->nseg = nseg;
    u->fl = 0;
}

static void infer(ed_tctx *c)
{
    ed_v3 d, x, y;
    double th, r;

    lock.on = st ? 3 : 0;
    lock.pl = pl;
    /* (the Arc's end is found from its center: its axes there) */
    ed_infer(c->ic, c->m->as, c->cam, (double)lx, (double)ly, c->ap,
             st == 0 ? NULL : &q[three ? st - 1 : 0], &lock, c->hidden,
             &cur);
    if (three || st != 2)
        return;
    /* the angle: on the way round it was going */
    d = ed_v3_sub(cur.p, q[0]);
    r = ed_v3_dist(q[1], q[0]);
    if (ed_v3_len(d) < c->m->as->tol || r < c->m->as->tol)
        return;
    x = ed_v3_scale(ed_v3_sub(q[1], q[0]), 1.0 / r);
    y = ed_v3_cross(pl.n, x);
    th = atan2(ed_v3_dot(d, y), ed_v3_dot(d, x));
    /* a free point near a step of 15 degrees: on it */
    if ((cur.type == ED_INF_FREE || cur.axis >= 0) &&
        fabs(th - SNAP * floor(th / SNAP + 0.5)) < NEAR)
        th = SNAP * floor(th / SNAP + 0.5);
    while (th - sweep > ED_PI)
        th -= 2.0 * ED_PI;
    while (th - sweep < -ED_PI)
        th += 2.0 * ED_PI;
    sweep = th > FULL ? FULL : th < -FULL ? -FULL : th;
}

static void show(ed_tctx *c)
{
    ed_v3 o, x, y, *pts;
    ed_gcurve u;
    double r, sw;
    char buf[32];
    int i;

    ed_tl_clear(c);
    if (!have)
        return;
    c->nov = ed_inf_overlay(&cur, c->cam, st == 0 ? NULL :
                            &q[three ? st - 1 : 0], 0, c->tips, lx, ly,
                            c->ov, ED_TOOL_OV);
    if (st == 0)
        return;
    if (st == 1) {
        ed_tl_line3(c, q[0], cur.p, ED_COL_EDGE, 1);
        ed_tl_length(c, ed_v3_dist(q[0], cur.p));
        return;
    }
    if (!three) {
        i = c->nov;
        ed_tl_line3(c, q[0], q[1], ED_COL_EDGE, 1);
        if (c->nov > i)
            c->ov[i].dash = ED_DASH_SHORT;
    }
    if (arc_now(c, cur.p, &o, &x, &y, &r, &sw)) {
        pts = (ed_v3 *)ed_malloc((size_t)(nseg + 1) * sizeof(ed_v3));
        arc_pts(o, x, y, r, sw, pts, &u);
        for (i = 0; i < nseg; i++)
            ed_tl_line3(c, pts[i], pts[i + 1], ED_COL_EDGE, 1);
        if (!three) {
            i = c->nov;
            ed_tl_line3(c, q[0], pts[nseg], ED_COL_EDGE, 1);
            if (c->nov > i)
                c->ov[i].dash = ED_DASH_SHORT;
        }
        ed_free(pts);
    } else if (three) {
        ed_tl_line3(c, q[0], q[1], ED_COL_EDGE, 1);
        ed_tl_line3(c, q[1], cur.p, ED_COL_EDGE, 1);
    }
    if (three) {
        ed_tl_length(c, ed_v3_dist(q[1], cur.p));
    } else {
        ed_snprintf(buf, sizeof buf, "%.1f", fabs(sweep) * 180.0 / ED_PI);
        ed_strlcpy(c->vcb, buf, sizeof c->vcb);
    }
}

static void state(ed_tctx *c, int s)
{
    st = s;
    c->hint = (three ? ED_HINT_ARCT0 : ED_HINT_ARCC0) + s;
    c->label = !three && s == 2 ? ED_VL_ANGLE :
               !three && s == 1 ? ED_VL_RADIUS : ED_VL_LENGTH;
    if (s == 0)
        c->vcb[0] = '\0';
}

static void start(ed_tctx *c, int t)
{
    three = t;
    state(c, 0);
    have = 0;
    done = 0;
    axis = -1;
    c->hface = 0;
    ed_tl_clear(c);
}

static void activate_c(ed_tctx *c)
{
    start(c, 0);
}

static void activate_t(ed_tctx *c)
{
    start(c, 1);
}

/* the arc o, x, y, r, sw into the model */
static void make(ed_tctx *c, ed_v3 o, ed_v3 x, ed_v3 y, double r, double sw)
{
    ed_v3 *pts;
    ed_gcurve u;
    char buf[32];
    int rc;

    pts = (ed_v3 *)ed_malloc((size_t)(nseg + 1) * sizeof(ed_v3));
    arc_pts(o, x, y, r, sw, pts, &u);
    rc = ed_md_poly(c->m, "Arc", pts, nseg + 1, 0, &u, &c->gopt);
    ed_free(pts);
    c->refused = rc == ED_G_FAIL;
    state(c, 0);
    if (rc != ED_G_OK)
        return;
    done = 1;
    done_pos = c->m->un.pos;
    d_three = three;
    d_o = o;
    d_x = x;
    d_y = y;
    d_r = r;
    d_sweep = sw;
    if (!three) {
        c->label = ED_VL_ANGLE;
        ed_snprintf(buf, sizeof buf, "%.1f", fabs(sw) * 180.0 / ED_PI);
        ed_strlcpy(c->vcb, buf, sizeof c->vcb);
    }
}

/* a point is given: the pointer's, or p */
static void point(ed_tctx *c, ed_v3 p)
{
    ed_v3 o, x, y;
    double r, sw;

    if (st == 0) {
        q[0] = p;
        pl = ed_tl_plane(c, (double)lx, (double)ly, p, axis);
        done = 0;
        state(c, 1);
    } else if (st == 1) {
        if (ed_v3_dist(q[0], p) < c->m->as->tol)
            return;
        q[1] = p;
        sweep = 0.0;
        state(c, 2);
    } else if (arc_now(c, p, &o, &x, &y, &r, &sw)) {
        make(c, o, x, y, r, sw);
    }
}

static void event(ed_tctx *c, const ed_tev *e)
{
    lx = e->x;
    ly = e->y;
    switch (e->type) {
    case ED_TE_LEAVE:
        have = 0;
        ed_tl_clear(c);
        return;
    case ED_TE_MOTION:
        have = 1;
        infer(c);
        show(c);
        return;
    case ED_TE_PRESS:
        have = 1;
        infer(c);
        point(c, cur.p);
        infer(c);
        show(c);
        return;
    }
}

static int vcb(ed_tctx *c, const ed_vcb *v)
{
    int redo = st == 0 && done && d_three == three &&
               c->m->un.pos == done_pos && c->m->un.n == done_pos;
    ed_v3 d;
    double a;
    int n;

    if (v->kind != ED_VCB_LIST || v->n != 1)
        return 0;
    if (v->v[0].kind == ED_VV_SEGS) {
        n = (int)floor(v->v[0].v + 0.5);
        if (n < 2 || n > ED_MAXSEG)
            return 0;
        nseg = n;
        if (redo) {
            ed_md_reenter(c->m);
            make(c, d_o, d_x, d_y, d_r, d_sweep);
        }
    } else if (!three && (st == 2 || redo)) {
        /* the angle, the way the arc goes (less than 0: the other) */
        if (v->v[0].kind != ED_VV_LEN && v->v[0].kind != ED_VV_ANGLE)
            return 0;
        a = ED_DEG(v->v[0].raw) * ((redo ? d_sweep : sweep) < 0.0 ? -1.0 :
                                   1.0);
        if (fabs(a) > FULL || fabs(a) * (redo ? d_r : ed_v3_dist(q[0],
            q[1])) < c->m->as->tol)
            return 0;
        if (redo) {
            ed_md_reenter(c->m);
            make(c, d_o, d_x, d_y, d_r, a);
        } else {
            d = ed_v3_norm(ed_v3_sub(q[1], q[0]));
            make(c, q[0], d, ed_v3_cross(pl.n, d), ed_v3_dist(q[0], q[1]),
                 a);
        }
    } else if (st > 0 && v->v[0].kind == ED_VV_LEN) {
        /* the radius, or how far the next point is, toward the pointer */
        d = ed_v3_sub(cur.p, q[st - 1]);
        if (!have || ed_v3_len(d) <= 0.0 || !(v->v[0].v > 0.0))
            return 0;
        point(c, ed_v3_add(q[st - 1], ed_v3_scale(ed_v3_norm(d),
                                                  v->v[0].v)));
    } else {
        return 0;
    }
    if (have) {
        infer(c);
        show(c);
    }
    return 1;
}

static void key(ed_tctx *c, int k)
{
    int a = k == ED_TK_RIGHT ? 0 : k == ED_TK_LEFT ? 1 :
            k == ED_TK_UP ? 2 : -1;

    ED_UNUSED(c);
    if (st != 0 || a < 0)
        return;
    axis = axis == a ? -1 : a;
}

static void cancel(ed_tctx *c)
{
    state(c, 0);
    if (have) {
        infer(c);
        show(c);
    } else {
        ed_tl_clear(c);
    }
}

static void refresh(ed_tctx *c)
{
    if (have) {
        infer(c);
        show(c);
    }
}

const ed_tool ed_tool_arcc = {
    "arcCenter", ED_TN_NONE, activate_c, event, vcb, key, cancel, refresh
};

const ed_tool ed_tool_arc3 = {
    "arc3", ED_TN_NONE, activate_t, event, vcb, key, cancel, refresh
};
