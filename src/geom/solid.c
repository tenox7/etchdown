/*
 * solid.c - solids and their problems (see solid.h).
 *
 * First the inner faces: faces whose every edge is on 3 or more faces
 * (a wall left inside a box) unless at each such edge a face in its
 * plane that looks its way goes on (then it is part of the skin, and
 * the other faces there meet it), or sets of faces that together part a
 * solid in two (a floor and a wall left by a Ctrl push); and flaps:
 * faces whose every edge is on 3 or more faces or on this face alone
 * (a fin on a box).  Leaving
 * those out, each edge has its face count: 0 stray, 1 the border of a
 * hole, 2 good, 3 or more shared.  The faces joined by good edges make
 * shells.  A walk over each shell turns every face to agree with the
 * first one, across every good edge.  A closed shell must then face
 * out, or in where it sits inside an odd number of other closed shells
 * (a ray from it counts their crossings); an open shell goes with most
 * of its faces.  The faces that disagree are the reversed ones.  A
 * shell whose faces can't all agree has twisted edges: where the walk
 * met itself the wrong way.
 */
#include <math.h>
#include <string.h>
#include "port/ed_port.h"
#include "math/bbox.h"
#include "math/seg.h"
#include "geom/gops.h"
#include "geom/solid.h"

#define GE(h) ED_GEP(s, h)
#define GC(h) ED_GCP(s, h)
#define GL(h) ED_GLP(s, h)
#define GF(h) ED_GFP(s, h)

#define MAX_NEST 400    /* closed shells: past this, no hollows */

static int root(int *up, int i)
{
    while (up[i] != i) {
        up[i] = up[up[i]];
        i = up[i];
    }
    return i;
}

static void join(int *up, int a, int b)    /* the lowest handle leads */
{
    a = root(up, a);
    b = root(up, b);
    if (a < b)
        up[b] = a;
    else if (b < a)
        up[a] = b;
}

/* Does face f go on, at every edge on 3 or more faces, into a face in
   its plane that looks its way (the coedges run opposite ways)? */
static int skin(ed_eset *s, ed_h f, const int *fc)
{
    ed_h l, c0, c, d;
    const ed_plane *pf = &GF(f)->pl, *pg;
    int ok;

    for (l = GF(f)->l; l != 0; l = GL(l)->n) {
        c0 = c = GL(l)->c;
        do {
            if (fc[GC(c)->e] >= 3) {
                ok = 0;
                for (d = GC(c)->rn; d != c && !ok; d = GC(d)->rn) {
                    pg = &GF(ed_g_cface(s, d))->pl;
                    ok = ed_g_cface(s, d) != f &&
                         ed_v3_dot(pf->n, pg->n) > 1.0 - 1e-9 &&
                         fabs(pf->d - pg->d) < s->tol &&
                         (GC(c)->fl & ED_C_REV) != (GC(d)->fl & ED_C_REV);
                }
                if (!ok)
                    return 0;
            }
            c = GC(c)->n;
        } while (c != c0);
    }
    return 1;
}

/* Inner sets: faces with no edge on fewer than 2 faces and some edge
   on 3 or more, joined by edges on 2 faces.  A set is inner when no
   such edge leads out of it, and without it each of its other edges
   is on exactly 2 faces: it parts a solid, as a floor and a wall left
   inside by a Ctrl push do.  The outer faces of a part can pass that
   test too: a set must also lie inside the other faces (a ray from it
   crosses them an odd number of times). */
