/* model.c - the document: sets, context, operations, undo, selection,
   observers. */
#include <math.h>
#include <string.h>
#include "port/ed_port.h"
#include "doc/model.h"
#include "geom/text3d.h"
#include "doc/material.h"
#include "geom/solid.h"

static void flip_paint(ed_eset *s, ed_h f);
static ed_u32 *paint_for(ed_model *dst, ed_model *src, ed_eset *s,
                         ed_u32 inherit);
static void put_back(ed_eset *s, ed_u32 *keep);

static void rollback(ed_model *m);

static int skind(int kind)
{
    return kind == ED_SK_EDGE ? ED_GE : kind == ED_SK_FACE ? ED_GF :
           kind == ED_SK_INST ? ED_GI : kind == ED_SK_DIM ? ED_GX :
           kind == ED_SK_SECT ? ED_GS : ED_GG;
}

static long gens;               /* models made: each its own number */

void ed_md_init(ed_model *m)
{
    memset(m, 0, sizeof *m);
    m->gen = ++gens;
    ed_g_init(&m->s, ED_G_TOL);
    m->capsets = 8;
    m->sets = (ed_eset **)ed_malloc((size_t)m->capsets * sizeof(ed_eset *));
    m->sets[0] = &m->s;
    m->nsets = 1;
    m->as = &m->s;
    ed_m4_ident(&m->axf);
    ed_m4_ident(&m->iaxf);
    ed_un_init(&m->un);
    m->units = ED_UNIT_MM;
    m->prec = 1;
    m->checks = 1;
}

static void free_sets(ed_model *m)
{
    int k;

    for (k = 1; k < m->nsets; k++) {
        ed_g_free(m->sets[k]);
        ed_free(m->sets[k]);
    }
    m->nsets = 1;
}

void ed_md_free(ed_model *m)
{
    int k;

    free_sets(m);
    ed_free(m->sets);
    ed_g_free(&m->s);
    ed_un_free(&m->un);
    ed_hv_free(&m->mv);
    ed_free(m->orig);
    m->orig = NULL;
    for (k = 0; k < ED_SK_COUNT; k++) {
        ed_free(m->sel[k]);
        m->sel[k] = NULL;
        m->selcap[k] = 0;
    }
    m->nsel = 0;
}

void ed_md_new(ed_model *m)
{
    if (m->un.open)
        rollback(m);
    ed_un_clear(&m->un);
    free_sets(m);
    ed_g_clear(&m->s);
    m->bed = ed_v3_make(0.0, 0.0, 0.0);
    m->bedname[0] = '\0';
    m->gen = ++gens;
    m->srcgen = 0;
    ed_free(m->orig);
    m->orig = NULL;
    ed_md_ctx_root(m);
    ed_md_sel_clear(m);
    ed_md_changed(m, ED_MD_GEOM | ED_MD_SEL | ED_MD_UNDO | ED_MD_CTX);
}

int ed_md_newset(ed_model *m)
{
    ed_eset *s;

    if (m->nsets == m->capsets) {
        m->capsets *= 2;
        m->sets = (ed_eset **)ed_realloc(m->sets, (size_t)m->capsets *
                                         sizeof(ed_eset *));
    }
    s = (ed_eset *)ed_malloc(sizeof *s);
    ed_g_init(s, m->s.tol);
    m->sets[m->nsets++] = s;
    if (m->un.open)
        ed_un_addset(&m->un, m->sets, m->nsets);
    return m->nsets - 1;
}

/* ---- the editing context -------------------------------------------- */

/* the active set and its transform from the path; a path entry that no
   longer exists (after undo) ends the path there */
static void ctx_update(ed_model *m)
{
    ed_eset *s = &m->s;
    ed_m4 A, B;
    int i, id = 0;

    ed_m4_ident(&m->axf);
    for (i = 0; i < m->npath; i++) {
        if (!ed_g_alive(s, ED_GI, m->path[i]) ||
            (int)ED_GIP(s, m->path[i])->def >= m->nsets) {
            m->npath = i;
            break;
        }
        ed_g_instm(s, m->path[i], &A);
        ed_m4_mul(&B, &m->axf, &A);
        m->axf = B;
        id = (int)ED_GIP(s, m->path[i])->def;
        s = m->sets[id];
    }
    m->as = s;
    m->asid = id;
    ed_m4_inv_affine(&m->iaxf, &m->axf);
}

int ed_md_enter(ed_model *m, ed_h inst)
{
    if (m->npath == ED_MD_DEPTH || !ed_g_alive(m->as, ED_GI, inst))
        return 0;
    m->path[m->npath++] = inst;
    ctx_update(m);
    ed_md_sel_clear(m);
    ed_md_changed(m, ED_MD_CTX | ED_MD_GEOM);
    return 1;
}

int ed_md_leave(ed_model *m)
{
    ed_h inst;

    if (m->npath == 0)
        return 0;
    inst = m->path[--m->npath];
    ctx_update(m);
    ed_md_sel_clear(m);
    ed_md_sel_set(m, ED_SK_INST, inst, ED_SEL_SET);  /* as in SketchUp */
    ed_md_changed(m, ED_MD_CTX | ED_MD_GEOM);
    return 1;
}

static void cat(char *buf, size_t n, const char *t)
{
    size_t l = strlen(buf);

    if (l + 1 < n)
        ed_strlcpy(buf + l, t, n - l);
}

void ed_md_path_text(const ed_model *m, const char *model,
                     const char *group, const char *sep, char *buf,
                     size_t n)
{
    const ed_eset *s = &m->s;
    int i, k;

    if (n == 0)
        return;
    buf[0] = '\0';
    if (m->npath == 0)
        return;
    cat(buf, n, model);
    for (i = 0; i < m->npath; i++) {
        cat(buf, n, sep);
        if (ed_g_alive(s, ED_GI, m->path[i]) &&
            (k = (int)ED_GIP(s, m->path[i])->def) < m->nsets) {
            s = m->sets[k];
            cat(buf, n, ed_md_is_comp(m, k) ? ed_md_def_name(m, k) : group);
        } else {
            cat(buf, n, group);
        }
    }
}

void ed_md_ctx_root(ed_model *m)
{
    m->npath = 0;
    ctx_update(m);
    ed_md_changed(m, ED_MD_CTX);
}

/* ---- operations ----------------------------------------------------- */

void ed_md_begin(ed_model *m, const char *name)
{
    m->err[0] = '\0';
    m->nsets0 = m->nsets;
    ed_un_begin(&m->un, m->sets, m->nsets, name);
}

/* roll the open operation back; sets it made (empty again) go */
static void rollback(ed_model *m)
{
    int i, any;

    ed_un_abort(&m->un, m->sets, m->nsets);
    while (m->nsets > m->nsets0 && m->nsets > 1) {
        for (any = 0, i = 0; i < ED_GKINDS; i++)
            any |= ed_g_count(m->sets[m->nsets - 1], i) > 0;
        if (any)
            break;
        m->nsets--;
        ed_g_free(m->sets[m->nsets]);
        ed_free(m->sets[m->nsets]);
    }
}

int ed_md_commit(ed_model *m)
{
    const ed_jrnl *j;
    int bad = 0, i;

    if (!m->un.open)
        return 1;
    for (i = 0; i < m->nsets; i++)
        if ((j = ed_un_curj(&m->un, i)) != NULL && j->n > 0)
            ed_g_curve_gc(m->sets[i]);
    for (i = 0; i < m->nsets && !bad; i++) {
        j = ed_un_curj(&m->un, i);
        if (j == NULL || j->n == 0)
            continue;
        if (m->checks == 1)
            bad = ed_g_check(m->sets[i], j, m->err, sizeof m->err);
        else if (m->checks >= 2)
            bad = ed_g_validate(m->sets[i], m->err, sizeof m->err);
    }
    if (bad) {
        rollback(m);
        ed_md_sel_prune(m);
        ed_md_changed(m, ED_MD_GEOM);
        return 0;
    }
    if (ed_un_commit(&m->un, m->sets, m->nsets)) {
        ed_md_sel_prune(m);
        ed_md_changed(m, ED_MD_GEOM | ED_MD_UNDO);
    }
    return 1;
}

void ed_md_abort(ed_model *m)
{
    rollback(m);
    ed_md_sel_prune(m);
    ed_md_changed(m, ED_MD_GEOM);
}

static void after_undo(ed_model *m)
{
    int n = m->npath;

    ctx_update(m);
    ed_md_sel_clear(m);
    ed_md_changed(m, ED_MD_GEOM | ED_MD_UNDO |
                  (m->npath != n ? ED_MD_CTX : 0));
}

int ed_md_undo(ed_model *m)
{
    if (!ed_un_undo(&m->un, m->sets, m->nsets))
        return 0;
    after_undo(m);
    return 1;
}

