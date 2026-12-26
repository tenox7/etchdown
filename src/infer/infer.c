/* infer.c - the inference engine, version 2 (ARCHITECTURE 6.3). */
#include <math.h>
#include <string.h>
#include "port/ed_port.h"
#include "math/plane.h"
#include "view/pick.h"
#include "infer/infer.h"

#define AXIS_AP 2.0             /* axis lines catch from this x aperture */
#define MAXDIR  32              /* linear directions from the anchor */
#define ANCHOR_E 8              /* edges at the anchor used as references */
#define AXIAL   1e-9            /* a direction this close to an axis is it */
#define NEAR_MAX 16             /* lines near the pointer, per kind */
#define COVER   1e-6            /* a face this much nearer hides a point */

void ed_inf_init(ed_icache *ic)
{
    memset(ic, 0, sizeof *ic);
}

void ed_inf_free(ed_icache *ic)
{
    ed_free(ic->xy);
    ed_free(ic->ok);
    ed_inf_init(ic);
}

void ed_inf_forget(ed_icache *ic)
{
    memset(ic->ref, 0, sizeof ic->ref);
    ic->nextref = 0;
}

static int same_v(ed_v3 a, ed_v3 b)
{
    return ed_v3_dist(a, b) <= 1e-9 * (1.0 + ed_v3_len(a));
}

int ed_inf_remember(ed_icache *ic)
{
    ed_iref *r;
    int i;

    if (ic->lastk == 0)
        return 0;
    for (i = 0; i < ED_INF_REFS; i++) {
        r = &ic->ref[i];
        if (r->kind == ic->lastk && same_v(r->p, ic->lastp) &&
            (r->kind == 1 || same_v(r->q, ic->lastq)))
            return 0;
    }
    r = &ic->ref[ic->nextref];
    r->kind = ic->lastk;
    r->p = ic->lastp;
    r->q = ic->lastq;
    ic->nextref = (ic->nextref + 1) % ED_INF_REFS;
    return 1;
}

static void project(ed_icache *ic, ed_eset *s, const ed_camera *cam)
{
    int i, n = ED_GN(s, ED_GV);

    if (ic->valid && ic->set == s && ic->ver == s->ver && ic->n == n &&
        ed_cam_same(&ic->cam, cam))
        return;
    if (n > ic->cap) {
        ic->cap = n + n / 2;
        ic->xy = (double *)ed_realloc(ic->xy, (size_t)ic->cap * 2 *
                                      sizeof(double));
        ic->ok = (ed_u8 *)ed_realloc(ic->ok, (size_t)ic->cap);
    }
    for (i = 1; i < n; i++)
        ic->ok[i] = (ed_u8)(ed_g_alive(s, ED_GV, (ed_h)i) &&
                            ed_cam_project(cam, ED_GVP(s, i)->p,
                                           &ic->xy[2 * i],
                                           &ic->xy[2 * i + 1]));
    ic->n = n;
    ic->set = s;
    ic->ver = s->ver;
    ic->cam = *cam;
    ic->valid = 1;
}

/* closest point on the line a + u d (d unit) to the ray o + t r */
static ed_v3 ray_line(ed_v3 o, ed_v3 r, ed_v3 a, ed_v3 d)
{
    ed_v3 w = ed_v3_sub(o, a);
    double b = ed_v3_dot(r, d), dr = ed_v3_dot(r, w), e = ed_v3_dot(d, w);
    double den = 1.0 - b * b;

    if (den < 1e-12)
        return a;               /* looking along the line */
    return ed_v3_add(a, ed_v3_scale(d, (e - b * dr) / den));
}

static ed_v3 ray_seg(ed_v3 o, ed_v3 r, ed_v3 a, ed_v3 b)
{
    ed_v3 d = ed_v3_sub(b, a), p;
    double l = ed_v3_len(d), u;

    if (l <= 0.0)
        return a;
    d = ed_v3_scale(d, 1.0 / l);
    p = ray_line(o, r, a, d);
    u = ed_v3_dot(ed_v3_sub(p, a), d);
    u = u < 0.0 ? 0.0 : (u > l ? l : u);
    return ed_v3_add(a, ed_v3_scale(d, u));
}

static double sdist(double ax, double ay, double bx, double by, double px,
                    double py)
{
    double dx = bx - ax, dy = by - ay, l2 = dx * dx + dy * dy, t = 0.0;

    if (l2 > 0.0) {
        t = ((px - ax) * dx + (py - ay) * dy) / l2;
        t = t < 0.0 ? 0.0 : (t > 1.0 ? 1.0 : t);
    }
    dx = ax + t * dx - px;
    dy = ay + t * dy - py;
    return sqrt(dx * dx + dy * dy);
}

static ed_v3 axis_dir(int k)
{
    return ed_v3_make(k == 0, k == 1, k == 2);
}

static int is_axial(ed_v3 d)
{
    return 1.0 - fabs(d.x) <= AXIAL || 1.0 - fabs(d.y) <= AXIAL ||
           1.0 - fabs(d.z) <= AXIAL;
}

/* Pixel distance from (sx, sy) to the screen line through a along d.
   Returns 0 if the line can't be seen (behind, or end on). */
static int line_dist(const ed_camera *cam, ed_v3 a, ed_v3 d, double sx,
                     double sy, double *dd)
{
    double x0, y0, x1, y1, l;

    if (!ed_cam_project(cam, a, &x0, &y0) ||
        !ed_cam_project(cam, ed_v3_add(a, ed_v3_scale(d, 0.25 * cam->dist)),
                        &x1, &y1))
        return 0;
    l = hypot(x1 - x0, y1 - y0);
    if (l < 1.0)
        return 0;
    *dd = fabs((x1 - x0) * (y0 - sy) - (x0 - sx) * (y1 - y0)) / l;
    return 1;
}

