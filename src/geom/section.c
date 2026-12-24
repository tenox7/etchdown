/*
 * section.c - the geometry of a section cut: see section.h.
 *
 * A face is cut in its own plane, along the line where the cut plane
 * meets it.  Each loop that crosses the line falls into chains: runs
 * of corners that stay, from where the loop comes in to where it goes
 * out.  Along the line the crossings come in pairs with the face
 * between them: the border of what stays goes from a chain's end
 * across to its partner, the start of a chain, and on.  Each closed
 * walk is one piece.  Loops that do not cross the line are holes: each
 * goes to the piece it lies in.
 *
 * A corner on the plane stays.  An edge of the face that lies on the
 * line, with the face on the side that is cut away, is not part of
 * what stays: there the loop goes out at the edge's first corner and
 * comes in at its second (a hole that touches the line opens to it).
 */
#include <math.h>
#include <stdlib.h>
#include <string.h>
#include "port/ed_port.h"
#include "geom/section.h"

int ed_cut_out(const ed_plane *cut, ed_v3 p)
{
    return ed_plane_dist(cut, p) > ED_CUT_EPS;
}

void ed_cut_init(ed_cutres *r)
{
    memset(r, 0, sizeof *r);
}

void ed_cut_free(ed_cutres *r)
{
    ed_free(r->idx);
    ed_free(r->src);
    ed_free(r->llen);
    ed_free(r->nloop);
    ed_free(r->seg);
    ed_free(r->w);
    ed_free(r->t);
    memset(r, 0, sizeof *r);
}

static void ipush(int **a, int *n, int *cap, int v)
{
    if (*n == *cap) {
        *cap = *cap ? 2 * *cap : 64;
        *a = (int *)ed_realloc(*a, (size_t)*cap * sizeof(int));
    }
    (*a)[(*n)++] = v;
}

/* a corner of a polygon of r */
static void corner(ed_cutres *r, int v, int src)
{
    if (r->nidx == r->capidx) {
        r->capidx = r->capidx ? 2 * r->capidx : 64;
        r->idx = (int *)ed_realloc(r->idx, (size_t)r->capidx * sizeof(int));
        r->src = (int *)ed_realloc(r->src, (size_t)r->capidx * sizeof(int));
    }
    r->idx[r->nidx] = v;
    r->src[r->nidx++] = src;
}

static void work(ed_cutres *r, int ni, int nd)
{
    if (ni > r->capw) {
        r->capw = ni + ni / 2;
        r->w = (int *)ed_realloc(r->w, (size_t)r->capw * sizeof(int));
    }
    if (nd > r->capt) {
        r->capt = nd + nd / 2;
        r->t = (double *)ed_realloc(r->t, (size_t)r->capt * sizeof(double));
    }
}

/* two axes across the unit vector n */
static void basis(ed_v3 n, ed_v3 *u, ed_v3 *w)
{
    const double a = 1.0 - 1e-9;

    if (fabs(n.z) > a) {
        *u = ed_v3_make(1.0, 0.0, 0.0);
        *w = ed_v3_make(0.0, n.z > 0.0 ? 1.0 : -1.0, 0.0);
    } else {
        *u = ed_v3_norm(ed_v3_cross(ed_v3_make(0.0, 0.0, 1.0), n));
        *w = ed_v3_cross(n, *u);
    }
}

/* Is the point (x, y) inside the loop ix[0 .. n - 1] of points v, seen
   along the axes u and w? */
static int inside(const int *ix, int n, const ed_v3 *v, ed_v3 u, ed_v3 w,
                  double x, double y)
{
    double ax, ay, bx, by;
    int i, in = 0;

    bx = ed_v3_dot(v[ix[n - 1]], u);
    by = ed_v3_dot(v[ix[n - 1]], w);
    for (i = 0; i < n; i++) {
        ax = bx;
        ay = by;
        bx = ed_v3_dot(v[ix[i]], u);
        by = ed_v3_dot(v[ix[i]], w);
        if ((ay > y) != (by > y) &&
            x < ax + (bx - ax) * (y - ay) / (by - ay))
            in = !in;
    }
    return in;
}

