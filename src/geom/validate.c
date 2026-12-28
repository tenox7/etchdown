/*
 * validate.c - check the invariants of ARCHITECTURE 4.3:
 *   1. no two vertices closer than the tolerance;
 *   2. no edge passes a vertex it doesn't end at, and no two edges meet
 *      except at a shared vertex;
 *   3. every face is planar;
 *   4. loops are closed and simple; the outer loop runs counterclockwise
 *      about the normal, inner loops clockwise and inside it (they may
 *      touch it at a vertex); a face uses an edge at most once; two
 *      coplanar faces on an edge lie on opposite sides of it;
 *   5. disk and radial cycles agree with the loops.
 * Distances use half the merge tolerance, so geometry that welding
 * keeps one tolerance apart has room to spare.
 */
#include <math.h>
#include <string.h>
#include <stdarg.h>
#include "port/ed_port.h"
#include "math/seg.h"
#include "geom/gops.h"

#define GV(h) ED_GVP(s, h)
#define GE(h) ED_GEP(s, h)
#define GC(h) ED_GCP(s, h)
#define GL(h) ED_GLP(s, h)
#define GF(h) ED_GFP(s, h)

/* A uniform grid over the vertices and edges, so that the checks of
   one entity against all others (vv_ok, ve_ok, ee_ok) look only near
   it: without it they are quadratic, and an import of 20000 triangles
   takes seconds. */
#define GRID_MIN   256          /* entities: fewer, no grid */
#define GRID_SPAN  512          /* cells an edge may fill; more: "big" */

typedef struct {
    double lo[3], h;            /* the corner, the cell size */
    int    g[3];                /* cells per axis */
    int   *vs, *vi;             /* per cell: its vertices (start, items) */
    int   *es, *ei;             /* per cell: its edges */
    int   *big, nbig;           /* edges in too many cells: always */
    int   *seen, ser;           /* per edge: checked in this query */
} vgrid;

typedef struct {
    ed_eset *s;
    char    *msg;
    int      msz;
    int     *mark;                  /* scratch, per vertex */
    int      serial;
    vgrid   *G;                     /* NULL: check against all */
} vctx;

static int bad(vctx *V, const char *fmt, ...)
{
    va_list ap;

    if (V->msg != NULL && V->msz > 0) {
        va_start(ap, fmt);
        ed_vsnprintf(V->msg, (size_t)V->msz, fmt, ap);
        va_end(ap);
    }
    return 1;
}

static int alive(const ed_eset *s, int k, ed_h h)
{
    return ed_g_alive(s, k, h);
}

/* ---- topology ------------------------------------------------------- */

static int topo_counts(vctx *V)
{
    ed_eset *s = V->s;
    int k, h, n;

    for (k = 0; k < ED_GKINDS; k++) {
        for (n = 0, h = 1; h < ED_GN(s, k); h++)
            n += alive(s, k, (ed_h)h);
        if (n != s->p[k].live)
            return bad(V, "kind %d: %d alive, count says %d", k, n,
                       s->p[k].live);
    }
    return 0;
}

static int topo_verts(vctx *V, const int *deg)
{
    ed_eset *s = V->s;
    ed_h v, e0, e, en;
    int n, nv = ED_GN(s, ED_GV), ne = ED_GN(s, ED_GE), sd;

    for (v = 1; (int)v < nv; v++) {
        if (!alive(s, ED_GV, v))
            continue;
        e0 = GV(v)->e;
        if (e0 == 0) {
            if (deg[v] != 0)
                return bad(V, "vertex %u: no disk but %d edges", v, deg[v]);
            continue;
        }
        n = 0;
        e = e0;
        do {
            if (!alive(s, ED_GE, e) ||
                (GE(e)->v[0] != v && GE(e)->v[1] != v))
                return bad(V, "vertex %u: disk has a bad edge %u", v, e);
            sd = GE(e)->v[0] == v ? 0 : 1;
            en = GE(e)->dn[sd];
            if (!alive(s, ED_GE, en) ||
                GE(en)->dp[GE(en)->v[0] == v ? 0 : 1] != e)
                return bad(V, "vertex %u: disk links broken at %u", v, e);
            e = en;
            if (++n > ne)
                return bad(V, "vertex %u: disk cycle does not close", v);
        } while (e != e0);
        if (n != deg[v])
            return bad(V, "vertex %u: disk has %d of %d edges", v, n,
                       deg[v]);
    }
    return 0;
}