static double sdist_pt(const ed_camera *cam, ed_v3 p, double sx, double sy)
{
    double x, y;

    if (!ed_cam_project(cam, p, &x, &y))
        return 1e30;
    return hypot(x - sx, y - sy);
}

/* ---- point candidates in groups ----------------------------------- */

/* the best endpoint, midpoint and on-edge point in the groups of s
   (and theirs), in s's space */
typedef struct {
    double de, dm, dg, ap;
    ed_v3  pe, pm, pg, ga, gb;
    int    nn;                          /* edges near the pointer */
    ed_v3  na[NEAR_MAX], nb[NEAR_MAX];
} ibest;

static void inst_walk(const ed_icache *ic, ed_eset *s, const ed_m4 *M,
                      int depth, const ed_camera *cam, double sx, double sy,
                      ed_v3 o, ed_v3 r, ed_u32 hide, ibest *b)
{
    ed_eset *d;
    ed_m4 A, I;
    ed_v3 p, q;
    double x0, y0, dd, seg[4];
    int i, k;
    const ed_gedge *e;

    if (depth > 16)
        return;
    for (i = 1; i < ED_GN(s, ED_GI); i++) {
        if (!ed_g_alive(s, ED_GI, (ed_h)i) ||
            (int)ED_GIP(s, i)->def >= ic->nsets ||
            ed_g_ihidden(ic->sets[0], ED_GIP(s, i)))
            continue;
        d = ic->sets[ED_GIP(s, i)->def];
        ed_g_instm(s, (ed_h)i, &I);
        ed_m4_mul(&A, M, &I);
        for (k = 1; k < ED_GN(d, ED_GV); k++) {
            if (!ed_g_alive(d, ED_GV, (ed_h)k))
                continue;
            p = ed_m4_point(&A, ED_GVP(d, k)->p);
            if (!ed_pick_cut_away(p) && ed_cam_project(cam, p, &x0, &y0) &&
                (dd = hypot(x0 - sx, y0 - sy)) < b->de) {
                b->de = dd;
                b->pe = p;
            }
        }
        for (k = 1; k < ED_GN(d, ED_GE); k++) {
            e = ED_GEP(d, k);
            if (!(e->fl & ED_ALIVE) || (e->fl & hide))
                continue;
            p = ed_m4_point(&A, ED_GVP(d, e->v[0])->p);
            q = ed_m4_point(&A, ED_GVP(d, e->v[1])->p);
            if (!ed_pick_cut_away(ed_v3_lerp(p, q, 0.5)) &&
                ed_cam_project(cam, ed_v3_lerp(p, q, 0.5), &x0, &y0) &&
                (dd = hypot(x0 - sx, y0 - sy)) < b->dm) {
                b->dm = dd;
                b->pm = ed_v3_lerp(p, q, 0.5);
            }
            if (!ed_cam_segment(cam, p, q, seg))
                continue;
            dd = sdist(seg[0], seg[1], seg[2], seg[3], sx, sy);
            if (dd <= b->ap && b->nn < NEAR_MAX) {
                b->na[b->nn] = p;
                b->nb[b->nn++] = q;
            }
            if (dd < b->dg && !ed_pick_cut_away(ray_seg(o, r, p, q))) {
                b->dg = dd;
                b->pg = ray_seg(o, r, p, q);
                b->ga = p;
                b->gb = q;
            }
        }
        inst_walk(ic, d, &A, depth + 1, cam, sx, sy, o, r, hide, b);
    }
}

/* ---- linear candidates from the anchor ---------------------------- */

typedef struct {
    ed_v3 d;            /* unit */
    int   type;         /* ED_INF_RED.., PARALLEL, PERP */
    ed_v3 ea, eb;       /* the reference edge */
} idir;

static int add_dir(idir *v, int n, ed_v3 d, int type, ed_v3 a, ed_v3 b)
{
    int i;

    if (n >= MAXDIR || ed_v3_len(d) < 1e-12)
        return n;
    d = ed_v3_norm(d);
    if (type != ED_INF_RED && type != ED_INF_GREEN && type != ED_INF_BLUE &&
        is_axial(d))
        return n;               /* the axis itself is already there */
    for (i = 0; i < n; i++)
        if (fabs(fabs(ed_v3_dot(v[i].d, d)) - 1.0) <= AXIAL)
            return n;           /* that direction is already there */
    v[n].d = d;
    v[n].type = type;
    v[n].ea = a;
    v[n].eb = b;
    return n + 1;
}

/* parallel to an edge a-b, and perpendicular to it in the planes with
   normals nrm[0..nn-1] (its faces), or else across the vertical */
static int edge_dirs(idir *v, int n, ed_v3 a, ed_v3 b, const ed_v3 *nrm,
                     int nn)
{
    ed_v3 d = ed_v3_norm(ed_v3_sub(b, a)), up = ed_v3_make(0, 0, 1);
    int i;

    if (ed_v3_len(d) < 1e-12)
        return n;
    n = add_dir(v, n, d, ED_INF_PARALLEL, a, b);
    for (i = 0; i < nn; i++)
        n = add_dir(v, n, ed_v3_cross(d, nrm[i]), ED_INF_PERP, a, b);
    if (nn == 0 && fabs(d.z) < 1.0 - AXIAL)
        n = add_dir(v, n, ed_v3_cross(d, up), ED_INF_PERP, a, b);
    return n;
}

/* The directions to try from the anchor: the axes, then the remembered
   edges and the edges at the anchor (parallel, perpendicular). */