static void inner_sets(ed_eset *s, const int *fc, ed_u8 *inner, int ne,
                       int nf)
{
    int *up, i, f, a, b, k, n, any = 0;
    ed_u8 *cand, *rej;
    ed_h l, c, c0, c2;
    ed_v3 p, dir;
    double t;

    cand = (ed_u8 *)ed_calloc((size_t)nf + 1, 1);
    for (f = 1; f < nf; f++) {
        if (!ed_g_alive(s, ED_GF, (ed_h)f) || inner[f])
            continue;
        k = 0;
        for (l = GF(f)->l; l != 0 && k >= 0; l = GL(l)->n) {
            c0 = c = GL(l)->c;
            do {
                if (fc[GC(c)->e] < 2) {
                    k = -1;
                    break;
                }
                if (fc[GC(c)->e] >= 3)
                    k = 1;
                c = GC(c)->n;
            } while (c != c0);
        }
        if (k > 0 && skin(s, (ed_h)f, fc))
            k = 0;
        cand[f] = (ed_u8)(k > 0);
        any |= k > 0;
    }
    if (!any) {
        ed_free(cand);
        return;
    }
    up = (int *)ed_malloc(((size_t)nf + 1) * sizeof(int));
    rej = (ed_u8 *)ed_calloc((size_t)nf + 1, 1);
    for (f = 0; f < nf; f++)
        up[f] = f;
    for (i = 1; i < ne; i++)
        if (fc[i] == 2) {
            c = GE(i)->c;
            a = (int)ed_g_cface(s, c);
            b = (int)ed_g_cface(s, GC(c)->rn);
            if (cand[a] && cand[b])
                join(up, a, b);
        }
    for (i = 1; i < ne; i++) {
        if (fc[i] < 2)
            continue;
        c0 = c = GE(i)->c;
        do {
            a = (int)ed_g_cface(s, c);
            if (cand[a]) {
                n = 0;
                c2 = c;
                do {
                    b = (int)ed_g_cface(s, c2);
                    if (cand[b] && root(up, b) == root(up, a))
                        n++;
                    c2 = GC(c2)->rn;
                } while (c2 != c);
                if (fc[i] == 2 ? n != 2 : fc[i] - n != 2)
                    rej[root(up, a)] = 1;
            }
            c = GC(c)->rn;
        } while (c != c0);
    }
    dir = ed_v3_norm(ed_v3_make(0.4731, 0.3517, 0.8078));
    for (f = 1; f < nf; f++) {
        if (!cand[f] || root(up, f) != f || rej[f])
            continue;
        if (!ed_g_fsample(s, (ed_h)f, &p)) {
            rej[f] = 1;
            continue;
        }
        n = 0;
        for (k = 1; k < nf; k++)
            if (ed_g_alive(s, ED_GF, (ed_h)k) && !inner[k] &&
                !(cand[k] && root(up, k) == f) &&
                ed_plane_ray(&GF(k)->pl, p, dir, &t) && t > s->tol &&
                ed_g_fhas(s, (ed_h)k, ed_v3_add(p, ed_v3_scale(dir, t))))
                n++;
        rej[f] = (ed_u8)!(n & 1);
    }
    for (f = 1; f < nf; f++)
        if (cand[f] && !rej[root(up, f)])
            inner[f] = 1;
    ed_free(up);
    ed_free(cand);
    ed_free(rej);
}

static void add_issue(ed_sreport *r, int kind, int first, int n)
{
    if (r->n == r->cap) {
        r->cap = r->cap ? 2 * r->cap : 8;
        r->is = (ed_sissue *)ed_realloc(r->is, (size_t)r->cap *
                                        sizeof(ed_sissue));
    }
    r->is[r->n].kind = kind;
    r->is[r->n].first = first;
    r->is[r->n].n = n;
    r->n++;
}

/* the edges with mark 1, in runs joined at their vertices: an issue a
   run */
static void edge_runs(ed_eset *s, ed_u8 *mark, int kind, ed_sreport *r)
{
    ed_hvec st;
    int i, k, first;
    ed_h e, e2, v;

    memset(&st, 0, sizeof st);
    for (i = 1; i < ED_GN(s, ED_GE); i++) {
        if (mark[i] != 1)
            continue;
        first = r->hs.n;
        mark[i] = 2;
        ed_hv_push(&st, (ed_h)i);
        while (st.n > 0) {
            e = st.a[--st.n];
            ed_hv_push(&r->hs, e);
            for (k = 0; k < 2; k++) {
                v = GE(e)->v[k];
                for (e2 = ed_g_dnext(s, e, v); e2 != 0 && e2 != e;
                     e2 = ed_g_dnext(s, e2, v))
                    if (mark[e2] == 1) {
                        mark[e2] = 2;
                        ed_hv_push(&st, e2);
                    }
            }
        }
        add_issue(r, kind, first, r->hs.n - first);
    }
    ed_hv_free(&st);
}

/* ---- faces that cross ------------------------------------------------ */

