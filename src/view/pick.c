/* pick.c - picking edges and faces (ARCHITECTURE 6.2). */
#include <math.h>
#include "port/ed_port.h"
#include "view/pick.h"
#include "view/dimline.h"
#include "geom/section.h"

/* ---- the section cut -------------------------------------------------- */

/* the cut in the space of the set being picked in; NULL: none */
static const ed_plane *cut;
static ed_plane cut0;

/* pl as seen in a space that M places in pl's own */
static void plane_in(const ed_plane *pl, const ed_m4 *M, ed_plane *out)
{
    ed_v3 n, o = ed_m4_point(M, ed_v3_make(0.0, 0.0, 0.0));
    double len;

    n.x = ed_v3_dot(pl->n, ed_m4_dir(M, ed_v3_make(1.0, 0.0, 0.0)));
    n.y = ed_v3_dot(pl->n, ed_m4_dir(M, ed_v3_make(0.0, 1.0, 0.0)));
    n.z = ed_v3_dot(pl->n, ed_m4_dir(M, ed_v3_make(0.0, 0.0, 1.0)));
    len = ed_v3_len(n);
    out->n = n;
    out->d = ed_plane_dist(pl, o);
    if (len > 0.0) {
        out->n = ed_v3_scale(n, 1.0 / len);
        out->d /= len;
    }
}

void ed_pick_cut(const ed_plane *pl, const ed_m4 *M)
{
    cut = NULL;
    if (pl == NULL)
        return;
    cut0 = *pl;
    if (M != NULL)
        plane_in(pl, M, &cut0);
    cut = &cut0;
}

int ed_pick_cut_away(ed_v3 p)
{
    return cut != NULL && ed_cut_out(cut, p);
}

/* is all of edge e of s cut away? */
static int edge_gone(ed_eset *s, const ed_gedge *e)
{
    return cut != NULL && ed_cut_out(cut, ED_GVP(s, e->v[0])->p) &&
           ed_cut_out(cut, ED_GVP(s, e->v[1])->p);
}

static int visible(const ed_gedge *e, int flags)
{
    return (e->fl & ED_ALIVE) &&
           ((flags & ED_PICK_HIDDEN) ||
            !(e->fl & (ED_E_HIDDEN | ED_E_SOFT)));
}

static double sdist(const double *s, double px, double py)
{
    double dx = s[2] - s[0], dy = s[3] - s[1], l2 = dx * dx + dy * dy, t;

    t = 0.0;
    if (l2 > 0.0) {
        t = ((px - s[0]) * dx + (py - s[1]) * dy) / l2;
        t = t < 0.0 ? 0.0 : (t > 1.0 ? 1.0 : t);
    }
    dx = s[0] + t * dx - px;
    dy = s[1] + t * dy - py;
    return sqrt(dx * dx + dy * dy);
}

/* the point of segment ab nearest the ray (o, d), d a unit vector */
static ed_v3 ray_seg(ed_v3 o, ed_v3 d, ed_v3 a, ed_v3 b)
{
    ed_v3 u = ed_v3_sub(b, a), w = ed_v3_sub(a, o);
    double uu = ed_v3_dot(u, u), ud = ed_v3_dot(u, d);
    double uw = ed_v3_dot(u, w), dw = ed_v3_dot(d, w);
    double den = uu - ud * ud, s = 0.0;

    if (den > 1e-12 * uu)
        s = (ud * dw - uw) / den;
    s = s < 0.0 ? 0.0 : (s > 1.0 ? 1.0 : s);
    return ed_v3_add(a, ed_v3_scale(u, s));
}