static int topo_edges(vctx *V, const int *nco)
{
    ed_eset *s = V->s;
    ed_h e, c0, c, v, e2, e0;
    int n, ne = ED_GN(s, ED_GE), nc = ED_GN(s, ED_GC);

    for (e = 1; (int)e < ne; e++) {
        if (!alive(s, ED_GE, e))
            continue;
        if (GE(e)->v[0] == GE(e)->v[1] || !alive(s, ED_GV, GE(e)->v[0]) ||
            !alive(s, ED_GV, GE(e)->v[1]))
            return bad(V, "edge %u: bad vertices", e);
        if (GE(e)->cu != 0 && !alive(s, ED_GU, GE(e)->cu))
            return bad(V, "edge %u: dead curve %u", e, GE(e)->cu);
        n = 0;
        c0 = c = GE(e)->c;
        if (c0 != 0) {
            do {
                if (!alive(s, ED_GC, c) || GC(c)->e != e ||
                    GC(GC(c)->rn)->rp != c)
                    return bad(V, "edge %u: radial cycle broken", e);
                c = GC(c)->rn;
                if (++n > nc)
                    return bad(V, "edge %u: radial cycle open", e);
            } while (c != c0);
        }
        if (n != nco[e])
            return bad(V, "edge %u: radial has %d of %d coedges", e, n,
                       nco[e]);
        /* no second edge between the same two vertices */
        v = GE(e)->v[0];
        e0 = e2 = GV(v)->e;
        do {
            if (e2 != e && ed_g_other(s, e2, v) == GE(e)->v[1])
                return bad(V, "edges %u and %u join the same vertices", e,
                           e2);
            e2 = ed_g_dnext(s, e2, v);
        } while (e2 != e0);
    }
    return 0;
}

static int topo_loops(vctx *V, const int *nlc, const int *nfl)
{
    ed_eset *s = V->s;
    ed_h c, l, f, c0, l0, v;
    int n, nl = ED_GN(s, ED_GL), nf = ED_GN(s, ED_GF);
    int nc = ED_GN(s, ED_GC);

    for (c = 1; (int)c < nc; c++) {
        if (!alive(s, ED_GC, c))
            continue;
        if (!alive(s, ED_GL, GC(c)->l) || !alive(s, ED_GE, GC(c)->e) ||
            !alive(s, ED_GC, GC(c)->n) || GC(GC(c)->n)->p != c ||
            ed_g_cto(s, c) != ed_g_cfrom(s, GC(c)->n))
            return bad(V, "coedge %u: loop links broken", c);
    }
    for (l = 1; (int)l < nl; l++) {
        if (!alive(s, ED_GL, l))
            continue;
        if (!alive(s, ED_GF, GL(l)->f))
            return bad(V, "loop %u: no face", l);
        V->serial++;
        n = 0;
        c0 = c = GL(l)->c;
        do {
            if (GC(c)->l != l)
                return bad(V, "loop %u: coedge %u is not its own", l, c);
            v = ed_g_cfrom(s, c);
            if (V->mark[v] == V->serial)
                return bad(V, "loop %u: not simple at vertex %u", l, v);
            V->mark[v] = V->serial;
            c = GC(c)->n;
            if (++n > nc)
                return bad(V, "loop %u: does not close", l);
        } while (c != c0);
        if (n < 3 || n != nlc[l])
            return bad(V, "loop %u: %d coedges (%d own it)", l, n, nlc[l]);
    }
    for (f = 1; (int)f < nf; f++) {
        if (!alive(s, ED_GF, f))
            continue;
        n = 0;
        for (l0 = l = GF(f)->l; l != 0; l = GL(l)->n) {
            if (!alive(s, ED_GL, l) || GL(l)->f != f ||
                ((GL(l)->fl & ED_L_OUTER) != 0) != (l == l0))
                return bad(V, "face %u: loop list broken", f);
            if (++n > nl)
                return bad(V, "face %u: loop list does not end", f);
        }
        if (n == 0 || n != nfl[f])
            return bad(V, "face %u: %d loops (%d own it)", f, n, nfl[f]);
    }
    return 0;
}