/* Take from the loop t[0 .. n - 1] (and s beside it) each corner that
   is its neighbour again.  Returns the new length. */
static int tidy(int *t, int *s, int n)
{
    int i, k = 0;

    for (i = 0; i < n; i++) {
        if (k > 0 && t[k - 1] == t[i])
            continue;
        t[k] = t[i];
        s[k++] = s[i];
    }
    while (k > 1 && t[k - 1] == t[0])
        k--;
    return k;
}

int ed_cut_face(ed_cutres *r, const ed_ccorner *c, const int *len, int nl,
                const ed_v3 *v, ed_v3 fn, const ed_plane *cut)
{
    int n = 0, nout = 0, i, j, k, l, b, L, nk = 0, bad = 0, a, e, k0;
    int *lb, *whole, *cje, *cjx, *cl, *cnx, *cus, *ord, *tix, *tsr, *tln;
    int *own, *sk, nt = 0, ntl = 0, start, seg0, at, nh, p, any, vin, vex;
    ed_v3 dir, u, w, q;
    double tt;

    for (l = 0; l < nl; l++)
        n += len[l];
    for (i = 0; i < n; i++)
        nout += c[i].out != 0;
    if (nout == 0)
        return ED_CUT_ALL;
    r->nidx = r->nll = r->np = 0;
    if (nout == n)
        return ED_CUT_GONE;
    work(r, 13 * n + 4 * nl + 16, n + 4);
    lb = r->w;
    whole = lb + nl + 1;
    own = whole + nl + 1;
    cje = own + nl + 1;
    cjx = cje + n;
    cl = cjx + n;
    cnx = cl + n;
    cus = cnx + n;
    ord = cus + n;
    tix = ord + n;              /* 2 n: the pieces' corners */
    tsr = tix + 2 * n;
    tln = tsr + 2 * n;          /* n: their lengths */
    sk = tln + n;               /* n: the edge from a corner is not kept */
    /* the chains: each from an edge that is not kept (it crosses, or
       lies on the line with the face on the side cut away) to the next
       one */
    for (b = 0, l = 0; l < nl; b += len[l], l++) {
        L = len[l];
        lb[l] = b;
        for (any = 0, k = 0, j = 0; j < L; j++) {
            a = b + j;
            e = b + (j + 1) % L;
            sk[a] = 0;
            if (c[a].out) {
                k++;
                continue;
            }
            if (c[e].out ||
                fabs(ed_plane_dist(cut, v[c[a].v])) > ED_CUT_EPS ||
                fabs(ed_plane_dist(cut, v[c[e].v])) > ED_CUT_EPS)
                continue;
            q = ed_v3_sub(v[c[e].v], v[c[a].v]);
            if (ed_v3_dot(ed_v3_cross(fn, q), cut->n) >
                1e-9 * ed_v3_len(q)) {
                sk[a] = 1;
                any = 1;
            }
        }
        whole[l] = k == 0 && !any;
        if (whole[l] || k == L)
            continue;
        for (j = 0; j < L; j++) {
            a = b + j;
            if (c[b + (j + 1) % L].out || !(c[a].out || sk[a]))
                continue;
            k = (j + 1) % L;
            while (!sk[b + k] && !c[b + (k + 1) % L].out)
                k = (k + 1) % L;
            if ((!sk[a] && c[a].x < 0) || (!sk[b + k] && c[b + k].x < 0))
                return ED_CUT_ALL;      /* the caller's fault */
            cje[nk] = a;
            cjx[nk] = b + k;
            cl[nk] = l;
            cus[nk++] = 0;
        }
    }
/* where chain k comes in and goes out: a crossing, or the corner itself
   at an edge on the line */
#define CH_IN(k)  (sk[cje[k]] ? c[lb[cl[k]] + (cje[k] - lb[cl[k]] + 1) % \
                                  len[cl[k]]].v : c[cje[k]].x)