int ed_pick_edge(const ed_camera *c, ed_eset *s, double sx, double sy,
                 double ap, int flags, ed_hit *h)
{
    double seg[4], d, best = ap;
    ed_v3 o, dir, a, b;
    int i, n = ED_GN(s, ED_GE);
    const ed_gedge *e;

    h->kind = ED_HIT_NONE;
    ed_cam_ray(c, sx, sy, &o, &dir);
    for (i = 1; i < n; i++) {
        e = ED_GEP(s, i);
        if (!visible(e, flags))
            continue;
        a = ED_GVP(s, e->v[0])->p;
        b = ED_GVP(s, e->v[1])->p;
        if (!ed_cam_segment(c, a, b, seg))
            continue;
        d = sdist(seg, sx, sy);
        if (d <= best) {
            /* not where the section plane cuts it away */
            if (cut != NULL && ed_cut_out(cut, ray_seg(o, dir, a, b)))
                continue;
            best = d;
            h->kind = ED_HIT_EDGE;
            h->h = (ed_h)i;
        }
    }
    if (h->kind == ED_HIT_NONE)
        return 0;
    e = ED_GEP(s, h->h);
    h->p = ray_seg(o, dir, ED_GVP(s, e->v[0])->p, ED_GVP(s, e->v[1])->p);
    h->t = ed_v3_dot(ed_v3_sub(h->p, o), dir);
    return 1;
}

static double comp(ed_v3 p, int i)
{
    return i == 0 ? p.x : (i == 1 ? p.y : p.z);
}

int ed_face_has(ed_eset *s, ed_h f, ed_v3 p)
{
    ed_v3 n = ED_GFP(s, f)->pl.n, a, b;
    int ax = 0, u, w, in = 0;
    ed_h l, c0, c;
    double ay, by, x;

    if (fabs(n.y) > fabs(n.x))
        ax = 1;
    if (fabs(n.z) > fabs(comp(n, ax)))
        ax = 2;
    u = (ax + 1) % 3;
    w = (ax + 2) % 3;
    for (l = ED_GFP(s, f)->l; l != 0; l = ED_GLP(s, l)->n) {
        c0 = c = ED_GLP(s, l)->c;
        do {
            a = ED_GVP(s, ed_g_cfrom(s, c))->p;
            b = ED_GVP(s, ed_g_cto(s, c))->p;
            ay = comp(a, w);
            by = comp(b, w);
            if ((ay > comp(p, w)) != (by > comp(p, w))) {
                x = comp(a, u) + (comp(p, w) - ay) *
                    (comp(b, u) - comp(a, u)) / (by - ay);
                if (x > comp(p, u))
                    in ^= 1;
            }
            c = ED_GCP(s, c)->n;
        } while (c != c0);
    }
    return in;
}

int ed_pick_face(const ed_camera *c, ed_eset *s, double sx, double sy,
                 ed_hit *h)
{
    ed_v3 o, d, p;
    double t;
    int i, n = ED_GN(s, ED_GF);

    h->kind = ED_HIT_NONE;
    ed_cam_ray(c, sx, sy, &o, &d);
    for (i = 1; i < n; i++) {
        if (!ed_g_alive(s, ED_GF, (ed_h)i))
            continue;
        if (!ed_plane_ray(&ED_GFP(s, i)->pl, o, d, &t) || t <= 0.0)
            continue;
        if (h->kind != ED_HIT_NONE && t >= h->t)
            continue;
        p = ed_v3_add(o, ed_v3_scale(d, t));
        if (!ed_face_has(s, (ed_h)i, p) || ed_pick_cut_away(p))
            continue;
        h->kind = ED_HIT_FACE;
        h->h = (ed_h)i;
        h->p = p;
        h->t = t;
    }
    return h->kind != ED_HIT_NONE;
}

int ed_pick(const ed_camera *c, ed_eset *s, double sx, double sy,
            double ap, int flags, ed_hit *h)
{
    if (ed_pick_edge(c, s, sx, sy, ap, flags, h))
        return 1;
    return ed_pick_face(c, s, sx, sy, h);
}

/* ---- rectangles ----------------------------------------------------- */

typedef struct {
    double x0, y0, x1, y1;
} rect;

static int pt_in(const rect *r, double x, double y)
{
    return x >= r->x0 && x <= r->x1 && y >= r->y0 && y <= r->y1;
}

