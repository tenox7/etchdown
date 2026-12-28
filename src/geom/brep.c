/* brep.c - pools, the journal and the low-level operators (ARCH 4.2). */
#include <string.h>
#include "port/ed_port.h"
#include "math/seg.h"
#include "geom/brep.h"

#define GV(h) ED_GVP(s, h)
#define GE(h) ED_GEP(s, h)
#define GC(h) ED_GCP(s, h)
#define GL(h) ED_GLP(s, h)
#define GF(h) ED_GFP(s, h)
#define GU(h) ED_GUP(s, h)

static const size_t ksize[ED_GKINDS] = {
    sizeof(ed_gvert), sizeof(ed_gedge), sizeof(ed_gcoed),
    sizeof(ed_gloop), sizeof(ed_gface), sizeof(ed_gcurve), sizeof(ed_ginst),
    sizeof(ed_gguide), sizeof(ed_gdef), sizeof(ed_gdef), sizeof(ed_gmat),
    sizeof(ed_gdim), sizeof(ed_gsect)
};

static void *slot(const ed_gpool *p, ed_h h)
{
    return (char *)p->a + (size_t)h * p->sz;
}

static ed_u32 img_fl(int kind, const void *img)
{
    switch (kind) {
    case ED_GV:
        return ((const ed_gvert *)img)->fl;
    case ED_GE:
        return ((const ed_gedge *)img)->fl;
    case ED_GC:
        return ((const ed_gcoed *)img)->fl;
    case ED_GL:
        return ((const ed_gloop *)img)->fl;
    case ED_GU:
        return ((const ed_gcurve *)img)->fl;
    case ED_GI:
        return ((const ed_ginst *)img)->fl;
    case ED_GG:
        return ((const ed_gguide *)img)->fl;
    case ED_GD:
    case ED_GT:
        return ((const ed_gdef *)img)->fl;
    case ED_GM:
        return ((const ed_gmat *)img)->fl;
    case ED_GX:
        return ((const ed_gdim *)img)->fl;
    case ED_GS:
        return ((const ed_gsect *)img)->fl;
    }
    return ((const ed_gface *)img)->fl;
}

/* ---- sets ----------------------------------------------------------- */

void ed_g_init(ed_eset *s, double tol)
{
    int k;

    memset(s, 0, sizeof *s);
    for (k = 0; k < ED_GKINDS; k++) {
        s->p[k].sz = ksize[k];
        s->p[k].n = 1;
    }
    s->tol = tol > 0.0 ? tol : ED_G_TOL;
    s->grid.dirty = 1;
}

void ed_g_free(ed_eset *s)
{
    int k;

    for (k = 0; k < ED_GKINDS; k++) {
        ed_free(s->p[k].a);
        ed_free(s->p[k].stamp);
        ed_free(s->p[k].fr);
    }
    ed_free(s->grid.head);
    ed_free(s->grid.next);
    ed_g_init(s, s->tol);
}

void ed_g_clear(ed_eset *s)
{
    double tol = s->tol;
    ed_u32 ver = s->ver;

    ed_g_free(s);
    ed_g_init(s, tol);
    s->ver = ver + 1;
}

void ed_g_freeze(ed_eset *dst, const ed_eset *src)
{
    ed_gpool *d;
    const ed_gpool *p;
    int k;

    ed_g_free(dst);
    dst->tol = src->tol;
    dst->ver = src->ver;
    dst->mesh = src->mesh;
    for (k = 0; k < ED_GKINDS; k++) {
        d = &dst->p[k];
        p = &src->p[k];
        d->n = p->n;
        d->live = p->live;
        d->frdirty = 1;
        if (p->cap == 0)
            continue;
        d->cap = p->n;
        d->a = ed_malloc((size_t)d->cap * p->sz);
        memcpy(d->a, p->a, (size_t)d->cap * p->sz);
        d->stamp = (ed_u32 *)ed_calloc((size_t)d->cap, sizeof(ed_u32));
    }
}

int ed_g_alive(const ed_eset *s, int kind, ed_h h)
{
    const ed_gpool *p = &s->p[kind];

    if (h == 0 || (int)h >= p->n)
        return 0;
    return (img_fl(kind, slot(p, h)) & ED_ALIVE) != 0;
}

int ed_g_count(const ed_eset *s, int kind)
{
    return s->p[kind].live;
}

/* ---- pools ---------------------------------------------------------- */

static void pgrow(ed_gpool *p, int need)
{
    int cap = p->cap ? p->cap : 64;

    if (need <= p->cap)
        return;
    while (cap < need)
        cap *= 2;
    p->a = ed_realloc(p->a, (size_t)cap * p->sz);
    memset((char *)p->a + (size_t)p->cap * p->sz, 0,
           (size_t)(cap - p->cap) * p->sz);
    p->stamp = (ed_u32 *)ed_realloc(p->stamp, (size_t)cap * sizeof(ed_u32));
    memset(p->stamp + p->cap, 0, (size_t)(cap - p->cap) * sizeof(ed_u32));
    p->cap = cap;
}