#define CH_OUT(k) (sk[cjx[k]] ? c[cjx[k]].v : c[cjx[k]].x)
    /* the crossings along the line: 2 k where chain k starts, 2 k + 1
       where it ends */
    dir = ed_v3_cross(fn, cut->n);
    if (ed_v3_len(dir) < 1e-12)
        bad = 1;
    for (k = 0; k < nk; k++) {
        r->t[2 * k] = ed_v3_dot(v[CH_IN(k)], dir);
        r->t[2 * k + 1] = ed_v3_dot(v[CH_OUT(k)], dir);
    }
    for (i = 0; i < 2 * nk; i++) {
        tt = r->t[i];
        for (j = i; j > 0 && r->t[ord[j - 1]] > tt; j--)
            ord[j] = ord[j - 1];
        ord[j] = i;
    }
    for (i = 0; i < nk && !bad; i++) {
        a = ord[2 * i];
        e = ord[2 * i + 1];
        if ((a & 1) == (e & 1))
            bad = 1;
        else if (a & 1)
            cnx[a / 2] = e / 2;
        else
            cnx[e / 2] = a / 2;
    }
    if (bad) {
        /* no sense in it: each loop closed along the line, a chain's
           end to the start of the loop's next chain */
        for (k = 0; k < nk; k++) {
            if (k + 1 < nk && cl[k + 1] == cl[k]) {
                cnx[k] = k + 1;
                continue;
            }
            for (j = k; j > 0 && cl[j - 1] == cl[k]; j--)
                ;
            cnx[k] = j;
        }
    }
    /* the pieces */
    for (k0 = 0; k0 < nk; k0++) {
        if (cus[k0])
            continue;
        start = nt;
        seg0 = r->nseg;
        k = k0;
        do {
            cus[k] = 1;
            b = lb[cl[k]];
            L = len[cl[k]];
            vin = CH_IN(k);
            vex = CH_OUT(k);
            j = cje[k];
            tix[nt] = vin;
            tsr[nt++] = sk[j] ? b + (j - b + 1) % L : -1 - j;
            do {
                j = b + (j - b + 1) % L;
                tix[nt] = c[j].v;
                tsr[nt++] = j;
            } while (j != cjx[k]);
            tix[nt] = vex;
            tsr[nt++] = sk[j] ? j : -1 - j;
            a = vex;
            e = CH_IN(cnx[k]);
            if (a != e) {
                ipush(&r->seg, &r->nseg, &r->capseg, a);
                ipush(&r->seg, &r->nseg, &r->capseg, e);
            }
            k = cnx[k];
        } while (k != k0 && !cus[k]);
        nt = start + tidy(tix + start, tsr + start, nt - start);
        if (nt - start < 3) {
            nt = start;
            r->nseg = seg0;
            continue;
        }
        tln[ntl++] = nt - start;
    }
    /* the loops that do not cross: each hole to its piece */
    nh = 0;
    for (l = 1; l < nl; l++)
        nh += whole[l];
    if (whole[0]) {
        /* (cannot be: its holes lie in it) the outer loop, and every
           other loop a hole */
        for (j = 0; j < len[0]; j++)
            corner(r, c[j].v, j);
        ipush(&r->llen, &r->nll, &r->capll, len[0]);
        for (at = 0, p = 0; p < ntl; at += tln[p], p++) {
            for (j = 0; j < tln[p]; j++)
                corner(r, tix[at + j], tsr[at + j]);
            ipush(&r->llen, &r->nll, &r->capll, tln[p]);
        }
        for (l = 1; l < nl; l++) {
            if (!whole[l])
                continue;
            for (j = 0; j < len[l]; j++)
                corner(r, c[lb[l] + j].v, lb[l] + j);
            ipush(&r->llen, &r->nll, &r->capll, len[l]);
        }
        ipush(&r->nloop, &r->np, &r->capnp, 1 + ntl + nh);
        return ED_CUT_PART;
    }
    if (ntl == 0)
        return ED_CUT_PART;
    if (nh > 0 && ntl > 1) {
        basis(fn, &u, &w);
        for (l = 1; l < nl; l++) {
            if (!whole[l])
                continue;
            q = v[c[lb[l]].v];
            own[l] = 0;
            for (any = 0, at = 0, p = 0; p < ntl && !any;
                 at += tln[p], p++)
                if (inside(tix + at, tln[p], v, u, w, ed_v3_dot(q, u),
                           ed_v3_dot(q, w))) {
                    own[l] = p;
                    any = 1;
                }
        }
    } else {
        for (l = 1; l < nl; l++)
            own[l] = 0;
    }
    for (at = 0, p = 0; p < ntl; at += tln[p], p++) {
        for (j = 0; j < tln[p]; j++)
            corner(r, tix[at + j], tsr[at + j]);
        ipush(&r->llen, &r->nll, &r->capll, tln[p]);
        k = 1;
        for (l = 1; l < nl; l++) {
            if (!whole[l] || own[l] != p)
                continue;
            for (j = 0; j < len[l]; j++)
                corner(r, c[lb[l] + j].v, lb[l] + j);
            ipush(&r->llen, &r->nll, &r->capll, len[l]);
            k++;
        }
        ipush(&r->nloop, &r->np, &r->capnp, k);
    }
    return ED_CUT_PART;