/* Liang-Barsky: does the 2D segment touch the rectangle? */
static int seg_hits(const rect *r, const double *s)
{
    double t0 = 0.0, t1 = 1.0, dx = s[2] - s[0], dy = s[3] - s[1];
    double p[4], q[4], t;
    int i;

    p[0] = -dx; q[0] = s[0] - r->x0;
    p[1] = dx;  q[1] = r->x1 - s[0];
    p[2] = -dy; q[2] = s[1] - r->y0;
    p[3] = dy;  q[3] = r->y1 - s[1];
    for (i = 0; i < 4; i++) {
        if (p[i] == 0.0) {
            if (q[i] < 0.0)
                return 0;
            continue;
        }
        t = q[i] / p[i];
        if (p[i] < 0.0) {
            if (t > t1)
                return 0;
            if (t > t0)
                t0 = t;
        } else {
            if (t < t0)
                return 0;
            if (t < t1)
                t1 = t;
        }
    }
    return 1;
}

/* edge e: 1 if fully inside (window) or touching (crossing) */
static int edge_in(const ed_camera *c, ed_eset *s, ed_h e, const rect *r,
                   int crossing)
{
    double sa[2], sb[2], seg[4];
    ed_v3 a = ED_GVP(s, ED_GEP(s, e)->v[0])->p;
    ed_v3 b = ED_GVP(s, ED_GEP(s, e)->v[1])->p;

    if (!crossing)
        return ed_cam_project(c, a, &sa[0], &sa[1]) &&
               ed_cam_project(c, b, &sb[0], &sb[1]) &&
               pt_in(r, sa[0], sa[1]) && pt_in(r, sb[0], sb[1]);
    return ed_cam_segment(c, a, b, seg) && seg_hits(r, seg);
}

void ed_pick_rect(const ed_camera *c, ed_eset *s, double x0, double y0,
                  double x1, double y1, int crossing, int flags,
                  ed_pick_fn fn, void *ctx)
{
    rect r;
    int i, n, all, any, gone;
    ed_h l, c0, k;
    ed_hit h;

    r.x0 = ED_MIN(x0, x1);
    r.x1 = ED_MAX(x0, x1);
    r.y0 = ED_MIN(y0, y1);
    r.y1 = ED_MAX(y0, y1);
    n = ED_GN(s, ED_GE);
    for (i = 1; i < n; i++)
        if (visible(ED_GEP(s, i), flags) && !edge_gone(s, ED_GEP(s, i)) &&
            edge_in(c, s, (ed_h)i, &r, crossing))
            fn(ctx, 0, (ed_h)i);
    n = ED_GN(s, ED_GF);
    for (i = 1; i < n; i++) {
        if (!ed_g_alive(s, ED_GF, (ed_h)i))
            continue;
        all = 1;
        any = 0;
        gone = 1;
        for (l = ED_GFP(s, i)->l; l != 0; l = ED_GLP(s, l)->n) {
            c0 = k = ED_GLP(s, l)->c;
            do {
                if (edge_in(c, s, ED_GCP(s, k)->e, &r, crossing))
                    any = 1;
                else
                    all = 0;
                gone &= edge_gone(s, ED_GEP(s, ED_GCP(s, k)->e));
                k = ED_GCP(s, k)->n;
            } while (k != c0);
        }
        if (gone)               /* the section plane cuts it away */
            continue;
        /* crossing also takes a face the rectangle lies inside */
        if (crossing && !any &&
            ed_pick_face(c, s, 0.5 * (r.x0 + r.x1), 0.5 * (r.y0 + r.y1),
                         &h) && h.h == (ed_h)i)
            any = 1;
        if (crossing ? any : all)
            fn(ctx, 1, (ed_h)i);
    }
}

/* ---- groups ----------------------------------------------------------- */

#define FAR 1e300

/* Hits in set s (and the groups in it, to 16 deep) under pixel sx, sy:
   *d and *hp the nearest face's distance and point, *ed and *ep the
   nearest edge's within ap pixels (edge set), all in c's space.  ed and
   d start at FAR. */