int ed_md_reenter(ed_model *m)
{
    int n = m->npath;

    if (!ed_un_undo(&m->un, m->sets, m->nsets))
        return 0;
    ctx_update(m);
    ed_md_sel_prune(m);
    ed_md_changed(m, ED_MD_GEOM | ED_MD_UNDO |
                  (m->npath != n ? ED_MD_CTX : 0));
    return 1;
}

int ed_md_redo(ed_model *m)
{
    if (!ed_un_redo(&m->un, m->sets, m->nsets))
        return 0;
    after_undo(m);
    return 1;
}

static int finish(ed_model *m, int rc)
{
    if (rc != ED_G_OK) {
        if (rc == ED_G_FAIL)
            ed_strlcpy(m->err, ed_g_why, sizeof m->err);
        ed_md_abort(m);
        return rc;
    }
    return ed_md_commit(m) ? ED_G_OK : ED_G_FAIL;
}

int ed_md_line(ed_model *m, ed_v3 a, ed_v3 b, const ed_gopt *o,
               ed_gres *r)
{
    int rc;

    ed_md_begin(m, "Line");
    rc = ed_g_line(m->as, a, b, o, r);
    if (rc == ED_G_FAIL) {
        ed_strlcpy(m->err, ed_g_why, sizeof m->err);
        ed_md_abort(m);
        return rc;
    }
    if (!ed_md_commit(m))
        return ED_G_FAIL;
    return rc;
}

int ed_md_poly(ed_model *m, const char *name, const ed_v3 *pts, int n,
               int closed, const ed_gcurve *cu, const ed_gopt *o)
{
    ed_md_begin(m, name);
    return finish(m, ed_g_poly(m->as, pts, n, closed, cu, o, NULL));
}

int ed_md_pushpull(ed_model *m, ed_h f, double dist, int newface,
                   const ed_gopt *o, ed_h *top)
{
    ed_md_begin(m, "Push/Pull");
    return finish(m, ed_g_pushpull(m->as, f, dist, newface, o, top));
}

int ed_md_xform(ed_model *m, const char *name, const ed_h *verts, int nv,
                const ed_m4 *M)
{
    ed_md_begin(m, name);
    return finish(m, ed_g_transform(m->as, verts, nv, M));
}

int ed_md_copy(ed_model *m, const char *name, const ed_h *edges, int ne,
               const ed_h *faces, int nf, const ed_m4 *M, const ed_gopt *o)
{
    ed_md_begin(m, name);
    return finish(m, ed_g_copy(m->as, edges, ne, faces, nf, M, o));
}

int ed_md_erase(ed_model *m, const ed_h *edges, int n)
{
    ed_md_begin(m, "Erase");
    ed_g_erase(m->as, edges, n, NULL);
    return ed_md_commit(m) ? ED_G_OK : ED_G_FAIL;
}

/* the selected handles of one kind */
static int sel_list(ed_model *m, int kind, ed_hvec *out)
{
    int i, n = ED_GN(m->as, skind(kind));

    for (i = 1; i < m->selcap[kind] && i < n; i++)
        if (m->sel[kind][i])
            ed_hv_push(out, (ed_h)i);
    return out->n;
}

static int erase_sel(ed_model *m, const char *name)
{
    ed_hvec l;
    int i;

    ed_md_sel_prune(m);
    if (m->nsel == 0)
        return ED_G_OK;
    memset(&l, 0, sizeof l);
    ed_md_begin(m, name);
    /* faces first: a selected face goes, its edges stay unless chosen */
    sel_list(m, ED_SK_FACE, &l);
    ed_g_kfaces(m->as, l.a, l.n);
    l.n = 0;
    sel_list(m, ED_SK_INST, &l);
    for (i = 0; i < l.n; i++)
        ed_g_kinst(m->as, l.a[i]);
    l.n = 0;
    sel_list(m, ED_SK_GUIDE, &l);
    for (i = 0; i < l.n; i++)
        ed_g_kguide(m->as, l.a[i]);
    l.n = 0;
    sel_list(m, ED_SK_DIM, &l);
    for (i = 0; i < l.n; i++)
        ed_g_kdim(m->as, l.a[i]);
    l.n = 0;
    sel_list(m, ED_SK_SECT, &l);
    for (i = 0; i < l.n; i++)
        ed_g_ksect(m->as, l.a[i]);
    l.n = 0;
    sel_list(m, ED_SK_EDGE, &l);
    ed_g_erase(m->as, l.a, l.n, NULL);
    ed_hv_free(&l);
    ed_md_sel_clear(m);
    return ed_md_commit(m) ? ED_G_OK : ED_G_FAIL;
}

int ed_md_erase_sel(ed_model *m)
{
    return erase_sel(m, "Erase");
}

int ed_md_cut(ed_model *m)
{
    return erase_sel(m, "Cut");
}

/* ---- the Solid Check's fixes (UX_SPEC 11) ------------------------------- */

/* edges of faces that went: where one now lies between two faces in
   one plane, erase it, so they are one face again */
static int merge_flat(ed_eset *s, const ed_hvec *es, const ed_gopt *o)
{
    ed_h e, c1, c2;
    const ed_gface *f1, *f2;
    int i;

    for (i = 0; i < es->n; i++) {
        e = es->a[i];
        if (!ed_g_alive(s, ED_GE, e) || ed_g_nfaces(s, e) != 2)
            continue;
        c1 = ED_GEP(s, e)->c;
        c2 = ED_GCP(s, c1)->rn;
        if (ed_g_cface(s, c1) == ed_g_cface(s, c2))
            continue;
        f1 = ED_GFP(s, ed_g_cface(s, c1));
        f2 = ED_GFP(s, ed_g_cface(s, c2));
        if (1.0 - ed_v3_dot(f1->pl.n, f2->pl.n) > 1e-9 ||
            fabs(f1->pl.d - f2->pl.d) >= s->tol)
            continue;
        if (ed_g_erase(s, &e, 1, o) == ED_G_FAIL)
            return 0;
    }
    /* two faces that met on two edges: the merge left one on no face */
    for (i = 0; i < es->n; i++) {
        e = es->a[i];
        if (ed_g_alive(s, ED_GE, e) && ed_g_nfaces(s, e) == 0 &&
            ed_g_erase(s, &e, 1, o) == ED_G_FAIL)
            return 0;
    }
    return 1;
}

/* issue i of r, in the open operation: 1 fixed, 0 not this kind or
   not here, -1 failed (the operation must go) */
static int fix_issue(ed_eset *s, const ed_sreport *r, int i,
                     const ed_gopt *o)
{
    const ed_sissue *is = &r->is[i];
    ed_hvec l, es;
    ed_sreport r2;
    ed_u8 *was;
    ed_h h, c, c0, lp;
    int k, j, nf, ok = 1, fresh;

    memset(&l, 0, sizeof l);
    memset(&es, 0, sizeof es);
    for (k = 0; k < is->n; k++) {
        h = r->hs.a[is->first + k];
        if (ed_g_alive(s, ED_SI_ON_FACES(is->kind) ? ED_GF : ED_GE, h))
            ed_hv_push(&l, h);
    }
    switch (is->kind) {
    case ED_SI_STRAY:
        ok = l.n == 0 || ed_g_erase(s, l.a, l.n, o) != ED_G_FAIL;
        break;
    case ED_SI_INNER:
    case ED_SI_FLAP:
        for (k = 0; k < l.n; k++)
            for (lp = ED_GFP(s, l.a[k])->l; lp != 0;
                 lp = ED_GLP(s, lp)->n) {
                c0 = c = ED_GLP(s, lp)->c;
                do {
                    if (!ed_hv_has(&es, ED_GCP(s, c)->e))
                        ed_hv_push(&es, ED_GCP(s, c)->e);
                    c = ED_GCP(s, c)->n;
                } while (c != c0);
            }
        ed_g_kfaces(s, l.a, l.n);
        /* a flap's own edges are left on no face: they go too */
        l.n = 0;
        for (k = 0; k < es.n; k++)
            if (ed_g_alive(s, ED_GE, es.a[k]) &&
                ed_g_nfaces(s, es.a[k]) == 0)
                ed_hv_push(&l, es.a[k]);
        ok = (l.n == 0 || ed_g_erase(s, l.a, l.n, o) != ED_G_FAIL) &&
             merge_flat(s, &es, o);
        break;
    case ED_SI_HOLE:
        nf = ED_GN(s, ED_GF);
        was = (ed_u8 *)ed_calloc((size_t)nf + 1, 1);
        for (k = 1; k < nf; k++)
            was[k] = (ed_u8)ed_g_alive(s, ED_GF, (ed_h)k);
        if (ed_g_faces(s, l.a, l.n, o) <= 0) {
            ed_free(was);
            ed_hv_free(&l);
            return 0;           /* not flat */
        }
        /* the new faces turn to agree with the rest */
        ed_sd_check(s, &r2);
        for (k = 0; k < r2.n; k++) {
            if (r2.is[k].kind != ED_SI_REVERSED)
                continue;
            fresh = 0;
            for (j = 0; j < r2.is[k].n; j++) {
                h = r2.hs.a[r2.is[k].first + j];
                fresh |= (int)h >= nf || !was[h];
            }
            for (j = 0; fresh && j < r2.is[k].n; j++)
                ed_g_flip(s, r2.hs.a[r2.is[k].first + j]);
        }
        ed_sd_free(&r2);
        ed_free(was);
        break;
    case ED_SI_REVERSED:
        for (k = 0; k < l.n; k++)
            flip_paint(s, l.a[k]);
        break;
    default:
        ed_hv_free(&l);
        return 0;
    }
    ed_hv_free(&l);
    ed_hv_free(&es);
    return ok ? 1 : -1;
}