static int directions(const ed_icache *ic, ed_eset *s, ed_v3 anchor,
                      int linear, idir *v)
{
    ed_v3 z = ed_v3_make(0, 0, 0), nrm[2];
    ed_h a, e, e0, c, c0;
    int n = 0, k, ne = 0, nn;

    for (k = 0; k < 3; k++)
        n = add_dir(v, n, axis_dir(k), ED_INF_RED + k, z, z);
    if (!linear)
        return n;
    for (k = 0; k < ED_INF_REFS; k++)
        if (ic->ref[k].kind == 2)
            n = edge_dirs(v, n, ic->ref[k].p, ic->ref[k].q, NULL, 0);
    a = ed_g_near_vert(s, anchor, s->tol);
    if (a == 0 || (e0 = ED_GVP(s, a)->e) == 0)
        return n;
    e = e0;
    do {
        nn = 0;
        c0 = c = ED_GEP(s, e)->c;
        if (c0 != 0)
            do {
                if (nn < 2)
                    nrm[nn++] = ED_GFP(s, ed_g_cface(s, c))->pl.n;
                c = ED_GCP(s, c)->rn;
            } while (c != c0);
        n = edge_dirs(v, n, ED_GVP(s, a)->p,
                      ED_GVP(s, ed_g_other(s, e, a))->p, nrm, nn);
        e = ed_g_dnext(s, e, a);
    } while (e != e0 && ++ne < ANCHOR_E);
    return n;
}

/* On the line anchor + t d at p: a remembered point R in line with it
   (the foot of R on the line near p).  Returns 1 and moves p. */
static int in_line(const ed_icache *ic, const ed_camera *cam, ed_v3 anchor,
                   ed_v3 d, double ap, ed_v3 *p, ed_v3 *ref)
{
    ed_v3 q, R, p0 = *p;
    double best = ap, dd, t, x0, y0;
    int k, found = 0;

    if (!ed_cam_project(cam, p0, &x0, &y0))
        return 0;
    for (k = 0; k < ED_INF_REFS; k++) {
        if (ic->ref[k].kind != 1)
            continue;
        R = ic->ref[k].p;
        t = ed_v3_dot(ed_v3_sub(R, anchor), d);
        q = ed_v3_add(anchor, ed_v3_scale(d, t));
        if (fabs(t) < 1e-9 || ed_v3_dist(q, R) < 1e-9)
            continue;           /* at the anchor, or on the line itself */
        dd = sdist_pt(cam, q, x0, y0);
        if (dd <= best) {
            best = dd;
            *p = q;
            *ref = R;
            found = 1;
        }
    }
    return found;
}

/* From Point without a line from the anchor: the cursor near one axis
   line through a remembered point (the point on it under the cursor),
   or near two that cross (the crossing).  pl (may be NULL): only lines
   in that plane, and the point is put into it.  Returns 1 if found. */
static int from_point(const ed_icache *ic, const ed_camera *cam, ed_v3 o,
                      ed_v3 r, double sx, double sy, double ap,
                      const ed_plane *pl, ed_inf *out)
{
    double dd, d1 = ap, d2 = ap, b, den, u;
    int k, j, i1 = -1, k1 = -1, i2 = -1, k2 = -1;
    ed_v3 R, w, p;

    for (k = 0; k < ED_INF_REFS; k++) {
        if (ic->ref[k].kind != 1)
            continue;
        R = ic->ref[k].p;
        for (j = 0; j < 3; j++) {
            if (pl != NULL && (fabs(ed_v3_dot(axis_dir(j), pl->n)) > AXIAL ||
                               fabs(ed_plane_dist(pl, R)) > 1e-6))
                continue;
            if (!line_dist(cam, R, axis_dir(j), sx, sy, &dd) || dd > ap)
                continue;
            if (dd <= d1) {
                if (k1 >= 0 && j != k1) {
                    d2 = d1;
                    i2 = i1;
                    k2 = k1;
                }
                d1 = dd;
                i1 = k;
                k1 = j;
            } else if (dd <= d2 && j != k1) {
                d2 = dd;
                i2 = k;
                k2 = j;
            }
        }
    }
    if (i1 < 0)
        return 0;
    memset(out, 0, sizeof *out);
    out->type = ED_INF_FROMPT;
    out->axis = -1;
    out->ref[0] = ic->ref[i1].p;
    out->nref = 1;
    if (i2 >= 0) {
        /* the two lines R1 + t e1 and R2 + u e2 (axes: perpendicular) */
        w = ed_v3_sub(ic->ref[i1].p, ic->ref[i2].p);
        b = ed_v3_dot(axis_dir(k1), axis_dir(k2));
        den = 1.0 - b * b;
        if (den > 1e-12) {
            u = (ed_v3_dot(axis_dir(k2), w) -
                 b * ed_v3_dot(axis_dir(k1), w)) / den;
            p = ed_v3_add(ic->ref[i2].p, ed_v3_scale(axis_dir(k2), u));
            /* they must really cross, not only on the screen */
            R = ed_v3_add(ic->ref[i1].p, ed_v3_scale(axis_dir(k1),
                    ed_v3_dot(ed_v3_sub(p, ic->ref[i1].p), axis_dir(k1))));
            if (ed_v3_dist(R, p) <= 1e-6 * (1.0 + ed_v3_len(p))) {
                out->p = R;
                out->ref[1] = ic->ref[i2].p;
                out->nref = 2;
                return 1;
            }
        }
    }
    out->p = ray_line(o, r, ic->ref[i1].p, axis_dir(k1));
    if (pl != NULL)
        out->p = ed_plane_project(pl, out->p);
    return 1;
}

/* ---- guides ---------------------------------------------------------- */

/* closest points of the lines a + t u and b + s v (u, v unit): the
   point on the first; 0 if parallel */
static int line_line(ed_v3 a, ed_v3 u, ed_v3 b, ed_v3 v, ed_v3 *pa,
                     ed_v3 *pb)
{
    ed_v3 w = ed_v3_sub(a, b);
    double c = ed_v3_dot(u, v), den = 1.0 - c * c, t, k;

    if (den < 1e-12)
        return 0;
    t = (c * ed_v3_dot(v, w) - ed_v3_dot(u, w)) / den;
    k = (ed_v3_dot(v, w) - c * ed_v3_dot(u, w)) / den;
    *pa = ed_v3_add(a, ed_v3_scale(u, t));
    *pb = ed_v3_add(b, ed_v3_scale(v, k));
    return 1;
}

