/*
 * msnap.c - the model as drawable batches, in world coordinates.
 *
 * The sets are walked from the root through their instances.  The
 * active set (the editing context) is drawn as usual, with its
 * selection; its groups too, in selection color when selected (plus
 * their bounding box).  Everything outside the context is dimmed
 * (UX_SPEC 9.2: the rest of the model fades).
 */
#include <math.h>
#include <string.h>
#include "port/ed_port.h"
#include "render/msnap.h"
#include "doc/material.h"
#include "view/dimline.h"
#include "view/pick.h"
#include "vcb/vcb.h"

/* what a set is to the context */
enum { OUTSIDE, ACTIVE, INSIDE, PICKED };

void ed_ms_init(ed_msnap *ms)
{
    memset(ms, 0, sizeof *ms);
    ed_wm_init(&ms->mesh);
}

void ed_ms_free(ed_msnap *ms)
{
    ed_wm_free(&ms->mesh);
    ed_free(ms->vmap);
    ed_free(ms->sel);
    ed_free(ms->hid);
    ed_free(ms->dim);
    ed_free(ms->pidx);
    ed_free(ms->plen);
    ed_free(ms->pnl);
    ed_free(ms->gv);
    ed_free(ms->gl);
    ed_free(ms->gs);
    ed_free(ms->gp);
    ed_free(ms->gpsel);
    ed_free(ms->pe);
    ed_free(ms->pn);
    ed_free(ms->pc);
    ed_free(ms->po[0]);
    ed_free(ms->po[1]);
    ed_free(ms->po[2]);
    ed_free(ms->aidx);
    ed_free(ms->alen);
    ed_free(ms->anl);
    ed_free(ms->acls);
    ed_free(ms->apl);
    ed_free(ms->argb);
    ed_free(ms->anrm);
    ed_free(ms->ef);
    ed_free(ms->dmp);
    ed_free(ms->dmc);
    ed_free(ms->dmk);
    ed_free(ms->dmh);
    ed_free(ms->dmv);
    ed_free(ms->dml[0]);
    ed_free(ms->dml[1]);
    ed_free(ms->dml[2]);
    ed_free(ms->cs);
    ed_free(ms->kidx);
    ed_free(ms->klen);
    ed_free(ms->knl);
    ed_free(ms->sv);
    ed_free(ms->sl[0]);
    ed_free(ms->sl[1]);
    ed_free(ms->sl[2]);
    ed_free(ms->cc);
    ed_free(ms->tn);
    ed_cut_free(&ms->cr);
    ed_cut_free(&ms->cap);
    ed_ms_init(ms);
}

static void ipush(int **a, int *n, int *cap, int v)
{
    if (*n == *cap) {
        *cap = *cap ? 2 * *cap : 256;
        *a = (int *)ed_realloc(*a, (size_t)*cap * sizeof(int));
    }
    (*a)[(*n)++] = v;
}

/* A set as the section plane cuts it: which of its vertices are cut
   away, and where each of its edges crosses the plane: a mesh vertex,
   made when first asked for, so the faces at an edge share it. */
typedef struct {
    ed_u8 *out;         /* per vertex; NULL: no cut */
    ed_u8 *on;          /* per vertex: it lies on the plane */
    int   *xe;          /* per edge; -1: not yet */
    ed_u8 *eg;          /* per edge that lies on the plane: how many
                           faces were seen at it (bits 0, 1) and, bit
                           2, whether what they say differs (on_plane) */
    int    any;         /* some vertex is cut away */
    int    anyon;       /* ... and some vertex lies on the plane */
} cutset;

static void cut_begin(const ed_msnap *ms, cutset *q, ed_eset *s,
                      const ed_m4 *M)
{
    int i, nv = ED_GN(s, ED_GV), ne = ED_GN(s, ED_GE);
    double d;

    q->out = q->on = q->eg = NULL;
    q->xe = NULL;
    q->any = q->anyon = 0;
    if (!ms->cut)
        return;
    q->out = (ed_u8 *)ed_calloc((size_t)nv + 1, 1);
    q->on = (ed_u8 *)ed_calloc((size_t)nv + 1, 1);
    for (i = 1; i < nv; i++) {
        if (!ed_g_alive(s, ED_GV, (ed_h)i))
            continue;
        d = ed_plane_dist(&ms->cpl, ed_m4_point(M, ED_GVP(s, i)->p));
        if (d > ED_CUT_EPS) {
            q->out[i] = 1;
            q->any = 1;
        } else if (d >= -ED_CUT_EPS) {
            q->on[i] = 1;
            q->anyon = 1;
        }
    }
    if (!q->any)
        return;
    q->xe = (int *)ed_malloc((size_t)(ne + 1) * sizeof(int));
    for (i = 0; i <= ne; i++)
        q->xe[i] = -1;
    if (q->anyon)
        q->eg = (ed_u8 *)ed_calloc((size_t)ne + 1, 1);
}

static void cut_end(cutset *q)
{
    ed_free(q->out);
    ed_free(q->on);
    ed_free(q->xe);
    ed_free(q->eg);
}

/* An edge of a face lies on the plane, from a to b, the way the
   face's loop runs (about its front's normal fn, or with turn -1 the
   other way: a mirrored group's), all in the world.  Which side of
   the plane does the face keep the solid on, there?  1: the side that
   stays (the face goes that way from the edge; or it lies in the
   plane, its front to the side cut away, the solid behind it).  The
   cut solid ends at the plane along an edge whose two faces differ in
   this: such an edge is one of the cut's lines, a border of the cap. */
static int on_plane(const ed_plane *cut, ed_v3 fn, double turn, ed_v3 a,
                    ed_v3 b)
{
    ed_v3 d = ed_v3_norm(ed_v3_sub(b, a));
    double t = turn * ed_v3_dot(ed_v3_cross(fn, d), cut->n);

    if (t < -1e-9)
        return 1;
    if (t > 1e-9)
        return 0;
    return ed_v3_dot(fn, cut->n) > 0.0;
}

/* The mesh vertex where edge e of s, one end cut away, meets the
   plane.  vm: the set's vertices in the mesh (-1: not yet). */
static int cross(ed_msnap *ms, cutset *q, ed_eset *s, const ed_m4 *M,
                 int *vm, ed_h e)
{
    const ed_gedge *g = ED_GEP(s, e);
    ed_h in, o;
    ed_v3 a, b;
    double da, db, t;

    if (q->xe[e] >= 0)
        return q->xe[e];
    in = q->out[g->v[0]] ? g->v[1] : g->v[0];
    o = q->out[g->v[0]] ? g->v[0] : g->v[1];
    a = ed_m4_point(M, ED_GVP(s, in)->p);
    b = ed_m4_point(M, ED_GVP(s, o)->p);
    da = ed_plane_dist(&ms->cpl, a);
    db = ed_plane_dist(&ms->cpl, b);
    t = da >= 0.0 ? 0.0 : da / (da - db);
    if (t <= 1e-9) {            /* at the end that stays */
        if (vm[in] < 0)
            vm[in] = ed_wm_vert(&ms->mesh, a);
        q->xe[e] = vm[in];
    } else {
        q->xe[e] = ed_wm_vert(&ms->mesh, ed_v3_lerp(a, b, t));
    }
    return q->xe[e];
}

/* What stays of edge e of s, as the mesh vertices *a and *b (made if
   not there yet).  0: nothing of it stays. */
static int edge_ends(ed_msnap *ms, cutset *q, ed_eset *s, const ed_m4 *M,
                     int *vm, ed_h e, int *a, int *b)
{
    const ed_gedge *g = ED_GEP(s, e);
    int o[2], k;

    o[0] = q->any && q->out[g->v[0]];
    o[1] = q->any && q->out[g->v[1]];
    if (o[0] && o[1])
        return 0;
    for (k = 0; k < 2; k++)
        if (!o[k] && vm[g->v[k]] < 0)
            vm[g->v[k]] = ed_wm_vert(&ms->mesh,
                                     ed_m4_point(M, ED_GVP(s, g->v[k])->p));
    *a = o[0] ? cross(ms, q, s, M, vm, e) : vm[g->v[0]];
    *b = o[1] ? cross(ms, q, s, M, vm, e) : vm[g->v[1]];
    return *a != *b;
}

/* the side of face g (in set s) across coedge c's edge, from vertex
   v, if that edge is smooth and between two faces: g's coedge there,
   and through *n its normal (turned like f's, n0) added; 0 if not */
static ed_h across(ed_eset *s, ed_h c, ed_v3 n0, ed_v3 *n)
{
    ed_h e = ED_GCP(s, c)->e, r = ED_GCP(s, c)->rn;
    ed_v3 g;

    if (!(ED_GEP(s, e)->fl & ED_E_SMOOTH) || r == c ||
        ED_GCP(s, r)->rn != c)
        return 0;
    g = ED_GFP(s, ED_GLP(s, ED_GCP(s, r)->l)->f)->pl.n;
    if (ed_v3_dot(g, n0) < 0.0)
        g = ed_v3_scale(g, -1.0);
    *n = ed_v3_add(*n, g);
    return r;
}

/* the normal at the corner of face f where coedge c starts: f's and
   those of the faces around that vertex joined to it by smooth edges
   (local, not of unit length) */