/* Two faces cross when an edge of one passes through the inside of the
   other: not in its plane, not at its edges.  Every two faces that cross
   have such an edge, one way or the other (where they cross, the line
   ends on an edge of one of them).  A grid of the faces' boxes keeps it
   near linear: each edge looks only at the faces near it. */
#define XG_MAX   64             /* cells per axis */
#define XG_SPAN  256            /* a face in more cells: always looked at */

typedef struct {
    double lo[3], h;
    int    g[3];
    int   *st, *it;             /* per cell: start in it */
    int   *big, nbig;
} xgrid;

static int xcell(const xgrid *G, int k, double x)
{
    double t = (x - G->lo[k]) / G->h;

    return t < 0.0 ? 0 : t >= (double)G->g[k] ? G->g[k] - 1 : (int)t;
}

static void xrange(const xgrid *G, const ed_box *b, double r, int *lo,
                   int *hi)
{
    lo[0] = xcell(G, 0, b->lo.x - r);
    lo[1] = xcell(G, 1, b->lo.y - r);
    lo[2] = xcell(G, 2, b->lo.z - r);
    hi[0] = xcell(G, 0, b->hi.x + r);
    hi[1] = xcell(G, 1, b->hi.y + r);
    hi[2] = xcell(G, 2, b->hi.z + r);
}

/* p in face f, tol away from its edges */
static int deep_in(ed_eset *s, ed_h f, ed_v3 p, double tol)
{
    ed_h l, c0, c;

    if (!ed_g_fhas(s, f, p))
        return 0;
    for (l = GF(f)->l; l != 0; l = GL(l)->n) {
        c0 = c = GL(l)->c;
        do {
            if (ed_seg_pt(ed_g_pos(s, ed_g_cfrom(s, c)),
                          ed_g_pos(s, ed_g_cto(s, c)), p, NULL) <= tol)
                return 0;
            c = GC(c)->n;
        } while (c != c0);
    }
    return 1;
}

/* edge e through face f */
static int pierces(ed_eset *s, ed_h e, ed_h f, const ed_box *fb, double tol)
{
    ed_v3 a = ed_g_pos(s, GE(e)->v[0]), b = ed_g_pos(s, GE(e)->v[1]), p;
    ed_v3 n = GF(f)->pl.n;
    double da = ed_v3_dot(n, a) + GF(f)->pl.d;
    double db = ed_v3_dot(n, b) + GF(f)->pl.d;

    if (!((da > tol && db < -tol) || (da < -tol && db > tol)))
        return 0;
    p = ed_v3_add(a, ed_v3_scale(ed_v3_sub(b, a), da / (da - db)));
    if (p.x < fb->lo.x - tol || p.x > fb->hi.x + tol ||
        p.y < fb->lo.y - tol || p.y > fb->hi.y + tol ||
        p.z < fb->lo.z - tol || p.z > fb->hi.z + tol)
        return 0;
    return deep_in(s, f, p, tol);
}

/* xf[f] = 1 for the faces that cross another (inner ones aside), each
   group of them joined in ux */
