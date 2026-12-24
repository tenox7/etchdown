/*
 * select.c - the Select tool (UX_SPEC 5).
 *
 *   click          the edge, face or group under the cursor
 *   double-click   a face and its edges; an edge and its faces; a group:
 *                  edit it (enter its context; Esc leaves)
 *   triple-click   everything connected
 *   drag right     window: what lies fully inside (solid rectangle)
 *   drag left      crossing: what the rectangle touches (dashed)
 *   Ctrl adds, Shift toggles, Ctrl+Shift removes; empty space clears.
 */
#include <stdlib.h>
#include "port/ed_port.h"
#include "view/pick.h"
#include "tool/tool.h"

#define DRAG 3                  /* pixels before a press becomes a drag */

static int down, drag, px, py, lx, ly, pmods;

static int mode_of(int mods)
{
    if ((mods & ED_TM_CTRL) && (mods & ED_TM_SHIFT))
        return ED_SEL_DEL;
    if (mods & ED_TM_CTRL)
        return ED_SEL_ADD;
    if (mods & ED_TM_SHIFT)
        return ED_SEL_TOGGLE;
    return ED_SEL_SET;
}

static void set(ed_model *m, int kind, ed_h h, int mode)
{
    ed_md_sel_set(m, kind, h, mode == ED_SEL_SET ? ED_SEL_ADD : mode);
}

static void activate(ed_tctx *c)
{
    down = drag = 0;
    ed_tl_clear(c);
    c->hint = ED_HINT_SELECT;
    c->label = ED_VL_NONE;
    c->vcb[0] = '\0';
}

/* a face and its edges, or an edge and its faces */
static void around(ed_model *m, const ed_hit *h, int mode)
{
    ed_eset *s = m->as;
    ed_h l, c0, c;

    if (h->kind == ED_HIT_FACE) {
        set(m, 1, h->h, mode);
        for (l = ED_GFP(s, h->h)->l; l != 0; l = ED_GLP(s, l)->n) {
            c0 = c = ED_GLP(s, l)->c;
            do {
                set(m, 0, ED_GCP(s, c)->e, mode);
                c = ED_GCP(s, c)->n;
            } while (c != c0);
        }
    } else {
        set(m, 0, h->h, mode);
        c0 = c = ED_GEP(s, h->h)->c;
        if (c0 != 0)
            do {
                set(m, 1, ed_g_cface(s, c), mode);
                c = ED_GCP(s, c)->rn;
            } while (c != c0);
    }
}

/* everything connected through vertices, and through faces: a hole's
   edges share no vertex with the face's outer edges */
static void connected(ed_model *m, const ed_hit *h, int mode)
{
    ed_eset *s = m->as;
    ed_h *q, e, v, e0, e2, c0, c, f, l, d0, d;
    ed_u8 *seen, *fseen;
    int n = 0, i, k;

    seen = (ed_u8 *)ed_calloc((size_t)ED_GN(s, ED_GE) + 1, 1);
    fseen = (ed_u8 *)ed_calloc((size_t)ED_GN(s, ED_GF) + 1, 1);
    q = (ed_h *)ed_malloc((size_t)ED_GN(s, ED_GE) * sizeof(ed_h));
    e = h->kind == ED_HIT_EDGE ? h->h
                               : ED_GCP(s, ED_GLP(s, ED_GFP(s, h->h)->l)->c)->e;
    q[n++] = e;
    seen[e] = 1;
    for (i = 0; i < n; i++) {
        e = q[i];
        set(m, 0, e, mode);
        c0 = c = ED_GEP(s, e)->c;
        if (c0 != 0)
            do {
                f = ed_g_cface(s, c);
                set(m, 1, f, mode);
                if (!fseen[f]) {
                    fseen[f] = 1;
                    for (l = ED_GFP(s, f)->l; l != 0; l = ED_GLP(s, l)->n) {
                        d0 = d = ED_GLP(s, l)->c;
                        do {
                            if (!seen[ED_GCP(s, d)->e]) {
                                seen[ED_GCP(s, d)->e] = 1;
                                q[n++] = ED_GCP(s, d)->e;
                            }
                            d = ED_GCP(s, d)->n;
                        } while (d != d0);
                    }
                }
                c = ED_GCP(s, c)->rn;
            } while (c != c0);
        for (k = 0; k < 2; k++) {
            v = ED_GEP(s, e)->v[k];
            e0 = e2 = ED_GVP(s, v)->e;
            do {
                if (!seen[e2]) {
                    seen[e2] = 1;
                    q[n++] = e2;
                }
                e2 = ed_g_dnext(s, e2, v);
            } while (e2 != e0);
        }
    }
    ed_free(seen);
    ed_free(fseen);
    ed_free(q);
}

