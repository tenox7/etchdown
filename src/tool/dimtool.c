/*
 * dimtool.c - the Dimension tool (UX_SPEC 8).
 *
 * Click two points, or one edge for its two ends; then move away from
 * them and click: the dimension's line lies there, with the distance
 * over it.  A typed length is how far the line lies from the two
 * points.  An end on a vertex stays on it: the dimension then follows
 * the model.  Arrows lock an axis.
 *
 * A click on an arc gives its radius, on a circle its diameter: then
 * move to where the dimension points, and click.  It follows the
 * curve, and goes with it.
 */
#include <string.h>
#include <math.h>
#include "port/ed_port.h"
#include "tool/tool.h"
#include "view/dimline.h"

static int st;                  /* 0: first end; 1: second; 2: the line;
                                   3: where a radius points */
static ed_h rcu;                /* st 3: the curve */
static ed_v3 a, b;
static ed_h va, vb;             /* their vertices, 0: none */
static ed_v3 at;                /* where the line would lie */
static ed_inf cur;
static ed_ilock lock;
static int lx, ly, have;

static ed_v3 middle(void)
{
    return ed_v3_scale(ed_v3_add(a, b), 0.5);
}

/* the vertex of the active set the cursor is on, or 0 */
static ed_h vertex(ed_tctx *c)
{
    return cur.type == ED_INF_ENDPOINT && !cur.grp && cur.ent != 0 &&
           ed_g_alive(c->m->as, ED_GV, cur.ent) ? cur.ent : 0;
}

/* The arc or circle the pointer is on, or 0: on one of its edges, or
   on a corner between two of them (not on an arc's end). */
static ed_h curve_at(ed_tctx *c)
{
    ed_eset *s = c->m->as;
    ed_h cu = 0, e, e2;

    if (cur.grp || cur.ent == 0)
        return 0;
    if ((cur.type == ED_INF_ONEDGE || cur.type == ED_INF_MIDPOINT) &&
        ed_g_alive(s, ED_GE, cur.ent)) {
        cu = ED_GEP(s, cur.ent)->cu;
    } else if (cur.type == ED_INF_ENDPOINT &&
               ed_g_alive(s, ED_GV, cur.ent) &&
               ed_g_valence(s, cur.ent) == 2) {
        e = ED_GVP(s, cur.ent)->e;
        e2 = ed_g_dnext(s, e, cur.ent);
        if (ED_GEP(s, e)->cu == ED_GEP(s, e2)->cu)
            cu = ED_GEP(s, e)->cu;
    }
    if (cu == 0 || !ed_g_alive(s, ED_GU, cu) ||
        (ED_GUP(s, cu)->kind != ED_CU_ARC &&
         ED_GUP(s, cu)->kind != ED_CU_CIRCLE))
        return 0;
    return cu;
}

static void infer(ed_tctx *c)
{
    ed_v3 m;

    if (st == 2) {
        m = middle();
        ed_infer(c->ic, c->m->as, c->cam, (double)lx, (double)ly, c->ap,
                 &m, &lock, c->hidden, &cur);
        at = cur.p;
        return;
    }
    if (st == 3) {
        /* in the curve's plane */
        if (!ed_g_alive(c->m->as, ED_GU, rcu)) {
            st = 0;
        } else {
            lock.on = 3;
            lock.pl = ed_plane_make(ED_GUP(c->m->as, rcu)->c,
                                    ED_GUP(c->m->as, rcu)->n);
            ed_infer(c->ic, c->m->as, c->cam, (double)lx, (double)ly,
                     c->ap, NULL, &lock, c->hidden, &cur);
            lock.on = 0;
            at = cur.p;
            return;
        }
    }
    ed_infer(c->ic, c->m->as, c->cam, (double)lx, (double)ly, c->ap,
             st ? &a : NULL, &lock, c->hidden, &cur);
}

/* from the two ends to the line through at */
static ed_v3 offset(void)
{
    ed_v3 a1, b1;

    if (!ed_dm_place(a, b, ed_v3_sub(at, a), &a1, &b1))
        return ed_v3_make(0.0, 0.0, 0.0);
    return ed_v3_sub(a1, a);
}

