/*
 * xsel.c - what Move, Rotate and Scale act on (UX_SPEC 5): the
 * selection, else the entity under the cursor at the first click; and
 * doing the transform (or copies) inside one open undo step, so the
 * tools can show it live and take it back on the next mouse motion.
 */
#include <string.h>
#include "port/ed_port.h"
#include "view/pick.h"
#include "tool/tool.h"

void ed_ts_free(ed_tsel *t)
{
    ed_hv_free(&t->v);
    ed_hv_free(&t->e);
    ed_hv_free(&t->f);
    ed_hv_free(&t->i);
    ed_hv_free(&t->g);
    ed_hv_free(&t->x);
}

static void add_v(ed_tsel *t, ed_h v)
{
    if (!ed_hv_has(&t->v, v))
        ed_hv_push(&t->v, v);
}

static void add_e(ed_tsel *t, ed_eset *s, ed_h e)
{
    if (ed_hv_has(&t->e, e))
        return;
    ed_hv_push(&t->e, e);
    add_v(t, ED_GEP(s, e)->v[0]);
    add_v(t, ED_GEP(s, e)->v[1]);
}

static void add_f(ed_tsel *t, ed_eset *s, ed_h f)
{
    ed_h l, c0, c;

    if (ed_hv_has(&t->f, f))
        return;
    ed_hv_push(&t->f, f);
    for (l = ED_GFP(s, f)->l; l != 0; l = ED_GLP(s, l)->n) {
        c0 = c = ED_GLP(s, l)->c;
        do {
            add_e(t, s, ED_GCP(s, c)->e);
            c = ED_GCP(s, c)->n;
        } while (c != c0);
    }
}

int ed_ts_pick(ed_tsel *t, ed_tctx *c, int x, int y, const ed_inf *at)
{
    ed_model *m = c->m;
    ed_eset *s = m->as;
    ed_hit h;
    int i;

    ed_ts_free(t);
    if (m->nsel > 0) {
        ed_md_sel_prune(m);
        for (i = 1; i < ED_GN(s, ED_GF); i++)
            if (ed_md_sel(m, 1, (ed_h)i))
                add_f(t, s, (ed_h)i);
        for (i = 1; i < ED_GN(s, ED_GE); i++)
            if (ed_md_sel(m, 0, (ed_h)i))
                add_e(t, s, (ed_h)i);
        for (i = 1; i < ED_GN(s, ED_GI); i++)
            if (ed_md_sel(m, ED_SK_INST, (ed_h)i))
                ed_hv_push(&t->i, (ed_h)i);
        for (i = 1; i < ED_GN(s, ED_GG); i++)
            if (ed_md_sel(m, ED_SK_GUIDE, (ed_h)i))
                ed_hv_push(&t->g, (ed_h)i);
        for (i = 1; i < ED_GN(s, ED_GS); i++)
            if (ed_md_sel(m, ED_SK_SECT, (ed_h)i))
                ed_hv_push(&t->x, (ed_h)i);
    } else if (s == &m->s && !c->nosect &&
               ed_pick_sect(c->cam, s, m->sets, m->nsets, (double)x,
                            (double)y, c->ap, &h)) {
        ed_hv_push(&t->x, h.h);                 /* a frame's line */
    } else if (at != NULL && at->type == ED_INF_ENDPOINT) {
        add_v(t, at->ent);                      /* a vertex alone */
    } else if (ed_pick_any(c->cam, s, m->sets, m->nsets, (double)x,
                           (double)y, c->ap,
                           c->hidden ? ED_PICK_HIDDEN : 0, &h)) {
        if (h.kind == ED_HIT_EDGE)
            add_e(t, s, h.h);
        else if (h.kind == ED_HIT_FACE)
            add_f(t, s, h.h);
        else if (h.kind == ED_HIT_GUIDE)
            ed_hv_push(&t->g, h.h);
        else
            ed_hv_push(&t->i, h.h);
    }
    return t->v.n + t->i.n + t->g.n + t->x.n;
}

/* a guide moved by M, or a copy of it */
static void guide_xf(ed_eset *s, ed_h g, const ed_m4 *M, int copy)
{
    const ed_gguide *d;
    ed_v3 p, v;

    if (!ed_g_alive(s, ED_GG, g))
        return;
    d = ED_GGP(s, g);
    p = ed_m4_point(M, d->p);
    v = ed_m4_dir(M, d->d);
    if (!(d->fl & ED_D_POINT) && ed_v3_len(v) <= 0.0)
        return;                 /* scaled flat: leave it */
    if (copy)
        ed_g_mkguide(s, p, v, d->fl);
    else
        ed_g_setguide(s, g, p, v);
}