#undef CH_IN
#undef CH_OUT
}

/* ---- the cap -------------------------------------------------------- */

static int icmp(const void *a, const void *b)
{
    int x = *(const int *)a, y = *(const int *)b;

    return x < y ? -1 : x > y;
}

static int pcmp(const void *a, const void *b)
{
    const int *x = (const int *)a, *y = (const int *)b;

    if (x[0] != y[0])
        return x[0] < y[0] ? -1 : 1;
    return x[1] < y[1] ? -1 : x[1] > y[1];
}

#define CAP_NEST 512        /* more loops than this: none is a hole */

void ed_cut_cap(ed_cutres *r, const int *seg, int ns, const ed_v3 *v,
                ed_v3 n)
{
    int *ids, *sg, *deg, *adj, *used, *tix, *tln, *par, *dep;
    int nu = 0, m = 0, i, j, k, a, b, cur, s, nt = 0, ntl = 0, start, at;
    int *pa, *pb, lo, hi, mid, bj, nl;
    double *area, x, y, x0, y0, x1, y1;
    ed_v3 u, w;

    r->nidx = r->nll = r->np = 0;
    if (ns < 3)
        return;
    work(r, 14 * ns + 16, ns + 4);
    ids = r->w;
    sg = ids + 2 * ns;
    deg = sg + 2 * ns;
    adj = deg + 2 * ns + 2;
    used = adj + 2 * ns;
    tix = used + ns;
    tln = tix + ns + 1;
    par = tln + ns + 1;
    dep = par + ns + 1;
    area = r->t;
    /* the vertices, numbered from 0 */
    for (i = 0; i < 2 * ns; i++)
        ids[i] = seg[i];
    qsort(ids, (size_t)(2 * ns), sizeof(int), icmp);
    for (i = 0; i < 2 * ns; i++)
        if (nu == 0 || ids[nu - 1] != ids[i])
            ids[nu++] = ids[i];
    /* the lines, each once */
    for (i = 0; i < ns; i++) {
        pa = (int *)bsearch(&seg[2 * i], ids, (size_t)nu, sizeof(int), icmp);
        pb = (int *)bsearch(&seg[2 * i + 1], ids, (size_t)nu, sizeof(int),
                            icmp);
        a = (int)(pa - ids);
        b = (int)(pb - ids);
        if (a == b)
            continue;
        sg[2 * m] = ED_MIN(a, b);
        sg[2 * m + 1] = ED_MAX(a, b);
        m++;
    }
    qsort(sg, (size_t)m, 2 * sizeof(int), pcmp);
    for (k = 0, i = 0; i < m; i++) {
        if (k > 0 && sg[2 * k - 2] == sg[2 * i] &&
            sg[2 * k - 1] == sg[2 * i + 1])
            continue;
        sg[2 * k] = sg[2 * i];
        sg[2 * k + 1] = sg[2 * i + 1];
        k++;
    }
    m = k;
    /* the lines at each vertex */
    for (i = 0; i <= nu; i++)
        deg[i] = 0;
    for (i = 0; i < 2 * m; i++)
        deg[sg[i] + 1]++;
    for (i = 0; i < nu; i++)
        deg[i + 1] += deg[i];
    for (i = 0; i < m; i++) {
        adj[deg[sg[2 * i]]++] = i;
        adj[deg[sg[2 * i + 1]]++] = i;
    }
    for (i = nu; i > 0; i--)
        deg[i] = deg[i - 1];
    deg[0] = 0;
    /* walk them into loops */
    for (i = 0; i < m; i++)
        used[i] = 0;
    for (i = 0; i < m; i++) {
        if (used[i])
            continue;
        start = nt;
        a = sg[2 * i];
        cur = sg[2 * i + 1];
        used[i] = 1;
        tix[nt++] = ids[a];
        while (cur != a) {
            for (s = -1, j = deg[cur]; j < deg[cur + 1] && s < 0; j++)
                if (!used[adj[j]])
                    s = adj[j];
            if (s < 0)
                break;
            used[s] = 1;
            tix[nt++] = ids[cur];
            cur = sg[2 * s] == cur ? sg[2 * s + 1] : sg[2 * s];
        }
        if (cur != a || nt - start < 3) {
            nt = start;
            continue;
        }
        tln[ntl++] = nt - start;
    }
    if (ntl == 0)
        return;
    /* which way each turns about n, and which lies in which */
    basis(n, &u, &w);
    for (at = 0, i = 0; i < ntl; at += tln[i], i++) {
        area[i] = 0.0;
        x0 = ed_v3_dot(v[tix[at + tln[i] - 1]], u);
        y0 = ed_v3_dot(v[tix[at + tln[i] - 1]], w);
        for (j = 0; j < tln[i]; j++) {
            x1 = ed_v3_dot(v[tix[at + j]], u);
            y1 = ed_v3_dot(v[tix[at + j]], w);
            area[i] += x0 * y1 - x1 * y0;
            x0 = x1;
            y0 = y1;
        }
        par[i] = -1;
        dep[i] = 0;
    }
    nl = ntl <= CAP_NEST ? ntl : 0;
    for (at = 0, i = 0; i < nl; at += tln[i], i++) {
        x = ed_v3_dot(v[tix[at]], u);
        y = ed_v3_dot(v[tix[at]], w);
        for (bj = 0, j = 0; j < ntl; bj += tln[j], j++) {
            if (j == i || !inside(tix + bj, tln[j], v, u, w, x, y))
                continue;
            dep[i]++;
            if (par[i] < 0 || fabs(area[j]) < fabs(area[par[i]]))
                par[i] = j;
        }
    }
    for (at = 0, i = 0; i < ntl; at += tln[i], i++) {
        if (dep[i] & 1)
            continue;
        lo = at;
        hi = at + tln[i] - 1;
        for (mid = 0; mid < tln[i]; mid++)
            corner(r, area[i] >= 0.0 ? tix[lo + mid] : tix[hi - mid], -1);
        ipush(&r->llen, &r->nll, &r->capll, tln[i]);
        k = 1;
        for (bj = 0, j = 0; j < ntl; bj += tln[j], j++) {
            if (par[j] != i || !(dep[j] & 1))
                continue;
            lo = bj;
            hi = bj + tln[j] - 1;
            for (mid = 0; mid < tln[j]; mid++)
                corner(r, area[j] <= 0.0 ? tix[lo + mid] : tix[hi - mid],
                       -1);
            ipush(&r->llen, &r->nll, &r->capll, tln[j]);
            k++;
        }
        ipush(&r->nloop, &r->np, &r->capnp, k);
    }
}