int ed_md_fix(ed_model *m, int set, int i)
{
    /* faces turned over first: an inner wall's going then leaves faces
       in one plane that face one way, and they join */
    static const int pass[4][3] = {
        { ED_SI_REVERSED, ED_SI_REVERSED, ED_SI_REVERSED },
        { ED_SI_INNER, ED_SI_FLAP, ED_SI_STRAY },
        { ED_SI_HOLE, ED_SI_HOLE, ED_SI_HOLE },
        { ED_SI_REVERSED, ED_SI_REVERSED, ED_SI_REVERSED }
    };
    ed_sreport r;
    ed_gopt o;
    ed_eset *s;
    int done = 0, p, j, k, rc = 0, tw;

    if (set < 0 || set >= m->nsets)
        return 0;
    s = m->sets[set];
    memset(&o, 0, sizeof o);
    ed_md_begin(m, "Fix Solid");
    tw = ed_g_twisted(s);
    ed_sd_check(s, &r);
    if (i >= 0) {
        if (i < r.n)
            rc = fix_issue(s, &r, i, &o);
        done = rc > 0;
    } else {
        /* each pass looks again: a filled hole joins a shell */
        for (p = 0; p < 4 && rc >= 0; p++) {
            for (j = r.n - 1; j >= 0 && rc >= 0; j--) {
                k = r.is[j].kind;
                if (k == pass[p][0] || k == pass[p][1] || k == pass[p][2]) {
                    rc = fix_issue(s, &r, j, &o);
                    done += rc > 0;
                }
            }
            ed_sd_free(&r);
            ed_sd_check(s, &r);
        }
    }
    ed_sd_free(&r);
    if (rc >= 0 && done > 0 && ed_g_twisted(s) > tw) {
        ed_g_why = "a face would turn inside out";
        rc = -1;
    }
    if (rc < 0 || done == 0) {
        if (rc < 0)
            ed_strlcpy(m->err, ed_g_why, sizeof m->err);
        ed_md_abort(m);
        return 0;
    }
    ed_md_sel_prune(m);
    return ed_md_commit(m) ? done : 0;
}

/* face f turned over, its paint staying on the side it was on (as
   the eye sees it): front and back materials trade places */
static void flip_paint(ed_eset *s, ed_h f)
{
    ed_u32 fm = ED_GFP(s, f)->mat;

    ed_g_flip(s, f);
    ED_GFP(s, f)->mat = ED_FM_MAKE(ED_FM_BACK(fm), ED_FM_FRONT(fm));
}

int ed_md_reverse_sel(ed_model *m)
{
    ed_hvec l, x;
    int i;

    ed_md_sel_prune(m);
    memset(&l, 0, sizeof l);
    memset(&x, 0, sizeof x);
    sel_list(m, ED_SK_FACE, &l);
    sel_list(m, ED_SK_SECT, &x);
    if (l.n + x.n == 0) {
        ed_hv_free(&l);
        ed_hv_free(&x);
        return ED_G_OK;
    }
    ed_md_begin(m, l.n ? "Reverse Faces" : "Reverse Section");
    for (i = 0; i < l.n; i++)
        flip_paint(m->as, l.a[i]);
    for (i = 0; i < x.n; i++)
        ed_g_setsect(m->as, x.a[i], ED_GSP(m->as, x.a[i])->p,
                     ed_v3_scale(ED_GSP(m->as, x.a[i])->n, -1.0));
    ed_hv_free(&l);
    ed_hv_free(&x);
    return ed_md_commit(m) ? ED_G_OK : ED_G_FAIL;
}

/* ---- 3D Text ---------------------------------------------------------- */

int ed_md_text3d(ed_model *t, const char *text, double size, double depth)
{
    ed_m4 I;
    int k, rc;

    ed_md_new(t);
    k = ed_md_newset(t);
    rc = ed_g_text3d(t->sets[k], text, size, depth);
    if (rc != ED_G_OK) {
        ed_md_new(t);
        return rc;
    }
    ed_m4_ident(&I);
    ed_g_mkinst(&t->s, (ed_u32)k, &I);
    return ED_G_OK;
}

/* ---- section planes -------------------------------------------------- */

/* no section plane of the model is active but keep (0: none) */
static void one_active(ed_model *m, ed_h keep)
{
    int i;

    for (i = 1; i < ED_GN(&m->s, ED_GS); i++)
        if (ed_g_alive(&m->s, ED_GS, (ed_h)i) && (ed_h)i != keep)
            ed_g_sectfl(&m->s, (ed_h)i, 0, ED_S_ACTIVE);
}

ed_h ed_md_sect_make(ed_model *m, ed_v3 p, ed_v3 n)
{
    ed_h x;

    if (!(ed_v3_len(n) > 0.0))
        return 0;
    one_active(m, 0);
    x = ed_g_mksect(&m->s, p, n, ED_S_ACTIVE);
    return x;
}

int ed_md_section(ed_model *m, ed_v3 p, ed_v3 n)
{
    if (!(ed_v3_len(n) > 0.0))
        return ED_G_SHORT;
    ed_md_begin(m, "Section Plane");
    ed_md_sect_make(m, p, n);
    return ed_md_commit(m) ? ED_G_OK : ED_G_FAIL;
}

int ed_md_sect_active(ed_model *m, ed_h x, int on)
{
    if (!ed_g_alive(&m->s, ED_GS, x))
        return ED_G_FAIL;
    if (((ED_GSP(&m->s, x)->fl & ED_S_ACTIVE) != 0) == (on != 0))
        return ED_G_OK;
    ed_md_begin(m, "Active Cut");
    if (on)
        one_active(m, x);
    ed_g_sectfl(&m->s, x, on ? ED_S_ACTIVE : 0, on ? 0 : ED_S_ACTIVE);
    return ed_md_commit(m) ? ED_G_OK : ED_G_FAIL;
}

int ed_md_sect_plane(const ed_model *m, ed_plane *pl)
{
    const ed_gsect *x;
    int i;

    if (m->s.p[ED_GS].live <= 0)
        return 0;
    for (i = 1; i < ED_GN(&m->s, ED_GS); i++) {
        x = ED_GSP(&m->s, i);
        if ((x->fl & (ED_ALIVE | ED_S_ACTIVE)) !=
            (ED_ALIVE | ED_S_ACTIVE))
            continue;
        *pl = ed_plane_make(x->p, x->n);
        return 1;
    }
    return 0;
}

int ed_md_guide(ed_model *m, ed_v3 p, ed_v3 d, int point)
{
    if (!point && ed_v3_len(d) <= 0.0)
        return ED_G_SHORT;
    ed_md_begin(m, point ? "Guide Point" : "Guide");
    ed_g_mkguide(m->as, p, d, point ? ED_D_POINT : 0);
    return ed_md_commit(m) ? ED_G_OK : ED_G_FAIL;
}

int ed_md_dimension(ed_model *m, ed_v3 a, ed_h va, ed_v3 b, ed_h vb,
                    ed_v3 off)
{
    ed_h v[2];
    ed_v3 p[2];

    v[0] = va;
    v[1] = vb;
    p[0] = a;
    p[1] = b;
    if ((va != 0 && !ed_g_alive(m->as, ED_GV, va)) ||
        (vb != 0 && !ed_g_alive(m->as, ED_GV, vb)))
        return ED_G_FAIL;
    if (va != 0)
        p[0] = ed_g_pos(m->as, va);
    if (vb != 0)
        p[1] = ed_g_pos(m->as, vb);
    if ((va != 0 && va == vb) || ed_v3_dist(p[0], p[1]) < m->as->tol)
        return ED_G_SHORT;
    ed_md_begin(m, "Dimension");
    ed_g_mkdim(m->as, v, p, off);
    return ed_md_commit(m) ? ED_G_OK : ED_G_FAIL;
}