static ed_v3 corner(ed_eset *s, ed_h f, ed_h c)
{
    ed_v3 n0 = ED_GFP(s, f)->pl.n, n = n0;
    ed_h v = ed_g_cfrom(s, c), k, cur, r;
    int dir, i;

    for (dir = 0; dir < 2; dir++) {
        cur = dir == 0 ? c : ED_GCP(s, c)->p;
        for (i = 0; i < 64; i++) {
            r = across(s, cur, n0, &n);
            if (r == 0)
                break;
            k = ED_GLP(s, ED_GCP(s, r)->l)->f;
            if (k == f) {               /* all the way round */
                n = ed_v3_sub(n, n0);
                return n;
            }
            /* the other edge of that face at v */
            cur = ed_g_cfrom(s, r) == v ? ED_GCP(s, r)->p :
                  ED_GCP(s, r)->n;
        }
    }
    return n;
}

static int root(int *up, int i)
{
    while (up[i] != i) {
        up[i] = up[up[i]];
        i = up[i];
    }
    return i;
}

/* Soft edge i of s, at mesh vertices a and b, as a profile candidate
   if exactly two faces meet there.  The world normals come from M times
   two tangents of each face, so any affine M (a stretch, a mirror) gives
   normals that compare right. */
static void soft(ed_msnap *ms, ed_eset *s, const ed_m4 *M, ed_h i, int a,
                 int b, int cls)
{
    const ed_gedge *e = ED_GEP(s, i);
    ed_h c1 = e->c, c2;
    ed_v3 t, n1, n2, tw;
    int k;

    if (c1 == 0 || (c2 = ED_GCP(s, c1)->rn) == c1 ||
        ED_GCP(s, c2)->rn != c1)
        return;
    n1 = ED_GFP(s, ED_GLP(s, ED_GCP(s, c1)->l)->f)->pl.n;
    n2 = ED_GFP(s, ED_GLP(s, ED_GCP(s, c2)->l)->f)->pl.n;
    t = ed_v3_sub(ED_GVP(s, e->v[1])->p, ED_GVP(s, e->v[0])->p);
    tw = ed_m4_dir(M, t);
    if (ms->npe == ms->cappe) {
        ms->cappe = ms->cappe ? 2 * ms->cappe : 64;
        ms->pe = (int *)ed_realloc(ms->pe, (size_t)ms->cappe * 2 *
                                   sizeof(int));
        ms->pn = (ed_v3 *)ed_realloc(ms->pn, (size_t)ms->cappe * 2 *
                                     sizeof(ed_v3));
        ms->pc = (ed_u8 *)ed_realloc(ms->pc, (size_t)ms->cappe);
    }
    k = ms->npe++;
    ms->pe[2 * k] = a;
    ms->pe[2 * k + 1] = b;
    n1 = ed_v3_cross(tw, ed_m4_dir(M, ed_v3_cross(n1, t)));
    n2 = ed_v3_cross(tw, ed_m4_dir(M, ed_v3_cross(n2, t)));
    ms->pn[2 * k] = ed_v3_norm(n1);
    ms->pn[2 * k + 1] = ed_v3_norm(n2);
    ms->pc[k] = (ed_u8)cls;
}

/* The two polygons of the all-faces batch at edge e (pmap: face ->
   polygon, or NULL), for the mesh edge just added: -1, -1 unless
   exactly two faces meet there. */
static void edge_faces(ed_msnap *ms, ed_eset *s, const ed_gedge *e,
                       const int *pmap)
{
    ed_h c1 = e->c, c2;
    int a = -1, b = -1;

    if (pmap != NULL && c1 != 0 && (c2 = ED_GCP(s, c1)->rn) != c1 &&
        ED_GCP(s, c2)->rn == c1) {
        a = pmap[ED_GLP(s, ED_GCP(s, c1)->l)->f];
        b = pmap[ED_GLP(s, ED_GCP(s, c2)->l)->f];
    }
    ipush(&ms->ef, &ms->nef, &ms->capef, a);
    ipush(&ms->ef, &ms->nef, &ms->capef, b);
}

/* the active set's vertices into the mesh: ms->vmap */
static void active_verts(ed_msnap *ms, ed_eset *s, const ed_m4 *M)
{
    int nv = ED_GN(s, ED_GV), i;

    if (nv > ms->capvm) {
        ms->capvm = nv + nv / 2;
        ms->vmap = (int *)ed_realloc(ms->vmap, (size_t)ms->capvm *
                                     sizeof(int));
    }
    for (i = 1; i < nv; i++)
        ms->vmap[i] = ed_g_alive(s, ED_GV, (ed_h)i) ?
                      ed_wm_vert(&ms->mesh, ed_m4_point(M, ED_GVP(s, i)->p)) :
                      -1;
}

/* the active set's own edges, as parts (its connected pieces); v0: the
   mesh's first vertex of this set (active_verts) */
static void active(ed_msnap *ms, ed_model *m, const ed_m4 *M,
                   int show_hidden, int v0, const int *pmap, cutset *q)
{
    ed_eset *s = m->as;
    int ne = ED_GN(s, ED_GE);
    int i, k, a, b, nv, *up, *cnt, *order, *rootof;
    ed_u32 hide = ED_E_HIDDEN | ED_E_SOFT;
    const ed_gedge *e;

    /* (the cut makes more vertices: the parts go by the set's own) */
    nv = ms->mesh.nv - v0;
    up = (int *)ed_malloc((size_t)(nv + 1) * sizeof(int));
    for (i = 0; i < nv; i++)
        up[i] = i;
    for (i = 1; i < ne; i++) {
        e = ED_GEP(s, i);
        if (!(e->fl & ED_ALIVE) || (e->fl & hide) ||
            (q->any && q->out[e->v[0]] && q->out[e->v[1]]))
            continue;
        a = root(up, ms->vmap[e->v[0]] - v0);
        b = root(up, ms->vmap[e->v[1]] - v0);
        if (a != b)
            up[a] = b;
    }
    cnt = (int *)ed_calloc((size_t)nv + 2, sizeof(int));
    order = (int *)ed_malloc((size_t)ne * sizeof(int));
    rootof = (int *)ed_malloc((size_t)ne * sizeof(int));
    for (i = 1; i < ne; i++) {
        e = ED_GEP(s, i);
        rootof[i] = -1;
        if (!(e->fl & ED_ALIVE) ||
            !edge_ends(ms, q, s, M, ms->vmap, (ed_h)i, &a, &b))
            continue;
        if (ed_md_sel(m, ED_SK_EDGE, (ed_h)i)) {
            ipush(&ms->sel, &ms->nsel, &ms->capsel, a);
            ipush(&ms->sel, &ms->nsel, &ms->capsel, b);
        }
        if ((e->fl & hide) == ED_E_SOFT &&
            !ed_md_sel(m, ED_SK_EDGE, (ed_h)i))
            soft(ms, s, M, (ed_h)i, a, b, 0);
        if (e->fl & hide) {
            if (show_hidden) {
                ipush(&ms->hid, &ms->nhid, &ms->caphid, a);
                ipush(&ms->hid, &ms->nhid, &ms->caphid, b);
            }
            continue;
        }
        rootof[i] = root(up, ms->vmap[e->v[q->any &&
                                           q->out[e->v[0]]]] - v0);
        cnt[rootof[i] + 1]++;
    }
    for (i = 1; i <= nv; i++)                   /* counting sort */
        cnt[i] += cnt[i - 1];
    for (i = 1; i < ne; i++)
        if (rootof[i] >= 0)
            order[cnt[rootof[i]]++] = i;
    for (i = 0, k = -1; i < cnt[nv]; i++) {
        e = ED_GEP(s, order[i]);
        if (rootof[order[i]] != k) {
            k = rootof[order[i]];
            ed_wm_part(&ms->mesh);
        }
        edge_ends(ms, q, s, M, ms->vmap, (ed_h)order[i], &a, &b);
        ed_wm_edge(&ms->mesh, a, b);
        edge_faces(ms, s, e, pmap);
    }
    ed_free(up);
    ed_free(cnt);
    ed_free(order);
    ed_free(rootof);
}

/* the bounding box of a set's vertices after M, in the selection */
static void picked_box(ed_msnap *ms, ed_eset *s, const ed_m4 *M)
{
    static const int ed[24] = { 0, 1, 2, 3, 4, 5, 6, 7, 0, 2, 1, 3,
                                4, 6, 5, 7, 0, 4, 1, 5, 2, 6, 3, 7 };
    ed_v3 lo, hi, p;
    int i, k, v0, any = 0;

    lo = hi = ed_v3_make(0, 0, 0);
    for (i = 1; i < ED_GN(s, ED_GV); i++) {
        if (!ed_g_alive(s, ED_GV, (ed_h)i))
            continue;
        p = ED_GVP(s, i)->p;
        if (!any) {
            lo = hi = p;
            any = 1;
        }
        lo = ed_v3_make(ED_MIN(lo.x, p.x), ED_MIN(lo.y, p.y),
                        ED_MIN(lo.z, p.z));
        hi = ed_v3_make(ED_MAX(hi.x, p.x), ED_MAX(hi.y, p.y),
                        ED_MAX(hi.z, p.z));
    }
    if (!any)
        return;
    v0 = ms->mesh.nv;
    for (k = 0; k < 8; k++)
        ed_wm_vert(&ms->mesh, ed_m4_point(M, ed_v3_make(k & 1 ? hi.x : lo.x,
                                                        k & 2 ? hi.y : lo.y,
                                                        k & 4 ? hi.z :
                                                        lo.z)));
    for (k = 0; k < 24; k++)
        ipush(&ms->sel, &ms->nsel, &ms->capsel, v0 + ed[k]);
}