static int topo(vctx *V)
{
    ed_eset *s = V->s;
    int *deg, *nco, *nlc, *nfl, r, h;

    if (topo_counts(V))
        return 1;
    deg = (int *)ed_calloc((size_t)ED_GN(s, ED_GV) + 1, sizeof(int));
    nco = (int *)ed_calloc((size_t)ED_GN(s, ED_GE) + 1, sizeof(int));
    nlc = (int *)ed_calloc((size_t)ED_GN(s, ED_GL) + 1, sizeof(int));
    nfl = (int *)ed_calloc((size_t)ED_GN(s, ED_GF) + 1, sizeof(int));
    for (h = 1; h < ED_GN(s, ED_GE); h++)
        if (alive(s, ED_GE, (ed_h)h)) {
            deg[GE(h)->v[0]]++;
            deg[GE(h)->v[1]]++;
        }
    for (h = 1; h < ED_GN(s, ED_GC); h++)
        if (alive(s, ED_GC, (ed_h)h)) {
            if (alive(s, ED_GE, GC(h)->e))
                nco[GC(h)->e]++;
            if (alive(s, ED_GL, GC(h)->l))
                nlc[GC(h)->l]++;
        }
    for (h = 1; h < ED_GN(s, ED_GL); h++)
        if (alive(s, ED_GL, (ed_h)h) && alive(s, ED_GF, GL(h)->f))
            nfl[GL(h)->f]++;
    r = topo_verts(V, deg) || topo_edges(V, nco) || topo_loops(V, nlc, nfl);
    ed_free(deg);
    ed_free(nco);
    ed_free(nlc);
    ed_free(nfl);
    return r;
}

/* ---- faces ---------------------------------------------------------- */

static double cmp(ed_v3 p, int i)
{
    return i == 0 ? p.x : (i == 1 ? p.y : p.z);
}

/* Newell normal of a loop (not unit). */
static ed_v3 lnormal(ed_eset *s, ed_h l)
{
    ed_h c0 = GL(l)->c, c = c0;
    ed_v3 n = ed_v3_make(0.0, 0.0, 0.0), o, a, b;

    o = GV(ed_g_cfrom(s, c0))->p;
    do {
        a = ed_v3_sub(GV(ed_g_cfrom(s, c))->p, o);
        b = ed_v3_sub(GV(ed_g_cto(s, c))->p, o);
        n = ed_v3_add(n, ed_v3_cross(a, b));
        c = GC(c)->n;
    } while (c != c0);
    return n;
}

/* Is vertex q (projected along axis ax) inside loop l? */
static int lhas(ed_eset *s, ed_h l, ed_v3 q, int ax)
{
    ed_h c0 = GL(l)->c, c = c0;
    int u = (ax + 1) % 3, w = (ax + 2) % 3, in = 0;
    double ay, by, ax_, bx_, x, qy = cmp(q, w), qx = cmp(q, u);
    ed_v3 a, b;

    do {
        a = GV(ed_g_cfrom(s, c))->p;
        b = GV(ed_g_cto(s, c))->p;
        ay = cmp(a, w);
        by = cmp(b, w);
        if ((ay > qy) != (by > qy)) {
            ax_ = cmp(a, u);
            bx_ = cmp(b, u);
            x = ax_ + (qy - ay) * (bx_ - ax_) / (by - ay);
            if (x > qx)
                in ^= 1;
        }
        c = GC(c)->n;
    } while (c != c0);
    return in;
}

static int on_loop(ed_eset *s, ed_h l, ed_h v)
{
    ed_h c0 = GL(l)->c, c = c0;

    do {
        if (ed_g_cfrom(s, c) == v)
            return 1;
        c = GC(c)->n;
    } while (c != c0);
    return 0;
}

static int face_ok(vctx *V, ed_h f, int *emk, int ser)
{
    ed_eset *s = V->s;
    ed_h l, l0, c0, c, v;
    ed_v3 n = GF(f)->pl.n;
    double an = fabs(n.x), ax2;
    int ax = 0;

    if (fabs(ed_v3_len(n) - 1.0) > 1e-9)
        return bad(V, "face %u: normal is not unit", f);
    if (fabs(n.y) > an) {
        an = fabs(n.y);
        ax = 1;
    }
    ax2 = fabs(n.z);
    if (ax2 > an)
        ax = 2;
    l0 = GF(f)->l;
    for (l = l0; l != 0; l = GL(l)->n) {
        c0 = c = GL(l)->c;
        do {
            v = ed_g_cfrom(s, c);
            if (fabs(ed_plane_dist(&GF(f)->pl, GV(v)->p)) >= s->tol)
                return bad(V, "face %u: vertex %u off its plane by %g", f,
                           v, ed_plane_dist(&GF(f)->pl, GV(v)->p));
            if (emk[GC(c)->e] == ser)
                return bad(V, "face %u: uses edge %u twice", f, GC(c)->e);
            emk[GC(c)->e] = ser;
            c = GC(c)->n;
        } while (c != c0);
        if ((ed_v3_dot(lnormal(s, l), n) > 0.0) != (l == l0))
            return bad(V, "face %u: loop %u runs the wrong way", f, l);
        if (l == l0)
            continue;
        /* an inner loop lies inside the outer one */
        c0 = c = GL(l)->c;
        do {
            v = ed_g_cfrom(s, c);
            if (!on_loop(s, l0, v)) {
                if (!lhas(s, l0, GV(v)->p, ax))
                    return bad(V, "face %u: hole %u outside", f, l);
                break;
            }
            c = GC(c)->n;
        } while (c != c0);
    }
    return 0;
}