int ed_md_dim_radial(ed_model *m, ed_h cu, ed_v3 dir, int dia)
{
    const ed_gcurve *u;

    if (!ed_g_alive(m->as, ED_GU, cu))
        return ED_G_FAIL;
    u = ED_GUP(m->as, cu);
    dir = ed_v3_sub(dir, ed_v3_scale(u->n, ed_v3_dot(dir, u->n)));
    if (ed_v3_len(dir) < m->as->tol)
        return ED_G_SHORT;
    ed_md_begin(m, "Dimension");
    ed_g_mkdimr(m->as, cu, dir, dia);
    return ed_md_commit(m) ? ED_G_OK : ED_G_FAIL;
}

int ed_md_del_guides(ed_model *m)
{
    int i;

    if (m->as->p[ED_GG].live == 0)
        return ED_G_OK;
    ed_md_begin(m, "Delete Guides");
    for (i = 1; i < ED_GN(m->as, ED_GG); i++)
        if (ed_g_alive(m->as, ED_GG, (ed_h)i))
            ed_g_kguide(m->as, (ed_h)i);
    ed_md_sel_prune(m);
    return ed_md_commit(m) ? ED_G_OK : ED_G_FAIL;
}

int ed_md_eflags(ed_model *m, const char *name, const ed_h *edges, int n,
                 ed_u32 set, ed_u32 clr)
{
    int i;

    ed_md_begin(m, name);
    for (i = 0; i < n; i++)
        if (ed_g_alive(m->as, ED_GE, edges[i]))
            ed_g_eflags(m->as, edges[i], set, clr);
    return ed_md_commit(m) ? ED_G_OK : ED_G_FAIL;
}

/* ---- groups ----------------------------------------------------------- */

/* the selection -> one new instance of a new set: a group, or with
   name a component */
static int make_group(ed_model *m, const char *op, const char *name)
{
    ed_eset *s = m->as;
    ed_hvec e, f, in;
    ed_h inst, l, c0, c, v[2], none = 0;
    ed_m4 I;
    int k, i, j;

    ed_md_sel_prune(m);
    memset(&e, 0, sizeof e);
    memset(&f, 0, sizeof f);
    memset(&in, 0, sizeof in);
    sel_list(m, ED_SK_EDGE, &e);
    sel_list(m, ED_SK_FACE, &f);
    sel_list(m, ED_SK_INST, &in);
    if (e.n + f.n + in.n == 0)
        return ED_G_SHORT;
    ed_md_begin(m, op);
    k = ed_md_newset(m);
    s = m->as;                          /* the sets array may have moved */
    if (name != NULL)
        ed_g_setdef(m->sets[k], name, ED_DEF_COMP);
    ed_m4_ident(&I);
    ed_g_clone(m->sets[k], s, e.n ? e.a : &none, e.n, f.a, f.n, in.a, in.n,
               &I);
    /* the originals go; edges still bounding a face outside stay */
    for (i = 0; i < f.n; i++)
        for (l = ED_GFP(s, f.a[i])->l; l != 0; l = ED_GLP(s, l)->n) {
            c0 = c = ED_GLP(s, l)->c;
            do {
                if (!ed_hv_has(&e, ED_GCP(s, c)->e))
                    ed_hv_push(&e, ED_GCP(s, c)->e);
                c = ED_GCP(s, c)->n;
            } while (c != c0);
        }
    ed_g_kfaces(s, f.a, f.n);
    for (i = 0; i < in.n; i++)
        ed_g_kinst(s, in.a[i]);
    for (i = 0; i < e.n; i++) {
        if (!ed_g_alive(s, ED_GE, e.a[i]) || ED_GEP(s, e.a[i])->c != 0)
            continue;
        v[0] = ED_GEP(s, e.a[i])->v[0];
        v[1] = ED_GEP(s, e.a[i])->v[1];
        ed_g_kedge(s, e.a[i]);
        for (j = 0; j < 2; j++)
            if (ED_GVP(s, v[j])->e == 0)
                ed_g_kvert(s, v[j]);
    }
    inst = ed_g_mkinst(s, (ed_u32)k, &I);
    ed_hv_free(&e);
    ed_hv_free(&f);
    ed_hv_free(&in);
    ed_md_sel_clear(m);
    if (!ed_md_commit(m))
        return ED_G_FAIL;
    ed_md_sel_set(m, ED_SK_INST, inst, ED_SEL_SET);
    return ED_G_OK;
}

int ed_md_group(ed_model *m)
{
    return make_group(m, "Make Group", NULL);
}

/* ---- components ------------------------------------------------------ */

int ed_md_is_comp(const ed_model *m, int k)
{
    const ed_gdef *d;

    if (k <= 0 || k >= m->nsets)
        return 0;
    d = ed_g_def(m->sets[k]);
    return d != NULL && (d->fl & ED_DEF_COMP) != 0;
}

const char *ed_md_def_name(const ed_model *m, int k)
{
    const ed_gdef *d;

    if (k < 0 || k >= m->nsets)
        return "";
    d = ed_g_def(k == 0 ? &m->s : m->sets[k]);
    return d != NULL ? d->name : "";
}

/* the sets the model uses, from the root down: used[k] */
static char *used_sets(const ed_model *m)
{
    char *u = (char *)ed_calloc((size_t)m->nsets + 1, 1);
    int *todo = (int *)ed_malloc(((size_t)m->nsets + 1) * sizeof(int));
    int n = 0, k, i, d;
    const ed_eset *s;

    u[0] = 1;
    todo[n++] = 0;
    while (n > 0) {
        k = todo[--n];
        s = k == 0 ? &m->s : m->sets[k];
        for (i = 1; i < ED_GN(s, ED_GI); i++)
            if (ed_g_alive(s, ED_GI, (ed_h)i) &&
                (d = (int)ED_GIP(s, i)->def) > 0 && d < m->nsets && !u[d]) {
                u[d] = 1;
                todo[n++] = d;
            }
    }
    ed_free(todo);
    return u;
}

int ed_md_uses(const ed_model *m, int k)
{
    char *u = used_sets(m);
    const ed_eset *s;
    int j, i, n = 0;

    for (j = 0; j < m->nsets; j++) {
        if (!u[j])
            continue;
        s = j == 0 ? &m->s : m->sets[j];
        for (i = 1; i < ED_GN(s, ED_GI); i++)
            if (ed_g_alive(s, ED_GI, (ed_h)i) &&
                (int)ED_GIP(s, i)->def == k)
                n++;
    }
    ed_free(u);
    return n;
}

/* a component name no used set has: base#1, base#2 ... */
static void free_name(const ed_model *m, const char *base, char *out,
                      size_t n)
{
    char *u = used_sets(m), b[ED_DEF_NAME];
    size_t l;
    int k, j, taken;

    ed_strlcpy(b, base, sizeof b);
    l = strlen(b);
    /* "Chair#2": the base is "Chair" */
    while (l > 0 && b[l - 1] >= '0' && b[l - 1] <= '9')
        l--;
    if (l > 0 && l < strlen(b) && b[l - 1] == '#')
        b[l - 1] = '\0';
    if (strlen(b) > ED_DEF_NAME - 12)
        b[ED_DEF_NAME - 12] = '\0';
    for (k = 1;; k++) {
        ed_snprintf(out, n, "%s#%d", b, k);
        for (taken = 0, j = 1; !taken && j < m->nsets; j++)
            taken = u[j] && ed_md_is_comp(m, j) &&
                    strcmp(ed_md_def_name(m, j), out) == 0;
        if (!taken)
            break;
    }
    ed_free(u);
}

int ed_md_component(ed_model *m, const char *name)
{
    char nm[ED_DEF_NAME];

    if (name == NULL || name[0] == '\0')
        free_name(m, "Component", nm, sizeof nm);
    else
        ed_strlcpy(nm, name, sizeof nm);
    return make_group(m, "Make Component", nm);
}

/* a copy of set k as a new set: the groups inside get copies of their
   own, the components inside stay shared */
static ed_u32 dup_set(ed_model *m, ed_u32 k, int depth)
{
    ed_eset *d;
    ed_m4 I;
    ed_u32 def;
    int n, i;

    n = ed_md_newset(m);
    d = m->sets[n];
    ed_m4_ident(&I);
    ed_g_clone(d, m->sets[k], NULL, 0, NULL, 0, NULL, 0, &I);
    for (i = 1; i < ED_GN(d, ED_GI); i++)
        if (ed_g_alive(d, ED_GI, (ed_h)i)) {
            def = ED_GIP(d, i)->def;
            if (def > 0 && (int)def < m->nsets &&
                !ed_md_is_comp(m, (int)def) && depth < ED_MD_DEPTH)
                ED_GIP(d, i)->def = dup_set(m, def, depth + 1);
        }
    return (ed_u32)n;
}