static void frpush(ed_gpool *p, ed_h h)
{
    if (p->nfr == p->capfr) {
        p->capfr = p->capfr ? 2 * p->capfr : 64;
        p->fr = (int *)ed_realloc(p->fr, (size_t)p->capfr * sizeof(int));
    }
    p->fr[p->nfr++] = (int)h;
}

/* After undo/redo the free list is stale: list the dead slots again,
   lowest on top so allocation stays compact. */
static void frebuild(ed_eset *s, int k)
{
    ed_gpool *p = &s->p[k];
    int h;

    p->nfr = 0;
    for (h = p->n - 1; h >= 1; h--)
        if (!(img_fl(k, slot(p, (ed_h)h)) & ED_ALIVE))
            frpush(p, (ed_h)h);
    p->frdirty = 0;
}

static ed_h palloc(ed_eset *s, int k)
{
    ed_gpool *p = &s->p[k];
    ed_h h;

    if (p->frdirty)
        frebuild(s, k);
    if (p->nfr > 0) {
        h = (ed_h)p->fr[--p->nfr];
    } else {
        pgrow(p, p->n + 1);
        h = (ed_h)p->n++;
    }
    ed_g_touch(s, k, h);
    memset(slot(p, h), 0, p->sz);
    p->live++;
    return h;
}

static void pfree(ed_eset *s, int k, ed_h h)
{
    ed_gpool *p = &s->p[k];

    ed_g_touch(s, k, h);
    memset(slot(p, h), 0, p->sz);
    p->live--;
    if (!p->frdirty)
        frpush(p, h);
}

/* ---- journal -------------------------------------------------------- */

/* the room one image takes in a journal: 8-byte steps keep every image
   aligned (PA-RISC and SPARC trap on a misaligned double) */
#define JSZ(k) ((ksize[k] + 7) & ~(size_t)7)

void ed_g_touch(ed_eset *s, int k, ed_h h)
{
    ed_gpool *p = &s->p[k];
    ed_jrnl *j = s->jr;
    ed_jrec *r;
    size_t need;

    s->ver++;
    if (j == NULL || p->stamp[h] == s->op)
        return;
    p->stamp[h] = s->op;
    if (j->n == j->cap) {
        j->cap = j->cap ? 2 * j->cap : 64;
        j->r = (ed_jrec *)ed_realloc(j->r, (size_t)j->cap * sizeof(ed_jrec));
    }
    need = j->nb + 2 * JSZ(k);
    if (need > j->capb) {
        j->capb = j->capb ? 2 * j->capb : 4096;
        while (j->capb < need)
            j->capb *= 2;
        j->buf = (char *)ed_realloc(j->buf, j->capb);
    }
    r = &j->r[j->n++];
    r->kind = k;
    r->h = h;
    r->off = j->nb;
    memset(j->buf + j->nb, 0, 2 * JSZ(k));
    memcpy(j->buf + j->nb, slot(p, h), p->sz);
    j->nb = need;
}

const void *ed_g_jimg(const ed_jrnl *j, int i, int after)
{
    return j->buf + j->r[i].off + (after ? JSZ(j->r[i].kind) : 0);
}

void ed_g_jopen(ed_eset *s, ed_jrnl *j)
{
    j->n = 0;
    j->nb = 0;
    s->jr = j;
    s->op++;
}

void ed_g_jclose(ed_eset *s)
{
    ed_jrnl *j = s->jr;
    int i;

    if (j == NULL)
        return;
    for (i = 0; i < j->n; i++)
        memcpy(j->buf + j->r[i].off + JSZ(j->r[i].kind),
               slot(&s->p[j->r[i].kind], j->r[i].h),
               s->p[j->r[i].kind].sz);
    s->jr = NULL;
    /* the undo stack keeps it: no spare room */
    if (j->n > 0 && j->n < j->cap) {
        j->r = (ed_jrec *)ed_realloc(j->r, (size_t)j->n * sizeof(ed_jrec));
        j->cap = j->n;
    }
    if (j->nb > 0 && j->nb < j->capb) {
        j->buf = (char *)ed_realloc(j->buf, j->nb);
        j->capb = j->nb;
    }
}

static void put(ed_eset *s, const ed_jrec *r, const void *img)
{
    ed_gpool *p = &s->p[r->kind];
    int was = (img_fl(r->kind, slot(p, r->h)) & ED_ALIVE) != 0;
    int now = (img_fl(r->kind, img) & ED_ALIVE) != 0;

    memcpy(slot(p, r->h), img, p->sz);
    p->live += now - was;
}