/* a set's own edges, not the active one: dimmed, normal or selected;
   vm: its vertices in the mesh so far (-1: not yet) */
static void other(ed_msnap *ms, ed_eset *s, const ed_m4 *M, int st, int *vm,
                  const int *pmap, cutset *q)
{
    const ed_gedge *e;
    int i, a, b, first = 1;

    for (i = 1; i < ED_GN(s, ED_GE); i++) {
        e = ED_GEP(s, i);
        if (!(e->fl & ED_ALIVE) || (e->fl & ED_E_HIDDEN) ||
            !edge_ends(ms, q, s, M, vm, (ed_h)i, &a, &b))
            continue;
        if (e->fl & ED_E_SOFT) {
            soft(ms, s, M, (ed_h)i, a, b,
                 st == OUTSIDE ? 1 : st == PICKED ? 2 : 0);
            continue;
        }
        if (st == OUTSIDE) {
            ipush(&ms->dim, &ms->ndim, &ms->capdim, a);
            ipush(&ms->dim, &ms->ndim, &ms->capdim, b);
        } else if (st == PICKED) {
            ipush(&ms->sel, &ms->nsel, &ms->capsel, a);
            ipush(&ms->sel, &ms->nsel, &ms->capsel, b);
        } else {
            if (first)
                ed_wm_part(&ms->mesh);
            first = 0;
            ed_wm_edge(&ms->mesh, a, b);
            edge_faces(ms, s, e, pmap);
        }
    }
}

static int froot(int *up, int i)
{
    while (up[i] != i) {
        up[i] = up[up[i]];
        i = up[i];
    }
    return i;
}

/* Which faces of s belong to a closed solid: a set of faces joined at
   edges where each edge has exactly two faces that run it opposite
   ways.  up[f] becomes the solid's id for each face f, open[id] is 1
   where it is not closed. */
static void solids(ed_eset *s, int *up, unsigned char *open)
{
    const ed_gedge *e;
    ed_h c1, c2, c;
    int i, nf = ED_GN(s, ED_GF), f1, f2;

    for (i = 0; i < nf; i++) {
        up[i] = i;
        open[i] = 0;
    }
    for (i = 1; i < ED_GN(s, ED_GE); i++) {
        e = ED_GEP(s, i);
        if (!(e->fl & ED_ALIVE) || (c1 = e->c) == 0)
            continue;
        c2 = ED_GCP(s, c1)->rn;
        f1 = (int)ED_GLP(s, ED_GCP(s, c1)->l)->f;
        f2 = (int)ED_GLP(s, ED_GCP(s, c2)->l)->f;
        if (c2 == c1 || ED_GCP(s, c2)->rn != c1 || f1 == f2 ||
            (ED_GCP(s, c1)->fl & ED_C_REV) ==
            (ED_GCP(s, c2)->fl & ED_C_REV)) {
            /* a border, a fin, or two faces at odds: no solid here */
            c = c1;
            do {
                open[(int)ED_GLP(s, ED_GCP(s, c)->l)->f] = 1;
                c = ED_GCP(s, c)->rn;
            } while (c != c1);
        }
        if (c2 != c1 && f1 != f2) {
            f1 = froot(up, f1);
            f2 = froot(up, f2);
            if (f1 != f2)
                up[f1] = f2;
        }
    }
    for (i = 1; i < nf; i++)
        if (open[i])
            open[froot(up, i)] = 1;
}

/* a corner of a polygon of the all-faces batch: mesh vertex v with
   the normal n (NULL: none, a flat face's) */
static void apush(ed_msnap *ms, int v, const double *n)
{
    double *q;

    ipush(&ms->aidx, &ms->naidx, &ms->capaidx, v);
    if (ms->naidx > ms->capanrm) {
        ms->capanrm = ms->capaidx;
        ms->anrm = (double *)ed_realloc(ms->anrm, (size_t)ms->capanrm * 3 *
                                        sizeof(double));
    }
    q = ms->anrm + 3 * (ms->naidx - 1);
    q[0] = n != NULL ? n[0] : 0.0;
    q[1] = n != NULL ? n[1] : 0.0;
    q[2] = n != NULL ? n[2] : 0.0;
}

/* a polygon of the all-faces batch, its nl loops just pushed: its
   colors, its class, its plane (4 numbers) */
static void face_rec(ed_msnap *ms, int nl, unsigned long front,
                     unsigned long back, int cls, const double *pl)
{
    ipush(&ms->anl, &ms->nanl, &ms->capanl, nl);
    if (ms->nanl > ms->capacls) {
        ms->capacls = ms->capanl;
        ms->acls = (unsigned char *)ed_realloc(ms->acls,
                                               (size_t)ms->capacls);
        ms->apl = (double *)ed_realloc(ms->apl, (size_t)ms->capacls *
                                       4 * sizeof(double));
        ms->argb = (unsigned long *)ed_realloc(ms->argb,
                                               (size_t)ms->capacls * 2 *
                                               sizeof(unsigned long));
    }
    ms->argb[2 * (ms->nanl - 1)] = front;
    ms->argb[2 * (ms->nanl - 1) + 1] = back;
    ms->acls[ms->nanl - 1] = (unsigned char)cls;
    memcpy(ms->apl + 4 * (ms->nanl - 1), pl, 4 * sizeof(double));
}

/* the polygon just made (nl loops from loop l0, corner i0) is selected,
   or the tool's: into the selected-faces batch too */
static void picked_face(ed_msnap *ms, int l0, int i0, int nl)
{
    int j, k;

    for (j = 0; j < nl; j++) {
        ipush(&ms->plen, &ms->nplen, &ms->capplen, ms->alen[l0 + j]);
        for (k = 0; k < ms->alen[l0 + j]; k++)
            ipush(&ms->pidx, &ms->npidx, &ms->cappidx, ms->aidx[i0++]);
    }
    ipush(&ms->pnl, &ms->npnl, &ms->cappnl, nl);
}

#define SECT_RGB 0x505050ul     /* a cut solid's inside (its cap) */

/* every face of s, after M, into the all-faces batch, each with its
   plane; faded outside the editing context; the faces of closed solids
   marked, so the far side of a solid is not drawn.  vm: the set's
   vertices in the mesh so far (-1: not yet).  With a cut (q), what
   stays of each face, a cut solid not marked (its far side shows), and
   the caps that close the cut solids.  Returns each face's (first)
   polygon in the batch (-1: none), to free; NULL if s has no face. */
