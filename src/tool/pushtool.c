/*
 * pushtool.c - the Push/Pull tool (UX_SPEC 8).  The face under the
 * cursor is highlighted; click it (or press and drag), move, click.
 * While the mouse moves, the push is done for real and undone again
 * (one open operation), so the model shows the result.  Most moves need
 * less: the push goes on (ed_g_slide), its corners moved and nothing
 * else.  The last one, at the click, is always done in full.  What the
 * cursor points at is looked up in a copy of the set from before the
 * push.  The distance
 * snaps to points (endpoint, midpoint, on edge) that are not in the
 * face's own plane, and to faces parallel
 * to the pushed one ("On Face").  Typed distance: negative goes the
 * other way (before the mouse moves, positive is toward the camera: up
 * for a face on the ground); typed right after a push, it redoes that
 * push.  Double-
 * click a face: the last distance again.  Ctrl held: keep the starting
 * face (a new face).  The face stops where it meets other geometry
 * (ed_g_pushpull): the Measurements box then shows how far it went, and
 * the status bar says the offset is limited.
 */
#include <stdlib.h>
#include <math.h>
#include "port/ed_port.h"
#include "view/pick.h"
#include "tool/tool.h"

#define DRAG 5
#define PARALLEL 1e-9

static int st;                  /* 0: pick a face; 1: pushing */
static ed_h f0;                 /* the face, in the model before the push */
static ed_v3 p0, n;             /* where it was clicked; its normal */
static double dist;
static double s0;               /* the sign toward the camera, along n */
static int snapped;             /* ED_INF_* of the snap, or 0 */
static ed_v3 snap_p;
static int ctrl;
static int limited;             /* the push stopped at other geometry */
static int lx, ly, have, down, px, py;
static double last;             /* the last distance (double-click) */
static int done, done_pos;      /* the last push, for re-entry */
static ed_h d_f;
static double d_dist;
static int d_new;

/* the push being shown (one operation is open) */
static ed_eset was;             /* the active set as it was before */
static const ed_eset *was_of;   /* which that is; NULL: no copy */
static ed_u32 was_ver;          /* its ver since our last change */
static double now;              /* how far it is pushed */
static int now_new, now_cut;    /* with Ctrl; it stopped at something */
static ed_ggrip grip;           /* to move it on */
static int gripped;             /* grip was tried for this push */

static double sgn(double x)
{
    return x < 0.0 ? -1.0 : 1.0;
}

/* Nobody but this tool changed the set since the copy. */
static int ours(ed_tctx *c)
{
    return was_of == c->m->as && was_ver == c->m->as->ver;
}

static void unpreview(ed_tctx *c)
{
    int k = ours(c);

    if (c->m->un.open)
        ed_md_abort(c->m);
    if (k)
        was_ver = c->m->as->ver;
    gripped = grip.ok = 0;
}

/* the set as it is without the push */
static ed_eset *before(ed_tctx *c)
{
    if (!ours(c)) {
        unpreview(c);
        ed_g_freeze(&was, c->m->as);
        was_of = c->m->as;
        was_ver = was_of->ver;
        c->ic->valid = 0;
    }
    return &was;
}

static void forget(void)
{
    ed_g_free(&was);
    was_of = NULL;
    ed_g_gripfree(&grip);
    gripped = 0;
}

/* The push that is shown, at the current distance; 0: do it again. */
static int go_on(ed_tctx *c)
{
    ed_model *m = c->m;
    int k;

    if (!m->un.open || !ours(c) || ctrl != now_new ||
        (dist < 0.0) != (now < 0.0))
        return 0;
    if (now_cut && fabs(dist) >= fabs(now))
        dist = now;                     /* it can go no further */
    if (dist == now) {
        limited = now_cut;
        return 1;
    }
    if (now_cut)
        return 0;
    if (!gripped) {
        gripped = 1;
        for (k = 0; k < m->nsets - 1 && m->sets[k] != m->as; k++)
            ;
        ed_g_grip(&was, m->as, f0, now, now_new, ed_un_curj(&m->un, k),
                  &grip);
    }
    if (!grip.ok || !ed_g_slide(m->as, &grip, dist))
        return 0;
    now = dist;
    was_ver = m->as->ver;
    limited = 0;
    ed_md_moved(m, grip.v.a, grip.v.n);
    return 1;
}

/* Do the push for the current distance, leaving the operation open.
   full: from the start, whatever is shown. */