/* Guide points and crossings: the nearest guide point (*dp), the
   nearest crossing in 3D of two lines near the pointer (*dx: guide
   lines, the context's edges, edges in groups; not two of the context's
   own edges, which meet only at their ends), the nearest guide line
   (*dl), each within ap. */
typedef struct {
    double dp, dx, dl;
    ed_v3  pp, px, pl, la, lb;
} gbest;

typedef struct {
    ed_v3  a, d;        /* d unit */
    double l;           /* length; < 0 a guide (no ends) */
    int    own;         /* an edge of the context */
} nline;

static int nl_add(nline *v, int n, ed_v3 a, ed_v3 b, int guide, int own)
{
    ed_v3 d = ed_v3_sub(b, a);
    double l = ed_v3_len(d);

    if (n >= 3 * NEAR_MAX || l <= 0.0)
        return n;
    v[n].a = a;
    v[n].d = ed_v3_scale(d, 1.0 / l);
    v[n].l = guide ? -1.0 : l;
    v[n].own = own;
    return n + 1;
}

static int nl_on(const nline *L, ed_v3 p, double tol)
{
    double t;

    if (L->l < 0.0)
        return 1;
    t = ed_v3_dot(ed_v3_sub(p, L->a), L->d);
    return t >= -tol && t <= L->l + tol;
}

static void guide_cands(ed_eset *s, const ed_icache *ic,
                        const ed_camera *cam, double sx, double sy,
                        double ap, ed_v3 o, ed_v3 r, ed_u32 hide,
                        const ibest *ib, gbest *b)
{
    nline L[3 * NEAR_MAX];
    int ng = 0, ne = 0, nl = 0, i, j, n;
    const ed_gguide *g;
    const ed_gedge *e;
    ed_v3 pa, pb, gp[NEAR_MAX], gd[NEAR_MAX];
    double dd, seg[4], tol = 10.0 * s->tol;

    b->dp = b->dx = b->dl = 1e30;
    n = ED_GN(s, ED_GG);
    for (i = 1; i < n; i++) {
        if (!ed_g_alive(s, ED_GG, (ed_h)i))
            continue;
        g = ED_GGP(s, i);
        if (g->fl & ED_D_POINT) {
            dd = sdist_pt(cam, g->p, sx, sy);
            if (dd <= ap && dd < b->dp) {
                b->dp = dd;
                b->pp = g->p;
            }
        } else if (line_dist(cam, g->p, g->d, sx, sy, &dd) && dd <= ap) {
            if (ng < NEAR_MAX) {
                gp[ng] = g->p;
                gd[ng++] = g->d;
            }
            if (dd < b->dl) {
                b->dl = dd;
                b->pl = ray_line(o, r, g->p, g->d);
                b->la = g->p;
                b->lb = ed_v3_add(g->p, g->d);
            }
        }
    }
    if (ng == 0 && ib->nn == 0)
        return;
    /* the lines, solid first: a crossing is taken on the first line of
       the pair, so it lies exactly on an edge when one is in it */
    n = ED_GN(s, ED_GE);
    for (i = 1; i < n && ne < NEAR_MAX; i++) {
        e = ED_GEP(s, i);
        if (!(e->fl & ED_ALIVE) || (e->fl & hide))
            continue;
        if (ic->ok[e->v[0]] && ic->ok[e->v[1]]) {
            seg[0] = ic->xy[2 * e->v[0]];
            seg[1] = ic->xy[2 * e->v[0] + 1];
            seg[2] = ic->xy[2 * e->v[1]];
            seg[3] = ic->xy[2 * e->v[1] + 1];
        } else if (!ed_cam_segment(cam, ED_GVP(s, e->v[0])->p,
                                   ED_GVP(s, e->v[1])->p, seg)) {
            continue;
        }
        if (sdist(seg[0], seg[1], seg[2], seg[3], sx, sy) <= ap) {
            nl = nl_add(L, nl, ED_GVP(s, e->v[0])->p, ED_GVP(s, e->v[1])->p,
                        0, 1);
            ne++;
        }
    }
    for (i = 0; i < ib->nn; i++)
        nl = nl_add(L, nl, ib->na[i], ib->nb[i], 0, 0);
    for (i = 0; i < ng; i++)
        nl = nl_add(L, nl, gp[i], ed_v3_add(gp[i], gd[i]), 1, 0);
    for (i = 0; i < nl; i++)
        for (j = i + 1; j < nl; j++) {
            if ((L[i].own && L[j].own) ||
                !line_line(L[i].a, L[i].d, L[j].a, L[j].d, &pa, &pb) ||
                ed_v3_dist(pa, pb) > tol || !nl_on(&L[i], pa, tol) ||
                !nl_on(&L[j], pb, tol))
                continue;
            dd = sdist_pt(cam, pa, sx, sy);
            if (dd <= ap && dd < b->dx) {
                b->dx = dd;
                b->px = pa;
            }
        }
}

/* The anchor's axis line that crosses the line through ea, eb (an edge
   when seg, else a guide) in 3D near the pointer: the axis, and the
   crossing in *p; -1 if none.  If the line lies on an axis line through
   the anchor, that axis, and *p stays. */
static int axis_cross(const ed_camera *cam, ed_v3 anchor, ed_v3 ea,
                      ed_v3 eb, int seg, double sx, double sy, double ap,
                      double tol, ed_v3 *p)
{
    nline L;
    ed_v3 pa, pb;
    double dd, bd = ap;
    int k, bk = -1;

    if (nl_add(&L, 0, ea, eb, !seg, 0) == 0)
        return -1;
    for (k = 0; k < 3; k++)
        if (1.0 - fabs(ed_v3_dot(axis_dir(k), L.d)) < 1e-12) {
            pa = ed_v3_sub(anchor, L.a);
            if (ed_v3_len(ed_v3_sub(pa, ed_v3_scale(L.d, ed_v3_dot(pa, L.d))))
                <= tol)
                return k;               /* along the axis itself */
        } else if (line_line(anchor, axis_dir(k), L.a, L.d, &pa, &pb) &&
            ed_v3_dist(pa, pb) <= tol && nl_on(&L, pb, tol) &&
            ed_v3_dist(pb, anchor) > tol &&
            (dd = sdist_pt(cam, pb, sx, sy)) <= bd) {
            bd = dd;
            bk = k;
            *p = pb;
        }
    return bk;
}

