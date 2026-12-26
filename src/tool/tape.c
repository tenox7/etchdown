/*
 * tape.c - the Tape Measure tool (UX_SPEC 8).
 *
 * Start on a point: click another; the Measurements box shows the
 * distance.  Typed right after, a length resizes the whole context about
 * the origin so that the measured distance gets that length (after a yes
 * to "Resize the model?").  Ctrl at the first click: a guide point is
 * left at the end (typed: at that distance).
 *
 * Start on an edge (or a guide line): a guide line parallel to it
 * follows the cursor; click to place it, or type the offset.  Typed
 * right after, the offset is redone.  Ctrl at the first click: only
 * measure.
 */
#include <stdlib.h>
#include <string.h>
#include <math.h>
#include "port/ed_port.h"
#include "tool/tool.h"

#define DRAG 5

enum { MEASURE, GLINE, GPOINT };

static int st;                  /* 0: first point; 1: second */
static int mode;                /* MEASURE, GLINE, GPOINT */
static ed_v3 a, b;
static ed_v3 gd;                /* GLINE: the edge's direction */
static ed_inf cur;
static ed_ilock lock;
static int lx, ly, have, down, px, py;
static int done, done_pos;      /* done: the mode + 1 of the last result */
static double d_len;
static ed_v3 d_a, d_dir;        /* the last guide: base, offset or ray */

static void infer(ed_tctx *c)
{
    ed_infer(c->ic, c->m->as, c->cam, (double)lx, (double)ly, c->ap,
             st ? &a : NULL, &lock, c->hidden, &cur);
    if (st)
        b = cur.p;
}

/* GLINE: the offset from the edge's line to b, across it */
static ed_v3 offset(void)
{
    ed_v3 w = ed_v3_sub(b, a);

    return ed_v3_sub(w, ed_v3_scale(gd, ed_v3_dot(w, gd)));
}

static void show(ed_tctx *c)
{
    ed_v3 w, p;
    int i;

    ed_tl_clear(c);
    if (!have)
        return;
    c->nov = ed_inf_overlay(&cur, c->cam, NULL, 0, c->tips, lx, ly, c->ov,
                            ED_TOOL_OV);
    if (!st)
        return;
    if (mode == GLINE) {
        /* the new guide, long, and the offset from the edge */
        w = offset();
        p = ed_v3_add(a, w);
        i = c->nov;
        ed_tl_line3(c, ed_v3_sub(p, ed_v3_scale(gd, 4.0 * c->cam->dist)),
                    ed_v3_add(p, ed_v3_scale(gd, 4.0 * c->cam->dist)),
                    ED_COL_GUIDE, 1);
        if (c->nov > i)
            c->ov[i].dash = ED_DASH_LONG;
        i = c->nov;
        ed_tl_line3(c, a, p, ED_COL_EDGE, 1);
        if (c->nov > i)
            c->ov[i].dash = ED_DASH_SHORT;
        ed_tl_length(c, ed_v3_len(w));
        return;
    }
    i = c->nov;
    ed_tl_line3(c, a, b, cur.axis >= 0 ? ED_COL_RED + cur.axis :
                                         ED_COL_EDGE, 1);
    if (c->nov > i)
        c->ov[i].dash = ED_DASH_SHORT;
    if (mode == GPOINT)
        ed_tl_glyph(c, b, ED_GL_CROSS, ED_COL_GUIDE);
    ed_tl_length(c, ed_v3_dist(a, b));
}

static void activate(ed_tctx *c)
{
    st = 0;
    down = 0;
    have = 0;
    done = 0;
    lock.on = 0;
    c->hint = ED_HINT_TAPE0;
    c->label = ED_VL_LENGTH;
    c->vcb[0] = '\0';
    c->hface = 0;
    ed_tl_clear(c);
}

static void ended(ed_tctx *c)
{
    st = 0;
    down = 0;
    lock.on = 0;
    c->hint = ED_HINT_TAPE0;
}