static int hit_set(const ed_camera *c, ed_eset *s, ed_eset *const *sets,
                   int nsets, double sx, double sy, double ap, int depth,
                   int *edge, double *ed, ed_v3 *ep, double *d, ed_v3 *hp)
{
    ed_camera lc;
    ed_hit h;
    ed_m4 M;
    ed_v3 p, q;
    double d2, ed2;
    int i, any = 0, e2, k;
    const ed_plane *up;
    ed_plane lpl;

    if (ed_pick_edge(c, s, sx, sy, ap, 0, &h)) {
        *edge = 1;
        any = 1;
        d2 = ed_v3_dist(h.p, c->eye);
        if (d2 < *ed) {
            *ed = d2;
            *ep = h.p;
        }
    }
    if (ed_pick_face(c, s, sx, sy, &h)) {
        any = 1;
        if (h.t < *d) {
            *d = h.t;
            *hp = h.p;
        }
    }
    if (depth >= 16)
        return any;
    for (i = 1; i < ED_GN(s, ED_GI); i++) {
        if (!ed_g_alive(s, ED_GI, (ed_h)i) ||
            (int)ED_GIP(s, i)->def >= nsets ||
            ed_g_ihidden(sets[0], ED_GIP(s, i)))
            continue;
        lc = *c;
        ed_g_instm(s, (ed_h)i, &M);
        ed_cam_local(&lc, &M);
        e2 = 0;
        d2 = ed2 = FAR;
        up = cut;               /* the cut, in the group's space */
        if (up != NULL) {
            plane_in(up, &M, &lpl);
            cut = &lpl;
        }
        k = hit_set(&lc, sets[ED_GIP(s, i)->def], sets, nsets, sx, sy, ap,
                    depth + 1, &e2, &ed2, &q, &d2, &p);
        cut = up;
        if (!k)
            continue;
        any = 1;
        if (e2) {
            *edge = 1;
            q = ed_m4_point(&M, q);
            ed2 = ed_v3_dist(q, c->eye);
            if (ed2 < *ed) {
                *ed = ed2;
                *ep = q;
            }
        }
        if (d2 < FAR) {
            p = ed_m4_point(&M, p);
            d2 = ed_v3_dist(p, c->eye);
            if (d2 < *d) {
                *d = d2;
                *hp = p;
            }
        }
    }
    return any;
}

/* the nearest face of s, or of a group in it, under the pixel: the
   point and the face's unit normal, in s's space */
static int face_under(const ed_camera *c, ed_eset *s, ed_eset *const *sets,
                      int nsets, double sx, double sy, int depth, ed_v3 *p,
                      ed_v3 *n)
{
    ed_camera lc;
    ed_hit h;
    ed_m4 M;
    ed_v3 q, m, u, w;
    double best = FAR, d;
    int i, any = 0, k;
    const ed_plane *up;
    ed_plane lpl;

    if (ed_pick_face(c, s, sx, sy, &h)) {
        best = ed_v3_dist(h.p, c->eye);
        *p = h.p;
        *n = ED_GFP(s, h.h)->pl.n;
        any = 1;
    }
    if (depth >= 16 || sets == NULL)
        return any;
    for (i = 1; i < ED_GN(s, ED_GI); i++) {
        if (!ed_g_alive(s, ED_GI, (ed_h)i) ||
            (int)ED_GIP(s, i)->def >= nsets ||
            ed_g_ihidden(sets[0], ED_GIP(s, i)))
            continue;
        lc = *c;
        ed_g_instm(s, (ed_h)i, &M);
        ed_cam_local(&lc, &M);
        up = cut;               /* the cut, in the group's space */
        if (up != NULL) {
            plane_in(up, &M, &lpl);
            cut = &lpl;
        }
        k = face_under(&lc, sets[ED_GIP(s, i)->def], sets, nsets, sx, sy,
                       depth + 1, &q, &m);
        cut = up;
        if (!k)
            continue;
        q = ed_m4_point(&M, q);
        d = ed_v3_dist(q, c->eye);
        if (d >= best)
            continue;
        best = d;
        *p = q;
        /* its normal here: across two lines of the face, as M places
           them (any M: a stretch, a mirror) */
        u = ed_v3_cross(m, fabs(m.z) < 0.9 ? ed_v3_make(0.0, 0.0, 1.0) :
                                             ed_v3_make(1.0, 0.0, 0.0));
        w = ed_v3_cross(m, u);
        *n = ed_v3_norm(ed_v3_cross(ed_m4_dir(&M, u), ed_m4_dir(&M, w)));
        if (ed_v3_dot(*n, ed_m4_dir(&M, m)) < 0.0)
            *n = ed_v3_scale(*n, -1.0);
        any = 1;
    }
    return any;
}