/* Does a face hide point p?  The ray from the eye to p meets a face of
   s, or of a group in it, before p.  A face that p lies on does not
   hide it.  A point that the section plane cuts away is hidden too. */
/* ---- the section cut ------------------------------------------------ */

/* point i of the cut, in the set's space */
static ed_v3 cut_pt(const ed_icache *ic, int i)
{
    ed_v3 p;

    p = ic->cv[i];
    if (ic->tos != NULL)
        p = ed_m4_point(ic->tos, p);
    return p;
}

/* Where the ray o + t r (the set's space) meets a cap of the cut: 1 and
   its t, else 0.  Even-odd over each cap's loops, in the plane. */
static int cap_hit(const ed_icache *ic, const ed_camera *cam, ed_v3 o,
                   ed_v3 r, double *tp)
{
    ed_v3 ow = o, rw = r, n = ic->cpl.n, u, v, p, a, b;
    double t, pu, pv, au, av, bu, bv;
    int c, l, j, k = 0, at = 0, in, len;

    if (ic->nk <= 0 || ic->cv == NULL)
        return 0;
    if (ic->tow != NULL) {
        ow = ed_m4_point(ic->tow, o);
        rw = ed_m4_dir(ic->tow, r);
    }
    if (!ed_plane_ray(&ic->cpl, ow, rw, &t) || (t <= 0.0 && !cam->ortho))
        return 0;
    p = ed_v3_add(ow, ed_v3_scale(rw, t));
    u = fabs(n.x) < 0.9 ? ed_v3_make(1.0, 0.0, 0.0)
                        : ed_v3_make(0.0, 1.0, 0.0);
    u = ed_v3_norm(ed_v3_cross(n, u));
    v = ed_v3_cross(n, u);
    pu = ed_v3_dot(p, u);
    pv = ed_v3_dot(p, v);
    for (c = 0; c < ic->nk; c++) {
        in = 0;
        for (l = 0; l < ic->knl[c]; l++, k++) {
            len = ic->klen[k];
            for (j = 0; j < len; j++) {
                a = ic->cv[ic->kidx[at + j]];
                b = ic->cv[ic->kidx[at + (j + 1) % len]];
                au = ed_v3_dot(a, u);
                av = ed_v3_dot(a, v);
                bu = ed_v3_dot(b, u);
                bv = ed_v3_dot(b, v);
                if ((av > pv) != (bv > pv) &&
                    pu < au + (pv - av) * (bu - au) / (bv - av))
                    in = !in;
            }
            at += len;
        }
        if (in) {
            *tp = t;
            return 1;
        }
    }
    return 0;
}

static int covered(const ed_icache *ic, ed_eset *s, const ed_camera *cam,
                   ed_v3 p)
{
    ed_v3 o, r, q;
    double x, y, t, tc;

    if (ed_pick_cut_away(p))    /* the section plane cuts it away */
        return 1;
    if (!ic->faces || !ed_cam_project(cam, p, &x, &y))
        return 0;
    ed_cam_ray(cam, x, y, &o, &r);
    t = ed_v3_dot(ed_v3_sub(p, o), r);
    /* a cap hides what is behind it, as a face does */
    if (cap_hit(ic, cam, o, r, &tc) &&
        tc * ed_v3_dot(r, r) < t - COVER * (1.0 + fabs(t)))
        return 1;
    if (!ed_pick_surface(cam, s, ic->sets, ic->nsets, x, y, &q))
        return 0;
    return ed_v3_dot(ed_v3_sub(q, o), r) < t - COVER * (1.0 + fabs(t));
}

/* ---- the engine ---------------------------------------------------- */