/* place the guide for the current b (GLINE, GPOINT) or just measure */
static void finish(ed_tctx *c)
{
    ed_v3 w;
    int rc = ED_G_OK;

    ended(c);
    if (mode == GLINE) {
        w = offset();
        d_len = ed_v3_len(w);
        if (d_len < c->m->as->tol)
            return;             /* on the edge itself: nothing */
        rc = ed_md_guide(c->m, ed_v3_add(a, w), gd, 0);
        d_a = a;
        d_dir = ed_v3_scale(w, 1.0 / d_len);
    } else {
        d_len = ed_v3_dist(a, b);
        if (mode == GPOINT && d_len >= c->m->as->tol) {
            rc = ed_md_guide(c->m, b, gd, 1);
            d_a = a;
            d_dir = ed_v3_scale(ed_v3_sub(b, a), 1.0 / d_len);
        }
    }
    if (rc != ED_G_OK) {
        c->refused = 1;
        return;
    }
    done = d_len >= c->m->as->tol ? mode + 1 : 0;
    done_pos = c->m->un.pos;
    ed_tl_length(c, d_len);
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
        if (!st && done)
            ed_tl_length(c, d_len);     /* the last result stays */
        return;
    case ED_TE_PRESS:
        have = 1;
        infer(c);
        if (st == 0) {
            a = b = cur.p;
            mode = MEASURE;
            if (c->ic->lastk == 2 && (cur.type == ED_INF_ONEDGE ||
                                      cur.type == ED_INF_ONGUIDE ||
                                      cur.type == ED_INF_ONSECT)) {
                gd = ed_v3_norm(ed_v3_sub(c->ic->lastq, c->ic->lastp));
                if (ed_v3_len(gd) > 0.0 && !(e->mods & ED_TM_CTRL))
                    mode = GLINE;
            } else if (e->mods & ED_TM_CTRL) {
                mode = GPOINT;
            }
            st = 1;
            done = 0;
            down = 1;
            px = e->x;
            py = e->y;
            c->hint = ED_HINT_TAPE1;
        } else {
            finish(c);
        }
        show(c);
        if (done)
            ed_tl_length(c, d_len);
        return;
    case ED_TE_RELEASE:
        if (down && st == 1 && (abs(e->x - px) > DRAG ||
                                abs(e->y - py) > DRAG)) {
            infer(c);
            finish(c);
            show(c);
            if (done)
                ed_tl_length(c, d_len);
        }
        down = 0;
        return;
    }
}

/* Scale the active set about the origin by k, groups and guides too:
   one undo step. */
static int resize(ed_tctx *c, double k)
{
    ed_eset *s = c->m->as;
    ed_tsel t;
    ed_m4 M;
    int i, rc;

    memset(&t, 0, sizeof t);
    for (i = 1; i < ED_GN(s, ED_GV); i++)
        if (ed_g_alive(s, ED_GV, (ed_h)i))
            ed_hv_push(&t.v, (ed_h)i);
    for (i = 1; i < ED_GN(s, ED_GI); i++)
        if (ed_g_alive(s, ED_GI, (ed_h)i))
            ed_hv_push(&t.i, (ed_h)i);
    for (i = 1; i < ED_GN(s, ED_GG); i++)
        if (ed_g_alive(s, ED_GG, (ed_h)i))
            ed_hv_push(&t.g, (ed_h)i);
    ed_m4_scale(&M, ed_v3_make(k, k, k));
    rc = ed_ts_apply(c, &t, &M, 0, 1, "Resize");
    if (rc == ED_G_OK && !ed_md_commit(c->m))
        rc = ED_G_FAIL;
    ed_ts_free(&t);
    return rc;
}

static int vcb(ed_tctx *c, const ed_vcb *v)
{
    double l;
    int redo;

    if (v->kind != ED_VCB_LIST || v->n != 1 || v->v[0].kind != ED_VV_LEN)
        return 0;
    l = fabs(v->v[0].v);
    if (l < c->m->as->tol)
        return 0;
    if (st == 1 && mode == GLINE) {
        /* the offset, toward the cursor's side */
        if (ed_v3_len(offset()) <= 0.0)
            return 0;
        b = ed_v3_add(a, ed_v3_scale(ed_v3_norm(offset()), l));
        finish(c);
        return 1;
    }
    if (st == 1 && mode == GPOINT) {
        if (ed_v3_dist(a, b) <= 0.0)
            return 0;
        b = ed_v3_add(a, ed_v3_scale(ed_v3_norm(ed_v3_sub(b, a)), l));
        finish(c);
        return 1;
    }
    redo = st == 0 && done && c->m->un.pos == done_pos &&
           c->m->un.n == done_pos;
    if (!redo)
        return 0;
    if (done == GLINE + 1 || done == GPOINT + 1) {
        ed_md_reenter(c->m);            /* the guide again, at l */
        mode = done - 1;
        a = d_a;
        b = ed_v3_add(d_a, ed_v3_scale(d_dir, l));
        finish(c);
        return 1;
    }
    if (c->ask != NULL && !c->ask(c, ED_ASK_RESIZE))
        return 1;
    if (resize(c, l / d_len) != ED_G_OK) {
        c->refused = 1;
        return 1;
    }
    d_len = l;
    done_pos = c->m->un.pos;
    ed_tl_length(c, l);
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
    ended(c);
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

const ed_tool ed_tool_tape = {
    "tape", ED_TN_NONE, activate, event, vcb, key, cancel, refresh
};
