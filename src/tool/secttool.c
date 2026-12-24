/*
 * secttool.c - the Section Plane tool (UX_SPEC 8).
 *
 * Move over a face: the plane lies on it, its arrows into the model.
 * Away from the faces it lies across an axis; an arrow key holds one.
 * Click: the plane is there.  Then move into the model: the plane
 * goes along and cuts the picture, to see inside (how thick a wall
 * is).  Click again, or type how deep.  The model stays whole: the
 * plane is the model's own, in every context.
 */
#include <string.h>
#include <math.h>
#include "port/ed_port.h"
#include "tool/tool.h"
#include "view/pick.h"
#include "geom/section.h"

static int st;                  /* 0: where; 1: how deep */
static ed_v3 at, nrm;           /* the click, and the normal out of the
                                   model there: the active set's space */
static double depth;            /* into the model from at */
static int axis = -1;           /* a held axis */
static int done;                /* a plane was just made: a typed depth
                                   moves it */
static ed_inf cur;
static int lx, ly, have;

/* The plane, d into the model, in an open step: the picture is cut
   while the pointer moves. */
static int place(ed_tctx *c, double d)
{
    ed_model *m = c->m;
    ed_v3 p = ed_v3_sub(at, ed_v3_scale(nrm, d));

    if (m->un.open)
        ed_md_abort(m);
    ed_md_begin(m, "Section Plane");
    if (ed_md_sect_make(m, ed_m4_point(&m->axf, p),
                        ed_m4_dir(&m->axf, nrm)) == 0) {
        ed_md_abort(m);
        return 0;
    }
    ed_md_changed(m, ED_MD_GEOM);
    return 1;
}

/* Where the plane would lie: on the face under the pointer (a group's
   too), through the point found there if that is on the face; with no
   face, or a held axis, across an axis through the point. */
static void hover(ed_tctx *c)
{
    ed_model *m = c->m;
    ed_plane pl;
    ed_v3 p, n;

    ed_infer(c->ic, m->as, c->cam, (double)lx, (double)ly, c->ap, NULL,
             NULL, c->hidden, &cur);
    at = cur.p;
    if (axis < 0 && ed_pick_normal(c->cam, m->as, m->sets, m->nsets,
                                   (double)lx, (double)ly, &p, &n)) {
        nrm = n;
        if (fabs(ed_v3_dot(n, ed_v3_sub(at, p))) > m->as->tol)
            at = p;
    } else {
        pl = ed_tl_plane(c, (double)lx, (double)ly, at, axis);
        nrm = pl.n;
    }
    if (ed_v3_dot(nrm, ed_v3_sub(c->cam->eye, at)) < 0.0)
        nrm = ed_v3_scale(nrm, -1.0);
}

/* how deep: the pointer along the plane's normal */
static void drag(ed_tctx *c)
{
    ed_ilock lock;

    memset(&lock, 0, sizeof lock);
    lock.on = 2;
    lock.dir = nrm;
    ed_infer(c->ic, c->m->as, c->cam, (double)lx, (double)ly, c->ap, &at,
             &lock, c->hidden, &cur);
    depth = ed_v3_dot(ed_v3_sub(at, cur.p), nrm);
    place(c, depth);
}

static void frame_seg(void *ctx, ed_v3 a, ed_v3 b)
{
    ed_tctx *c = (ed_tctx *)ctx;

    ed_tl_line3(c, ed_m4_point(&c->m->iaxf, a), ed_m4_point(&c->m->iaxf, b),
                ED_COL_MAGENTA, 1);
}

static void show(ed_tctx *c)
{
    ed_model *m = c->m;
    ed_box box;
    ed_v3 f[4], n;

    ed_tl_clear(c);
    if (!have)
        return;
    if (st == 1) {
        ed_tl_length(c, depth);
        return;
    }
    c->nov = ed_inf_overlay(&cur, c->cam, NULL, 0, c->tips, lx, ly, c->ov,
                            ED_TOOL_OV);
    n = ed_v3_norm(ed_m4_dir(&m->axf, nrm));
    if (ed_v3_len(n) <= 0.0)
        return;
    ed_sect_box(&m->s, m->sets, m->nsets, &box);
    ed_cut_frame(ed_m4_point(&m->axf, at), n, &box, f);
    ed_cut_symbol(f, n, frame_seg, c);
}

static void start(ed_tctx *c)
{
    if (st == 1 && c->m->un.open)
        ed_md_abort(c->m);
    st = 0;
    c->hint = ED_HINT_SECT0;
}

static void activate(ed_tctx *c)
{
    st = 0;
    start(c);
    have = 0;
    done = 0;
    axis = -1;
    c->label = ED_VL_DIST;
    c->vcb[0] = '\0';
    c->hface = 0;
    ed_tl_clear(c);
}

static void finish(ed_tctx *c)
{
    st = 0;
    c->hint = ED_HINT_SECT0;
    if (!ed_md_commit(c->m))
        c->refused = 1;
    else
        done = 1;
}

static void event(ed_tctx *c, const ed_tev *e)
{
    lx = e->x;
    ly = e->y;
    switch (e->type) {
    case ED_TE_LEAVE:
        have = 0;
        if (st == 0)
            ed_tl_clear(c);
        return;
    case ED_TE_MOTION:
        have = 1;
        if (st == 0)
            hover(c);
        else
            drag(c);
        show(c);
        return;
    case ED_TE_PRESS:
        have = 1;
        if (st == 0) {
            hover(c);
            done = 0;
            depth = 0.0;
            if (place(c, 0.0)) {
                st = 1;
                c->hint = ED_HINT_SECT1;
            } else {
                c->refused = 1;
            }
        } else {
            drag(c);
            finish(c);
            hover(c);
        }
        show(c);
        return;
    }
}

/* a length: how deep in the model the plane lies (less than 0: out
   of it) */
static int vcb(ed_tctx *c, const ed_vcb *v)
{
    if (v->kind != ED_VCB_LIST || v->n != 1 || v->v[0].kind != ED_VV_LEN)
        return 0;
    if (st == 0) {
        if (!done || !ed_md_reenter(c->m))
            return 0;
        done = 0;
    }
    depth = v->v[0].v;
    if (!place(c, depth)) {
        st = 0;
        return 0;
    }
    finish(c);
    if (have) {
        hover(c);
        show(c);
    } else {
        ed_tl_clear(c);
    }
    return 1;
}

static void key(ed_tctx *c, int k)
{
    int a = k == ED_TK_RIGHT ? 0 : k == ED_TK_LEFT ? 1 :
            k == ED_TK_UP ? 2 : -1;

    if (st != 0 || a < 0)
        return;
    axis = axis == a ? -1 : a;
    if (have) {
        hover(c);
        show(c);
    }
}

static void cancel(ed_tctx *c)
{
    start(c);
    done = 0;
    if (have) {
        hover(c);
        show(c);
    } else {
        ed_tl_clear(c);
    }
}

static void refresh(ed_tctx *c)
{
    if (!have)
        return;
    if (st == 0)
        hover(c);
    show(c);
}

const ed_tool ed_tool_sect = {
    "sectionPlane", ED_TN_NONE, activate, event, vcb, key, cancel, refresh
};