static int *faces_of(ed_msnap *ms, ed_model *m, ed_eset *s, const ed_m4 *M,
                     int st, int *vm, ed_u32 imat, cutset *q)
{
    int *up, *pmap, nf = ED_GN(s, ED_GF), i, j, k, r, p, t, at, la, nc;
    int rt;
    int first = ms->nanl, *fidx = NULL, nfi = 0, capfi = 0, n0, l0, i1, l1;
    int *capsg = NULL, ncap = 0, capcap = 0, rc, cls, want;
    int *nxt = NULL, nnx = 0, capnx = 0;
    int *ceh = NULL, nceh = 0, capceh = 0, allon, g;
    ed_v3 fn;
    unsigned char *open, *wcut;
    double *vol, len, sgn, nx, ny, nz, cof[3][3], mm[3][3], fpl[4];
    double nn[3], *tn, w, tl;
    unsigned long front, back;
    ed_u32 fm;
    int smooth;
    ed_v3 cn, a, b, x;
    ed_h l, c0, c, v, vt;
    ed_ccorner *cc;

    if (s->p[ED_GF].live <= 0)
        return NULL;
    ed_m4_lin3(M, mm);
    /* a mirror turns a face's loop the other way: its front is still
       where the transformed normal points */
    sgn = mm[0][0] * (mm[1][1] * mm[2][2] - mm[1][2] * mm[2][1]) -
          mm[0][1] * (mm[1][0] * mm[2][2] - mm[1][2] * mm[2][0]) +
          mm[0][2] * (mm[1][0] * mm[2][1] - mm[1][1] * mm[2][0]) < 0.0 ?
          -1.0 : 1.0;
    /* normals go by the cofactors (the inverse transpose, times the
       determinant: sgn makes it the right way) */
    for (j = 0; j < 3; j++)
        for (k = 0; k < 3; k++)
            cof[j][k] = sgn * (mm[(j + 1) % 3][(k + 1) % 3] *
                               mm[(j + 2) % 3][(k + 2) % 3] -
                               mm[(j + 1) % 3][(k + 2) % 3] *
                               mm[(j + 2) % 3][(k + 1) % 3]);
    up = (int *)ed_malloc((size_t)(nf + 1) * sizeof(int));
    pmap = (int *)ed_malloc((size_t)(nf + 1) * sizeof(int));
    open = (unsigned char *)ed_malloc((size_t)nf + 1);
    wcut = (unsigned char *)ed_calloc((size_t)nf + 1, 1);
    vol = (double *)ed_calloc((size_t)nf + 1, sizeof(double));
    for (i = 0; i < nf; i++)
        pmap[i] = -1;
    solids(s, up, open);
    for (i = 1; i < nf; i++) {
        if (!ed_g_alive(s, ED_GF, (ed_h)i))
            continue;
        k = 0;
        nc = nnx = nceh = 0;
        allon = 1;
        nx = ny = nz = 0.0;
        n0 = ms->naidx;
        l0 = ms->nalen;
        smooth = 0;
        for (l = ED_GFP(s, i)->l; l != 0 && !smooth; l = ED_GLP(s, l)->n) {
            c0 = c = ED_GLP(s, l)->c;
            do {
                smooth |= (ED_GEP(s, ED_GCP(s, c)->e)->fl & ED_E_SMOOTH) !=
                          0;
                c = ED_GCP(s, c)->n;
            } while (c != c0 && !smooth);
        }
        for (l = ED_GFP(s, i)->l; l != 0; l = ED_GLP(s, l)->n, k++) {
            ipush(&ms->alen, &ms->nalen, &ms->capalen, ed_g_llen(s, l));
            c0 = c = ED_GLP(s, l)->c;
            j = ms->naidx;
            do {
                v = ed_g_cfrom(s, c);
                if (vm[v] < 0)
                    vm[v] = ed_wm_vert(&ms->mesh, ed_m4_point(M,
                                       ED_GVP(s, v)->p));
                nn[0] = nn[1] = nn[2] = 0.0;
                if (smooth) {
                    cn = corner(s, (ed_h)i, c);
                    nn[0] = cof[0][0] * cn.x + cof[0][1] * cn.y +
                            cof[0][2] * cn.z;
                    nn[1] = cof[1][0] * cn.x + cof[1][1] * cn.y +
                            cof[1][2] * cn.z;
                    nn[2] = cof[2][0] * cn.x + cof[2][1] * cn.y +
                            cof[2][2] * cn.z;
                    len = sqrt(nn[0] * nn[0] + nn[1] * nn[1] +
                               nn[2] * nn[2]);
                    if (len > 0.0) {
                        nn[0] /= len;
                        nn[1] /= len;
                        nn[2] /= len;
                    }
                }
                apush(ms, vm[v], smooth ? nn : NULL);
                if (q->any) {
                    /* the corner for the cut: its side, where its edge
                       crosses, its normal */
                    if (nc == ms->capcc) {
                        ms->capcc = ms->capcc ? 2 * ms->capcc : 64;
                        ms->cc = (ed_ccorner *)ed_realloc(ms->cc,
                                     (size_t)ms->capcc * sizeof(ed_ccorner));
                    }
                    if (3 * (nc + 1) > ms->captn) {
                        ms->captn = 6 * (nc + 1) + 60;
                        ms->tn = (double *)ed_realloc(ms->tn,
                                     (size_t)ms->captn * sizeof(double));
                    }
                    vt = ed_g_cto(s, c);
                    cc = ms->cc + nc;
                    cc->v = vm[v];
                    cc->out = q->out[v];
                    cc->x = q->out[v] != q->out[vt] ?
                            cross(ms, q, s, M, vm, ED_GCP(s, c)->e) : -1;
                    memcpy(ms->tn + 3 * nc, nn, sizeof nn);
                    ipush(&nxt, &nnx, &capnx, nc + 1);
                    /* an edge that lies on the plane: its handle */
                    ipush(&ceh, &nceh, &capceh,
                          q->anyon && q->on[v] && q->on[vt] ?
                          (int)ED_GCP(s, c)->e : 0);
                    allon &= q->anyon && q->on[v];
                    nc++;
                }
                c = ED_GCP(s, c)->n;
            } while (c != c0);
            if (q->any)             /* the loop's last corner: its first */
                nxt[nc - 1] = nc - ed_g_llen(s, l);
            /* Newell over every loop: twice the face's area vector
               (holes turn the other way and take theirs off) */
            for (r = j; r < ms->naidx; r++) {
                a = ms->mesh.v[ms->aidx[r]];
                b = ms->mesh.v[ms->aidx[r + 1 < ms->naidx ? r + 1 : j]];
                nx += (a.y - b.y) * (a.z + b.z);
                ny += (a.z - b.z) * (a.x + b.x);
                nz += (a.x - b.x) * (a.y + b.y);
            }
        }
        len = sqrt(nx * nx + ny * ny + nz * nz);
        a = ms->mesh.v[ms->aidx[n0]];
        if (len > 0.0) {
            fpl[0] = sgn * nx / len;
            fpl[1] = sgn * ny / len;
            fpl[2] = sgn * nz / len;
        } else {
            fpl[0] = fpl[1] = 0.0;
            fpl[2] = 1.0;
        }
        fpl[3] = fpl[0] * a.x + fpl[1] * a.y + fpl[2] * a.z;
        /* six times the volume its solid holds, if the normals point
           out of it */
        rt = froot(up, i);
        vol[rt] += fpl[3] * len;
        /* its paint: its own, else the group's (inherited) */
        fm = ED_GFP(s, i)->mat;
        front = ed_md_mat_rgb(m, ED_FM_FRONT(fm) ? ED_FM_FRONT(fm) : imat,
                              0);
        back = ed_md_mat_rgb(m, ED_FM_BACK(fm) ? ED_FM_BACK(fm) : imat, 1);
        cls = (st == OUTSIDE ? ED_FC_FADED : ED_FC_NORMAL) |
              (smooth ? ED_FC_SMOOTH : 0);
        want = st == ACTIVE && (ed_md_sel(m, ED_SK_FACE, (ed_h)i) ||
                                (ed_h)i == ms->hface);
        rc = ED_CUT_ALL;
        if (q->any) {
            fn = ed_v3_make(fpl[0], fpl[1], fpl[2]);
            /* its edges that lie on the plane: the second face at one
               tells if the cut solid ends there */
            for (j = 0; j < nc; j++) {
                if (ceh[j] == 0 || (q->eg[ceh[j]] & 3) >= 2)
                    continue;
                g = on_plane(&ms->cpl, fn, sgn, ms->mesh.v[ms->cc[j].v],
                             ms->mesh.v[ms->cc[nxt[j]].v]);
                q->eg[ceh[j]] = (ed_u8)(((q->eg[ceh[j]] & 3) + 1) |
                                        ((q->eg[ceh[j]] & 4) ^ (g << 2)));
                if (q->eg[ceh[j]] != (2 | 4))
                    continue;
                wcut[rt] = 1;
                for (r = 0; r < 2; r++) {
                    p = r ? ms->cc[nxt[j]].v : ms->cc[j].v;
                    ipush(&ms->cs, &ms->ncs, &ms->capcs, p);
                    if (!open[rt])
                        ipush(&capsg, &ncap, &capcap, p);
                }
            }
            /* a face in the plane, the solid behind it cut away: gone */
            if (allon && nc > 0 && !open[rt] &&
                ed_v3_dot(fn, ms->cpl.n) < 0.0) {
                wcut[rt] = 1;
                ms->naidx = n0;
                ms->nalen = l0;
                continue;
            }
            ms->cr.nseg = 0;
            rc = ed_cut_face(&ms->cr, ms->cc, ms->alen + l0, k, ms->mesh.v,
                             ed_v3_scale(fn, sgn), &ms->cpl);
        }
        if (rc == ED_CUT_ALL) {
            face_rec(ms, k, front, back, cls, fpl);
            ipush(&fidx, &nfi, &capfi, i);
            pmap[i] = ms->nanl - 1;
            if (want)
                picked_face(ms, l0, n0, k);
            continue;
        }
        /* cut: its solid's far side shows; the cut's lines are drawn,
           and a closed solid's also close its cap */
        wcut[rt] = 1;
        ms->naidx = n0;
        ms->nalen = l0;
        if (rc == ED_CUT_GONE)
            continue;
        for (j = 0; j < ms->cr.nseg; j++) {
            ipush(&ms->cs, &ms->ncs, &ms->capcs, ms->cr.seg[j]);
            if (!open[rt])
                ipush(&capsg, &ncap, &capcap, ms->cr.seg[j]);
        }
        /* what stays of it, in place of its loops */
        for (p = 0, at = 0, la = 0; p < ms->cr.np; p++) {
            l1 = ms->nalen;
            i1 = ms->naidx;
            for (j = 0; j < ms->cr.nloop[p]; j++, la++) {
                ipush(&ms->alen, &ms->nalen, &ms->capalen, ms->cr.llen[la]);
                for (t = 0; t < ms->cr.llen[la]; t++, at++) {
                    k = ms->cr.src[at];
                    if (!smooth) {
                        apush(ms, ms->cr.idx[at], NULL);
                    } else if (k >= 0) {
                        apush(ms, ms->cr.idx[at], ms->tn + 3 * k);
                    } else {
                        /* on the edge from corner k to the next:
                           between their normals, by where */
                        k = -1 - k;
                        r = nxt[k];
                        tn = ms->tn + 3 * k;
                        a = ms->mesh.v[ms->cc[k].v];
                        b = ms->mesh.v[ms->cc[r].v];
                        x = ms->mesh.v[ms->cr.idx[at]];
                        tl = ed_v3_dist(a, b);
                        w = tl > 0.0 ? ed_v3_dist(a, x) / tl : 0.0;
                        nn[0] = tn[0] + w * (ms->tn[3 * r] - tn[0]);
                        nn[1] = tn[1] + w * (ms->tn[3 * r + 1] - tn[1]);
                        nn[2] = tn[2] + w * (ms->tn[3 * r + 2] - tn[2]);
                        tl = sqrt(nn[0] * nn[0] + nn[1] * nn[1] +
                                  nn[2] * nn[2]);
                        if (tl > 0.0) {
                            nn[0] /= tl;
                            nn[1] /= tl;
                            nn[2] /= tl;
                        }
                        apush(ms, ms->cr.idx[at], nn);
                    }
                }
            }
            face_rec(ms, ms->cr.nloop[p], front, back, cls, fpl);
            ipush(&fidx, &nfi, &capfi, i);
            if (pmap[i] < 0)
                pmap[i] = ms->nanl - 1;
            if (want)
                picked_face(ms, l1, i1, ms->cr.nloop[p]);
        }
    }
    for (k = first; k < ms->nanl; k++) {
        r = froot(up, fidx[k - first]);
        if (!open[r] && vol[r] != 0.0 && !wcut[r])
            ms->acls[k] |= vol[r] > 0.0 ? ED_FC_CULLB : ED_FC_CULLF;
    }
    /* the caps: the cut's lines closed, seen from the side cut away */
    if (ncap >= 6) {
        ed_cut_cap(&ms->cap, capsg, ncap / 2, ms->mesh.v, ms->cpl.n);
        fpl[0] = ms->cpl.n.x;
        fpl[1] = ms->cpl.n.y;
        fpl[2] = ms->cpl.n.z;
        fpl[3] = -ms->cpl.d;
        for (p = 0, at = 0, la = 0; p < ms->cap.np; p++) {
            ipush(&ms->knl, &ms->nknl, &ms->capknl, ms->cap.nloop[p]);
            for (j = 0; j < ms->cap.nloop[p]; j++, la++) {
                ipush(&ms->alen, &ms->nalen, &ms->capalen,
                      ms->cap.llen[la]);
                ipush(&ms->klen, &ms->nklen, &ms->capklen,
                      ms->cap.llen[la]);
                for (t = 0; t < ms->cap.llen[la]; t++, at++) {
                    apush(ms, ms->cap.idx[at], NULL);
                    ipush(&ms->kidx, &ms->nkidx, &ms->capkidx,
                          ms->cap.idx[at]);
                }
            }
            face_rec(ms, ms->cap.nloop[p], SECT_RGB, SECT_RGB,
                     st == OUTSIDE ? ED_FC_FADED : ED_FC_NORMAL, fpl);
        }
    }
    ed_free(up);
    ed_free(fidx);
    ed_free(open);
    ed_free(wcut);
    ed_free(vol);
    ed_free(capsg);
    ed_free(nxt);
    ed_free(ceh);
    return pmap;
}