static void crossings(ed_eset *s, const ed_u8 *inner, int *ux, ed_u8 *xf)
{
    int ne = ED_GN(s, ED_GE), nf = ED_GN(s, ED_GF), f, i, k, x, y, z, c;
    int lo[3], hi[3], pass, nc, *seen, ser = 0, any = 0;
    ed_box *fb, all, eb;
    double tol = s->tol, e[3], cb;
    xgrid G;
    ed_h l, c0, cc, cf;

    fb = (ed_box *)ed_malloc(((size_t)nf + 1) * sizeof(ed_box));
    ed_box_clear(&all);
    for (f = 1; f < nf; f++) {
        ed_box_clear(&fb[f]);
        if (!ed_g_alive(s, ED_GF, (ed_h)f) || inner[f])
            continue;
        l = GF(f)->l;
        c0 = cc = GL(l)->c;
        do {
            ed_box_add(&fb[f], ed_g_pos(s, ed_g_cfrom(s, cc)));
            cc = GC(cc)->n;
        } while (cc != c0);
        ed_box_union(&all, &fb[f]);
        any++;
    }
    if (any < 4) {              /* 4 faces at least, to cross */
        ed_free(fb);
        return;
    }
    memset(&G, 0, sizeof G);
    e[0] = all.hi.x - all.lo.x;
    e[1] = all.hi.y - all.lo.y;
    e[2] = all.hi.z - all.lo.z;
    cb = pow((double)any, 1.0 / 3.0);
    G.h = ED_MAX(e[0], ED_MAX(e[1], e[2])) / (cb + 1.0);
    if (G.h < 4.0 * tol)
        G.h = 4.0 * tol;
    G.lo[0] = all.lo.x;
    G.lo[1] = all.lo.y;
    G.lo[2] = all.lo.z;
    for (k = 0, nc = 1; k < 3; k++) {
        G.g[k] = (int)(e[k] / G.h) + 1;
        if (G.g[k] > XG_MAX)
            G.g[k] = XG_MAX;
        nc *= G.g[k];
    }
    G.st = (int *)ed_calloc((size_t)nc + 1, sizeof(int));
    G.big = (int *)ed_malloc(((size_t)nf + 1) * sizeof(int));
    for (pass = 0; pass < 2; pass++) {
        if (pass == 1) {
            for (i = 0; i < nc; i++)
                G.st[i + 1] += G.st[i];
            G.it = (int *)ed_malloc((size_t)G.st[nc] * sizeof(int) + 1);
        }
        G.nbig = 0;
        for (f = 1; f < nf; f++) {
            if (fb[f].empty)
                continue;
            xrange(&G, &fb[f], tol, lo, hi);
            if ((double)(hi[0] - lo[0] + 1) * (hi[1] - lo[1] + 1) *
                (hi[2] - lo[2] + 1) > XG_SPAN) {
                G.big[G.nbig++] = f;
                continue;
            }
            for (z = lo[2]; z <= hi[2]; z++)
                for (y = lo[1]; y <= hi[1]; y++)
                    for (x = lo[0]; x <= hi[0]; x++) {
                        c = (z * G.g[1] + y) * G.g[0] + x;
                        if (pass == 1)
                            G.it[G.st[c]++] = f;
                        else
                            G.st[c + 1]++;
                    }
        }
    }
    for (i = nc; i > 0; i--)    /* the cursors ran to each cell's end */
        G.st[i] = G.st[i - 1];
    G.st[0] = 0;

    seen = (int *)ed_calloc((size_t)nf + 1, sizeof(int));
    for (i = 1; i < ne; i++) {
        if (!ed_g_alive(s, ED_GE, (ed_h)i) || GE(i)->c == 0)
            continue;
        ed_box_clear(&eb);
        ed_box_add(&eb, ed_g_pos(s, GE(i)->v[0]));
        ed_box_add(&eb, ed_g_pos(s, GE(i)->v[1]));
        xrange(&G, &eb, tol, lo, hi);
        ser++;
        for (k = -1; k < G.nbig; k++)
            for (z = k < 0 ? lo[2] : 0; z <= (k < 0 ? hi[2] : 0); z++)
                for (y = k < 0 ? lo[1] : 0; y <= (k < 0 ? hi[1] : 0); y++)
                    for (x = k < 0 ? lo[0] : 0;
                         x <= (k < 0 ? hi[0] : 0); x++) {
                        int a0, a1, j;

                        if (k < 0) {
                            c = (z * G.g[1] + y) * G.g[0] + x;
                            a0 = G.st[c];
                            a1 = G.st[c + 1];
                        } else {
                            a0 = 0;
                            a1 = 1;
                        }
                        for (j = a0; j < a1; j++) {
                            f = k < 0 ? G.it[j] : G.big[k];
                            if (seen[f] == ser)
                                continue;
                            seen[f] = ser;
                            if (!pierces(s, (ed_h)i, (ed_h)f, &fb[f], tol))
                                continue;
                            xf[f] = 1;
                            c0 = cc = GE(i)->c;
                            do {
                                cf = ed_g_cface(s, cc);
                                if (!inner[cf]) {
                                    xf[cf] = 1;
                                    join(ux, (int)cf, f);
                                }
                                cc = GC(cc)->rn;
                            } while (cc != c0);
                        }
                    }
    }
    ed_free(seen);
    ed_free(G.st);
    ed_free(G.it);
    ed_free(G.big);
    ed_free(fb);
}