void ed_infer(ed_icache *ic, ed_eset *s, const ed_camera *cam, double sx,
              double sy, double ap, const ed_v3 *anchor,
              const ed_ilock *lock, int hidden, ed_inf *out)
{
    ed_u32 hide = hidden ? 0u : (ED_E_HIDDEN | ED_E_SOFT);
    ed_v3 o, r, d, p, best_p = ed_v3_make(0, 0, 0), ea, eb, R;
    double bd, dd, x0, y0, seg[4], t;
    int i, n, best = ED_INF_FREE, k, bk = -1, grp = 0, nd, ax = -1;
    ibest ib;
    ed_m4 I;
    ed_h bent = 0;
    const ed_gedge *e;
    const ed_gcurve *u;
    ed_plane pl;
    ed_hit h;
    idir dirs[MAXDIR];
    gbest gb;
    nline nl1;

    if (ic->rset != s) {        /* another context: other coordinates */
        ed_inf_forget(ic);
        ic->rset = s;
    }
    project(ic, s, cam);
    ed_cam_ray(cam, sx, sy, &o, &r);
    memset(out, 0, sizeof *out);
    out->axis = -1;
    ib.de = ib.dm = ib.dg = 1e30;
    ib.ap = ap;
    ib.nn = 0;
    if (ic->sets != NULL && s->p[ED_GI].live > 0) {
        ed_m4_ident(&I);
        inst_walk(ic, s, &I, 0, cam, sx, sy, o, r, hide, &ib);
    }
    ea = eb = best_p;
    guide_cands(s, ic, cam, sx, sy, ap, o, r, hide, &ib, &gb);

    /* 1. endpoints, guide points, then the origin */
    bd = ap;
    for (i = 1; i < ic->n; i++) {
        if (!ic->ok[i])
            continue;
        dd = hypot(ic->xy[2 * i] - sx, ic->xy[2 * i + 1] - sy);
        if (dd <= bd && !covered(ic, s, cam, ED_GVP(s, i)->p)) {
            bd = dd;
            best = ED_INF_ENDPOINT;
            bent = (ed_h)i;
            best_p = ED_GVP(s, i)->p;
        }
    }
    if (best == ED_INF_FREE && ib.de <= ap && !covered(ic, s, cam, ib.pe)) {
        best = ED_INF_ENDPOINT;
        best_p = ib.pe;
        grp = 1;
    }
    /* the ends of the section cut's lines */
    if (best == ED_INF_FREE && ic->ncs > 0) {
        bd = ap;
        for (i = 0; i < ic->ncs; i++) {
            p = cut_pt(ic, ic->cs[i]);
            if (ed_cam_project(cam, p, &x0, &y0) &&
                (dd = hypot(x0 - sx, y0 - sy)) <= bd &&
                !covered(ic, s, cam, p)) {
                bd = dd;
                best = ED_INF_SECTPT;
                best_p = p;
            }
        }
    }
    if (best == ED_INF_FREE && gb.dp <= ap) {
        best = ED_INF_GPOINT;
        best_p = gb.pp;
    }
    if (best == ED_INF_FREE &&
        ed_cam_project(cam, ed_v3_make(0, 0, 0), &x0, &y0) &&
        hypot(x0 - sx, y0 - sy) <= ap &&
        !covered(ic, s, cam, ed_v3_make(0, 0, 0))) {
        best = ED_INF_ORIGIN;
        best_p = ed_v3_make(0, 0, 0);
    }
    /* 2. intersections, midpoints and centers, 3. on edge, on a guide */
    if (best == ED_INF_FREE) {
        n = ED_GN(s, ED_GE);
        bd = ap;
        if (gb.dx <= ap) {
            bd = gb.dx;
            best = ED_INF_ISECT;
            best_p = gb.px;
        }
        for (i = 1; i < n; i++) {
            e = ED_GEP(s, i);
            if (!(e->fl & ED_ALIVE) || (e->fl & hide) || !ic->ok[e->v[0]] ||
                !ic->ok[e->v[1]])
                continue;
            /* the 3D midpoint projected: in perspective it is not the
               middle of the projected ends */
            p = ed_v3_lerp(ED_GVP(s, e->v[0])->p, ED_GVP(s, e->v[1])->p,
                           0.5);
            dd = sdist_pt(cam, p, sx, sy);
            if (dd <= bd && !covered(ic, s, cam, p)) {
                bd = dd;
                best = ED_INF_MIDPOINT;
                bent = (ed_h)i;
                best_p = p;
            }
        }
        n = ED_GN(s, ED_GU);
        for (i = 1; i < n; i++) {
            if (!ed_g_alive(s, ED_GU, (ed_h)i))
                continue;
            u = ED_GUP(s, i);
            dd = sdist_pt(cam, u->c, sx, sy);
            if (dd <= bd && !covered(ic, s, cam, u->c)) {
                bd = dd;
                best = ED_INF_CENTER;
                bent = 0;
                best_p = u->c;
            }
        }
    }
    if (best == ED_INF_FREE && ib.dm <= ap && !covered(ic, s, cam, ib.pm)) {
        best = ED_INF_MIDPOINT;
        best_p = ib.pm;
        grp = 1;
    }
    if (best == ED_INF_FREE) {
        n = ED_GN(s, ED_GE);
        bd = ap;
        for (i = 1; i < n; i++) {
            e = ED_GEP(s, i);
            if (!(e->fl & ED_ALIVE) || (e->fl & hide))
                continue;
            if (ic->ok[e->v[0]] && ic->ok[e->v[1]]) {
                seg[0] = ic->xy[2 * e->v[0]];
                seg[1] = ic->xy[2 * e->v[0] + 1];
                seg[2] = ic->xy[2 * e->v[1]];
                seg[3] = ic->xy[2 * e->v[1] + 1];
            } else if (!ed_cam_segment(cam, ED_GVP(s, e->v[0])->p,
                                       ED_GVP(s, e->v[1])->p, seg)) {
                continue;
            }
            dd = sdist(seg[0], seg[1], seg[2], seg[3], sx, sy);
            if (dd <= bd &&
                !covered(ic, s, cam, ray_seg(o, r, ED_GVP(s, e->v[0])->p,
                                             ED_GVP(s, e->v[1])->p))) {
                bd = dd;
                best = ED_INF_ONEDGE;
                bent = (ed_h)i;
            }
        }
        if (best == ED_INF_ONEDGE) {
            e = ED_GEP(s, bent);
            ea = ED_GVP(s, e->v[0])->p;
            eb = ED_GVP(s, e->v[1])->p;
            best_p = ray_seg(o, r, ea, eb);
        }
    }
    if (best == ED_INF_FREE && ib.dg <= ap && !covered(ic, s, cam, ib.pg)) {
        best = ED_INF_ONEDGE;
        best_p = ib.pg;
        ea = ib.ga;
        eb = ib.gb;
        grp = 1;
    }
    if (best == ED_INF_FREE && ic->ncs > 1) {
        bd = ap;
        for (i = 0; i + 1 < ic->ncs; i += 2) {
            d = cut_pt(ic, ic->cs[i]);
            R = cut_pt(ic, ic->cs[i + 1]);
            if (!ed_cam_segment(cam, d, R, seg))
                continue;
            dd = sdist(seg[0], seg[1], seg[2], seg[3], sx, sy);
            p = ray_seg(o, r, d, R);
            if (dd <= bd && !covered(ic, s, cam, p)) {
                bd = dd;
                best = ED_INF_ONSECT;
                best_p = p;
                ea = d;
                eb = R;
            }
        }
    }
    if (best == ED_INF_FREE && gb.dl <= ap) {
        best = ED_INF_ONGUIDE;
        best_p = gb.pl;
        ea = gb.la;
        eb = gb.lb;
    }

    /* on an edge or a guide where an axis from the anchor crosses it:
       there, and on that axis */
    if (anchor != NULL && (lock == NULL || !lock->on) &&
        (best == ED_INF_ONEDGE || best == ED_INF_ONGUIDE ||
         best == ED_INF_ONSECT)) {
        p = best_p;
        ax = axis_cross(cam, *anchor, ea, eb, best != ED_INF_ONGUIDE, sx, sy,
                        ap, 10.0 * s->tol, &p);
        if (ax >= 0)
            best_p = p;
    }

    /* what the pointer is on, for inference memory */
    ic->lastk = best == ED_INF_FREE ? 0 :
                best == ED_INF_ONEDGE || best == ED_INF_ONGUIDE ||
                best == ED_INF_ONSECT ? 2 : 1;
    ic->lastp = ic->lastk == 2 ? ea : best_p;
    ic->lastq = eb;

    /* a plane lock (shape tools): points found above are projected into
       it, an axis through the anchor in the plane comes next (in line
       with a remembered point, if one is), then From Point in the plane,
       else the ray meets the plane */
    if (lock != NULL && lock->on == 3) {
        pl = lock->pl;
        if (best != ED_INF_FREE) {
            out->type = best;
            out->p = ed_plane_project(&pl, best_p);
            out->ent = grp ? 0 : bent;
            out->grp = grp;
            return;
        }
        if (anchor != NULL) {
            bd = AXIS_AP * ap;
            for (k = 0; k < 3; k++) {
                if (fabs(ed_v3_dot(axis_dir(k), pl.n)) > 1e-9)
                    continue;
                if (line_dist(cam, *anchor, axis_dir(k), sx, sy, &dd) &&
                    dd <= bd) {
                    bd = dd;
                    bk = k;
                }
            }
            if (bk >= 0) {
                out->type = ED_INF_RED + bk;
                out->axis = bk;
                out->p = ray_line(o, r, *anchor, axis_dir(bk));
                if (in_line(ic, cam, *anchor, axis_dir(bk), ap, &out->p,
                            &R)) {
                    out->type = ED_INF_FROMPT;
                    out->ref[0] = R;
                    out->nref = 1;
                }
                return;
            }
        }
        if (from_point(ic, cam, o, r, sx, sy, ap, &pl, out))
            return;
        out->type = ED_INF_FREE;
        if (ed_plane_ray(&pl, o, r, &t) && (t > 0.0 || cam->ortho) &&
            t < 100.0 * cam->dist)
            out->p = ed_v3_add(o, ed_v3_scale(r, t));
        else
            out->p = ed_plane_project(&pl, ed_cam_at_depth(cam, sx, sy));
        return;
    }

    /* a lock: the point is on the locked line; a point inference found
       above is projected onto it (so the line stops in line with it),
       and so is a remembered point near it */
    if (anchor != NULL && lock != NULL && lock->on) {
        if (lock->on == 1)      /* not ?: with a const struct: IRIX cc */
            d = axis_dir(lock->axis);
        else
            d = lock->dir;
        if ((best == ED_INF_ONEDGE || best == ED_INF_ONGUIDE ||
             best == ED_INF_ONSECT) &&
            nl_add(&nl1, 0, ea, eb, best == ED_INF_ONGUIDE, 0) &&
            line_line(*anchor, d, nl1.a, nl1.d, &p, &R) &&
            nl_on(&nl1, R, 10.0 * s->tol))
            ;       /* where the locked line comes nearest the edge */
        else if (best != ED_INF_FREE)
            p = ed_v3_add(*anchor, ed_v3_scale(d, ed_v3_dot(
                    ed_v3_sub(best_p, *anchor), d)));
        else
            p = ray_line(o, r, *anchor, d);
        out->type = lock->on == 1 ? ED_INF_RED + lock->axis : ED_INF_LINE;
        out->axis = lock->on == 1 ? lock->axis : -1;
        if (best == ED_INF_FREE && in_line(ic, cam, *anchor, d, ap, &p, &R)) {
            out->type = ED_INF_FROMPT;
            out->ref[0] = R;
            out->nref = 1;
        }
        out->p = p;
        return;
    }
    if (best != ED_INF_FREE) {
        out->type = best;
        out->p = best_p;
        out->ent = grp ? 0 : bent;
        out->grp = grp;
        out->axis = ax;
        return;
    }

    /* 4. along a direction from the anchor: an axis, or parallel or
       perpendicular to a reference edge; in line with a remembered
       point if one is */
    if (anchor != NULL && ed_cam_project(cam, *anchor, &x0, &y0)) {
        nd = directions(ic, s, *anchor, 1, dirs);
        bd = AXIS_AP * ap;
        for (k = 0; k < nd; k++)
            if (line_dist(cam, *anchor, dirs[k].d, sx, sy, &dd) &&
                (dd < bd || (dd <= bd && k < 3))) {
                bd = dd;
                bk = k;
            }
        if (bk >= 0) {
            out->type = dirs[bk].type;
            out->axis = bk < 3 ? bk : -1;
            out->ea = dirs[bk].ea;
            out->eb = dirs[bk].eb;
            out->p = ray_line(o, r, *anchor, dirs[bk].d);
            if (in_line(ic, cam, *anchor, dirs[bk].d, ap, &out->p, &R)) {
                out->type = ED_INF_FROMPT;
                out->ref[0] = R;
                out->nref = 1;
            }
            return;
        }
    }

    /* 5. From Point: axis lines through remembered points */
    if (from_point(ic, cam, o, r, sx, sy, ap, NULL, out))
        return;

    /* 6. on a cap of the section cut, unless a face is in front of
       it; on a face */
    k = ed_pick_face(cam, s, sx, sy, &h);
    if (ic->faces && cap_hit(ic, cam, o, r, &t) &&
        (!k || ed_v3_dot(ed_v3_sub(h.p, o), r) >
               t * ed_v3_dot(r, r) * (1.0 - COVER))) {
        out->type = ED_INF_ONCAP;
        out->p = ed_v3_add(o, ed_v3_scale(r, t));
        return;
    }
    if (k) {
        out->type = ED_INF_ONFACE;
        out->p = h.p;
        out->ent = h.h;
        return;
    }

    /* 7. the drawing plane: the ground, or through the anchor across the
       axis that faces the camera most */
    out->type = ED_INF_FREE;
    if (anchor != NULL) {
        k = 0;
        if (fabs(cam->fwd.y) > fabs(cam->fwd.x))
            k = 1;
        if (fabs(cam->fwd.z) > fabs(k ? cam->fwd.y : cam->fwd.x))
            k = 2;
        pl = ed_plane_make(*anchor, axis_dir(k));
    } else {
        pl = ed_plane_make(ed_v3_make(0, 0, 0), ed_v3_make(0, 0, 1));
    }
    if (ed_plane_ray(&pl, o, r, &t) && (t > 0.0 || cam->ortho) &&
        t < 100.0 * cam->dist)
        out->p = ed_v3_add(o, ed_v3_scale(r, t));
    else
        out->p = ed_cam_at_depth(cam, sx, sy);
}