static void after_restore(ed_eset *s)
{
    int k;

    for (k = 0; k < ED_GKINDS; k++)
        s->p[k].frdirty = 1;
    s->grid.dirty = 1;
    s->ver++;
}

void ed_g_jundo(ed_eset *s, const ed_jrnl *j)
{
    int i;

    for (i = j->n - 1; i >= 0; i--)
        put(s, &j->r[i], ed_g_jimg(j, i, 0));
    after_restore(s);
}

void ed_g_jredo(ed_eset *s, const ed_jrnl *j)
{
    int i;

    for (i = 0; i < j->n; i++)
        put(s, &j->r[i], ed_g_jimg(j, i, 1));
    after_restore(s);
}

void ed_g_jfree(ed_jrnl *j)
{
    ed_free(j->r);
    ed_free(j->buf);
    j->r = NULL;
    j->buf = NULL;
    j->n = j->cap = 0;
    j->nb = j->capb = 0;
}

size_t ed_g_jbytes(const ed_jrnl *j)
{
    return (size_t)j->cap * sizeof(ed_jrec) + j->capb;
}

/* ---- queries -------------------------------------------------------- */

static int side(const ed_eset *s, ed_h e, ed_h v)
{
    return ED_GEP(s, e)->v[0] == v ? 0 : 1;
}

ed_h ed_g_dnext(const ed_eset *s, ed_h e, ed_h v)
{
    return ED_GEP(s, e)->dn[side(s, e, v)];
}

ed_h ed_g_other(const ed_eset *s, ed_h e, ed_h v)
{
    const ed_gedge *g = ED_GEP(s, e);

    return g->v[0] == v ? g->v[1] : g->v[0];
}

ed_h ed_g_edge_of(const ed_eset *s, ed_h a, ed_h b)
{
    ed_h e0 = ED_GVP(s, a)->e, e = e0;

    if (e0 == 0)
        return 0;
    do {
        if (ed_g_other(s, e, a) == b)
            return e;
        e = ed_g_dnext(s, e, a);
    } while (e != e0);
    return 0;
}

int ed_g_valence(const ed_eset *s, ed_h v)
{
    ed_h e0 = ED_GVP(s, v)->e, e = e0;
    int n = 0;

    if (e0 == 0)
        return 0;
    do {
        n++;
        e = ed_g_dnext(s, e, v);
    } while (e != e0);
    return n;
}

ed_h ed_g_cfrom(const ed_eset *s, ed_h c)
{
    const ed_gcoed *k = ED_GCP(s, c);

    return ED_GEP(s, k->e)->v[(k->fl & ED_C_REV) ? 1 : 0];
}

ed_h ed_g_cto(const ed_eset *s, ed_h c)
{
    const ed_gcoed *k = ED_GCP(s, c);

    return ED_GEP(s, k->e)->v[(k->fl & ED_C_REV) ? 0 : 1];
}

ed_h ed_g_cface(const ed_eset *s, ed_h c)
{
    return ED_GLP(s, ED_GCP(s, c)->l)->f;
}

int ed_g_nfaces(const ed_eset *s, ed_h e)
{
    ed_h c0 = ED_GEP(s, e)->c, c = c0;
    int n = 0;

    if (c0 == 0)
        return 0;
    do {
        n++;
        c = ED_GCP(s, c)->rn;
    } while (c != c0);
    return n;
}

int ed_g_llen(const ed_eset *s, ed_h l)
{
    ed_h c0 = ED_GLP(s, l)->c, c = c0;
    int n = 0;

    do {
        n++;
        c = ED_GCP(s, c)->n;
    } while (c != c0);
    return n;
}

ed_v3 ed_g_pos(const ed_eset *s, ed_h v)
{
    return ED_GVP(s, v)->p;
}

/* ---- disk and radial cycles ----------------------------------------- */

static void dlink(ed_eset *s, ed_h e, ed_h v)
{
    int es = side(s, e, v), fs, gs;
    ed_h f, g;

    ed_g_touch(s, ED_GE, e);
    ed_g_touch(s, ED_GV, v);
    f = GV(v)->e;
    if (f == 0) {
        GE(e)->dn[es] = GE(e)->dp[es] = e;
        GV(v)->e = e;
        return;
    }
    fs = side(s, f, v);
    g = GE(f)->dp[fs];
    gs = side(s, g, v);
    ed_g_touch(s, ED_GE, f);
    ed_g_touch(s, ED_GE, g);
    GE(e)->dn[es] = f;
    GE(e)->dp[es] = g;
    GE(g)->dn[gs] = e;
    GE(f)->dp[fs] = e;
}