/* the faces with key >= 0: an issue for each key, in the order of
   their first faces */
static void face_runs(int nf, const int *key, int kind, ed_sreport *r)
{
    int *grp, *cnt, *pos, i, g, ng = 0, base = r->hs.n;

    grp = (int *)ed_calloc((size_t)nf + 1, sizeof(int));
    cnt = (int *)ed_calloc((size_t)nf + 2, sizeof(int));
    pos = (int *)ed_calloc((size_t)nf + 2, sizeof(int));
    for (i = 1; i < nf; i++)
        if (key[i] >= 0) {
            if (grp[key[i]] == 0)
                grp[key[i]] = ++ng;
            cnt[grp[key[i]]]++;
            ed_hv_push(&r->hs, 0);
        }
    for (g = 1; g <= ng; g++) {
        pos[g + 1] = pos[g] + cnt[g];
        add_issue(r, kind, base + pos[g], cnt[g]);
    }
    for (i = 1; i < nf; i++)
        if (key[i] >= 0)
            r->hs.a[base + pos[grp[key[i]]]++] = (ed_h)i;
    ed_free(grp);
    ed_free(cnt);
    ed_free(pos);
}

/* the other coedge on c's edge whose face is not inner (fo is 2) */
static ed_h other(ed_eset *s, ed_h c, const ed_u8 *inner)
{
    ed_h c2;

    for (c2 = GC(c)->rn; c2 != c; c2 = GC(c2)->rn)
        if (!inner[ed_g_cface(s, c2)])
            return c2;
    return 0;
}

/* the faces of shell rt (closed, with its box) that a ray from p
   crosses: odd if p is inside */
static int inside(ed_eset *s, ed_v3 p, int rt, int *us, const ed_u8 *inner,
                  ed_v3 dir)
{
    int f, n = 0, nf = ED_GN(s, ED_GF);
    double t;

    for (f = rt; f < nf; f++) {
        if (!ed_g_alive(s, ED_GF, (ed_h)f) || inner[f] ||
            root(us, f) != rt)
            continue;
        if (ed_plane_ray(&GF(f)->pl, p, dir, &t) && t > s->tol &&
            ed_g_fhas(s, (ed_h)f, ed_v3_add(p, ed_v3_scale(dir, t))))
            n++;
    }
    return n & 1;
}