static void show(ed_tctx *c)
{
    ed_v3 o, a1, b1;
    int i;

    ed_tl_clear(c);
    if (!have)
        return;
    c->nov = ed_inf_overlay(&cur, c->cam, NULL, 0, c->tips, lx, ly, c->ov,
                            ED_TOOL_OV);
    if (st == 0)
        return;
    if (st == 3) {
        const ed_gcurve *u = ED_GUP(c->m->as, rcu);
        ed_v3 d;

        /* (not in the declaration: IRIX 5's cc warns there) */
        d = ed_v3_sub(at, u->c);
        d = ed_v3_sub(d, ed_v3_scale(u->n, ed_v3_dot(d, u->n)));
        if (ed_v3_len(d) < c->m->as->tol)
            return;
        d = ed_v3_scale(ed_v3_norm(d), u->r);
        /* (not ?: : IRIX 5's cc refuses it when one struct is const) */
        a1 = u->c;
        if (u->kind == ED_CU_CIRCLE)
            a1 = ed_v3_sub(u->c, d);
        ed_tl_line3(c, a1, ed_v3_add(u->c, d), ED_COL_EDGE, 1);
        ed_tl_length(c, u->kind == ED_CU_CIRCLE ? 2.0 * u->r : u->r);
        return;
    }
    if (st == 1) {
        i = c->nov;
        ed_tl_line3(c, a, cur.p, cur.axis >= 0 ? ED_COL_RED + cur.axis :
                                                 ED_COL_EDGE, 1);
        if (c->nov > i)
            c->ov[i].dash = ED_DASH_SHORT;
        ed_tl_length(c, ed_v3_dist(a, cur.p));
        return;
    }
    o = offset();
    a1 = ed_v3_add(a, o);
    b1 = ed_v3_add(b, o);
    ed_tl_line3(c, a, a1, ED_COL_EDGE, 1);
    ed_tl_line3(c, b, b1, ED_COL_EDGE, 1);
    ed_tl_line3(c, a1, b1, ED_COL_EDGE, 1);
    ed_tl_length(c, ed_v3_dist(a, b));
}

static void start(ed_tctx *c)
{
    st = 0;
    lock.on = 0;
    c->hint = ED_HINT_DIM0;
}

static void activate(ed_tctx *c)
{
    start(c);
    have = 0;
    c->label = ED_VL_LENGTH;
    c->vcb[0] = '\0';
    c->hface = 0;
    ed_tl_clear(c);
}

/* the dimension, its line through at */
static void finish(ed_tctx *c)
{
    ed_v3 o = offset();
    int rc;

    start(c);
    rc = ed_md_dimension(c->m, a, va, b, vb, o);
    if (rc == ED_G_FAIL)
        c->refused = 1;
}

static void press(ed_tctx *c)
{
    const ed_gedge *e;

    if (st == 3) {
        /* the radius of an arc, the diameter of a circle */
        const ed_gcurve *u = ED_GUP(c->m->as, rcu);
        int rc;

        rc = ed_md_dim_radial(c->m, rcu, ed_v3_sub(at, u->c),
                              u->kind == ED_CU_CIRCLE);
        if (rc == ED_G_SHORT)
            return;
        start(c);
        if (rc == ED_G_FAIL)
            c->refused = 1;
        return;
    }
    if (st == 0) {
        if ((rcu = curve_at(c)) != 0) {
            /* an arc or a circle: its radius */
            st = 3;
            lock.on = 0;
            c->hint = ED_HINT_DIM3;
        } else if (cur.type == ED_INF_ONEDGE && !cur.grp && cur.ent != 0 &&
            ed_g_alive(c->m->as, ED_GE, cur.ent)) {
            /* an edge: its two ends */
            e = ED_GEP(c->m->as, cur.ent);
            va = e->v[0];
            vb = e->v[1];
            a = ed_g_pos(c->m->as, va);
            b = ed_g_pos(c->m->as, vb);
            st = 2;
            c->hint = ED_HINT_DIM2;
        } else {
            a = cur.p;
            va = vertex(c);
            st = 1;
            c->hint = ED_HINT_DIM1;
        }
        lock.on = 0;
    } else if (st == 1) {
        if (ed_v3_dist(a, cur.p) < c->m->as->tol)
            return;
        b = cur.p;
        vb = vertex(c);
        st = 2;
        lock.on = 0;
        c->hint = ED_HINT_DIM2;
    } else {
        finish(c);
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
        press(c);
        infer(c);
        show(c);
        return;
    }
}

/* a length: how far the line lies from the two ends, on the cursor's
   side */
static int vcb(ed_tctx *c, const ed_vcb *v)
{
    ed_v3 o;
    double l;

    if (st != 2 || v->kind != ED_VCB_LIST || v->n != 1 ||
        v->v[0].kind != ED_VV_LEN)
        return 0;
    l = fabs(v->v[0].v);
    o = offset();
    if (ed_v3_len(o) <= 0.0)
        return 0;
    at = ed_v3_add(a, ed_v3_scale(ed_v3_norm(o), l));
    finish(c);
    if (have) {
        infer(c);
        show(c);
    } else {
        ed_tl_clear(c);
    }
    return 1;
}

static void key(ed_tctx *c, int k)
{
    int axis = k == ED_TK_RIGHT ? 0 : k == ED_TK_LEFT ? 1 :
               k == ED_TK_UP ? 2 : -1;

    if (st == 0 || axis < 0)
        return;
    if (lock.on == 1 && lock.axis == axis) {
        lock.on = 0;
    } else {
        lock.on = 1;
        lock.axis = axis;
    }
    if (have) {
        infer(c);
        show(c);
    }
}

static void cancel(ed_tctx *c)
{
    start(c);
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

const ed_tool ed_tool_dim = {
    "dimension", ED_TN_NONE, activate, event, vcb, key, cancel, refresh
};