static void dunlink(ed_eset *s, ed_h e, ed_h v)
{
    int es = side(s, e, v);
    ed_h n = GE(e)->dn[es], p = GE(e)->dp[es];

    ed_g_touch(s, ED_GV, v);
    ed_g_touch(s, ED_GE, e);
    if (n == e) {
        GV(v)->e = 0;
    } else {
        ed_g_touch(s, ED_GE, n);
        ed_g_touch(s, ED_GE, p);
        GE(p)->dn[side(s, p, v)] = n;
        GE(n)->dp[side(s, n, v)] = p;
        if (GV(v)->e == e)
            GV(v)->e = n;
    }
    GE(e)->dn[es] = GE(e)->dp[es] = 0;
}

static void rlink(ed_eset *s, ed_h c)
{
    ed_h e = GC(c)->e, f, p;

    ed_g_touch(s, ED_GC, c);
    ed_g_touch(s, ED_GE, e);
    f = GE(e)->c;
    if (f == 0) {
        GC(c)->rn = GC(c)->rp = c;
        GE(e)->c = c;
        return;
    }
    p = GC(f)->rp;
    ed_g_touch(s, ED_GC, f);
    ed_g_touch(s, ED_GC, p);
    GC(c)->rn = f;
    GC(c)->rp = p;
    GC(p)->rn = c;
    GC(f)->rp = c;
}

static void runlink(ed_eset *s, ed_h c)
{
    ed_h e = GC(c)->e, n = GC(c)->rn, p = GC(c)->rp;

    ed_g_touch(s, ED_GC, c);
    ed_g_touch(s, ED_GE, e);
    if (n == c) {
        GE(e)->c = 0;
    } else {
        ed_g_touch(s, ED_GC, n);
        ed_g_touch(s, ED_GC, p);
        GC(p)->rn = n;
        GC(n)->rp = p;
        if (GE(e)->c == c)
            GE(e)->c = n;
    }
    GC(c)->rn = GC(c)->rp = 0;
}

/* ---- low-level operators -------------------------------------------- */

ed_h ed_g_mkvert(ed_eset *s, ed_v3 p)
{
    ed_h v = palloc(s, ED_GV);

    GV(v)->p = p;
    GV(v)->fl = ED_ALIVE;
    ed_g_grid_add(s, v);
    return v;
}

void ed_g_kvert(ed_eset *s, ed_h v)
{
    ed_gdim *x;
    int i, k;

    if (GV(v)->e != 0)
        ed_die("ed_g_kvert: vertex %u still has edges", (unsigned)v);
    /* a dimension's end on it stays where the vertex was */
    if (s->p[ED_GX].live > 0)
        for (i = 1; i < ED_GN(s, ED_GX); i++) {
            x = ED_GXP(s, i);
            if (!(x->fl & ED_ALIVE) || (x->v[0] != v && x->v[1] != v))
                continue;
            ed_g_touch(s, ED_GX, (ed_h)i);
            for (k = 0; k < 2; k++)
                if (x->v[k] == v) {
                    x->p[k] = GV(v)->p;
                    x->v[k] = 0;
                }
        }
    pfree(s, ED_GV, v);
    s->grid.dirty = 1;
}

ed_h ed_g_mkedge(ed_eset *s, ed_h a, ed_h b)
{
    ed_h e = palloc(s, ED_GE);

    GE(e)->v[0] = a;
    GE(e)->v[1] = b;
    GE(e)->fl = ED_ALIVE;
    dlink(s, e, a);
    dlink(s, e, b);
    return e;
}

void ed_g_kedge(ed_eset *s, ed_h e)
{
    if (GE(e)->c != 0)
        ed_die("ed_g_kedge: edge %u still has faces", (unsigned)e);
    dunlink(s, e, GE(e)->v[0]);
    dunlink(s, e, GE(e)->v[1]);
    pfree(s, ED_GE, e);
}

ed_h ed_g_mkface(ed_eset *s, const ed_plane *pl, int nl, const int *len,
                 const ed_h *ce, const ed_u8 *rev)
{
    ed_h f, l, pl_prev = 0, c, first, prev;
    int i, j, k = 0;

    f = palloc(s, ED_GF);
    GF(f)->pl = *pl;
    GF(f)->fl = ED_ALIVE;
    for (i = 0; i < nl; i++) {
        l = palloc(s, ED_GL);
        GL(l)->f = f;
        GL(l)->fl = ED_ALIVE | (i == 0 ? ED_L_OUTER : 0u);
        if (i == 0) {
            ed_g_touch(s, ED_GF, f);
            GF(f)->l = l;
        } else {
            ed_g_touch(s, ED_GL, pl_prev);
            GL(pl_prev)->n = l;
        }
        first = prev = 0;
        for (j = 0; j < len[i]; j++, k++) {
            c = palloc(s, ED_GC);
            GC(c)->e = ce[k];
            GC(c)->l = l;
            GC(c)->fl = ED_ALIVE | (rev[k] ? ED_C_REV : 0u);
            if (first == 0) {
                first = c;
            } else {
                ed_g_touch(s, ED_GC, prev);
                GC(prev)->n = c;
                GC(c)->p = prev;
            }
            prev = c;
            rlink(s, c);
        }
        ed_g_touch(s, ED_GC, first);
        ed_g_touch(s, ED_GC, prev);
        GC(first)->p = prev;
        GC(prev)->n = first;
        ed_g_touch(s, ED_GL, l);
        GL(l)->c = first;
        pl_prev = l;
    }
    return f;
}