void ed_sd_check(ed_eset *s, ed_sreport *r)
{
    int ne = ED_GN(s, ED_GE), nf = ED_GN(s, ED_GF), i, k, f, g, h;
    int *fc, *fo, *us, *ui, *key, *n1, *nclosed = NULL, ncl = 0, *q, nq;
    int *ux;
    ed_u8 *inner, *mark, *flip, *seen, *open, *bad, *inv, *twist, *xf;
    double *sv, a, t;
    ed_box *bx = NULL;
    ed_h l, c, c0, c2;
    ed_v3 p, dir;

    memset(r, 0, sizeof *r);
    fc = (int *)ed_calloc((size_t)ne + 1, sizeof(int));
    fo = (int *)ed_calloc((size_t)ne + 1, sizeof(int));
    mark = (ed_u8 *)ed_calloc((size_t)ne + 1, 1);
    twist = (ed_u8 *)ed_calloc((size_t)ne + 1, 1);
    us = (int *)ed_malloc(((size_t)nf + 1) * sizeof(int));
    ui = (int *)ed_malloc(((size_t)nf + 1) * sizeof(int));
    key = (int *)ed_malloc(((size_t)nf + 1) * sizeof(int));
    n1 = (int *)ed_calloc((size_t)nf + 1, sizeof(int));
    q = (int *)ed_malloc(((size_t)nf + 1) * sizeof(int));
    sv = (double *)ed_calloc((size_t)nf + 1, sizeof(double));
    inner = (ed_u8 *)ed_calloc((size_t)nf + 1, 1);
    flip = (ed_u8 *)ed_calloc((size_t)nf + 1, 1);
    seen = (ed_u8 *)ed_calloc((size_t)nf + 1, 1);
    open = (ed_u8 *)ed_calloc((size_t)nf + 1, 1);
    bad = (ed_u8 *)ed_calloc((size_t)nf + 1, 1);
    inv = (ed_u8 *)ed_calloc((size_t)nf + 1, 1);
    xf = (ed_u8 *)ed_calloc((size_t)nf + 1, 1);
    ux = (int *)ed_malloc(((size_t)nf + 1) * sizeof(int));
    for (f = 0; f < nf; f++)
        us[f] = ui[f] = ux[f] = f;

    for (i = 1; i < ne; i++)
        if (ed_g_alive(s, ED_GE, (ed_h)i))
            fc[i] = ed_g_nfaces(s, (ed_h)i);
    /* inner faces (1): every edge on 3 or more faces; flaps (2): the
       same, but for edges on this face alone */
    for (f = 1; f < nf; f++) {
        if (!ed_g_alive(s, ED_GF, (ed_h)f))
            continue;
        r->faces++;
        g = h = 0;
        for (l = GF(f)->l; l != 0 && g >= 0; l = GL(l)->n) {
            c0 = c = GL(l)->c;
            do {
                k = fc[GC(c)->e];
                if (k == 1)
                    h = 1;
                else if (k >= 3)
                    g = 1;
                else {
                    g = -1;
                    break;
                }
                c = GC(c)->n;
            } while (c != c0);
        }
        if (g > 0 && h == 0 && skin(s, (ed_h)f, fc))
            g = 0;
        inner[f] = (ed_u8)(g > 0 ? 1 + h : 0);
    }
    inner_sets(s, fc, inner, ne, nf);
    /* each edge's faces, the inner ones aside; inner faces that meet
       make one issue */
    for (i = 1; i < ne; i++) {
        if (fc[i] == 0)
            continue;
        c0 = c = GE(i)->c;
        g = 0;
        do {
            f = (int)ed_g_cface(s, c);
            if (!inner[f])
                fo[i]++;
            else if (g != 0)
                join(ui, g, f);
            else
                g = f;
            c = GC(c)->rn;
        } while (c != c0);
    }
    /* shells: faces joined by good edges */
    for (i = 1; i < ne; i++) {
        if (fo[i] != 2)
            continue;
        for (c = GE(i)->c; inner[ed_g_cface(s, c)]; c = GC(c)->rn)
            ;
        join(us, (int)ed_g_cface(s, c), (int)ed_g_cface(s, other(s, c,
                                                                inner)));
    }
    for (i = 1; i < ne; i++) {
        if (fo[i] == 0 || fo[i] == 2)
            continue;
        c0 = c = GE(i)->c;
        do {
            f = (int)ed_g_cface(s, c);
            if (!inner[f])
                open[root(us, f)] = 1;
            c = GC(c)->rn;
        } while (c != c0);
    }
    /* turn each shell's faces to agree with its first */
    for (f = 1; f < nf; f++) {
        if (!ed_g_alive(s, ED_GF, (ed_h)f) || inner[f] || seen[f])
            continue;
        seen[f] = 1;
        q[0] = f;
        nq = 1;
        while (nq > 0) {
            g = q[--nq];
            for (l = GF(g)->l; l != 0; l = GL(l)->n) {
                c0 = c = GL(l)->c;
                do {
                    if (fo[GC(c)->e] == 2 &&
                        (c2 = other(s, c, inner)) != 0 &&
                        (h = (int)ed_g_cface(s, c2)) != g) {
                        k = flip[g] ^ ((GC(c)->fl & ED_C_REV) ==
                                       (GC(c2)->fl & ED_C_REV));
                        if (!seen[h]) {
                            seen[h] = 1;
                            flip[h] = (ed_u8)k;
                            q[nq++] = h;
                        } else if (flip[h] != k) {
                            bad[root(us, g)] = 1;   /* no inside */
                            twist[GC(c)->e] = 1;
                        }
                    }
                    c = GC(c)->n;
                } while (c != c0);
            }
        }
    }
    /* each shell's volume with its faces turned so */
    for (f = 1; f < nf; f++) {
        if (!ed_g_alive(s, ED_GF, (ed_h)f) || inner[f])
            continue;
        a = ed_g_farea(s, (ed_h)f) * -GF(f)->pl.d / 3.0;
        r->vol += a;
        g = root(us, f);
        sv[g] += flip[f] ? -a : a;
        n1[g] += flip[f] ? 1 : -1;
    }
    /* closed shells face out, or in inside an odd number of others */
    for (f = 1; f < nf; f++)
        if (ed_g_alive(s, ED_GF, (ed_h)f) && !inner[f] && root(us, f) == f &&
            !open[f] && !bad[f])
            ncl++;
    r->shells = ncl;
    if (ncl > 1 && ncl <= MAX_NEST) {
        nclosed = (int *)ed_malloc((size_t)ncl * sizeof(int));
        bx = (ed_box *)ed_malloc(((size_t)nf + 1) * sizeof(ed_box));
        ncl = 0;
        for (f = 1; f < nf; f++) {
            if (!ed_g_alive(s, ED_GF, (ed_h)f) || inner[f])
                continue;
            g = root(us, f);
            if (g == f && !open[f] && !bad[f]) {
                nclosed[ncl++] = f;
                ed_box_clear(&bx[f]);
            }
            if (open[g] || bad[g])
                continue;
            c0 = c = GL(GF(f)->l)->c;
            do {
                ed_box_add(&bx[g], ed_g_pos(s, ed_g_cfrom(s, c)));
                c = GC(c)->n;
            } while (c != c0);
        }
    }
    dir = ed_v3_norm(ed_v3_make(0.4731, 0.3517, 0.8078));
    for (f = 1; f < nf; f++) {
        if (!ed_g_alive(s, ED_GF, (ed_h)f) || inner[f] || root(us, f) != f ||
            bad[f])
            continue;
        if (open[f]) {
            inv[f] = n1[f] > 0;         /* most of its faces lead */
            continue;
        }
        k = 0;
        if (nclosed != NULL && ed_g_fsample(s, (ed_h)f, &p))
            for (i = 0; i < ncl; i++) {
                g = nclosed[i];
                if (g != f && p.x >= bx[g].lo.x && p.x <= bx[g].hi.x &&
                    p.y >= bx[g].lo.y && p.y <= bx[g].hi.y &&
                    p.z >= bx[g].lo.z && p.z <= bx[g].hi.z)
                    k ^= inside(s, p, g, us, inner, dir);
            }
        t = k ? -sv[f] : sv[f];         /* > 0 if it faces right */
        inv[f] = t < 0.0;
    }

    /* the issues, kind by kind */
    for (i = 1; i < ne; i++)
        mark[i] = (ed_u8)(ed_g_alive(s, ED_GE, (ed_h)i) && fc[i] == 0);
    edge_runs(s, mark, ED_SI_STRAY, r);
    for (i = 1; i < ne; i++)
        mark[i] = (ed_u8)(fo[i] == 1);
    edge_runs(s, mark, ED_SI_HOLE, r);
    for (f = 0; f < nf; f++)
        key[f] = f > 0 && inner[f] == 1 ? root(ui, f) : -1;
    face_runs(nf, key, ED_SI_INNER, r);
    for (f = 0; f < nf; f++)
        key[f] = f > 0 && inner[f] == 2 ? root(ui, f) : -1;
    face_runs(nf, key, ED_SI_FLAP, r);
    for (f = 0; f < nf; f++) {
        key[f] = -1;
        if (f > 0 && ed_g_alive(s, ED_GF, (ed_h)f) && !inner[f]) {
            g = root(us, f);
            if (!bad[g] && (flip[f] ^ inv[g]))
                key[f] = g;
        }
    }
    face_runs(nf, key, ED_SI_REVERSED, r);
    for (i = 1; i < ne; i++)
        mark[i] = (ed_u8)(fo[i] >= 3);
    edge_runs(s, mark, ED_SI_SHARED, r);
    edge_runs(s, twist, ED_SI_TWIST, r);
    crossings(s, inner, ux, xf);
    for (f = 0; f < nf; f++)
        key[f] = f > 0 && xf[f] ? root(ux, f) : -1;
    face_runs(nf, key, ED_SI_CROSS, r);
    k = r->hs.n;
    for (i = 1; i < ED_GN(s, ED_GI); i++)
        if (ed_g_alive(s, ED_GI, (ed_h)i))
            ed_hv_push(&r->hs, (ed_h)i);
    if (r->hs.n > k)
        add_issue(r, ED_SI_GROUP, k, r->hs.n - k);
    r->solid = r->faces > 0 && r->n == 0;

    ed_free(fc);
    ed_free(fo);
    ed_free(twist);
    ed_free(mark);
    ed_free(us);
    ed_free(ui);
    ed_free(key);
    ed_free(n1);
    ed_free(q);
    ed_free(sv);
    ed_free(inner);
    ed_free(flip);
    ed_free(seen);
    ed_free(open);
    ed_free(bad);
    ed_free(inv);
    ed_free(xf);
    ed_free(ux);
    ed_free(nclosed);
    ed_free(bx);
}