/* Two coplanar faces on one edge must lie on opposite sides of it. */
static int sides_ok(vctx *V, ed_h e)
{
    ed_eset *s = V->s;
    ed_h c0 = GE(e)->c, c, d, f, g;
    ed_v3 nf, ng;
    int sf, sg;

    if (c0 == 0 || GC(c0)->rn == c0)
        return 0;
    c = c0;
    do {
        f = ed_g_cface(s, c);
        nf = GF(f)->pl.n;
        for (d = GC(c)->rn; d != c0; d = GC(d)->rn) {
            g = ed_g_cface(s, d);
            ng = GF(g)->pl.n;
            if (1.0 - fabs(ed_v3_dot(nf, ng)) > 1e-9 ||
                fabs(ed_plane_dist(&GF(f)->pl, GV(ed_g_cfrom(s,
                    GL(GF(g)->l)->c))->p)) >= s->tol)
                continue;
            sf = (GC(c)->fl & ED_C_REV) ? -1 : 1;
            sg = ((GC(d)->fl & ED_C_REV) ? -1 : 1) *
                 (ed_v3_dot(nf, ng) > 0.0 ? 1 : -1);
            if (sf == sg)
                return bad(V, "faces %u and %u overlap at edge %u", f, g, e);
        }
        c = GC(c)->rn;
    } while (c != c0);
    return 0;
}

/* ---- distances ------------------------------------------------------ */

/* ---- the grid --------------------------------------------------------- */

static int cell1(const vgrid *G, int ax, double x)
{
    double t = (x - G->lo[ax]) / G->h;

    if (t < 0.0)
        return 0;
    if (t >= (double)G->g[ax])
        return G->g[ax] - 1;
    return (int)t;
}

/* the cells of the box a..b grown by r */
static void range(const vgrid *G, ed_v3 a, ed_v3 b, double r, int *lo,
                  int *hi)
{
    double pa[3], pb[3];
    int k;

    pa[0] = ED_MIN(a.x, b.x) - r;
    pa[1] = ED_MIN(a.y, b.y) - r;
    pa[2] = ED_MIN(a.z, b.z) - r;
    pb[0] = ED_MAX(a.x, b.x) + r;
    pb[1] = ED_MAX(a.y, b.y) + r;
    pb[2] = ED_MAX(a.z, b.z) + r;
    for (k = 0; k < 3; k++) {
        lo[k] = cell1(G, k, pa[k]);
        hi[k] = cell1(G, k, pb[k]);
    }
}

#define CELL(G, x, y, z) (((z) * (G)->g[1] + (y)) * (G)->g[0] + (x))

/* fill: 0 counts into st, 1 puts the items */
static void put(vgrid *G, int *st, int *it, int item, const int *lo,
                const int *hi, int fill)
{
    int x, y, z, c;

    for (z = lo[2]; z <= hi[2]; z++)
        for (y = lo[1]; y <= hi[1]; y++)
            for (x = lo[0]; x <= hi[0]; x++) {
                c = CELL(G, x, y, z);
                if (fill)
                    it[st[c]++] = item;
                else
                    st[c + 1]++;
            }
}

int ed_g_nogrid;