int ed_md_unique(ed_model *m)
{
    ed_eset *s;
    ed_hvec in;
    ed_u32 *from, *to;
    char nm[ED_DEF_NAME];
    int i, j, nf = 0, any = 0;
    ed_u32 def;

    ed_md_sel_prune(m);
    memset(&in, 0, sizeof in);
    sel_list(m, ED_SK_INST, &in);
    from = (ed_u32 *)ed_malloc(((size_t)in.n + 1) * sizeof(ed_u32));
    to = (ed_u32 *)ed_malloc(((size_t)in.n + 1) * sizeof(ed_u32));
    ed_md_begin(m, "Make Unique");
    for (i = 0; i < in.n; i++) {
        s = m->as;
        def = ED_GIP(s, in.a[i])->def;
        if (!ed_md_is_comp(m, (int)def))
            continue;
        for (j = 0; j < nf && from[j] != def; j++)
            ;
        if (j == nf) {
            from[nf] = def;
            to[nf] = dup_set(m, def, 0);
            free_name(m, ed_md_def_name(m, (int)def), nm, sizeof nm);
            ed_g_setdef(m->sets[to[nf]], nm, ED_DEF_COMP);
            nf++;
        }
        s = m->as;
        ed_g_touch(s, ED_GI, in.a[i]);
        ED_GIP(s, in.a[i])->def = to[j];
        any = 1;
    }
    ed_free(from);
    ed_free(to);
    ed_hv_free(&in);
    if (!any) {
        ed_md_abort(m);
        return ED_G_SHORT;
    }
    return ed_md_commit(m) ? ED_G_OK : ED_G_FAIL;
}

/* a name: one line, no control characters, no spaces at the ends */
static void clean_name(const char *name, char *nm, size_t sz)
{
    int i;

    while (*name == ' ' || *name == '\t')
        name++;
    ed_strlcpy(nm, name, sz);
    for (i = 0; nm[i] != '\0'; i++)
        if ((unsigned char)nm[i] < ' ')
            nm[i] = ' ';
    while (i > 0 && nm[i - 1] == ' ')
        nm[--i] = '\0';
}

int ed_md_rename(ed_model *m, int k, const char *name)
{
    char nm[ED_DEF_NAME];

    if (k <= 0 || k >= m->nsets || ed_g_def(m->sets[k]) == NULL)
        return ED_G_SHORT;
    clean_name(name, nm, sizeof nm);
    if (nm[0] == '\0' || strcmp(nm, ed_md_def_name(m, k)) == 0)
        return ED_G_SHORT;
    ed_md_begin(m, "Rename");
    ed_g_setdef(m->sets[k], nm, ed_g_def(m->sets[k])->fl);
    return ed_md_commit(m) ? ED_G_OK : ED_G_FAIL;
}

/* ---- import ---------------------------------------------------------- */

/* the cosine of the angle between the faces at edge e, if it joins
   two faces; else -2 */
static double edge_cos(ed_eset *s, ed_h e)
{
    ed_h c1 = ED_GEP(s, e)->c, c2;

    if (c1 == 0 || (c2 = ED_GCP(s, c1)->rn) == c1 ||
        ED_GCP(s, c2)->rn != c1)
        return -2.0;
    return ed_v3_dot(ED_GFP(s, ED_GLP(s, ED_GCP(s, c1)->l)->f)->pl.n,
                     ED_GFP(s, ED_GLP(s, ED_GCP(s, c2)->l)->f)->pl.n);
}

/* edge e joins two faces of one plane that look the same way */
static int flat_edge(ed_eset *s, ed_h e)
{
    ed_h c1 = ED_GEP(s, e)->c, c2, f1, f2;
    ed_v3 p;

    if (c1 == 0 || (c2 = ED_GCP(s, c1)->rn) == c1 ||
        ED_GCP(s, c2)->rn != c1)
        return 0;
    f1 = ED_GLP(s, ED_GCP(s, c1)->l)->f;
    f2 = ED_GLP(s, ED_GCP(s, c2)->l)->f;
    if (f1 == f2 || ed_v3_dot(ED_GFP(s, f1)->pl.n, ED_GFP(s, f2)->pl.n) <
        1.0 - 1e-9)
        return 0;
    p = ED_GVP(s, ED_GEP(s, e)->v[0])->p;
    return fabs(ed_plane_dist(&ED_GFP(s, f2)->pl, p)) < s->tol &&
           fabs(ed_plane_dist(&ED_GFP(s, f1)->pl, p)) < s->tol;
}

int ed_md_import_tris(ed_model *m, const double *tri, long nt, int merge,
                      int mesh, int *nfaces)
{
    ed_eset *s;
    ed_hvec flat;
    ed_v3 q[3];
    ed_h h;
    long i;
    int k, j, nf = 0;

    *nfaces = 0;
    if (nt <= 0)
        return ED_G_SHORT;
    ed_md_begin(m, "Import");
    k = ed_md_newset(m);
    s = m->sets[k];
    s->mesh = mesh != 0;
    if (mesh)
        merge = 0;
    for (i = 0; i < nt; i++) {
        for (j = 0; j < 3; j++)
            q[j] = ed_v3_make(tri[i * 9 + j * 3], tri[i * 9 + j * 3 + 1],
                              tri[i * 9 + j * 3 + 2]);
        if (ed_g_addface(s, q, 3, ed_v3_cross(ed_v3_sub(q[1], q[0]),
                                              ed_v3_sub(q[2], q[0]))) != 0)
            nf++;
    }
    if (nf == 0) {
        ed_md_abort(m);
        return ED_G_SHORT;
    }
    if (merge) {
        memset(&flat, 0, sizeof flat);
        for (i = 1; i < ED_GN(s, ED_GE); i++)
            if (ed_g_alive(s, ED_GE, (ed_h)i) && flat_edge(s, (ed_h)i))
                ed_hv_push(&flat, (ed_h)i);
        if (flat.n > 0 && ed_g_erase(s, flat.a, flat.n, NULL) == ED_G_FAIL) {
            ed_hv_free(&flat);
            return finish(m, ED_G_FAIL);
        }
        ed_hv_free(&flat);
    }
    /* soft and smooth where the faces bend less than 20 degrees, as
       Soften Edges would: a curved mesh looks round */
    for (i = 1; i < ED_GN(s, ED_GE); i++)
        if (ed_g_alive(s, ED_GE, (ed_h)i) &&
            edge_cos(s, (ed_h)i) > 0.9396926)
            ed_g_eflags(s, (ed_h)i, ED_E_SOFT | ED_E_SMOOTH, 0);
    *nfaces = ed_g_count(s, ED_GF);
    h = ed_g_mkinst(m->as, (ed_u32)k, &m->iaxf);
    ed_md_sel_clear(m);
    ed_md_sel_set(m, ED_SK_INST, h, ED_SEL_SET);
    return finish(m, ED_G_OK);
}

/* ---- Follow Me ------------------------------------------------------- */

/* the edges as one chain of points from the end nearest face f (open)
   or from the point nearest it (closed); smooth[i]: the path is a curve
   there.  Returns the number of points, 0 if not one chain. */
static int chain(ed_eset *s, ed_h f, const ed_h *edges, int ne, ed_v3 *pts,
                 ed_u8 *smooth, int *closed)
{
    ed_h *used, v, best = 0, e, prev = 0;
    ed_gloops L;
    double bd = 1e300, dd;
    int i, j, k, deg, ends = 0, n = 0;

    for (i = 0; i < ne; i++)
        if (!ed_g_alive(s, ED_GE, edges[i]))
            return 0;
    /* degrees: 2 at most; ends: 0 or 2 */
    for (i = 0; i < ne; i++)
        for (k = 0; k < 2; k++) {
            v = ED_GEP(s, edges[i])->v[k];
            for (deg = 0, j = 0; j < ne; j++)
                deg += (ED_GEP(s, edges[j])->v[0] == v) +
                       (ED_GEP(s, edges[j])->v[1] == v);
            if (deg > 2)
                return 0;
            ends += deg == 1;
        }
    if (ends != 0 && ends != 2)
        return 0;
    *closed = ends == 0;
    /* where to start: nearest the face's outline */
    ed_g_floops(s, f, &L);
    for (i = 0; i < ne; i++)
        for (k = 0; k < 2; k++) {
            v = ED_GEP(s, edges[i])->v[k];
            for (deg = 0, j = 0; j < ne; j++)
                deg += (ED_GEP(s, edges[j])->v[0] == v) +
                       (ED_GEP(s, edges[j])->v[1] == v);
            if (!*closed && deg != 1)
                continue;
            for (j = 0; j < L.np; j++)
                if ((dd = ed_v3_dist(L.p[j], ED_GVP(s, v)->p)) < bd) {
                    bd = dd;
                    best = v;
                }
        }
    ed_g_lfree(&L);
    used = (ed_h *)ed_calloc((size_t)ne, sizeof(ed_h));
    for (v = best; n <= ne;) {
        pts[n] = ED_GVP(s, v)->p;
        smooth[n] = 0;
        for (e = 0, i = 0; i < ne; i++)
            if (!used[i] && (ED_GEP(s, edges[i])->v[0] == v ||
                             ED_GEP(s, edges[i])->v[1] == v)) {
                e = edges[i];
                used[i] = 1;
                break;
            }
        if (prev != 0 && e != 0 && ED_GEP(s, prev)->cu != 0 &&
            ED_GEP(s, prev)->cu == ED_GEP(s, e)->cu &&
            ED_GUP(s, ED_GEP(s, e)->cu)->kind != ED_CU_POLYGON)
            smooth[n] = 1;
        n++;
        if (e == 0)
            break;
        prev = e;
        v = ED_GEP(s, e)->v[0] == v ? ED_GEP(s, e)->v[1] :
            ED_GEP(s, e)->v[0];
        if (*closed && v == best) {
            e = edges[0];       /* the first point: smooth? */
            for (i = 0; i < ne; i++)
                if (ED_GEP(s, edges[i])->v[0] == v ||
                    ED_GEP(s, edges[i])->v[1] == v)
                    if (edges[i] != prev)
                        e = edges[i];
            smooth[0] = ED_GEP(s, prev)->cu != 0 &&
                        ED_GEP(s, prev)->cu == ED_GEP(s, e)->cu &&
                        ED_GUP(s, ED_GEP(s, e)->cu)->kind != ED_CU_POLYGON;
            break;
        }
    }
    for (i = 0; i < ne; i++)
        if (!used[i])
            n = 0;              /* not one piece */
    ed_free(used);
    return n;
}