int ed_pick_normal(const ed_camera *c, ed_eset *s, ed_eset *const *sets,
                   int nsets, double sx, double sy, ed_v3 *p, ed_v3 *n)
{
    return face_under(c, s, sets, nsets, sx, sy, 0, p, n) &&
           ed_v3_len(*n) > 0.0;
}

/* The nearest point of a face under the pixel: a face of s or of a
   group in it (sets and nsets: the model's; sets may be NULL: then only
   s's own faces).  0: no face there. */
int ed_pick_surface(const ed_camera *c, ed_eset *s, ed_eset *const *sets,
                    int nsets, double sx, double sy, ed_v3 *p)
{
    ed_hit h;
    ed_v3 ep;
    double d = FAR, ed = FAR;
    int edge = 0;

    if (sets == NULL) {
        if (!ed_pick_face(c, s, sx, sy, &h))
            return 0;
        *p = h.p;
        return 1;
    }
    hit_set(c, s, sets, nsets, sx, sy, -1.0, 0, &edge, &ed, &ep, &d, p);
    return d < FAR;
}

/* The group under the cursor.  An edge under the cursor beats a face
   at about its depth, but not a face of another group in front of it
   (a hidden edge). */
int ed_pick_inst(const ed_camera *c, ed_eset *s, ed_eset *const *sets,
                 int nsets, double sx, double sy, double ap, ed_hit *h)
{
    ed_camera lc;
    ed_m4 M;
    ed_v3 p, q;
    double d, ed, z, best = FAR, slack;
    int i, e, edge = 0, win;
    const ed_plane *up;
    ed_plane lpl;

    h->kind = ED_HIT_NONE;
    for (i = 1; i < ED_GN(s, ED_GI); i++) {
        if (!ed_g_alive(s, ED_GI, (ed_h)i) ||
            (int)ED_GIP(s, i)->def >= nsets ||
            ed_g_ihidden(sets[0], ED_GIP(s, i)))
            continue;
        lc = *c;
        ed_g_instm(s, (ed_h)i, &M);
        ed_cam_local(&lc, &M);
        e = 0;
        d = ed = FAR;
        up = cut;               /* the cut, in the group's space */
        if (up != NULL) {
            plane_in(up, &M, &lpl);
            cut = &lpl;
        }
        win = hit_set(&lc, sets[ED_GIP(s, i)->def], sets, nsets, sx, sy, ap,
                      1, &e, &ed, &q, &d, &p);
        cut = up;
        if (!win)
            continue;
        if (d < FAR) {
            p = ed_m4_point(&M, p);
            d = ed_v3_dist(p, c->eye);
        }
        if (e) {
            q = ed_m4_point(&M, q);
            ed = ed_v3_dist(q, c->eye);
        }
        z = e ? ED_MIN(ed, d) : d;
        slack = 0.01 * ED_MIN(z, best);
        if (h->kind == ED_HIT_NONE)
            win = 1;
        else if (e != edge)             /* the edge wins unless behind */
            win = e ? z < best + slack : z < best - slack;
        else
            win = z < best;
        if (win) {
            edge = e;
            best = z;
            h->kind = ED_HIT_INST;
            h->h = (ed_h)i;
            if (d < FAR)        /* not ?: : IRIX 5's cc refuses it when */
                h->p = p;       /* one struct is const (c->eye) */
            else if (e)
                h->p = q;
            else
                h->p = c->eye;
            h->t = e ? 0.0 : d;
        }
    }
    return h->kind != ED_HIT_NONE;
}