/* ---- the frame ------------------------------------------------------ */

#define FRAME_EMPTY 50.0        /* mm each way, with no model */
#define FRAME_MARGIN 0.08       /* of the larger side, around the model */
#define FRAME_ARROW 0.07        /* an arrow's length, of the smaller side */

void ed_cut_frame(ed_v3 p, ed_v3 n, const ed_box *box, ed_v3 *c)
{
    ed_v3 u, w, q;
    double lo[2], hi[2], a, b, m;
    int i;

    basis(ed_v3_norm(n), &u, &w);
    lo[0] = lo[1] = -FRAME_EMPTY;
    hi[0] = hi[1] = FRAME_EMPTY;
    for (i = 0; box != NULL && !box->empty && i < 8; i++) {
        q = ed_v3_sub(ed_box_corner(box, i), p);
        a = ed_v3_dot(q, u);
        b = ed_v3_dot(q, w);
        if (i == 0) {
            lo[0] = hi[0] = a;
            lo[1] = hi[1] = b;
        }
        lo[0] = ED_MIN(lo[0], a);
        hi[0] = ED_MAX(hi[0], a);
        lo[1] = ED_MIN(lo[1], b);
        hi[1] = ED_MAX(hi[1], b);
    }
    m = FRAME_MARGIN * ED_MAX(hi[0] - lo[0], hi[1] - lo[1]);
    if (m < 1.0)
        m = 1.0;
    lo[0] -= m;
    lo[1] -= m;
    hi[0] += m;
    hi[1] += m;
    c[0] = ed_v3_add(p, ed_v3_add(ed_v3_scale(u, lo[0]),
                                  ed_v3_scale(w, lo[1])));
    c[1] = ed_v3_add(p, ed_v3_add(ed_v3_scale(u, hi[0]),
                                  ed_v3_scale(w, lo[1])));
    c[2] = ed_v3_add(p, ed_v3_add(ed_v3_scale(u, hi[0]),
                                  ed_v3_scale(w, hi[1])));
    c[3] = ed_v3_add(p, ed_v3_add(ed_v3_scale(u, lo[0]),
                                  ed_v3_scale(w, hi[1])));
}