int ed_md_follow(ed_model *m, ed_h f, const ed_h *edges, int ne)
{
    ed_eset *s = m->as;
    ed_v3 *pts;
    ed_u8 *sm;
    int n, closed, rc;

    if (!ed_g_alive(s, ED_GF, f) || ne < 1)
        return ED_G_SHORT;
    pts = (ed_v3 *)ed_malloc(((size_t)ne + 2) * sizeof(ed_v3));
    sm = (ed_u8 *)ed_malloc((size_t)ne + 2);
    n = chain(s, f, edges, ne, pts, sm, &closed);
    if (n < 2) {
        ed_strlcpy(m->err, "the path is not one line of edges",
                   sizeof m->err);
        ed_free(pts);
        ed_free(sm);
        return ED_G_FAIL;
    }
    ed_md_begin(m, "Follow Me");
    rc = ed_g_follow(s, f, pts, n, closed, sm);
    ed_free(pts);
    ed_free(sm);
    ed_md_sel_clear(m);
    return finish(m, rc);
}

/* ---- tags ------------------------------------------------------------ */

ed_h ed_md_tag_find(const ed_model *m, const char *name)
{
    const ed_eset *s = &m->s;
    int i;

    for (i = 1; i < ED_GN(s, ED_GT); i++)
        if (ed_g_alive(s, ED_GT, (ed_h)i) &&
            strcmp(ED_GTP(s, i)->name, name) == 0)
            return (ed_h)i;
    return 0;
}

const char *ed_md_tag_name(const ed_model *m, ed_u32 t)
{
    return ed_g_tagok(&m->s, t) ? ED_GTP(&m->s, t)->name : "";
}

int ed_md_tag_hidden(const ed_model *m, ed_u32 t)
{
    return ed_g_tagok(&m->s, t) && (ED_GTP(&m->s, t)->fl & ED_T_HIDDEN);
}

ed_h ed_md_tag_new(ed_model *m, const char *name)
{
    char nm[ED_DEF_NAME];
    ed_h h;
    int n = 1;

    if (name != NULL)
        clean_name(name, nm, sizeof nm);
    else
        nm[0] = '\0';
    while (nm[0] == '\0' || ed_md_tag_find(m, nm) != 0) {
        if (name != NULL && nm[0] != '\0') {
            ed_strlcpy(m->err, "a tag of that name is there",
                       sizeof m->err);
            return 0;
        }
        ed_snprintf(nm, sizeof nm, "Tag%d", n++);
        name = NULL;
    }
    ed_md_begin(m, "New Tag");
    h = ed_g_mktag(&m->s, nm, 0);
    return ed_md_commit(m) ? h : 0;
}

int ed_md_tag_rename(ed_model *m, ed_u32 t, const char *name)
{
    char nm[ED_DEF_NAME];
    ed_h o;

    if (!ed_g_tagok(&m->s, t))
        return ED_G_SHORT;
    clean_name(name, nm, sizeof nm);
    if (nm[0] == '\0' || strcmp(nm, ED_GTP(&m->s, t)->name) == 0)
        return ED_G_SHORT;
    if ((o = ed_md_tag_find(m, nm)) != 0 && o != t) {
        ed_strlcpy(m->err, "a tag of that name is there", sizeof m->err);
        return ED_G_FAIL;
    }
    ed_md_begin(m, "Rename Tag");
    ed_g_touch(&m->s, ED_GT, (ed_h)t);
    memset(ED_GTP(&m->s, t)->name, 0, ED_DEF_NAME);
    ed_strlcpy(ED_GTP(&m->s, t)->name, nm, ED_DEF_NAME);
    return ed_md_commit(m) ? ED_G_OK : ED_G_FAIL;
}

/* what can no longer be seen is no longer selected */
static void unsel_hidden(ed_model *m)
{
    int i;

    for (i = 1; i < ED_GN(m->as, ED_GI) && i < m->selcap[ED_SK_INST]; i++)
        if (ed_md_sel(m, ED_SK_INST, (ed_h)i) &&
            ed_g_ihidden(&m->s, ED_GIP(m->as, i)))
            ed_md_sel_set(m, ED_SK_INST, (ed_h)i, ED_SEL_DEL);
}

int ed_md_tag_show(ed_model *m, ed_u32 t, int on)
{
    ed_gdef *g;

    if (!ed_g_tagok(&m->s, t) || ed_md_tag_hidden(m, t) == !on)
        return ED_G_SHORT;
    ed_md_begin(m, on ? "Show Tag" : "Hide Tag");
    ed_g_touch(&m->s, ED_GT, (ed_h)t);
    g = ED_GTP(&m->s, t);
    g->fl = on ? g->fl & ~ED_T_HIDDEN : g->fl | ED_T_HIDDEN;
    unsel_hidden(m);
    return ed_md_commit(m) ? ED_G_OK : ED_G_FAIL;
}

int ed_md_tag_uses(const ed_model *m, ed_u32 t)
{
    const ed_eset *s;
    int k, i, n = 0;

    for (k = 0; k < m->nsets; k++) {
        s = m->sets[k];
        for (i = 1; i < ED_GN(s, ED_GI); i++)
            if (ed_g_alive(s, ED_GI, (ed_h)i) && ED_GIP(s, i)->tag == t)
                n++;
    }
    return n;
}

int ed_md_tag_delete(ed_model *m, ed_u32 t)
{
    ed_eset *s;
    int k, i;

    if (!ed_g_tagok(&m->s, t))
        return ED_G_SHORT;
    ed_md_begin(m, "Delete Tag");
    for (k = 0; k < m->nsets; k++) {
        s = m->sets[k];
        for (i = 1; i < ED_GN(s, ED_GI); i++)
            if (ed_g_alive(s, ED_GI, (ed_h)i) && ED_GIP(s, i)->tag == t) {
                ed_g_touch(s, ED_GI, (ed_h)i);
                ED_GIP(s, i)->tag = 0;
            }
    }
    ed_g_ktag(&m->s, (ed_h)t);
    return ed_md_commit(m) ? ED_G_OK : ED_G_FAIL;
}

int ed_md_tag_assign(ed_model *m, ed_u32 t)
{
    ed_hvec in;
    int i, any = 0;

    if (t != 0 && !ed_g_tagok(&m->s, t))
        return ED_G_SHORT;
    ed_md_sel_prune(m);
    memset(&in, 0, sizeof in);
    sel_list(m, ED_SK_INST, &in);
    ed_md_begin(m, "Tag");
    for (i = 0; i < in.n; i++)
        if (ED_GIP(m->as, in.a[i])->tag != t) {
            ed_g_touch(m->as, ED_GI, in.a[i]);
            ED_GIP(m->as, in.a[i])->tag = t;
            any = 1;
        }
    ed_hv_free(&in);
    if (!any) {
        ed_md_abort(m);
        return ED_G_SHORT;
    }
    unsel_hidden(m);
    return ed_md_commit(m) ? ED_G_OK : ED_G_FAIL;
}