int ed_pick_guide(const ed_camera *c, ed_eset *s, double sx, double sy,
                  double ap, ed_hit *h)
{
    const ed_gguide *g;
    double x0, y0, x1, y1, l, dd, best = ap;
    int i, found = 0;

    for (i = 1; i < ED_GN(s, ED_GG); i++) {
        if (!ed_g_alive(s, ED_GG, (ed_h)i))
            continue;
        g = ED_GGP(s, i);
        if (!ed_cam_project(c, g->p, &x0, &y0)) {
            if (g->fl & ED_D_POINT)
                continue;
            /* the line's anchor is behind: use a point ahead on it */
            if (!ed_cam_project(c, ed_v3_add(g->p, ed_v3_scale(g->d,
                                c->dist)), &x0, &y0) &&
                !ed_cam_project(c, ed_v3_sub(g->p, ed_v3_scale(g->d,
                                c->dist)), &x0, &y0))
                continue;
        }
        if (g->fl & ED_D_POINT) {
            dd = hypot(x0 - sx, y0 - sy);
        } else {
            if (!ed_cam_project(c, ed_v3_add(g->p, ed_v3_scale(g->d,
                                0.25 * c->dist)), &x1, &y1) &&
                !ed_cam_project(c, ed_v3_sub(g->p, ed_v3_scale(g->d,
                                0.25 * c->dist)), &x1, &y1))
                continue;
            l = hypot(x1 - x0, y1 - y0);
            if (l < 1e-9)
                continue;       /* seen end on */
            dd = fabs((x1 - x0) * (y0 - sy) - (x0 - sx) * (y1 - y0)) / l;
        }
        if (dd <= best) {
            best = dd;
            h->kind = ED_HIT_GUIDE;
            h->h = (ed_h)i;
            h->p = g->p;
            h->t = 0.0;
            found = 1;
        }
    }
    return found;
}

/* the distance in pixels from (sx, sy) to the segment a - b as c shows
   it; a big number if it shows none of it */
static double seg_dist(const ed_camera *c, ed_v3 a, ed_v3 b, double sx,
                       double sy)
{
    double q[4], dx, dy, l2, t;

    if (!ed_cam_segment(c, a, b, q))
        return 1e30;
    dx = q[2] - q[0];
    dy = q[3] - q[1];
    l2 = dx * dx + dy * dy;
    t = l2 > 0.0 ? ((sx - q[0]) * dx + (sy - q[1]) * dy) / l2 : 0.0;
    t = t < 0.0 ? 0.0 : t > 1.0 ? 1.0 : t;
    return hypot(q[0] + t * dx - sx, q[1] + t * dy - sy);
}

int ed_pick_dim(const ed_camera *c, ed_eset *s, double sx, double sy,
                double ap, ed_hit *h)
{
    ed_v3 a, b, a1, b1;
    double dd, best = ap;
    int i, found = 0;

    for (i = 1; i < ED_GN(s, ED_GX); i++) {
        if (!ed_g_alive(s, ED_GX, (ed_h)i))
            continue;
        a = ed_g_dimend(s, (ed_h)i, 0);
        b = ed_g_dimend(s, (ed_h)i, 1);
        if (!ed_dm_place(a, b, ed_g_dimoff(s, (ed_h)i), &a1, &b1))
            continue;
        dd = seg_dist(c, a1, b1, sx, sy);
        dd = ED_MIN(dd, seg_dist(c, a, a1, sx, sy));
        dd = ED_MIN(dd, seg_dist(c, b, b1, sx, sy));
        if (dd <= best) {
            best = dd;
            h->kind = ED_HIT_DIM;
            h->h = (ed_h)i;
            h->p = ed_v3_lerp(a1, b1, 0.5);
            h->t = 0.0;
            found = 1;
        }
    }
    return found;
}

void ed_sect_box(ed_eset *root, ed_eset *const *sets, int nsets,
                 ed_box *box)
{
    ed_m4 I;
    ed_v3 lo, hi;
    int any = 0;

    ed_m4_ident(&I);
    ed_box_clear(box);
    lo = hi = ed_v3_make(0.0, 0.0, 0.0);
    if (ed_set_mbox(root, sets, nsets, &I, &lo, &hi, &any)) {
        ed_box_add(box, lo);
        ed_box_add(box, hi);
    }
}

/* the nearest of a frame's lines to the pointer, from ed_cut_symbol */
typedef struct {
    const ed_camera *c;
    double sx, sy, best;
} sxbest;

static void sect_seg(void *ctx, ed_v3 a, ed_v3 b)
{
    sxbest *x = (sxbest *)ctx;
    double d = seg_dist(x->c, a, b, x->sx, x->sy);

    if (d < x->best)
        x->best = d;
}