/* set s's dimensions, in the world */
static void dims_of(ed_msnap *ms, ed_model *m, ed_eset *s, const ed_m4 *M,
                    int st)
{
    ed_v3 *p;
    int i;

    for (i = 1; i < ED_GN(s, ED_GX); i++) {
        if (!ed_g_alive(s, ED_GX, (ed_h)i))
            continue;
        if (ms->ndm == ms->capdm) {
            ms->capdm = ms->capdm ? 2 * ms->capdm : 16;
            ms->dmp = (ed_v3 *)ed_realloc(ms->dmp, (size_t)ms->capdm * 3 *
                                          sizeof(ed_v3));
            ms->dmc = (ed_u8 *)ed_realloc(ms->dmc, (size_t)ms->capdm);
            ms->dmk = (ed_u8 *)ed_realloc(ms->dmk, (size_t)ms->capdm);
            ms->dmh = (ed_h *)ed_realloc(ms->dmh, (size_t)ms->capdm *
                                         sizeof(ed_h));
        }
        p = ms->dmp + 3 * ms->ndm;
        p[0] = ed_m4_point(M, ed_g_dimend(s, (ed_h)i, 0));
        p[1] = ed_m4_point(M, ed_g_dimend(s, (ed_h)i, 1));
        p[2] = ed_m4_dir(M, ed_g_dimoff(s, (ed_h)i));
        ms->dmk[ms->ndm] = (ed_u8)(ED_GXP(s, i)->cu == 0 ? 0 :
                                   (ED_GXP(s, i)->fl & ED_X_DIA) ? 2 : 1);
        ms->dmh[ms->ndm] = st == ACTIVE ? (ed_h)i : 0;
        ms->dmc[ms->ndm++] = (ed_u8)(st == OUTSIDE ? 1 :
                                     st == ACTIVE &&
                                     ed_md_sel(m, ED_SK_DIM, (ed_h)i) ? 2
                                                                      : 0);
    }
}

/* onpath: s is an ancestor of the active set (on the context path) */
static void walk(ed_msnap *ms, ed_model *m, ed_eset *s, const ed_m4 *M,
                 int st, int depth, int onpath, int show_hidden, ed_u32 imat)
{
    ed_m4 A, B;
    ed_eset *d;
    int i, cst, cpath, *vm, *pmap, v0 = ms->mesh.nv, nv = ED_GN(s, ED_GV);
    cutset q;

    if (depth > ED_MD_DEPTH)
        return;
    cut_begin(ms, &q, s, M);
    /* the vertices once for edges and faces; the faces first: the
       edges note the two faces they lie between */
    if (st == ACTIVE) {
        ms->am = *M;
        active_verts(ms, s, M);
        pmap = faces_of(ms, m, s, M, st, ms->vmap, imat, &q);
        active(ms, m, M, show_hidden, v0, pmap, &q);
    } else {
        vm = (int *)ed_malloc((size_t)(nv + 1) * sizeof(int));
        for (i = 0; i <= nv; i++)
            vm[i] = -1;
        pmap = faces_of(ms, m, s, M, st, vm, imat, &q);
        other(ms, s, M, st, vm, pmap, &q);
        ed_free(vm);
    }
    ed_free(pmap);
    cut_end(&q);
    if (s->p[ED_GX].live > 0)
        dims_of(ms, m, s, M, st);
    for (i = 1; i < ED_GN(s, ED_GI); i++) {
        if (!ed_g_alive(s, ED_GI, (ed_h)i) ||
            ed_g_ihidden(&m->s, ED_GIP(s, i)) ||
            (int)ED_GIP(s, i)->def >= m->nsets)
            continue;
        d = m->sets[ED_GIP(s, i)->def];
        ed_g_instm(s, (ed_h)i, &A);
        ed_m4_mul(&B, M, &A);
        cpath = 0;
        if (st == ACTIVE) {
            cst = ed_md_sel(m, ED_SK_INST, (ed_h)i) ? PICKED : INSIDE;
        } else if (onpath && m->path[depth] == (ed_h)i) {
            cpath = depth + 1 < m->npath;
            cst = cpath ? OUTSIDE : ACTIVE;
        } else {
            cst = st;
        }
        if (cst == PICKED)
            picked_box(ms, d, &B);
        walk(ms, m, d, &B, cst, depth + 1, cpath, show_hidden,
             ed_g_matok(&m->s, ED_GIP(s, i)->mat) ? ED_GIP(s, i)->mat :
             imat);
    }
}

#define GUIDE_LEN 1.0e6      /* a guide line drawn this far each way, mm */

static int gvert(ed_msnap *ms, ed_v3 p)
{
    if (ms->ngv == ms->capgv) {
        ms->capgv = ms->capgv ? 2 * ms->capgv : 64;
        ms->gv = (ed_v3 *)ed_realloc(ms->gv, (size_t)ms->capgv *
                                     sizeof(ed_v3));
    }
    ms->gv[ms->ngv] = p;
    return ms->ngv++;
}

/* the active set's guides, in world space */
static void guides(ed_msnap *ms, ed_model *m)
{
    ed_eset *s = m->as;
    const ed_gguide *g;
    ed_v3 p, d;
    int i, a, b, sel;

    ms->ngv = ms->ngl = ms->ngs = ms->ngp = 0;
    for (i = 1; i < ED_GN(s, ED_GG); i++) {
        if (!ed_g_alive(s, ED_GG, (ed_h)i))
            continue;
        g = ED_GGP(s, i);
        sel = ed_md_sel(m, ED_SK_GUIDE, (ed_h)i);
        p = ed_m4_point(&m->axf, g->p);
        if (g->fl & ED_D_POINT) {
            if (ms->ngp == ms->capgp) {
                ms->capgp = ms->capgp ? 2 * ms->capgp : 32;
                ms->gp = (ed_v3 *)ed_realloc(ms->gp, (size_t)ms->capgp *
                                             sizeof(ed_v3));
                ms->gpsel = (ed_u8 *)ed_realloc(ms->gpsel,
                                                (size_t)ms->capgp);
            }
            ms->gp[ms->ngp] = p;
            ms->gpsel[ms->ngp++] = (ed_u8)sel;
            continue;
        }
        d = ed_v3_norm(ed_m4_dir(&m->axf, g->d));
        a = gvert(ms, ed_v3_sub(p, ed_v3_scale(d, GUIDE_LEN)));
        b = gvert(ms, ed_v3_add(p, ed_v3_scale(d, GUIDE_LEN)));
        if (sel) {
            ipush(&ms->gs, &ms->ngs, &ms->capgs, a);
            ipush(&ms->gs, &ms->ngs, &ms->capgs, b);
        } else {
            ipush(&ms->gl, &ms->ngl, &ms->capgl, a);
            ipush(&ms->gl, &ms->ngl, &ms->capgl, b);
        }
    }
}