int ed_md_hide(ed_model *m, int hide)
{
    ed_eset *s = m->as;
    ed_hvec in;
    int i, any = 0;

    memset(&in, 0, sizeof in);
    if (hide) {
        ed_md_sel_prune(m);
        sel_list(m, ED_SK_INST, &in);
    } else {
        for (i = 1; i < ED_GN(s, ED_GI); i++)
            if (ed_g_alive(s, ED_GI, (ed_h)i) &&
                (ED_GIP(s, i)->fl & ED_I_HIDDEN))
                ed_hv_push(&in, (ed_h)i);
    }
    ed_md_begin(m, hide ? "Hide" : "Unhide All");
    for (i = 0; i < in.n; i++)
        if (!(ED_GIP(s, in.a[i])->fl & ED_I_HIDDEN) == !!hide) {
            ed_g_touch(s, ED_GI, in.a[i]);
            ED_GIP(s, in.a[i])->fl ^= ED_I_HIDDEN;
            any = 1;
        }
    ed_hv_free(&in);
    if (!any) {
        ed_md_abort(m);
        return ED_G_SHORT;
    }
    unsel_hidden(m);
    return ed_md_commit(m) ? ED_G_OK : ED_G_FAIL;
}

int ed_md_explode(ed_model *m, ed_h inst, const ed_gopt *o)
{
    ed_eset *s = m->as, *src;
    ed_hvec e, f;
    ed_m4 M, A, B;
    ed_u32 def, imat, *keep;
    ed_h h;
    int i, rc, comp;

    if (!ed_g_alive(s, ED_GI, inst))
        return ED_G_SHORT;
    src = m->sets[ED_GIP(s, inst)->def];
    ed_g_instm(s, inst, &M);
    memset(&e, 0, sizeof e);
    memset(&f, 0, sizeof f);
    for (i = 1; i < ED_GN(src, ED_GE); i++)
        if (ed_g_alive(src, ED_GE, (ed_h)i))
            ed_hv_push(&e, (ed_h)i);
    for (i = 1; i < ED_GN(src, ED_GF); i++)
        if (ed_g_alive(src, ED_GF, (ed_h)i))
            ed_hv_push(&f, (ed_h)i);
    comp = ed_md_is_comp(m, (int)ED_GIP(s, inst)->def);
    imat = ED_GIP(s, inst)->mat;
    ed_md_begin(m, "Explode");
    /* the group's paint goes on the faces that had none */
    keep = paint_for(m, m, src, imat);
    rc = ed_g_paste(s, src, e.a, e.n, f.a, f.n, &M, o);
    put_back(src, keep);
    for (i = 1; rc == ED_G_OK && i < ED_GN(src, ED_GI); i++)
        if (ed_g_alive(src, ED_GI, (ed_h)i)) {
            ed_g_instm(src, (ed_h)i, &A);
            ed_m4_mul(&B, &M, &A);
            def = ED_GIP(src, i)->def;
            /* a component's groups stay its own: these are copies */
            if (comp && (int)def < m->nsets && !ed_md_is_comp(m, (int)def))
                def = dup_set(m, def, 0);
            h = ed_g_mkinst(m->as, def, &B);
            ED_GIP(m->as, h)->tag = ED_GIP(src, i)->tag;
            ED_GIP(m->as, h)->mat = ED_GIP(src, i)->mat ?
                                    ED_GIP(src, i)->mat : imat;
        }
    if (rc == ED_G_OK)
        ed_g_kinst(m->as, inst);
    ed_hv_free(&e);
    ed_hv_free(&f);
    ed_md_sel_clear(m);
    return finish(m, rc);
}

int ed_md_inst_xform(ed_model *m, ed_h i, const ed_m4 *M)
{
    ed_m4 A, B;

    if (!ed_g_alive(m->as, ED_GI, i))
        return ED_G_FAIL;
    ed_g_instm(m->as, i, &A);
    ed_m4_mul(&B, M, &A);
    if (!ed_m4_inv_affine(&A, &B)) {
        ed_g_why = "it would be flat";
        return ED_G_FAIL;
    }
    ed_g_setinst(m->as, i, &B);
    return ED_G_OK;
}

int ed_md_inst_copy(ed_model *m, ed_h i, const ed_m4 *M)
{
    ed_m4 A, B;
    ed_u32 def;
    ed_h h;

    if (!ed_g_alive(m->as, ED_GI, i))
        return ED_G_FAIL;
    def = ED_GIP(m->as, i)->def;
    ed_g_instm(m->as, i, &A);
    ed_m4_mul(&B, M, &A);
    if (!ed_md_is_comp(m, (int)def))
        def = dup_set(m, def, 0);       /* a component: shared */
    h = ed_g_mkinst(m->as, def, &B);
    ED_GIP(m->as, h)->tag = ED_GIP(m->as, i)->tag;
    ED_GIP(m->as, h)->mat = ED_GIP(m->as, i)->mat;
    return ED_G_OK;
}

/* ---- the clipboard -------------------------------------------------- */

/* tag t of src as a tag of dst: the one of that name, or a new one */
static ed_u32 tag_in(ed_model *dst, ed_model *src, ed_u32 t)
{
    ed_h h;

    if (!ed_g_tagok(&src->s, t))
        return 0;
    if (dst == src)
        return t;
    if ((h = ed_md_tag_find(dst, ED_GTP(&src->s, t)->name)) != 0)
        return h;
    return ed_g_mktag(&dst->s, ED_GTP(&src->s, t)->name,
                      ED_GTP(&src->s, t)->fl);
}

/* set d (in dst) copied from src: its tags and materials as dst's */
static void tags_in(ed_model *dst, ed_model *src, ed_eset *d)
{
    int i;

    for (i = 1; i < ED_GN(d, ED_GI); i++)
        if (ed_g_alive(d, ED_GI, (ed_h)i))
            ED_GIP(d, i)->tag = tag_in(dst, src, ED_GIP(d, i)->tag);
    ed_md_mats_in(dst, src, d);
}

/* Before ed_g_paste from set s of model src into dst: each face's
   materials as dst's (map != NULL), or its side's 0 as inherit (an
   exploded group's material); the words before go into *keep, for
   put_back.  Not journaled: put back before the step ends. */
static ed_u32 *paint_for(ed_model *dst, ed_model *src, ed_eset *s,
                         ed_u32 inherit)
{
    ed_u32 *keep = (ed_u32 *)ed_malloc(((size_t)ED_GN(s, ED_GF) + 1) *
                                       sizeof(ed_u32));
    ed_u32 fm;
    int i;

    for (i = 1; i < ED_GN(s, ED_GF); i++) {
        if (!ed_g_alive(s, ED_GF, (ed_h)i))
            continue;
        fm = keep[i] = ED_GFP(s, i)->mat;
        if (dst != src)
            fm = ed_md_fmat_in(dst, src, fm);
        if (inherit != 0)
            fm = ED_FM_MAKE(ED_FM_FRONT(fm) ? ED_FM_FRONT(fm) : inherit,
                            ED_FM_BACK(fm) ? ED_FM_BACK(fm) : inherit);
        ED_GFP(s, i)->mat = fm;
    }
    return keep;
}

static void put_back(ed_eset *s, ed_u32 *keep)
{
    int i;

    for (i = 1; i < ED_GN(s, ED_GF); i++)
        if (ed_g_alive(s, ED_GF, (ed_h)i))
            ED_GFP(s, i)->mat = keep[i];
    ed_free(keep);
}

/* Set k of src, and the sets its groups use, as new sets of dst (in
   dst's open operation, if one is open); map[k]: the copy, 0 not yet.
   A component copied from dst itself (src is dst's clipboard) is dst's
   own definition again, if it is still there under its name. */
static ed_u32 import_set(ed_model *dst, ed_model *src, ed_u32 k, int *map,
                         int depth)
{
    ed_eset *d;
    ed_m4 I;
    int n, i, o;

    if (map[k] != 0)
        return (ed_u32)map[k];
    if (src->orig != NULL && src->srcgen == dst->gen &&
        (o = src->orig[k]) > 0 && o < dst->nsets &&
        ed_md_is_comp(src, (int)k) && ed_md_is_comp(dst, o) &&
        strcmp(ed_md_def_name(src, (int)k), ed_md_def_name(dst, o)) == 0) {
        map[k] = o;
        return (ed_u32)o;
    }
    n = ed_md_newset(dst);
    map[k] = n;
    d = dst->sets[n];
    ed_m4_ident(&I);
    ed_g_clone(d, src->sets[k], NULL, 0, NULL, 0, NULL, 0, &I);
    tags_in(dst, src, d);
    for (i = 1; i < ED_GN(d, ED_GI); i++)
        if (ed_g_alive(d, ED_GI, (ed_h)i)) {
            if (depth < ED_MD_DEPTH * 16 &&
                (int)ED_GIP(d, i)->def < src->nsets)
                ED_GIP(d, i)->def = import_set(dst, src, ED_GIP(d, i)->def,
                                               map, depth + 1);
            else
                ed_g_kinst(d, (ed_h)i);
        }
    return (ed_u32)n;
}