/* ---- overlays ------------------------------------------------------ */

static ed_oitem *item(ed_oitem *ov, int *n, int max, int kind)
{
    ed_oitem *o;

    if (*n >= max)
        return NULL;
    o = &ov[(*n)++];
    memset(o, 0, sizeof *o);
    o->kind = kind;
    return o;
}

static void seg_item(ed_oitem *ov, int *n, int max, const ed_camera *cam,
                     ed_v3 a, ed_v3 b, int color, int dash, int width)
{
    double seg[4];
    ed_oitem *o;

    if (!ed_cam_segment(cam, a, b, seg) ||
        (o = item(ov, n, max, ED_OV_LINE)) == NULL)
        return;
    o->x0 = (int)floor(seg[0] + 0.5);
    o->y0 = (int)floor(seg[1] + 0.5);
    o->x1 = (int)floor(seg[2] + 0.5);
    o->y1 = (int)floor(seg[3] + 0.5);
    o->color = color;
    o->dash = dash;
    o->width = width;
}

/* the axis a vector runs along most */
static int main_axis(ed_v3 v)
{
    double x = fabs(v.x), y = fabs(v.y), z = fabs(v.z);

    return x >= y && x >= z ? 0 : y >= z ? 1 : 2;
}

int ed_inf_overlay(const ed_inf *f, const ed_camera *cam,
                   const ed_v3 *anchor, int locked,
                   const char *const *tips, int sx, int sy,
                   ed_oitem *ov, int max)
{
    static const int glyph[ED_INF_COUNT] = {
        -1, ED_GL_CIRCLE, ED_GL_CIRCLE, ED_GL_SQUARE, ED_GL_DIAMOND,
        -1, -1, -1, ED_GL_CIRCLE, -1, ED_GL_CIRCLE, -1, -1, -1,
        ED_GL_CROSS, ED_GL_SQUARE, ED_GL_CROSS, ED_GL_CIRCLE, ED_GL_SQUARE,
        ED_GL_DIAMOND
    };
    static const int color[ED_INF_COUNT] = {
        ED_COL_EDGE, ED_COL_GREEN, ED_COL_CYAN, ED_COL_RED, ED_COL_BLUE,
        ED_COL_RED, ED_COL_GREEN, ED_COL_BLUE, ED_COL_YELLOW, ED_COL_MAGENTA,
        ED_COL_GREEN, ED_COL_EDGE, ED_COL_MAGENTA, ED_COL_MAGENTA,
        ED_COL_EDGE, ED_COL_EDGE, ED_COL_RED, ED_COL_RED, ED_COL_RED,
        ED_COL_BLUE
    };
    double x, y;
    int n = 0, i, lc;
    ed_oitem *o;

    /* the line from the anchor: in the axis color on an axis, magenta
       on a held direction or a reference edge */
    if (anchor != NULL) {
        lc = f->axis >= 0 ? ED_COL_RED + f->axis :
             f->type == ED_INF_LINE || f->type == ED_INF_PARALLEL ||
             f->type == ED_INF_PERP ? ED_COL_MAGENTA : ED_COL_EDGE;
        seg_item(ov, &n, max, cam, *anchor, f->p, lc, ED_DASH_SOLID,
                 locked ? 3 : 1);
    }
    /* From Point: dotted from each remembered point, in its axis color */
    if (f->type == ED_INF_FROMPT)
        for (i = 0; i < f->nref && i < 2; i++)
            if (ed_v3_dist(f->ref[i], f->p) > 0.0)
                seg_item(ov, &n, max, cam, f->ref[i], f->p, ED_COL_RED +
                         main_axis(ed_v3_sub(f->p, f->ref[i])),
                         ED_DASH_DOT, 1);
    /* Parallel, Perpendicular: the reference edge in magenta */
    if (f->type == ED_INF_PARALLEL || f->type == ED_INF_PERP)
        seg_item(ov, &n, max, cam, f->ea, f->eb, ED_COL_MAGENTA,
                 ED_DASH_SOLID, 3);
    if (glyph[f->type] >= 0 && ed_cam_project(cam, f->p, &x, &y) &&
        (o = item(ov, &n, max, ED_OV_GLYPH)) != NULL) {
        o->x0 = (int)floor(x + 0.5);
        o->y0 = (int)floor(y + 0.5);
        o->color = f->grp ? ED_COL_MAGENTA : color[f->type];
        o->shape = glyph[f->type];
    }
    if (tips != NULL && tips[f->type] != NULL && tips[f->type][0] != '\0' &&
        (o = item(ov, &n, max, ED_OV_TEXT)) != NULL) {
        o->x0 = sx + 14;
        o->y0 = sy + 14;
        o->text = tips[f->type];
    }
    return n;
}