/* a line of a section plane's frame, from ed_cut_symbol */
typedef struct {
    ed_msnap *ms;
    int       cls;
} sxctx;

static void sect_seg(void *ctx, ed_v3 a, ed_v3 b)
{
    sxctx *x = (sxctx *)ctx;
    ed_msnap *ms = x->ms;

    if (ms->nsv + 2 > ms->capsv) {
        ms->capsv = ms->capsv ? 2 * ms->capsv : 64;
        ms->sv = (ed_v3 *)ed_realloc(ms->sv, (size_t)ms->capsv *
                                     sizeof(ed_v3));
    }
    ms->sv[ms->nsv] = a;
    ms->sv[ms->nsv + 1] = b;
    ipush(&ms->sl[x->cls], &ms->nsl[x->cls], &ms->capsl[x->cls], ms->nsv);
    ipush(&ms->sl[x->cls], &ms->nsl[x->cls], &ms->capsl[x->cls],
          ms->nsv + 1);
    ms->nsv += 2;
}

/* the model's section planes, as frames around all of it */
static void sects(ed_msnap *ms, ed_model *m)
{
    const ed_gsect *x;
    ed_v3 c[4];
    ed_box box;
    sxctx ctx;
    int i;

    if (ms->nosym || m->s.p[ED_GS].live <= 0)
        return;
    ed_sect_box(&m->s, m->sets, m->nsets, &box);
    ctx.ms = ms;
    for (i = 1; i < ED_GN(&m->s, ED_GS); i++) {
        if (!ed_g_alive(&m->s, ED_GS, (ed_h)i))
            continue;
        x = ED_GSP(&m->s, i);
        ctx.cls = m->as == &m->s && ed_md_sel(m, ED_SK_SECT, (ed_h)i) ? 2 :
                  (x->fl & ED_S_ACTIVE) ? 1 : 0;
        ed_cut_frame(x->p, x->n, &box, c);
        ed_cut_symbol(c, x->n, sect_seg, &ctx);
    }
}

/* a line of a dimension of class cls, from ed_dm_lines */
typedef struct {
    ed_msnap *ms;
    int       cls;
} dmctx;

static void dim_seg(void *ctx, ed_v3 a, ed_v3 b)
{
    dmctx *d = (dmctx *)ctx;
    ed_msnap *ms = d->ms;

    if (ms->ndmv + 2 > ms->capdmv) {
        ms->capdmv = ms->capdmv ? 2 * ms->capdmv : 256;
        ms->dmv = (ed_v3 *)ed_realloc(ms->dmv, (size_t)ms->capdmv *
                                      sizeof(ed_v3));
    }
    ms->dmv[ms->ndmv] = a;
    ms->dmv[ms->ndmv + 1] = b;
    ipush(&ms->dml[d->cls], &ms->ndml[d->cls], &ms->capdml[d->cls],
          ms->ndmv);
    ipush(&ms->dml[d->cls], &ms->ndml[d->cls], &ms->capdml[d->cls],
          ms->ndmv + 1);
    ms->ndmv += 2;
}

void ed_ms_dims(ed_msnap *ms, const ed_camera *c)
{
    static const int color[3] = { ED_COL_EDGE, ED_COL_GUIDE,
                                  ED_COL_SELECT };
    char text[64];
    const ed_v3 *p;
    dmctx d;
    int i, k;

    ms->ndmv = ms->ndml[0] = ms->ndml[1] = ms->ndml[2] = 0;
    d.ms = ms;
    for (i = 0; i < ms->ndm; i++) {
        p = ms->dmp + 3 * i;
        d.cls = ms->dmc[i];
        k = 0;
        if (ms->dmk[i] != 0) {          /* "R 12.5mm": a radius */
            text[k++] = ms->dmk[i] == 2 ? 'D' : 'R';
            text[k++] = ' ';
        }
        ed_vcb_fmt(ed_v3_dist(p[0], p[1]), ms->units, ms->prec, text + k,
                   (int)sizeof text - k);
        ed_dm_lines(c, p[0], p[1], p[2], text, ms->dmk[i] == 1, dim_seg,
                    &d);
    }
    for (i = 0; i < 3; i++) {
        ms->dmb[i].v = ms->dmv;
        ms->dmb[i].nv = ms->ndmv;
        ms->dmb[i].e = ms->dml[i];
        ms->dmb[i].ne = ms->ndml[i] / 2;
        ms->dmb[i].color = color[i];
        ms->dmb[i].dash = ED_DASH_SOLID;
        ms->dmb[i].width = 1;
        ms->dmb[i].ef = NULL;
        ms->dmb[i].key = 0;
    }
}

int ed_ms_marks(const ed_msnap *ms, const ed_camera *c, ed_oitem *ov,
                int max)
{
    double x, y;
    int i, n = 0;

    for (i = 0; i < ms->ngp && n < max; i++) {
        if (!ed_cam_project(c, ms->gp[i], &x, &y))
            continue;
        memset(&ov[n], 0, sizeof ov[n]);
        ov[n].kind = ED_OV_GLYPH;
        ov[n].x0 = (int)(x + 0.5);
        ov[n].y0 = (int)(y + 0.5);
        ov[n].shape = ED_GL_CROSS;
        ov[n].color = ms->gpsel[i] ? ED_COL_SELECT : ED_COL_GUIDE;
        n++;
    }
    return n;
}

static void new_key(ed_msnap *ms)
{
    static unsigned long serial;

    if (++serial == 0)
        serial = 1;
    ms->key = ms->allf.key = serial;
}

void ed_ms_build(ed_msnap *ms, ed_model *m, int show_hidden, ed_h hface)
{
    ed_m4 I;
    int i;

    ed_wm_free(&ms->mesh);
    ms->hface = hface;
    ms->cut = !ms->nocut && ed_md_sect_plane(m, &ms->cpl);
    ms->ncs = ms->nsv = ms->nsl[0] = ms->nsl[1] = ms->nsl[2] = 0;
    ms->nkidx = ms->nklen = ms->nknl = 0;
    ms->nsel = ms->nhid = ms->ndim = ms->npidx = ms->nplen = ms->npnl = 0;
    ms->npe = ms->npo[0] = ms->npo[1] = ms->npo[2] = 0;
    ms->naidx = ms->nalen = ms->nanl = 0;
    ms->nef = 0;
    ms->ndm = 0;
    ms->dmb[0].ne = ms->dmb[1].ne = ms->dmb[2].ne = 0;
    ms->units = m->units;
    ms->prec = m->prec;
    ed_m4_ident(&I);
    walk(ms, m, &m->s, &I, m->npath == 0 ? ACTIVE : OUTSIDE, 0,
         m->npath > 0, show_hidden, 0);

    /* (the selected faces and the tool's face: faces_of) */
    sects(ms, m);
    ms->cutb.v = ms->mesh.v;
    ms->cutb.nv = ms->mesh.nv;
    ms->cutb.e = ms->cs;
    ms->cutb.ne = ms->ncs / 2;
    ms->cutb.color = ED_COL_EDGE;
    ms->cutb.dash = ED_DASH_SOLID;
    ms->cutb.width = 3;
    for (i = 0; i < 3; i++) {
        ms->sectb[i].v = ms->sv;
        ms->sectb[i].nv = ms->nsv;
        ms->sectb[i].e = ms->sl[i];
        ms->sectb[i].ne = ms->nsl[i] / 2;
        ms->sectb[i].color = i == 2 ? ED_COL_SELECT : i == 1 ?
                             ED_COL_MAGENTA : ED_COL_GUIDE;
        ms->sectb[i].dash = i == 0 ? ED_DASH_SHORT : ED_DASH_SOLID;
        ms->sectb[i].width = i == 0 ? 1 : 2;
    }
    ms->selb.v = ms->hidb.v = ms->dimb.v = ms->mesh.v;
    ms->selb.nv = ms->hidb.nv = ms->dimb.nv = ms->mesh.nv;
    ms->selb.e = ms->sel;
    ms->selb.ne = ms->nsel / 2;
    ms->selb.color = ED_COL_SELECT;
    ms->selb.dash = ED_DASH_SOLID;
    ms->selb.width = 1;
    ms->hidb.e = ms->hid;
    ms->hidb.ne = ms->nhid / 2;
    ms->hidb.color = ED_COL_EDGE;
    ms->hidb.dash = ED_DASH_SHORT;
    ms->hidb.width = 1;
    ms->dimb.e = ms->dim;
    ms->dimb.ne = ms->ndim / 2;
    ms->dimb.color = ED_COL_GUIDE;
    ms->dimb.dash = ED_DASH_SOLID;
    ms->dimb.width = 1;
    guides(ms, m);
    ms->guib.v = ms->gselb.v = ms->gv;
    ms->guib.nv = ms->gselb.nv = ms->ngv;
    ms->guib.e = ms->gl;
    ms->guib.ne = ms->ngl / 2;
    ms->guib.color = ED_COL_GUIDE;
    ms->guib.dash = ED_DASH_LONG;
    ms->guib.width = 1;
    ms->gselb.e = ms->gs;
    ms->gselb.ne = ms->ngs / 2;
    ms->gselb.color = ED_COL_SELECT;
    ms->gselb.dash = ED_DASH_LONG;
    ms->gselb.width = 1;
    ms->faces.v = ms->mesh.v;
    ms->faces.nv = ms->mesh.nv;
    ms->faces.idx = ms->pidx;
    ms->faces.llen = ms->plen;
    ms->faces.nloop = ms->pnl;
    ms->faces.np = ms->npnl;
    ms->faces.color = ED_COL_SELECT;
    ms->faces.cls = NULL;
    ms->faces.pl = NULL;
    ms->faces.rgb = NULL;
    ms->faces.mrgb = NULL;
    ms->faces.vn = NULL;
    ms->faces.xv = NULL;
    ms->faces.nxv = 0;
    ms->allf.v = ms->mesh.v;
    ms->allf.nv = ms->mesh.nv;
    ms->allf.idx = ms->aidx;
    ms->allf.llen = ms->alen;
    ms->allf.nloop = ms->anl;
    ms->allf.np = ms->nanl;
    ms->allf.color = ED_COL_WHITE;
    ms->allf.cls = ms->acls;
    ms->allf.pl = ms->apl;
    ms->allf.rgb = NULL;
    ms->allf.mrgb = ms->argb;
    ms->allf.vn = ms->anrm;
    ms->allf.xv = NULL;
    ms->allf.nxv = 0;
    new_key(ms);
    for (i = 0; i < 3; i++) {
        ms->profb[i].v = ms->mesh.v;
        ms->profb[i].nv = ms->mesh.nv;
        ms->profb[i].e = ms->po[i];
        ms->profb[i].ne = 0;
        ms->profb[i].color = i == 1 ? ED_COL_GUIDE :
                             i == 2 ? ED_COL_SELECT : ED_COL_EDGE;
        ms->profb[i].dash = ED_DASH_SOLID;
        ms->profb[i].width = 1;
    }
}