void ed_cut_symbol(const ed_v3 *c, ed_v3 n, ed_cut_fn fn, void *ctx)
{
    ed_v3 mid, at, tip, side, d;
    double s;
    int i;

    n = ed_v3_norm(n);
    s = FRAME_ARROW * ED_MIN(ed_v3_dist(c[0], c[1]), ed_v3_dist(c[1], c[2]));
    mid = ed_v3_scale(ed_v3_add(c[0], c[2]), 0.5);
    for (i = 0; i < 4; i++)
        fn(ctx, c[i], c[(i + 1) % 4]);
    for (i = 0; i < 4; i++) {
        /* from the corner, a little toward the middle, to the side
           that stays */
        d = ed_v3_norm(ed_v3_sub(mid, c[i]));
        at = ed_v3_add(c[i], ed_v3_scale(d, s));
        tip = ed_v3_sub(at, ed_v3_scale(n, 2.0 * s));
        side = ed_v3_scale(d, 0.4 * s);
        fn(ctx, at, tip);
        fn(ctx, tip, ed_v3_add(ed_v3_add(tip, ed_v3_scale(n, 0.7 * s)),
                               side));
        fn(ctx, tip, ed_v3_sub(ed_v3_add(tip, ed_v3_scale(n, 0.7 * s)),
                               side));
    }
}