static vgrid *grid_make(ed_eset *s, double r)
{
    vgrid *G;
    ed_v3 lo = { 0.0, 0.0, 0.0 }, hi = { 0.0, 0.0, 0.0 }, p;
    double ext, e[3], cb;
    int nv = ED_GN(s, ED_GV), ne = ED_GN(s, ED_GE), n = 0, i, k, nc;
    int clo[3], chi[3], pass, *tmp, any = 0;

    for (i = 1; i < nv; i++)
        if (alive(s, ED_GV, (ed_h)i)) {
            p = GV(i)->p;
            if (!any++) {
                lo = hi = p;
            } else {
                lo.x = ED_MIN(lo.x, p.x);
                lo.y = ED_MIN(lo.y, p.y);
                lo.z = ED_MIN(lo.z, p.z);
                hi.x = ED_MAX(hi.x, p.x);
                hi.y = ED_MAX(hi.y, p.y);
                hi.z = ED_MAX(hi.z, p.z);
            }
            n++;
        }
    if (ed_g_nogrid || n + ed_g_count(s, ED_GE) < GRID_MIN)
        return NULL;
    G = (vgrid *)ed_calloc(1, sizeof(vgrid));
    e[0] = hi.x - lo.x;
    e[1] = hi.y - lo.y;
    e[2] = hi.z - lo.z;
    ext = ED_MAX(e[0], ED_MAX(e[1], e[2]));
    cb = pow((double)(n > 1 ? n : 1), 1.0 / 3.0);
    G->h = ext / (1.5 * cb + 1.0);
    if (G->h < 4.0 * r)
        G->h = 4.0 * r;
    G->lo[0] = lo.x;
    G->lo[1] = lo.y;
    G->lo[2] = lo.z;
    for (k = 0, nc = 1; k < 3; k++) {
        G->g[k] = (int)(e[k] / G->h) + 1;
        if (G->g[k] > 256)
            G->g[k] = 256;
        nc *= G->g[k];
    }
    G->vs = (int *)ed_calloc((size_t)nc + 1, sizeof(int));
    G->es = (int *)ed_calloc((size_t)nc + 1, sizeof(int));
    G->big = (int *)ed_malloc((size_t)ne * sizeof(int));
    G->seen = (int *)ed_calloc((size_t)ne + 1, sizeof(int));
    for (pass = 0; pass < 2; pass++) {
        if (pass == 1) {
            for (i = 0; i < nc; i++) {
                G->vs[i + 1] += G->vs[i];
                G->es[i + 1] += G->es[i];
            }
            G->vi = (int *)ed_malloc((size_t)G->vs[nc] * sizeof(int) + 1);
            G->ei = (int *)ed_malloc((size_t)G->es[nc] * sizeof(int) + 1);
            /* starts as cursors; put back after */
        }
        for (i = 1; i < nv; i++)
            if (alive(s, ED_GV, (ed_h)i)) {
                range(G, GV(i)->p, GV(i)->p, 0.0, clo, chi);
                put(G, G->vs, G->vi, i, clo, chi, pass);
            }
        G->nbig = 0;
        for (i = 1; i < ne; i++)
            if (alive(s, ED_GE, (ed_h)i)) {
                range(G, GV(GE(i)->v[0])->p, GV(GE(i)->v[1])->p, r, clo,
                      chi);
                if ((double)(chi[0] - clo[0] + 1) * (chi[1] - clo[1] + 1) *
                    (chi[2] - clo[2] + 1) > GRID_SPAN)
                    G->big[G->nbig++] = i;
                else
                    put(G, G->es, G->ei, i, clo, chi, pass);
            }
    }
    /* the cursors stopped at each cell's end: shift them back */
    tmp = G->vs;
    for (i = nc; i > 0; i--)
        tmp[i] = tmp[i - 1];
    tmp[0] = 0;
    tmp = G->es;
    for (i = nc; i > 0; i--)
        tmp[i] = tmp[i - 1];
    tmp[0] = 0;
    return G;
}

static void grid_free(vgrid *G)
{
    if (G == NULL)
        return;
    ed_free(G->vs);
    ed_free(G->vi);
    ed_free(G->es);
    ed_free(G->ei);
    ed_free(G->big);
    ed_free(G->seen);
    ed_free(G);
}

/* the candidates near box a..b (grown by r): vertices into *pv, edges
   (each once, the big ones too) into *pe; counts returned through nv,
   ne.  The lists are V's scratch, grown as needed. */
static int *cv, *ce, ccv, cce;