void ed_ms_profile(ed_msnap *ms, const ed_camera *c)
{
    const ed_v3 *v = ms->mesh.v;
    ed_v3 d;
    double s1, s2, e;
    int i, k, a, b;

    ms->npo[0] = ms->npo[1] = ms->npo[2] = 0;
    for (i = 0; i < ms->npe; i++) {
        a = ms->pe[2 * i];
        b = ms->pe[2 * i + 1];
        if (c->ortho)
            d = c->fwd;
        else
            d = ed_v3_sub(ed_v3_scale(ed_v3_add(v[a], v[b]), 0.5), c->eye);
        /* one face toward the eye, the other away; a face seen edge-on
           (as in a plan view of a cylinder) makes no profile */
        e = 1.0e-9 * (fabs(d.x) + fabs(d.y) + fabs(d.z));
        s1 = ed_v3_dot(ms->pn[2 * i], d);
        s2 = ed_v3_dot(ms->pn[2 * i + 1], d);
        if (!((s1 > e && s2 < -e) || (s1 < -e && s2 > e)))
            continue;
        k = ms->pc[i];
        ipush(&ms->po[k], &ms->npo[k], &ms->cappo[k], a);
        ipush(&ms->po[k], &ms->npo[k], &ms->cappo[k], b);
    }
    for (k = 0; k < 3; k++) {
        ms->profb[k].v = ms->mesh.v;
        ms->profb[k].nv = ms->mesh.nv;
        ms->profb[k].e = ms->po[k];
        ms->profb[k].ne = ms->npo[k] / 2;
    }
}

/* ---- what changed on the screen -------------------------------------- */

/* A line shows where it is not behind every surface in the 3 x 3 pixels
   around it: what moves changes a pixel or two around it. */
#define EDGE 3

typedef struct {
    const ed_camera *c;
    double x0, y0, x1, y1;
    int    any, bad;            /* bad: a point near the eye's plane */
} area;

static void area_init(area *a, const ed_camera *c)
{
    a->c = c;
    a->x0 = a->y0 = a->x1 = a->y1 = 0.0;
    a->any = a->bad = 0;
}

static void area_add(area *a, ed_v3 p)
{
    double x, y;

    if (a->bad)
        return;
    if (!ed_cam_project(a->c, p, &x, &y)) {
        a->bad = 1;
        return;
    }
    if (!a->any) {
        a->any = 1;
        a->x0 = a->x1 = x;
        a->y0 = a->y1 = y;
        return;
    }
    if (x < a->x0)
        a->x0 = x;
    else if (x > a->x1)
        a->x1 = x;
    if (y < a->y0)
        a->y0 = y;
    else if (y > a->y1)
        a->y1 = y;
}

/* v as a pixel of 0 .. n */
static int bound(double v, int n)
{
    return v < 0.0 ? 0 : v > (double)n ? n : (int)v;
}

static int area_rect(const area *a, int *r)
{
    if (a->bad)
        return 0;
    if (!a->any) {
        r[0] = r[1] = r[2] = r[3] = 0;
        return 1;
    }
    r[0] = bound(a->x0 - EDGE, a->c->w);
    r[1] = bound(a->y0 - EDGE, a->c->h);
    r[2] = bound(a->x1 + EDGE + 1.0, a->c->w);
    r[3] = bound(a->y1 + EDGE + 1.0, a->c->h);
    return 1;
}

int ed_ms_slide(ed_msnap *ms, ed_model *m, const ed_h *v, int n,
                const ed_camera *c, int *r)
{
    ed_wmesh *w = &ms->mesh;
    ed_u8 *mark, *fm;
    area a;
    double *pl;
    int i, j, k, l, p, t, hit, off, pass;

    mark = (ed_u8 *)ed_calloc((size_t)w->nv + 1, 1);
    fm = (ed_u8 *)ed_calloc((size_t)ms->nanl + 1, 1);
    for (i = 0; i < n; i++)
        mark[ms->vmap[v[i]]] = 1;
    /* the faces and lines that end at them, where they are and where
       they will be */
    area_init(&a, c);
    for (p = 0, k = 0, off = 0; p < ms->nanl; p++, k = l, off = j) {
        for (l = k, j = off; l < k + ms->anl[p]; l++)
            j += ms->alen[l];
        for (i = off, hit = 0; i < j; i++)
            hit |= mark[ms->aidx[i]];
        if (!hit)
            continue;
        fm[p] = 1;
        for (i = off; i < j; i++)
            area_add(&a, w->v[ms->aidx[i]]);
    }
    for (pass = 0; pass < 2; pass++) {
        for (i = 0; i < w->ne; i++)
            if (mark[w->e[2 * i]] | mark[w->e[2 * i + 1]]) {
                area_add(&a, w->v[w->e[2 * i]]);
                area_add(&a, w->v[w->e[2 * i + 1]]);
            }
        for (i = 0; i < ms->nhid; i++)
            if (mark[ms->hid[i]] | mark[ms->hid[i ^ 1]])
                area_add(&a, w->v[ms->hid[i]]);
        for (i = 0; i < ms->nsel; i++)
            if (mark[ms->sel[i]] | mark[ms->sel[i ^ 1]])
                area_add(&a, w->v[ms->sel[i]]);
        if (pass == 0)
            for (i = 0; i < n; i++) {
                t = ms->vmap[v[i]];
                w->v[t] = ed_m4_point(&ms->am, ED_GVP(m->as, v[i])->p);
                area_add(&a, w->v[t]);
            }
    }
    /* the planes and boxes that moved along */
    for (p = 0, k = 0, off = 0; p < ms->nanl; p++) {
        if (fm[p]) {
            pl = ms->apl + 4 * p;
            t = ms->aidx[off];
            pl[3] = pl[0] * w->v[t].x + pl[1] * w->v[t].y +
                    pl[2] * w->v[t].z;
        }
        for (l = 0; l < ms->anl[p]; l++)
            off += ms->alen[k++];
    }
    ed_box_clear(&w->box);
    for (i = 0; i < w->nv; i++)
        ed_box_add(&w->box, w->v[i]);
    for (p = 0; p < w->np; p++) {
        ed_wpart *q = &w->part[p];

        for (i = q->first, hit = 0; i < q->first + q->ne && !hit; i++)
            hit = mark[w->e[2 * i]] | mark[w->e[2 * i + 1]];
        if (!hit)
            continue;
        ed_box_clear(&q->box);
        for (i = q->first; i < q->first + q->ne; i++) {
            ed_box_add(&q->box, w->v[w->e[2 * i]]);
            ed_box_add(&q->box, w->v[w->e[2 * i + 1]]);
        }
    }
    new_key(ms);
    ed_free(mark);
    ed_free(fm);
    /* the active set's dimensions go along: where, is not told */
    for (i = 0; i < ms->ndm; i++)
        if (ms->dmh[i] != 0 && ed_g_alive(m->as, ED_GX, ms->dmh[i])) {
            ms->dmp[3 * i] = ed_m4_point(&ms->am, ed_g_dimend(m->as,
                                         ms->dmh[i], 0));
            ms->dmp[3 * i + 1] = ed_m4_point(&ms->am, ed_g_dimend(m->as,
                                             ms->dmh[i], 1));
        }
    if (ms->ndm != 0)
        return 0;
    return area_rect(&a, r);
}