void ed_g_kface(ed_eset *s, ed_h f)
{
    ed_h l = GF(f)->l, ln, c, cn, c0;

    while (l != 0) {
        ln = GL(l)->n;
        c0 = c = GL(l)->c;
        do {
            cn = GC(c)->n;
            runlink(s, c);
            pfree(s, ED_GC, c);
            c = cn;
        } while (c != c0);
        pfree(s, ED_GL, l);
        l = ln;
    }
    pfree(s, ED_GF, f);
}

ed_h ed_g_split(ed_eset *s, ed_h e, ed_v3 p)
{
    ed_h b = GE(e)->v[1], x, e2, c, c0, c2, n, pv, l;
    ed_h list[64], *cs = list;
    int i, nc = 0, cap = 64;

    x = ed_g_mkvert(s, p);
    /* collect the coedges first: e2's radial cycle grows below */
    c0 = c = GE(e)->c;
    if (c0 != 0) {
        do {
            if (nc == cap) {
                cap *= 2;
                if (cs == list) {
                    cs = (ed_h *)ed_malloc((size_t)cap * sizeof(ed_h));
                    memcpy(cs, list, sizeof list);
                } else {
                    cs = (ed_h *)ed_realloc(cs, (size_t)cap * sizeof(ed_h));
                }
            }
            cs[nc++] = c;
            c = GC(c)->rn;
        } while (c != c0);
    }
    dunlink(s, e, b);
    ed_g_touch(s, ED_GE, e);
    GE(e)->v[1] = x;
    dlink(s, e, x);
    e2 = ed_g_mkedge(s, x, b);
    GE(e2)->fl = GE(e)->fl;
    GE(e2)->cu = GE(e)->cu;

    for (i = 0; i < nc; i++) {
        c = cs[i];
        l = GC(c)->l;
        c2 = palloc(s, ED_GC);
        GC(c2)->e = e2;
        GC(c2)->l = l;
        GC(c2)->fl = ED_ALIVE | (GC(c)->fl & ED_C_REV);
        ed_g_touch(s, ED_GC, c);
        if (!(GC(c)->fl & ED_C_REV)) {
            /* c ran v0 -> b: now v0 -> x (c), then x -> b (c2) */
            n = GC(c)->n;
            ed_g_touch(s, ED_GC, n);
            GC(c2)->p = c;
            GC(c2)->n = n;
            GC(c)->n = c2;
            GC(n)->p = c2;
        } else {
            /* c ran b -> v0: now b -> x (c2), then x -> v0 (c) */
            pv = GC(c)->p;
            ed_g_touch(s, ED_GC, pv);
            GC(c2)->n = c;
            GC(c2)->p = pv;
            GC(c)->p = c2;
            GC(pv)->n = c2;
        }
        rlink(s, c2);
    }
    if (cs != list)
        ed_free(cs);
    return x;
}

int ed_g_join(ed_eset *s, ed_h v)
{
    ed_h e1, e2, a, b, c, c0, n, pv, l, cu2;
    ed_u32 m = ED_E_SOFT | ED_E_SMOOTH | ED_E_HIDDEN;
    double t;
    int sd;

    if (!ed_g_alive(s, ED_GV, v) || ed_g_valence(s, v) != 2)
        return 0;
    e1 = GV(v)->e;
    e2 = ed_g_dnext(s, e1, v);
    a = ed_g_other(s, e1, v);
    b = ed_g_other(s, e2, v);
    if (a == b || ed_g_edge_of(s, a, b) != 0)
        return 0;
    if ((GE(e1)->fl ^ GE(e2)->fl) & m)
        return 0;
    if (ed_g_nfaces(s, e1) != ed_g_nfaces(s, e2))
        return 0;
    if (ed_seg_pt(GV(a)->p, GV(b)->p, GV(v)->p, &t) >= s->tol ||
        t <= 0.0 || t >= 1.0)
        return 0;
    /* every loop through v must keep at least three coedges */
    c0 = c = GE(e1)->c;
    if (c0 != 0) {
        do {
            if (ed_g_llen(s, GC(c)->l) <= 3)
                return 0;
            c = GC(c)->rn;
        } while (c != c0);
    }

    /* drop e2's coedges from their loops: e1's coedge takes the span */
    while ((c = GE(e2)->c) != 0) {
        l = GC(c)->l;
        n = GC(c)->n;
        pv = GC(c)->p;
        ed_g_touch(s, ED_GC, n);
        ed_g_touch(s, ED_GC, pv);
        GC(pv)->n = n;
        GC(n)->p = pv;
        ed_g_touch(s, ED_GL, l);
        if (GL(l)->c == c)
            GL(l)->c = n;
        runlink(s, c);
        pfree(s, ED_GC, c);
    }
    cu2 = GE(e2)->cu;
    dunlink(s, e2, b);
    dunlink(s, e2, v);
    pfree(s, ED_GE, e2);
    sd = side(s, e1, v);
    dunlink(s, e1, v);
    ed_g_touch(s, ED_GE, e1);
    GE(e1)->v[sd] = b;
    if (GE(e1)->cu != cu2)
        GE(e1)->cu = 0;
    dlink(s, e1, b);
    ed_g_kvert(s, v);
    return 1;
}