int ed_sd_inner(ed_eset *s, ed_hvec *edges)
{
    int nf = ED_GN(s, ED_GF), ne = ED_GN(s, ED_GE), f, g, k, n = 0;
    int *us;
    ed_u8 *none, *in, *em;
    ed_box *bx;
    ed_h l, c, c0, c2;
    ed_v3 p, dir;

    if (nf <= 1)
        return 0;
    us = (int *)ed_malloc((size_t)nf * sizeof(int));
    none = (ed_u8 *)ed_malloc((size_t)nf);
    in = (ed_u8 *)ed_malloc((size_t)nf);
    em = (ed_u8 *)ed_malloc((size_t)ne + 1);
    bx = (ed_box *)ed_malloc((size_t)nf * sizeof(ed_box));
    memset(none, 0, (size_t)nf);
    memset(in, 0, (size_t)nf);
    memset(em, 0, (size_t)ne + 1);
    for (f = 0; f < nf; f++) {
        us[f] = f;
        ed_box_clear(&bx[f]);
    }
    /* the shells: faces that meet at an edge are of one */
    for (f = 1; f < nf; f++) {
        if (!ed_g_alive(s, ED_GF, (ed_h)f))
            continue;
        for (l = GF(f)->l; l != 0; l = GL(l)->n) {
            c0 = c = GL(l)->c;
            do {
                for (c2 = GC(c)->rn; c2 != c; c2 = GC(c2)->rn)
                    join(us, f, (int)ed_g_cface(s, c2));
                c = GC(c)->n;
            } while (c != c0);
        }
    }
    for (f = 1; f < nf; f++) {
        if (!ed_g_alive(s, ED_GF, (ed_h)f))
            continue;
        g = root(us, f);
        c0 = c = GL(GF(f)->l)->c;
        do {
            ed_box_add(&bx[g], ed_g_pos(s, ed_g_cfrom(s, c)));
            c = GC(c)->n;
        } while (c != c0);
    }
    dir = ed_v3_norm(ed_v3_make(0.4731, 0.3517, 0.8078));
    for (f = 1; f < nf; f++) {
        if (!ed_g_alive(s, ED_GF, (ed_h)f) || root(us, f) != f ||
            !ed_g_fsample(s, (ed_h)f, &p))
            continue;
        k = 0;
        for (g = 1; g < nf && !k; g++)
            if (g != f && ed_g_alive(s, ED_GF, (ed_h)g) &&
                root(us, g) == g && p.x >= bx[g].lo.x &&
                p.x <= bx[g].hi.x && p.y >= bx[g].lo.y &&
                p.y <= bx[g].hi.y && p.z >= bx[g].lo.z &&
                p.z <= bx[g].hi.z)
                k = inside(s, p, g, us, none, dir);
        if (k) {
            in[f] = 1;
            n++;
        }
    }
    for (f = 1; f < nf && n > 0; f++) {
        if (!ed_g_alive(s, ED_GF, (ed_h)f) || !in[root(us, f)])
            continue;
        for (l = GF(f)->l; l != 0; l = GL(l)->n) {
            c0 = c = GL(l)->c;
            do {
                if (!em[GC(c)->e]) {
                    em[GC(c)->e] = 1;
                    ed_hv_push(edges, GC(c)->e);
                }
                c = GC(c)->n;
            } while (c != c0);
        }
    }
    ed_free(us);
    ed_free(none);
    ed_free(in);
    ed_free(em);
    ed_free(bx);
    return n;
}

void ed_sd_free(ed_sreport *r)
{
    ed_free(r->is);
    ed_hv_free(&r->hs);
    memset(r, 0, sizeof *r);
}