static void near(vctx *V, ed_v3 a, ed_v3 b, double r, int want_v,
                 int want_e, int *nv, int *ne)
{
    vgrid *G = V->G;
    int lo[3], hi[3], x, y, z, c, i, e;

    *nv = *ne = 0;
    range(G, a, b, r, lo, hi);
    G->ser++;
    for (z = lo[2]; z <= hi[2]; z++)
        for (y = lo[1]; y <= hi[1]; y++)
            for (x = lo[0]; x <= hi[0]; x++) {
                c = CELL(G, x, y, z);
                for (i = G->vs[c]; want_v && i < G->vs[c + 1]; i++) {
                    if (*nv == ccv) {
                        ccv = ccv ? 2 * ccv : 256;
                        cv = (int *)ed_realloc(cv, (size_t)ccv *
                                               sizeof(int));
                    }
                    cv[(*nv)++] = G->vi[i];
                }
                for (i = G->es[c]; want_e && i < G->es[c + 1]; i++) {
                    e = G->ei[i];
                    if (G->seen[e] == G->ser)
                        continue;
                    G->seen[e] = G->ser;
                    if (*ne == cce) {
                        cce = cce ? 2 * cce : 256;
                        ce = (int *)ed_realloc(ce, (size_t)cce *
                                               sizeof(int));
                    }
                    ce[(*ne)++] = e;
                }
            }
    for (i = 0; want_e && i < G->nbig; i++) {
        if (*ne == cce) {
            cce = cce ? 2 * cce : 256;
            ce = (int *)ed_realloc(ce, (size_t)cce * sizeof(int));
        }
        ce[(*ne)++] = G->big[i];
    }
}

/* the vertices (or edges) to look at: all, or those near */
#define FOR_V(V, a, b, r, i, j, n)                                       \
    if ((V)->G != NULL)                                                  \
        near(V, a, b, r, 1, 0, &n, &j);                                  \
    else                                                                 \
        n = ED_GN((V)->s, ED_GV) - 1;                                    \
    for (j = 0; j < n && ((i = (V)->G != NULL ? cv[j] : j + 1), 1); j++)
#define FOR_E(V, a, b, r, i, j, n)                                       \
    if ((V)->G != NULL)                                                  \
        near(V, a, b, r, 0, 1, &j, &n);                                  \
    else                                                                 \
        n = ED_GN((V)->s, ED_GE) - 1;                                    \
    for (j = 0; j < n && ((i = (V)->G != NULL ? ce[j] : j + 1), 1); j++)

static int vv_ok(vctx *V, ed_h v, double r)
{
    ed_eset *s = V->s;
    ed_v3 p = GV(v)->p, q;
    int i, j, n;

    FOR_V(V, p, p, r, i, j, n) {
        if ((ed_h)i == v || !alive(s, ED_GV, (ed_h)i))
            continue;
        q = GV(i)->p;
        if (fabs(q.x - p.x) < r && fabs(q.y - p.y) < r &&
            fabs(q.z - p.z) < r && ed_v3_dist(p, q) < r)
            return bad(V, "vertices %u and %u are %g apart", v, i,
                       ed_v3_dist(p, q));
    }
    return 0;
}

static int box(ed_v3 a, ed_v3 b, ed_v3 c, ed_v3 d, double r);

/* vertex v against every edge not at it (a moved vertex can land on an
   edge the operation never touched) */
static int ve_ok(vctx *V, ed_h v, double r)
{
    ed_eset *s = V->s;
    ed_v3 p = GV(v)->p, pa, pb;
    int i, j, n;

    FOR_E(V, p, p, r, i, j, n) {
        if (!alive(s, ED_GE, (ed_h)i) || GE(i)->v[0] == v ||
            GE(i)->v[1] == v)
            continue;
        pa = GV(GE(i)->v[0])->p;
        pb = GV(GE(i)->v[1])->p;
        if (box(pa, pb, p, p, r) && ed_seg_pt(pa, pb, p, NULL) < r)
            return bad(V, "vertex %u lies on edge %u", v, i);
    }
    return 0;
}

static int box(ed_v3 a, ed_v3 b, ed_v3 c, ed_v3 d, double r)
{
    return ED_MAX(a.x, b.x) + r >= ED_MIN(c.x, d.x) &&
           ED_MAX(c.x, d.x) + r >= ED_MIN(a.x, b.x) &&
           ED_MAX(a.y, b.y) + r >= ED_MIN(c.y, d.y) &&
           ED_MAX(c.y, d.y) + r >= ED_MIN(a.y, b.y) &&
           ED_MAX(a.z, b.z) + r >= ED_MIN(c.z, d.z) &&
           ED_MAX(c.z, d.z) + r >= ED_MIN(a.z, b.z);
}