/* Everything a snapshot draws, as numbers that stand for what it is and
   where: two snapshots are compared by them, in any order. */
typedef struct {
    ed_u32 *h;
    int    *at, *len;           /* its points: indices from here */
    const int **idx;
    int     n, cap;
} items;

static ed_u32 mix(ed_u32 h, ed_u32 w)
{
    h ^= w;
    h += h << 10;
    return h ^ (h >> 6);
}

static ed_u32 mix3(ed_u32 h, const double *p)
{
    ed_u32 w[6];
    int i;

    memcpy(w, p, sizeof w);
    for (i = 0; i < 6; i++)
        h = mix(h, w[i]);
    return h;
}

static void item(items *t, ed_u32 h, const int *idx, int at, int len)
{
    if (t->n == t->cap) {
        t->cap = t->cap ? 2 * t->cap : 1024;
        t->h = (ed_u32 *)ed_realloc(t->h, (size_t)t->cap * sizeof(ed_u32));
        t->at = (int *)ed_realloc(t->at, (size_t)t->cap * sizeof(int));
        t->len = (int *)ed_realloc(t->len, (size_t)t->cap * sizeof(int));
        t->idx = (const int **)ed_realloc((void *)t->idx, (size_t)t->cap *
                                          sizeof(int *));
    }
    h += h << 3;
    h ^= h >> 11;
    t->h[t->n] = h;
    t->idx[t->n] = idx;
    t->at[t->n] = at;
    t->len[t->n++] = len;
}

static void pairs(items *t, const ed_u32 *vh, const int *e, int n,
                  ed_u32 kind)
{
    int i;

    for (i = 0; i + 1 < n; i += 2)
        item(t, mix(mix(kind, vh[e[i]]), vh[e[i + 1]]), e, i, 2);
}

static void polys(items *t, const ed_msnap *ms, const ed_u32 *vh,
                  const ed_pbatch *pb, ed_u32 kind)
{
    int p, l, i, k = 0, off = 0, o0;
    ed_u32 h;

    for (p = 0; p < pb->np; p++) {
        o0 = off;
        h = kind;
        if (pb->cls != NULL) {
            h = mix(h, pb->cls[p]);
            h = mix(h, (ed_u32)pb->mrgb[2 * p]);
            h = mix(h, (ed_u32)pb->mrgb[2 * p + 1]);
        }
        for (l = 0; l < pb->nloop[p]; l++, k++) {
            h = mix(h, (ed_u32)pb->llen[k]);
            for (i = 0; i < pb->llen[k]; i++, off++) {
                h = mix(h, vh[pb->idx[off]]);
                if (pb->cls != NULL && (pb->cls[p] & ED_FC_SMOOTH))
                    h = mix3(h, ms->anrm + 3 * off);
            }
        }
        item(t, h, pb->idx, o0, off - o0);
    }
}

static void list(items *t, const ed_msnap *ms)
{
    ed_u32 *vh = (ed_u32 *)ed_malloc((size_t)(ms->mesh.nv + 1) *
                                     sizeof(ed_u32));
    double p[3];
    int i;

    for (i = 0; i < ms->mesh.nv; i++) {
        p[0] = ms->mesh.v[i].x;
        p[1] = ms->mesh.v[i].y;
        p[2] = ms->mesh.v[i].z;
        vh[i] = mix3(0x9E3779B9UL, p);
    }
    polys(t, ms, vh, &ms->allf, 1);
    polys(t, ms, vh, &ms->faces, 2);
    pairs(t, vh, ms->mesh.e, 2 * ms->mesh.ne, 3);
    pairs(t, vh, ms->sel, ms->nsel, 4);
    pairs(t, vh, ms->hid, ms->nhid, 5);
    pairs(t, vh, ms->dim, ms->ndim, 6);
    for (i = 0; i < ms->npe; i++)
        item(t, mix(mix(mix(7, vh[ms->pe[2 * i]]), vh[ms->pe[2 * i + 1]]),
                    ms->pc[i]), ms->pe, 2 * i, 2);
    ed_free(vh);
}

static void item_area(area *a, const items *t, int i, const ed_v3 *v)
{
    int k;

    for (k = 0; k < t->len[i]; k++)
        area_add(a, v[t->idx[i][t->at[i] + k]]);
}

static void items_free(items *t)
{
    ed_free(t->h);
    ed_free(t->at);
    ed_free(t->len);
    ed_free((void *)t->idx);
}

static int same_guides(const ed_msnap *a, const ed_msnap *b)
{
    return a->ngv == b->ngv && a->ngl == b->ngl && a->ngs == b->ngs &&
           (a->ngv == 0 ||
            (memcmp(a->gv, b->gv, (size_t)a->ngv * sizeof(ed_v3)) == 0 &&
             (a->ngl == 0 || memcmp(a->gl, b->gl, (size_t)a->ngl *
                                    sizeof(int)) == 0) &&
             (a->ngs == 0 || memcmp(a->gs, b->gs, (size_t)a->ngs *
                                    sizeof(int)) == 0)));
}

int ed_ms_diff(const ed_msnap *a, const ed_msnap *b, const ed_camera *c,
               int *r)
{
    items ia, ib;
    area ar;
    int *tab, size = 64, i, k, lo, ea, eb;

    if (!same_guides(a, b))             /* they go across the view */
        return 0;
    if (a->cut || b->cut || a->nsv != b->nsv ||
        (a->nsv != 0 && memcmp(a->sv, b->sv, (size_t)a->nsv *
                               sizeof(ed_v3)) != 0) ||
        a->nsl[1] != b->nsl[1] || a->nsl[2] != b->nsl[2])
        return 0;                       /* a cut, a frame: all of it */
    if (a->ndm != 0 || b->ndm != 0)     /* their texts turn with it */
        return 0;
    memset(&ia, 0, sizeof ia);
    memset(&ib, 0, sizeof ib);
    list(&ia, a);
    list(&ib, b);
    /* most of it is the same from the front and from the back */
    for (lo = 0; lo < ia.n && lo < ib.n && ia.h[lo] == ib.h[lo]; lo++)
        ;
    for (ea = ia.n, eb = ib.n; ea > lo && eb > lo &&
         ia.h[ea - 1] == ib.h[eb - 1]; ea--, eb--)
        ;
    /* between, the old ones go into a table (open addressing; a slot
       holds the index + 1, -1 one that was found) */
    while (size < 2 * (ea - lo))
        size *= 2;
    tab = (int *)ed_calloc((size_t)size, sizeof(int));
    for (i = lo; i < ea; i++) {
        for (k = (int)(ia.h[i] & (ed_u32)(size - 1)); tab[k] != 0;
             k = (k + 1) & (size - 1))
            ;
        tab[k] = i + 1;
    }
    area_init(&ar, c);
    for (i = lo; i < eb && !ar.bad; i++) {
        for (k = (int)(ib.h[i] & (ed_u32)(size - 1)); tab[k] != 0;
             k = (k + 1) & (size - 1))
            if (tab[k] > 0 && ia.h[tab[k] - 1] == ib.h[i])
                break;
        if (tab[k] != 0)
            tab[k] = -1;
        else
            item_area(&ar, &ib, i, b->mesh.v);
    }
    for (k = 0; k < size && !ar.bad; k++)
        if (tab[k] > 0)
            item_area(&ar, &ia, tab[k] - 1, a->mesh.v);
    ed_free(tab);
    items_free(&ia);
    items_free(&ib);
    return area_rect(&ar, r);
}

void ed_ms_attach(ed_msnap *ms, ed_scene *scn, int show_hidden)
{
    int k = 0;

    ed_scn_set_mesh(scn, &ms->mesh);
    scn->mkey = ms->key;
    scn->ef = ms->ef;
    scn->xb[k++] = &ms->dimb;
    scn->xb[k++] = &ms->cutb;
    scn->xb[k++] = &ms->sectb[0];
    scn->xb[k++] = &ms->sectb[1];
    scn->xb[k++] = &ms->sectb[2];
    scn->xb[k++] = &ms->profb[1];
    scn->xb[k++] = &ms->guib;
    scn->xb[k++] = &ms->profb[0];
    scn->xb[k++] = &ms->gselb;
    scn->xb[k++] = &ms->dmb[1];
    scn->xb[k++] = &ms->dmb[0];
    scn->xb[k++] = &ms->selb;
    scn->xb[k++] = &ms->dmb[2];
    scn->xb[k++] = &ms->profb[2];
    if (show_hidden)
        scn->xb[k++] = &ms->hidb;
    scn->nxb = k;
}

void ed_ms_cut_infer(const ed_msnap *ms, const ed_model *m,
                     ed_icache *ic)
{
    ic->cv = NULL;
    ic->cs = ic->kidx = ic->klen = ic->knl = NULL;
    ic->ncs = ic->nk = 0;
    ic->tow = ic->tos = NULL;
    if (ms == NULL || !ms->cut)
        return;
    ic->cv = ms->mesh.v;
    ic->cs = ms->cs;
    ic->ncs = ms->ncs;
    ic->kidx = ms->kidx;
    ic->klen = ms->klen;
    ic->knl = ms->knl;
    ic->nk = ms->nknl;
    ic->cpl = ms->cpl;
    if (m->npath > 0) {
        ic->tow = &m->axf;
        ic->tos = &m->iaxf;
    }
}