int ed_pick_sect(const ed_camera *c, ed_eset *root, ed_eset *const *sets,
                 int nsets, double sx, double sy, double ap, ed_hit *h)
{
    const ed_gsect *x;
    ed_v3 f[4];
    ed_box box;
    sxbest b;
    double best = ap;
    int i, found = 0;

    if (root->p[ED_GS].live <= 0)
        return 0;
    ed_sect_box(root, sets, nsets, &box);
    b.c = c;
    b.sx = sx;
    b.sy = sy;
    for (i = 1; i < ED_GN(root, ED_GS); i++) {
        if (!ed_g_alive(root, ED_GS, (ed_h)i))
            continue;
        x = ED_GSP(root, i);
        ed_cut_frame(x->p, x->n, &box, f);
        b.best = 1e30;
        ed_cut_symbol(f, x->n, sect_seg, &b);
        if (b.best <= best) {
            best = b.best;
            h->kind = ED_HIT_SECT;
            h->h = (ed_h)i;
            h->p = x->p;
            h->t = 0.0;
            found = 1;
        }
    }
    return found;
}

int ed_pick_any(const ed_camera *c, ed_eset *s, ed_eset *const *sets,
                int nsets, double sx, double sy, double ap, int flags,
                ed_hit *h)
{
    ed_hit g;
    int loose, gd = ed_pick_guide(c, s, sx, sy, ap, &g);

    if (gd && (ED_GGP(s, g.h)->fl & ED_D_POINT)) {
        *h = g;                 /* a guide point: the smallest target */
        return 1;
    }
    loose = ed_pick(c, s, sx, sy, ap, flags, h);
    if (loose && h->kind == ED_HIT_EDGE)
        return 1;
    if (gd) {
        *h = g;
        return 1;
    }
    if (ed_pick_inst(c, s, sets, nsets, sx, sy, ap, &g) &&
        (!loose || g.t < h->t)) {
        *h = g;
        return 1;
    }
    return loose;
}

static void box_add(ed_eset *s, ed_eset *const *sets, int nsets,
                    const ed_m4 *M, int depth, ed_v3 *lo, ed_v3 *hi, int *any)
{
    ed_m4 A, B;
    ed_v3 p;
    int i;

    for (i = 1; i < ED_GN(s, ED_GV); i++) {
        if (!ed_g_alive(s, ED_GV, (ed_h)i))
            continue;
        p = ed_m4_point(M, ED_GVP(s, i)->p);
        if (!*any) {
            *lo = *hi = p;
            *any = 1;
        }
        *lo = ed_v3_make(ED_MIN(lo->x, p.x), ED_MIN(lo->y, p.y),
                         ED_MIN(lo->z, p.z));
        *hi = ed_v3_make(ED_MAX(hi->x, p.x), ED_MAX(hi->y, p.y),
                         ED_MAX(hi->z, p.z));
    }
    if (depth >= 16)
        return;
    for (i = 1; i < ED_GN(s, ED_GI); i++)
        if (ed_g_alive(s, ED_GI, (ed_h)i) &&
            (int)ED_GIP(s, i)->def < nsets) {
            ed_g_instm(s, (ed_h)i, &A);
            ed_m4_mul(&B, M, &A);
            box_add(sets[ED_GIP(s, i)->def], sets, nsets, &B, depth + 1, lo,
                    hi, any);
        }
}

int ed_set_mbox(ed_eset *s, ed_eset *const *sets, int nsets,
                const ed_m4 *M, ed_v3 *lo, ed_v3 *hi, int *any)
{
    box_add(s, sets, nsets, M, 0, lo, hi, any);
    return *any;
}

int ed_set_box(ed_eset *s, ed_eset *const *sets, int nsets,
               const ed_m4 *M, ed_v3 *corners)
{
    ed_m4 I;
    ed_v3 lo, hi;
    int k, any = 0;

    ed_m4_ident(&I);
    lo = hi = ed_v3_make(0, 0, 0);
    box_add(s, sets, nsets, &I, 0, &lo, &hi, &any);
    if (!any)
        return 0;
    for (k = 0; k < 8; k++)
        corners[k] = ed_m4_point(M, ed_v3_make(k & 1 ? hi.x : lo.x,
                                               k & 2 ? hi.y : lo.y,
                                               k & 4 ? hi.z : lo.z));
    return 1;
}