/* edge e against every vertex not on it and every edge not touching it */
static int ee_ok(vctx *V, ed_h e, double r)
{
    ed_eset *s = V->s;
    ed_h a = GE(e)->v[0], b = GE(e)->v[1], x, y;
    ed_v3 pa = GV(a)->p, pb = GV(b)->p, p, q;
    int i, j, n;

    FOR_V(V, pa, pb, r, i, j, n) {
        if ((ed_h)i == a || (ed_h)i == b || !alive(s, ED_GV, (ed_h)i))
            continue;
        p = GV(i)->p;
        if (box(pa, pb, p, p, r) && ed_seg_pt(pa, pb, p, NULL) < r)
            return bad(V, "vertex %u lies on edge %u", i, e);
    }
    FOR_E(V, pa, pb, r, i, j, n) {
        if ((ed_h)i == e || !alive(s, ED_GE, (ed_h)i))
            continue;
        x = GE(i)->v[0];
        y = GE(i)->v[1];
        if (x == a || x == b || y == a || y == b)
            continue;
        p = GV(x)->p;
        q = GV(y)->p;
        if (box(pa, pb, p, q, r) &&
            ed_seg_seg(pa, pb, p, q, NULL, NULL) < r)
            return bad(V, "edges %u and %u cross", e, i);
    }
    return 0;
}