static int preview(ed_tctx *c, int full)
{
    ed_h top = 0;
    int rc, k;

    if (!full && fabs(dist) >= c->m->as->tol && go_on(c))
        return ED_G_OK;
    unpreview(c);
    c->hface = f0;
    limited = 0;
    if (fabs(dist) < c->m->as->tol)
        return ED_G_SHORT;
    k = ours(c);
    ed_md_begin(c->m, "Push/Pull");
    rc = ed_g_pushpull(c->m->as, f0, dist, ctrl, &c->gopt, &top);
    if (ed_g_cut) {
        limited = 1;
        dist = ed_g_cutdist;
    }
    if (rc != ED_G_OK) {
        ed_md_abort(c->m);
        if (k)
            was_ver = c->m->as->ver;
        return rc;
    }
    if (k)
        was_ver = c->m->as->ver;
    now = dist;
    now_new = ctrl;
    now_cut = limited;
    c->hface = top;
    ed_md_changed(c->m, ED_MD_GEOM);
    return rc;
}

/* closest point of the line a + t d (d unit) to the ray o + s r: t */
static double ray_t(ed_v3 o, ed_v3 r, ed_v3 a, ed_v3 d)
{
    ed_v3 w = ed_v3_sub(o, a);
    double b = ed_v3_dot(r, d), den = 1.0 - b * b;

    if (den < 1e-12)
        return 0.0;
    return (ed_v3_dot(d, w) - b * ed_v3_dot(r, w)) / den;
}

/* The distance from the cursor, on the model before the push. */
static void track(ed_tctx *c)
{
    ed_eset *s = before(c);
    ed_inf pt;
    ed_v3 o, r, q;
    double x0, y0, x1, y1, t, best, dd, dn;
    int i, nf;

    /* the remembered points are the active set's: they hold in its copy */
    if (c->ic->rset == c->m->as)
        c->ic->rset = s;
    ed_infer(c->ic, s, c->cam, (double)lx, (double)ly, c->ap, NULL, NULL,
             c->hidden, &pt);
    if (c->ic->rset == s)
        c->ic->rset = c->m->as;
    snapped = 0;
    if (pt.type == ED_INF_ENDPOINT || pt.type == ED_INF_MIDPOINT ||
        pt.type == ED_INF_ONEDGE || pt.type == ED_INF_ORIGIN ||
        pt.type == ED_INF_CENTER || pt.type == ED_INF_GPOINT ||
        pt.type == ED_INF_ONGUIDE || pt.type == ED_INF_ISECT ||
        pt.type == ED_INF_SECTPT || pt.type == ED_INF_ONSECT) {
        dist = ed_v3_dot(ed_v3_sub(pt.p, p0), n);
        /* a point in the face's own plane (its own edges, as the
           pointer leaves it) is no snap: the push would be none */
        if (fabs(dist) > 10.0 * s->tol) {
            snapped = pt.type;
            snap_p = pt.p;
            return;
        }
    }
    ed_cam_ray(c->cam, (double)lx, (double)ly, &o, &r);
    dist = ray_t(o, r, p0, n);
    /* a face parallel to the pushed one, in line with it */
    if (!ed_cam_project(c->cam, ed_v3_add(p0, ed_v3_scale(n, dist)), &x0,
                        &y0))
        return;
    best = c->ap;
    nf = ED_GN(s, ED_GF);
    for (i = 1; i < nf; i++) {
        if ((ed_h)i == f0 || !ed_g_alive(s, ED_GF, (ed_h)i))
            continue;
        dn = ed_v3_dot(ED_GFP(s, i)->pl.n, n);
        if (1.0 - fabs(dn) > PARALLEL)
            continue;
        t = -ed_plane_dist(&ED_GFP(s, i)->pl, p0) / dn;
        q = ed_v3_add(p0, ed_v3_scale(n, t));
        if (!ed_g_fhas(s, (ed_h)i, q) ||
            !ed_cam_project(c->cam, q, &x1, &y1))
            continue;
        dd = hypot(x1 - x0, y1 - y0);
        if (dd <= best) {
            best = dd;
            dist = t;
            snapped = ED_INF_ONFACE;
            snap_p = q;
        }
    }
}

static void show(ed_tctx *c)
{
    ed_inf f;

    ed_tl_clear(c);
    if (!have || st == 0)
        return;
    c->hint = limited ? ED_HINT_PUSHLIM : ED_HINT_PUSH1;
    if (snapped) {
        f.type = snapped;
        f.p = snap_p;
        f.ent = 0;
        f.axis = -1;
        f.grp = 0;
        c->nov = ed_inf_overlay(&f, c->cam, NULL, 0, c->tips, lx, ly, c->ov,
                                ED_TOOL_OV);
    }
    ed_tl_length(c, fabs(dist));
}