/* a section plane moved by M, or a copy of it (not active) */
static void sect_xf(ed_eset *s, ed_h x, const ed_m4 *M, int copy)
{
    const ed_gsect *d;
    ed_v3 p, n;

    if (!ed_g_alive(s, ED_GS, x))
        return;
    d = ED_GSP(s, x);
    p = ed_m4_point(M, d->p);
    n = ed_m4_dir(M, d->n);
    if (ed_v3_len(n) <= 0.0)
        return;                 /* scaled flat: leave it */
    if (copy)
        ed_g_mksect(s, p, n, 0);
    else
        ed_g_setsect(s, x, p, n);
}

int ed_ts_apply(ed_tctx *c, const ed_tsel *t, const ed_m4 *M, int copy,
                int n, const char *name)
{
    ed_model *m = c->m;
    ed_m4 Mk, tmp;
    int k, i, rc = ED_G_OK;

    if (m->un.open)
        ed_md_abort(m);
    ed_md_begin(m, name);
    if (copy) {
        Mk = *M;
        for (k = 0; k < n && rc == ED_G_OK; k++) {
            if (t->e.n > 0)
                rc = ed_g_copy(m->as, t->e.a, t->e.n, t->f.a, t->f.n, &Mk,
                               &c->gopt);
            for (i = 0; i < t->i.n && rc == ED_G_OK; i++)
                rc = ed_md_inst_copy(m, t->i.a[i], &Mk);
            for (i = 0; i < t->g.n && rc == ED_G_OK; i++)
                guide_xf(m->as, t->g.a[i], &Mk, 1);
            for (i = 0; i < t->x.n && rc == ED_G_OK; i++)
                sect_xf(m->as, t->x.a[i], &Mk, 1);
            tmp = Mk;
            ed_m4_mul(&Mk, M, &tmp);
        }
    } else {
        if (t->v.n > 0)
            rc = ed_g_transform(m->as, t->v.a, t->v.n, M);
        for (i = 0; i < t->i.n && rc == ED_G_OK; i++)
            rc = ed_md_inst_xform(m, t->i.a[i], M);
        for (i = 0; i < t->g.n && rc == ED_G_OK; i++)
            guide_xf(m->as, t->g.a[i], M, 0);
        for (i = 0; i < t->x.n && rc == ED_G_OK; i++)
            sect_xf(m->as, t->x.a[i], M, 0);
    }
    if (rc != ED_G_OK) {
        ed_strlcpy(m->err, ed_g_why, sizeof m->err);
        ed_md_abort(m);
        return rc;
    }
    ed_md_changed(m, ED_MD_GEOM);
    return ED_G_OK;
}

/* Select what the open step made in the active set (the copies). */
static void select_new(ed_model *m)
{
    const ed_jrnl *j = ed_un_curj(&m->un, m->asid);
    ed_eset *s = m->as;
    const ed_jrec *r;
    const void *b;
    int i, any = 0, k;
    ed_u32 fl;

    if (j == NULL)
        return;
    for (i = 0; i < j->n; i++) {
        r = &j->r[i];
        b = ed_g_jimg(j, i, 0);
        switch (r->kind) {
        case ED_GE:
            fl = ((const ed_gedge *)b)->fl;
            k = ED_SK_EDGE;
            break;
        case ED_GF:
            fl = ((const ed_gface *)b)->fl;
            k = ED_SK_FACE;
            break;
        case ED_GI:
            fl = ((const ed_ginst *)b)->fl;
            k = ED_SK_INST;
            break;
        case ED_GG:
            fl = ((const ed_gguide *)b)->fl;
            k = ED_SK_GUIDE;
            break;
        case ED_GS:
            fl = ((const ed_gsect *)b)->fl;
            k = ED_SK_SECT;
            break;
        default:
            continue;
        }
        if ((fl & ED_ALIVE) || !ed_g_alive(s, r->kind, r->h))
            continue;
        if (!any)
            ed_md_sel_clear(m);
        any = 1;
        ed_md_sel_set(m, k, r->h, ED_SEL_ADD);
    }
}

int ed_ts_commit(ed_tctx *c, int copy)
{
    if (copy)
        select_new(c->m);
    return ed_md_commit(c->m);
}