static int check(ed_eset *s, const ed_jrnl *j, char *msg, int msz)
{
    vctx V;
    int r = 0, i, k, n, *emk, ser = 0, nd;
    double rr = 0.5 * s->tol;
    ed_u8 *tv = NULL, *te = NULL, *tf = NULL;
    ed_h h;

    V.s = s;
    V.msg = msg;
    V.msz = msz;
    V.serial = 0;
    V.mark = (int *)ed_calloc((size_t)ED_GN(s, ED_GV) + 1, sizeof(int));
    V.G = NULL;
    if (msg != NULL && msz > 0)
        msg[0] = '\0';
    r = topo(&V);
    if (!r)
        V.G = grid_make(s, rr);
    if (j != NULL) {
        /* the entities the journal touched, and the faces of any
           touched loop or coedge */
        tv = (ed_u8 *)ed_calloc((size_t)ED_GN(s, ED_GV) + 1, 1);
        te = (ed_u8 *)ed_calloc((size_t)ED_GN(s, ED_GE) + 1, 1);
        tf = (ed_u8 *)ed_calloc((size_t)ED_GN(s, ED_GF) + 1, 1);
        for (i = 0; i < j->n; i++) {
            h = j->r[i].h;
            switch (j->r[i].kind) {
            case ED_GV:
                tv[h] = 1;
                break;
            case ED_GE:
                te[h] = 1;
                break;
            case ED_GC:
                if (alive(s, ED_GC, h))
                    tf[ed_g_cface(s, h)] = 1;
                break;
            case ED_GL:
                if (alive(s, ED_GL, h))
                    tf[GL(h)->f] = 1;
                break;
            case ED_GF:
                tf[h] = 1;
                break;
            }
        }
        /* a moved vertex moves its edges and bends its faces */
        n = ED_GN(s, ED_GV);
        for (k = 1; k < n; k++) {
            ed_h e0, e, c0, c;

            if (!tv[k] || !alive(s, ED_GV, (ed_h)k) || GV(k)->e == 0)
                continue;
            e0 = e = GV(k)->e;
            do {
                te[e] = 1;
                c0 = c = GE(e)->c;
                if (c0 != 0) {
                    do {
                        tf[ed_g_cface(s, c)] = 1;
                        c = GC(c)->rn;
                    } while (c != c0);
                }
                e = ed_g_dnext(s, e, (ed_h)k);
            } while (e != e0);
        }
    }
    /* a touched face can turn onto a neighbor about an edge the
       operation never touched: check every edge of a touched face */
    if (tf != NULL) {
        n = ED_GN(s, ED_GF);
        for (k = 1; k < n; k++) {
            ed_h l, c0, c;

            if (!tf[k] || !alive(s, ED_GF, (ed_h)k))
                continue;
            for (l = GF(k)->l; l != 0; l = GL(l)->n) {
                c0 = c = GL(l)->c;
                do {
                    te[GC(c)->e] = 1;
                    c = GC(c)->n;
                } while (c != c0);
            }
        }
    }
    emk = (int *)ed_calloc((size_t)ED_GN(s, ED_GE) + 1, sizeof(int));
    /* the shapes: faces flat and the right way round, edges and
       vertices apart; not in a mesh, which may have it otherwise */
    n = s->mesh ? 0 : ED_GN(s, ED_GF);
    for (k = 1; !r && k < n; k++)
        if (alive(s, ED_GF, (ed_h)k) && (tf == NULL || tf[k]))
            r = face_ok(&V, (ed_h)k, emk, ++ser);
    n = s->mesh ? 0 : ED_GN(s, ED_GE);
    for (k = 1; !r && k < n; k++)
        if (alive(s, ED_GE, (ed_h)k) && (te == NULL || te[k]))
            r = sides_ok(&V, (ed_h)k) || ee_ok(&V, (ed_h)k, rr);
    n = s->mesh ? 0 : ED_GN(s, ED_GV);
    for (k = 1; !r && k < n; k++)
        if (alive(s, ED_GV, (ed_h)k) && (tv == NULL || tv[k]))
            r = vv_ok(&V, (ed_h)k, rr) ||
                (tv != NULL && ve_ok(&V, (ed_h)k, rr));
    /* guides: a line's direction is a unit vector */
    n = ED_GN(s, ED_GG);
    for (k = 1; !r && k < n; k++)
        if (alive(s, ED_GG, (ed_h)k) && !(ED_GGP(s, k)->fl & ED_D_POINT) &&
            fabs(ed_v3_len(ED_GGP(s, k)->d) - 1.0) > 1e-9)
            r = bad(&V, "guide %d: direction not unit", k);
    /* dimensions: an end's vertex is alive, the numbers are numbers */
    n = ED_GN(s, ED_GX);
    for (k = 1; !r && k < n; k++) {
        const ed_gdim *x = ED_GXP(s, k);
        int i;

        if (!alive(s, ED_GX, (ed_h)k))
            continue;
        if (x->cu != 0 && ((int)x->cu >= ED_GN(s, ED_GU) ||
                           !alive(s, ED_GU, x->cu)))
            r = bad(&V, "dimension %d: of a dead curve", k);
        for (i = 0; !r && i < 2; i++)
            if (x->v[i] != 0 && ((int)x->v[i] >= ED_GN(s, ED_GV) ||
                                 !alive(s, ED_GV, x->v[i])))
                r = bad(&V, "dimension %d: an end on a dead vertex", k);
            else if (x->p[i].x - x->p[i].x != 0.0 ||
                     x->p[i].y - x->p[i].y != 0.0 ||
                     x->p[i].z - x->p[i].z != 0.0)
                r = bad(&V, "dimension %d: an end is not a point", k);
        if (!r && (x->off.x - x->off.x != 0.0 ||
                   x->off.y - x->off.y != 0.0 ||
                   x->off.z - x->off.z != 0.0))
            r = bad(&V, "dimension %d: the offset is not a vector", k);
    }
    /* section planes: the normal is a unit vector, one active at most */
    n = ED_GN(s, ED_GS);
    for (nd = 0, k = 1; !r && k < n; k++) {
        const ed_gsect *x = ED_GSP(s, k);

        if (!alive(s, ED_GS, (ed_h)k))
            continue;
        if (!(fabs(ed_v3_len(x->n) - 1.0) <= 1e-9) ||
            x->p.x - x->p.x != 0.0 || x->p.y - x->p.y != 0.0 ||
            x->p.z - x->p.z != 0.0)
            r = bad(&V, "section plane %d: not a plane", k);
        else if ((x->fl & ED_S_ACTIVE) && ++nd > 1)
            r = bad(&V, "section plane %d: a second active one", k);
    }
    /* the set's own record: one at most, its name ends */
    n = ED_GN(s, ED_GD);
    for (nd = 0, k = 1; !r && k < n; k++)
        if (alive(s, ED_GD, (ed_h)k)) {
            if (++nd > 1)
                r = bad(&V, "def %d: a second one", k);
            else if (memchr(ED_GDP(s, k)->name, '\0', ED_DEF_NAME) == NULL)
                r = bad(&V, "def %d: the name does not end", k);
        }
    /* tags: their names end */
    n = ED_GN(s, ED_GT);
    for (k = 1; !r && k < n; k++)
        if (alive(s, ED_GT, (ed_h)k) &&
            memchr(ED_GTP(s, k)->name, '\0', ED_DEF_NAME) == NULL)
            r = bad(&V, "tag %d: the name does not end", k);
    /* materials: their names end */
    n = ED_GN(s, ED_GM);
    for (k = 1; !r && k < n; k++)
        if (alive(s, ED_GM, (ed_h)k) &&
            memchr(ED_GMP(s, k)->name, '\0', ED_DEF_NAME) == NULL)
            r = bad(&V, "material %d: the name does not end", k);
    ed_free(emk);
    ed_free(tv);
    ed_free(te);
    ed_free(tf);
    grid_free(V.G);
    ed_free(V.mark);
    return r;
}

int ed_g_validate(ed_eset *s, char *msg, int msz)
{
    return check(s, NULL, msg, msz);
}

int ed_g_check(ed_eset *s, const ed_jrnl *j, char *msg, int msz)
{
    return check(s, j, msg, msz);
}