int ed_md_clip(ed_model *m, ed_model *t)
{
    ed_eset *s = m->as, *d = &t->s;
    ed_hvec e, f, in, g;
    const ed_gguide *gd;
    ed_h none = 0;
    ed_v3 v;
    int i, n, *map;

    ed_md_sel_prune(m);
    memset(&e, 0, sizeof e);
    memset(&f, 0, sizeof f);
    memset(&in, 0, sizeof in);
    memset(&g, 0, sizeof g);
    sel_list(m, ED_SK_EDGE, &e);
    sel_list(m, ED_SK_FACE, &f);
    sel_list(m, ED_SK_INST, &in);
    sel_list(m, ED_SK_GUIDE, &g);
    n = e.n + f.n + in.n + g.n;
    t->units = m->units;
    t->prec = m->prec;
    d->tol = m->s.tol;
    if (n > 0)
        ed_g_clone(d, s, e.n ? e.a : &none, e.n, f.a, f.n, in.a, in.n,
                   &m->axf);
    tags_in(t, m, d);
    for (i = 0; i < g.n; i++) {
        gd = ED_GGP(s, g.a[i]);
        v = ed_m4_dir(&m->axf, gd->d);
        if ((gd->fl & ED_D_POINT) || ed_v3_len(v) > 0.0)
            ed_g_mkguide(d, ed_m4_point(&m->axf, gd->p), v, gd->fl);
    }
    /* the groups' sets: copies of their own; where each came from */
    map = (int *)ed_calloc((size_t)m->nsets, sizeof(int));
    for (i = 1; i < ED_GN(d, ED_GI); i++)
        if (ed_g_alive(d, ED_GI, (ed_h)i))
            ED_GIP(d, i)->def = import_set(t, m, ED_GIP(d, i)->def, map, 0);
    ed_free(t->orig);
    t->orig = (int *)ed_calloc((size_t)t->nsets + 1, sizeof(int));
    for (i = 1; i < m->nsets; i++)
        if (map[i] > 0 && map[i] < t->nsets)
            t->orig[map[i]] = i;
    t->srcgen = m->gen;
    ed_free(map);
    ed_hv_free(&e);
    ed_hv_free(&f);
    ed_hv_free(&in);
    ed_hv_free(&g);
    return n;
}

void ed_md_clip_def(ed_model *m, int k, ed_model *t)
{
    int *map, i;
    ed_m4 I;

    if (k <= 0 || k >= m->nsets)
        return;
    t->units = m->units;
    t->prec = m->prec;
    t->s.tol = m->s.tol;
    map = (int *)ed_calloc((size_t)m->nsets, sizeof(int));
    ed_m4_ident(&I);
    ed_g_mkinst(&t->s, import_set(t, m, (ed_u32)k, map, 0), &I);
    ed_free(t->orig);
    t->orig = (int *)ed_calloc((size_t)t->nsets + 1, sizeof(int));
    for (i = 1; i < m->nsets; i++)
        if (map[i] > 0 && map[i] < t->nsets)
            t->orig[map[i]] = i;
    t->srcgen = m->gen;
    ed_free(map);
}

int ed_md_paste(ed_model *m, ed_model *src, const ed_m4 *M,
                const ed_gopt *o)
{
    ed_eset *s = &src->s;
    const ed_gguide *gd;
    ed_hvec e, f;
    ed_m4 A, B;
    ed_v3 v;
    ed_h h;
    ed_u32 *keep;
    int i, rc = ED_G_OK, *map;

    memset(&e, 0, sizeof e);
    memset(&f, 0, sizeof f);
    for (i = 1; i < ED_GN(s, ED_GE); i++)
        if (ed_g_alive(s, ED_GE, (ed_h)i))
            ed_hv_push(&e, (ed_h)i);
    for (i = 1; i < ED_GN(s, ED_GF); i++)
        if (ed_g_alive(s, ED_GF, (ed_h)i))
            ed_hv_push(&f, (ed_h)i);
    if (e.n > 0) {
        keep = paint_for(m, src, s, 0);
        rc = ed_g_paste(m->as, s, e.a, e.n, f.a, f.n, M, o);
        put_back(s, keep);
    }
    map = (int *)ed_calloc((size_t)src->nsets, sizeof(int));
    for (i = 1; rc == ED_G_OK && i < ED_GN(s, ED_GI); i++)
        if (ed_g_alive(s, ED_GI, (ed_h)i) &&
            (int)ED_GIP(s, i)->def < src->nsets) {
            ed_g_instm(s, (ed_h)i, &A);
            ed_m4_mul(&B, M, &A);
            h = ed_g_mkinst(m->as, import_set(m, src, ED_GIP(s, i)->def,
                                              map, 0), &B);
            ED_GIP(m->as, h)->tag = tag_in(m, src, ED_GIP(s, i)->tag);
            ED_GIP(m->as, h)->mat = ed_md_mat_in(m, src,
                                                 ED_GIP(s, i)->mat);
        }
    for (i = 1; rc == ED_G_OK && i < ED_GN(s, ED_GG); i++)
        if (ed_g_alive(s, ED_GG, (ed_h)i)) {
            gd = ED_GGP(s, i);
            v = ed_m4_dir(M, gd->d);
            if ((gd->fl & ED_D_POINT) || ed_v3_len(v) > 0.0)
                ed_g_mkguide(m->as, ed_m4_point(M, gd->p), v, gd->fl);
        }
    ed_free(map);
    ed_hv_free(&e);
    ed_hv_free(&f);
    return rc;
}

void ed_md_dump(ed_model *m, ed_sbuf *b)
{
    int k, i, any;

    ed_g_dump(&m->s, b);
    for (k = 1; k < m->nsets; k++) {
        for (any = 0, i = 0; i < ED_GKINDS; i++)
            any |= ed_g_count(m->sets[k], i) > 0;
        if (!any)
            continue;
        ed_sb_printf(b, "set %d\n", k);
        ed_g_dump(m->sets[k], b);
    }
}

/* ---- selection ------------------------------------------------------ */

int ed_md_sel(const ed_model *m, int kind, ed_h h)
{
    return (int)h < m->selcap[kind] && m->sel[kind][h];
}

void ed_md_sel_set(ed_model *m, int kind, ed_h h, int mode)
{
    int was, now, cap;

    if (!ed_g_alive(m->as, skind(kind), h))
        return;
    if ((int)h >= m->selcap[kind]) {
        cap = m->selcap[kind] ? m->selcap[kind] : 64;
        while (cap <= (int)h)
            cap *= 2;
        m->sel[kind] = (ed_u8 *)ed_realloc(m->sel[kind], (size_t)cap);
        memset(m->sel[kind] + m->selcap[kind], 0,
               (size_t)(cap - m->selcap[kind]));
        m->selcap[kind] = cap;
    }
    was = m->sel[kind][h];
    now = mode == ED_SEL_DEL ? 0 : (mode == ED_SEL_TOGGLE ? !was : 1);
    if (now != was) {
        m->sel[kind][h] = (ed_u8)now;
        m->nsel += now - was;
        ed_md_changed(m, ED_MD_SEL);
    }
}

void ed_md_sel_clear(ed_model *m)
{
    int k;

    if (m->nsel == 0)
        return;
    for (k = 0; k < ED_SK_COUNT; k++)
        if (m->selcap[k])
            memset(m->sel[k], 0, (size_t)m->selcap[k]);
    m->nsel = 0;
    ed_md_changed(m, ED_MD_SEL);
}

void ed_md_sel_all(ed_model *m)
{
    int k, i;

    for (k = 0; k < ED_SK_COUNT; k++)
        for (i = 1; i < ED_GN(m->as, skind(k)); i++)
            ed_md_sel_set(m, k, (ed_h)i, ED_SEL_ADD);
}

void ed_md_sel_prune(ed_model *m)
{
    int k, i;

    for (k = 0; k < ED_SK_COUNT; k++)
        for (i = 1; i < m->selcap[k]; i++)
            if (m->sel[k][i] && !ed_g_alive(m->as, skind(k), (ed_h)i)) {
                m->sel[k][i] = 0;
                m->nsel--;
                m->pending |= ED_MD_SEL;
            }
}

/* ---- observers ------------------------------------------------------ */

void ed_md_watch(ed_model *m, ed_md_cb cb, void *ctx)
{
    if (m->ncb < ED_MD_WATCHERS) {
        m->cb[m->ncb] = cb;
        m->cbctx[m->ncb++] = ctx;
    }
}

void ed_md_changed(ed_model *m, int what)
{
    m->pending |= what;
}

void ed_md_moved(ed_model *m, const ed_h *v, int n)
{
    int i;

    m->pending |= ED_MD_MOVE;
    m->mv.n = 0;
    for (i = 0; i < n; i++)
        ed_hv_push(&m->mv, v[i]);
}

void ed_md_notify(ed_model *m)
{
    int i, what = m->pending;

    if (what == 0)
        return;
    m->pending = 0;
    for (i = 0; i < m->ncb; i++)
        m->cb[i](m->cbctx[i], what);
}