void ed_g_eflags(ed_eset *s, ed_h e, ed_u32 set, ed_u32 clr)
{
    ed_g_touch(s, ED_GE, e);
    GE(e)->fl = (GE(e)->fl | set) & ~clr;
}

void ed_g_vmove(ed_eset *s, ed_h v, ed_v3 p)
{
    ed_g_touch(s, ED_GV, v);
    GV(v)->p = p;
    s->grid.dirty = 1;
}

void ed_g_fplane(ed_eset *s, ed_h f, const ed_plane *pl)
{
    ed_g_touch(s, ED_GF, f);
    GF(f)->pl = *pl;
}

/* Reverse every loop in place: each coedge runs the other way and the
   loop order turns round, so outer loops stay counterclockwise about
   the new normal. */
void ed_g_flip(ed_eset *s, ed_h f)
{
    ed_h l, c0, c, t;

    ed_g_touch(s, ED_GF, f);
    GF(f)->pl.n = ed_v3_scale(GF(f)->pl.n, -1.0);
    GF(f)->pl.d = -GF(f)->pl.d;
    for (l = GF(f)->l; l != 0; l = GL(l)->n) {
        c0 = c = GL(l)->c;
        do {
            ed_g_touch(s, ED_GC, c);
            GC(c)->fl ^= ED_C_REV;
            t = GC(c)->n;
            GC(c)->n = GC(c)->p;
            GC(c)->p = t;
            c = t;                      /* the old next */
        } while (c != c0);
    }
}

ed_h ed_g_mkcurve(ed_eset *s, const ed_gcurve *u)
{
    ed_h h = palloc(s, ED_GU);

    *GU(h) = *u;
    GU(h)->fl = ED_ALIVE;
    return h;
}

void ed_g_setcurve(ed_eset *s, ed_h cu, const ed_gcurve *u)
{
    ed_g_touch(s, ED_GU, cu);
    *GU(cu) = *u;
    GU(cu)->fl = ED_ALIVE;
}

void ed_g_ecurve(ed_eset *s, ed_h e, ed_h cu)
{
    if (GE(e)->cu == cu)
        return;
    ed_g_touch(s, ED_GE, e);
    GE(e)->cu = cu;
}

void ed_g_curve_gc(ed_eset *s)
{
    int i, n = ED_GN(s, ED_GU), ne = ED_GN(s, ED_GE);
    ed_u8 *used;

    if (s->p[ED_GU].live == 0)
        return;
    used = (ed_u8 *)ed_calloc((size_t)n + 1, 1);
    for (i = 1; i < ne; i++)
        if ((GE(i)->fl & ED_ALIVE) && GE(i)->cu != 0 && (int)GE(i)->cu < n)
            used[GE(i)->cu] = 1;
    for (i = 1; i < n; i++)
        if ((GU(i)->fl & ED_ALIVE) && !used[i])
            pfree(s, ED_GU, (ed_h)i);
    /* a radius or diameter goes with its curve */
    for (i = 1; s->p[ED_GX].live > 0 && i < ED_GN(s, ED_GX); i++)
        if ((ED_GXP(s, i)->fl & ED_ALIVE) && ED_GXP(s, i)->cu != 0 &&
            ((int)ED_GXP(s, i)->cu >= n ||
             !(GU(ED_GXP(s, i)->cu)->fl & ED_ALIVE)))
            pfree(s, ED_GX, (ed_h)i);
    ed_free(used);
}

/* ---- instances ------------------------------------------------------- */

static void put_m(ed_ginst *g, const ed_m4 *M)
{
    int r, c;

    for (r = 0; r < 3; r++)
        for (c = 0; c < 4; c++)
            g->m[r][c] = M->m[r][c];
}