static void hover(ed_tctx *c)
{
    ed_hit h;

    c->hface = ed_pick_face(c->cam, c->m->as, (double)lx, (double)ly, &h) ?
               h.h : 0;
}

static void reset(ed_tctx *c)
{
    unpreview(c);
    forget();
    st = 0;
    down = 0;
    c->hint = ED_HINT_PUSH0;
    c->vcb[0] = '\0';
}

static void activate(ed_tctx *c)
{
    reset(c);
    have = 0;
    done = 0;
    c->label = ED_VL_DIST;
    c->hface = 0;
    ed_tl_clear(c);
}

/* end the push: keep what the preview did */
static void finish(ed_tctx *c)
{
    int rc = preview(c, 1);

    forget();
    st = 0;
    down = 0;
    c->hint = limited ? ED_HINT_PUSHLIM : ED_HINT_PUSH0;
    if (rc != ED_G_OK) {
        c->refused = rc == ED_G_FAIL;
        c->hface = 0;
        return;
    }
    if (!ed_md_commit(c->m)) {
        c->refused = 1;
        c->hface = 0;
        return;
    }
    done = 1;
    done_pos = c->m->un.pos;
    d_f = f0;
    d_dist = dist;
    d_new = ctrl;
    last = dist;
    ed_tl_length(c, fabs(dist));
}

static void event(ed_tctx *c, const ed_tev *e)
{
    ed_hit h;

    lx = e->x;
    ly = e->y;
    ctrl = (e->mods & ED_TM_CTRL) != 0;
    switch (e->type) {
    case ED_TE_LEAVE:
        have = 0;
        if (st == 0)
            c->hface = 0;
        ed_tl_clear(c);
        return;
    case ED_TE_MOTION:
        have = 1;
        if (st == 0) {
            hover(c);
        } else {
            track(c);
            preview(c, 0);
        }
        show(c);
        return;
    case ED_TE_PRESS:
        have = 1;
        if (st == 1 && e->clicks >= 2 && last != 0.0) {
            dist = last;                /* double-click: again */
            finish(c);
        } else if (st == 1) {
            track(c);
            finish(c);
        } else if (ed_pick_face(c->cam, c->m->as, (double)lx, (double)ly,
                                &h)) {
            f0 = h.h;
            p0 = h.p;
            n = ED_GFP(c->m->as, f0)->pl.n;
            s0 = ed_v3_dot(n, c->cam->ortho ? ed_v3_scale(c->cam->fwd, -1.0)
                                  : ed_v3_sub(c->cam->eye, p0)) < 0.0 ? -1.0
                                                                   : 1.0;
            dist = 0.0;
            snapped = 0;
            st = 1;
            done = 0;
            down = 1;
            px = e->x;
            py = e->y;
            c->hint = ED_HINT_PUSH1;
            c->hface = f0;
        }
        if (st == 0)
            hover(c);
        show(c);
        return;
    case ED_TE_RELEASE:
        if (down && st == 1 && (abs(e->x - px) > DRAG ||
                                abs(e->y - py) > DRAG)) {
            track(c);
            finish(c);                  /* press, drag, release */
            hover(c);
            show(c);
        }
        down = 0;
        return;
    }
}

static int vcb(ed_tctx *c, const ed_vcb *v)
{
    if (v->kind != ED_VCB_LIST || v->n != 1 || v->v[0].kind != ED_VV_LEN)
        return 0;
    if (st == 1) {
        dist = v->v[0].v * (fabs(dist) > ED_G_TOL ? sgn(dist) : s0);
    } else if (done && c->m->un.pos == done_pos &&
               c->m->un.n == done_pos) {
        ed_md_reenter(c->m);               /* re-entry */
        f0 = d_f;
        ctrl = d_new;
        dist = v->v[0].v * sgn(d_dist);
    } else {
        return 0;
    }
    finish(c);
    if (have)
        show(c);
    return 1;
}

static void key(ed_tctx *c, int k)
{
    ED_UNUSED(c);
    ED_UNUSED(k);
}

static void cancel(ed_tctx *c)
{
    reset(c);
    c->hface = 0;
    ed_tl_clear(c);
}

static void refresh(ed_tctx *c)
{
    if (!have)
        return;
    if (st == 0) {
        hover(c);
    } else {
        track(c);
        preview(c, 0);
    }
    show(c);
}

const ed_tool ed_tool_pushpull = {
    "pushpull", ED_TN_NONE, activate, event, vcb, key, cancel, refresh
};