static void click(ed_tctx *c, int x, int y, int clicks, int mods)
{
    int mode = mode_of(mods);
    ed_hit h;

    /* a dimension's lines first: they are thin, and beside the model */
    if (ed_pick_dim(c->cam, c->m->as, (double)x, (double)y, c->ap, &h)) {
        if (mode == ED_SEL_SET && clicks == 1)
            ed_md_sel_clear(c->m);
        set(c->m, ED_SK_DIM, h.h, mode == ED_SEL_SET ? ED_SEL_ADD : mode);
        return;
    }
    /* a section plane's frame; a double click: it cuts, or no more */
    if (!c->nosect && c->m->as == &c->m->s &&
        ed_pick_sect(c->cam, c->m->as, c->m->sets, c->m->nsets, (double)x,
                     (double)y, c->ap, &h)) {
        if (clicks == 2 && mode == ED_SEL_SET) {
            ed_md_sect_active(c->m, h.h, !(ED_GSP(c->m->as, h.h)->fl &
                                           ED_S_ACTIVE));
            return;
        }
        if (mode == ED_SEL_SET && clicks == 1)
            ed_md_sel_clear(c->m);
        set(c->m, ED_SK_SECT, h.h, mode == ED_SEL_SET ? ED_SEL_ADD : mode);
        return;
    }
    if (!ed_pick_any(c->cam, c->m->as, c->m->sets, c->m->nsets, (double)x,
                     (double)y, c->ap, c->hidden ? ED_PICK_HIDDEN : 0, &h)) {
        if (mode == ED_SEL_SET)
            ed_md_sel_clear(c->m);
        return;
    }
    if (mode == ED_SEL_SET && clicks == 1)
        ed_md_sel_clear(c->m);
    if (mode == ED_SEL_SET)
        mode = ED_SEL_ADD;
    if (h.kind == ED_HIT_INST) {
        if (clicks == 2 && mode == ED_SEL_ADD)
            ed_md_enter(c->m, h.h);     /* edit the group */
        else
            set(c->m, ED_SK_INST, h.h, mode);
        return;
    }
    if (h.kind == ED_HIT_GUIDE) {
        set(c->m, ED_SK_GUIDE, h.h, mode);
        return;
    }
    if (clicks >= 3)
        connected(c->m, &h, mode);
    else if (clicks == 2)
        around(c->m, &h, mode);
    else
        set(c->m, h.kind == ED_HIT_FACE, h.h, mode);
}

typedef struct {
    ed_model *m;
    int       mode;
} rctx;

static void rect_fn(void *ctx, int kind, ed_h h)
{
    rctx *r = (rctx *)ctx;

    set(r->m, kind, h, r->mode);
}

/* groups: window takes those whose box lies inside; crossing those
   whose box reaches into the rectangle */