ed_h ed_g_mkinst(ed_eset *s, ed_u32 def, const ed_m4 *M)
{
    ed_h h = palloc(s, ED_GI);

    put_m(ED_GIP(s, h), M);
    ED_GIP(s, h)->def = def;
    ED_GIP(s, h)->tag = 0;
    ED_GIP(s, h)->mat = 0;
    ED_GIP(s, h)->fl = ED_ALIVE;
    return h;
}

void ed_g_kinst(ed_eset *s, ed_h i)
{
    pfree(s, ED_GI, i);
}

void ed_g_setinst(ed_eset *s, ed_h i, const ed_m4 *M)
{
    ed_g_touch(s, ED_GI, i);
    put_m(ED_GIP(s, i), M);
}

ed_h ed_g_mkguide(ed_eset *s, ed_v3 p, ed_v3 d, ed_u32 fl)
{
    ed_h h = palloc(s, ED_GG);

    ED_GGP(s, h)->p = p;
    ED_GGP(s, h)->d = (fl & ED_D_POINT) ? ed_v3_make(0, 0, 0)
                                        : ed_v3_norm(d);
    ED_GGP(s, h)->fl = ED_ALIVE | (fl & ED_D_POINT);
    return h;
}

void ed_g_kguide(ed_eset *s, ed_h g)
{
    pfree(s, ED_GG, g);
}

void ed_g_setguide(ed_eset *s, ed_h g, ed_v3 p, ed_v3 d)
{
    ed_g_touch(s, ED_GG, g);
    ED_GGP(s, g)->p = p;
    if (!(ED_GGP(s, g)->fl & ED_D_POINT))
        ED_GGP(s, g)->d = ed_v3_norm(d);
}

static void put_dim(ed_eset *s, ed_h x, const ed_h *v, const ed_v3 *p,
                    ed_v3 off)
{
    ed_gdim *d = ED_GXP(s, x);
    int k;

    /* (if, not ?: : IRIX 5's cc refuses ?: when one struct is const) */
    for (k = 0; k < 2; k++) {
        d->v[k] = v[k];
        if (v[k] != 0)
            d->p[k] = GV(v[k])->p;
        else
            d->p[k] = p[k];
    }
    d->off = off;
    d->cu = 0;
}

ed_h ed_g_mkdim(ed_eset *s, const ed_h *v, const ed_v3 *p, ed_v3 off)
{
    ed_h h = palloc(s, ED_GX);

    put_dim(s, h, v, p, off);
    ED_GXP(s, h)->fl = ED_ALIVE;
    return h;
}

void ed_g_kdim(ed_eset *s, ed_h x)
{
    pfree(s, ED_GX, x);
}

void ed_g_setdim(ed_eset *s, ed_h x, const ed_h *v, const ed_v3 *p,
                 ed_v3 off)
{
    ed_g_touch(s, ED_GX, x);
    put_dim(s, x, v, p, off);
}

ed_h ed_g_mkdimr(ed_eset *s, ed_h cu, ed_v3 dir, int dia)
{
    ed_h h = palloc(s, ED_GX);
    ed_gdim *d = ED_GXP(s, h);

    d->v[0] = d->v[1] = 0;
    d->p[0] = d->p[1] = ed_v3_make(0.0, 0.0, 0.0);
    d->off = dir;
    d->cu = cu;
    d->fl = ED_ALIVE | (dia ? ED_X_DIA : 0);
    return h;
}

ed_v3 ed_g_dimend(const ed_eset *s, ed_h x, int i)
{
    const ed_gdim *d = ED_GXP(s, x);
    const ed_gcurve *u;
    ed_v3 t;

    if (d->cu != 0) {
        /* on the curve where off points, in the curve's plane; the
           other end: the center, or the curve's far side */
        u = ED_GUP(s, d->cu);
        t = ed_v3_sub(d->off, ed_v3_scale(u->n, ed_v3_dot(d->off, u->n)));
        if (ed_v3_len(t) < 1e-9)
            t = u->x;
        t = ed_v3_scale(ed_v3_norm(t), u->r);
        if (i == 1)
            return ed_v3_add(u->c, t);
        if (d->fl & ED_X_DIA)
            return ed_v3_sub(u->c, t);
        return u->c;
    }
    if (d->v[i] != 0)
        return ED_GVP(s, d->v[i])->p;
    return d->p[i];
}

ed_v3 ed_g_dimoff(const ed_eset *s, ed_h x)
{
    const ed_gdim *d = ED_GXP(s, x);

    if (d->cu != 0)
        return ed_v3_make(0.0, 0.0, 0.0);
    return d->off;
}

ed_h ed_g_mksect(ed_eset *s, ed_v3 p, ed_v3 n, ed_u32 fl)
{
    ed_h h = palloc(s, ED_GS);
    ed_gsect *x = ED_GSP(s, h);

    x->p = p;
    x->n = ed_v3_norm(n);
    x->fl = ED_ALIVE | (fl & ED_S_ACTIVE);
    return h;
}

void ed_g_ksect(ed_eset *s, ed_h x)
{
    pfree(s, ED_GS, x);
}

void ed_g_setsect(ed_eset *s, ed_h x, ed_v3 p, ed_v3 n)
{
    ed_g_touch(s, ED_GS, x);
    ED_GSP(s, x)->p = p;
    ED_GSP(s, x)->n = ed_v3_norm(n);
}

void ed_g_sectfl(ed_eset *s, ed_h x, ed_u32 set, ed_u32 clr)
{
    ed_gsect *d = ED_GSP(s, x);
    ed_u32 fl = (d->fl & ~(clr & ED_S_ACTIVE)) | (set & ED_S_ACTIVE);

    if (fl == d->fl)
        return;
    ed_g_touch(s, ED_GS, x);
    ED_GSP(s, x)->fl = fl;
}

ed_h ed_g_defh(const ed_eset *s)
{
    int i;

    for (i = 1; i < ED_GN(s, ED_GD); i++)
        if (ed_g_alive(s, ED_GD, (ed_h)i))
            return (ed_h)i;
    return 0;
}

const ed_gdef *ed_g_def(const ed_eset *s)
{
    ed_h h = ed_g_defh(s);

    return h != 0 ? ED_GDP(s, h) : NULL;
}

void ed_g_setdef(ed_eset *s, const char *name, ed_u32 fl)
{
    ed_h h = ed_g_defh(s);
    ed_gdef *d;

    if (h == 0)
        h = palloc(s, ED_GD);
    else
        ed_g_touch(s, ED_GD, h);
    d = ED_GDP(s, h);
    memset(d->name, 0, sizeof d->name);
    ed_strlcpy(d->name, name != NULL ? name : "", sizeof d->name);
    d->fl = ED_ALIVE | (fl & ED_DEF_COMP);
}

ed_h ed_g_mktag(ed_eset *root, const char *name, ed_u32 fl)
{
    ed_h h = palloc(root, ED_GT);
    ed_gdef *t = ED_GTP(root, h);

    memset(t->name, 0, sizeof t->name);
    ed_strlcpy(t->name, name != NULL ? name : "", sizeof t->name);
    t->fl = ED_ALIVE | (fl & ED_T_HIDDEN);
    return h;
}

void ed_g_ktag(ed_eset *root, ed_h t)
{
    pfree(root, ED_GT, t);
}

int ed_g_tagok(const ed_eset *root, ed_u32 t)
{
    return t > 0 && (int)t < ED_GN(root, ED_GT) &&
           ed_g_alive(root, ED_GT, (ed_h)t);
}

ed_h ed_g_mkmat(ed_eset *root, const char *name, ed_u32 rgb)
{
    ed_h h = palloc(root, ED_GM);
    ed_gmat *t = ED_GMP(root, h);

    memset(t->name, 0, sizeof t->name);
    ed_strlcpy(t->name, name != NULL ? name : "", sizeof t->name);
    t->rgb = rgb & 0xFFFFFFu;
    t->fl = ED_ALIVE;
    return h;
}

void ed_g_kmat(ed_eset *root, ed_h m)
{
    pfree(root, ED_GM, m);
}

int ed_g_matok(const ed_eset *root, ed_u32 m)
{
    return m > 0 && (int)m < ED_GN(root, ED_GM) &&
           ed_g_alive(root, ED_GM, (ed_h)m);
}

int ed_g_ihidden(const ed_eset *root, const ed_ginst *in)
{
    return (in->fl & ED_I_HIDDEN) ||
           (ed_g_tagok(root, in->tag) &&
            (ED_GTP(root, in->tag)->fl & ED_T_HIDDEN));
}

void ed_g_kdef(ed_eset *s)
{
    ed_h h = ed_g_defh(s);

    if (h != 0)
        pfree(s, ED_GD, h);
}

void ed_g_instm(const ed_eset *s, ed_h i, ed_m4 *M)
{
    int r, c;

    ed_m4_ident(M);
    for (r = 0; r < 3; r++)
        for (c = 0; c < 4; c++)
            M->m[r][c] = ED_GIP(s, i)->m[r][c];
}

/* ---- handle lists --------------------------------------------------- */

void ed_hv_push(ed_hvec *v, ed_h h)
{
    if (v->n == v->cap) {
        v->cap = v->cap ? 2 * v->cap : 16;
        v->a = (ed_h *)ed_realloc(v->a, (size_t)v->cap * sizeof(ed_h));
    }
    v->a[v->n++] = h;
}

void ed_hv_free(ed_hvec *v)
{
    ed_free(v->a);
    v->a = NULL;
    v->n = v->cap = 0;
}

int ed_hv_has(const ed_hvec *v, ed_h h)
{
    int i;

    for (i = 0; i < v->n; i++)
        if (v->a[i] == h)
            return 1;
    return 0;
}