static void rect_groups(ed_tctx *c, rctx *r, int x0, int y0, int x1,
                        int y1, int crossing)
{
    ed_model *m = c->m;
    ed_v3 k[8];
    ed_m4 M;
    double x, y, lo[2], hi[2];
    int i, j, in, all;

    for (i = 1; i < ED_GN(m->as, ED_GI); i++) {
        if (!ed_g_alive(m->as, ED_GI, (ed_h)i) ||
            (int)ED_GIP(m->as, i)->def >= m->nsets)
            continue;
        ed_g_instm(m->as, (ed_h)i, &M);
        if (!ed_set_box(m->sets[ED_GIP(m->as, i)->def], m->sets, m->nsets,
                        &M, k))
            continue;
        in = 0;
        all = 1;
        lo[0] = lo[1] = 1e30;
        hi[0] = hi[1] = -1e30;
        for (j = 0; j < 8; j++) {
            if (!ed_cam_project(c->cam, k[j], &x, &y)) {
                all = 0;
                continue;
            }
            lo[0] = ED_MIN(lo[0], x);
            lo[1] = ED_MIN(lo[1], y);
            hi[0] = ED_MAX(hi[0], x);
            hi[1] = ED_MAX(hi[1], y);
            if (x >= ED_MIN(x0, x1) && x <= ED_MAX(x0, x1) &&
                y >= ED_MIN(y0, y1) && y <= ED_MAX(y0, y1))
                in++;
            else
                all = 0;
        }
        if (crossing)
            all = in > 0 || (lo[0] <= ED_MAX(x0, x1) &&
                             hi[0] >= ED_MIN(x0, x1) &&
                             lo[1] <= ED_MAX(y0, y1) &&
                             hi[1] >= ED_MIN(y0, y1));
        if (all)
            set(r->m, ED_SK_INST, (ed_h)i, r->mode);
    }
}

static void band(ed_tctx *c)
{
    ed_oitem *o;

    ed_tl_clear(c);
    if (!drag || (o = ed_tl_item(c, ED_OV_RECT)) == NULL)
        return;
    o->x0 = px;
    o->y0 = py;
    o->x1 = lx;
    o->y1 = ly;
    o->color = ED_COL_EDGE;
    /* right to left: crossing, dashed (UX_SPEC 5) */
    o->dash = lx < px ? ED_DASH_SHORT : ED_DASH_SOLID;
}

static void event(ed_tctx *c, const ed_tev *e)
{
    rctx r;

    switch (e->type) {
    case ED_TE_PRESS:
        down = 1;
        drag = 0;
        px = lx = e->x;
        py = ly = e->y;
        pmods = e->mods;
        if (e->clicks >= 2)             /* act at once on double/triple */
            click(c, e->x, e->y, e->clicks, e->mods);
        if (e->clicks >= 2)
            down = 0;
        break;
    case ED_TE_MOTION:
        if (!down)
            break;
        lx = e->x;
        ly = e->y;
        if (abs(lx - px) > DRAG || abs(ly - py) > DRAG)
            drag = 1;
        band(c);
        break;
    case ED_TE_RELEASE:
        if (!down)
            break;
        down = 0;
        if (drag) {
            r.m = c->m;
            r.mode = mode_of(pmods);
            if (r.mode == ED_SEL_SET)
                ed_md_sel_clear(c->m);
            ed_pick_rect(c->cam, c->m->as, (double)px, (double)py,
                         (double)e->x, (double)e->y, e->x < px,
                         c->hidden ? ED_PICK_HIDDEN : 0, rect_fn, &r);
            rect_groups(c, &r, px, py, e->x, e->y, e->x < px);
        } else {
            click(c, px, py, 1, pmods);
        }
        drag = 0;
        ed_tl_clear(c);
        break;
    }
}

static int vcb(ed_tctx *c, const ed_vcb *v)
{
    ED_UNUSED(c);
    ED_UNUSED(v);
    return 0;
}

static void key(ed_tctx *c, int k)
{
    ED_UNUSED(c);
    ED_UNUSED(k);
}

/* Esc, or another tool: drop a rectangle in progress.  The selection
   stays (UX_SPEC 5: it persists across tool changes). */
static void cancel(ed_tctx *c)
{
    down = drag = 0;
    ed_tl_clear(c);
}

static void refresh(ed_tctx *c)
{
    band(c);
}

const ed_tool ed_tool_select = {
    "select", ED_TN_NONE, activate, event, vcb, key, cancel, refresh
};
