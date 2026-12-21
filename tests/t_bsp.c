/* t_bsp.c - the tree of planes (bsp.h) has its faces and lines in the
   right order: at points all over the screen the face painted last is
   the nearest one there, and a line shows where no face is nearer. */
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "ed_test.h"
#include "doc/model.h"
#include "render/msnap.h"
#include "render/bsp.h"
#include "render/glview.h"
#include "render/demoscn.h"
#include "render/testscn.h"

#define W 400
#define H 300

static double rnd(double a, double b)
{
    return a + (b - a) * (rand() % 10001) / 10000.0;
}

static double pick(const ed_v3 *v, int axis)
{
    return axis == 0 ? v->x : axis == 1 ? v->y : v->z;
}

#define NOWHERE (-1e33)
#define BORDER  (-1e34)

/* Where the ray from o along d meets a polygon (nl loops of v) in plane
   pl: its distance, or NOWHERE, or BORDER: too near to its border (tol,
   or < 0: -tol times the distance). */
static double meets(const ed_v3 *v, const int *idx, const int *llen, int nl,
                    const double *pl, ed_v3 o, ed_v3 d, double tol)
{
    double dn = pl[0] * d.x + pl[1] * d.y + pl[2] * d.z, t, k, ux, uy, x, y;
    double ax, ay, bx, by;
    ed_v3 p;
    int l, i, n, in = 0, i0, i1;

    if (fabs(dn) < 1e-9)
        return NOWHERE;
    t = (pl[3] - pl[0] * o.x - pl[1] * o.y - pl[2] * o.z) / dn;
    p = ed_v3_add(o, ed_v3_scale(d, t));
    i0 = fabs(pl[0]) >= fabs(pl[1]) && fabs(pl[0]) >= fabs(pl[2]) ? 1 : 0;
    i1 = fabs(pl[2]) >= fabs(pl[0]) && fabs(pl[2]) >= fabs(pl[1]) ? 1 : 2;
    x = pick(&p, i0);
    y = pick(&p, i1);
    tol = (tol < 0.0 ? -tol * fabs(t) : tol) / fabs(dn);
    for (l = 0; l < nl; idx += n, l++) {
        n = llen[l];
        for (i = 0; i < n; i++) {
            ax = pick(&v[idx[i]], i0);
            ay = pick(&v[idx[i]], i1);
            bx = pick(&v[idx[(i + 1) % n]], i0);
            by = pick(&v[idx[(i + 1) % n]], i1);
            ux = bx - ax;
            uy = by - ay;
            k = ux * ux + uy * uy;
            k = k > 0.0 ? ((x - ax) * ux + (y - ay) * uy) / k : 0.0;
            k = k < 0.0 ? 0.0 : k > 1.0 ? 1.0 : k;
            if (fabs(ax + k * ux - x) + fabs(ay + k * uy - y) < tol)
                return BORDER;
            if ((ay > y) != (by > y) && x < ux * (y - ay) / uy + ax)
                in = !in;
        }
    }
    return in ? t : NOWHERE;
}

/* Faces cut off in front of the eye (ed_gv_cut()): does the ray from o
   along d meet the rest of each just where it met the whole one, from
   depth 2 nz on?  Returns the number of faces where it does not. */
static int cut_faces(const ed_camera *c, const ed_pbatch *pb, ed_gvcut *g,
                     double nz, ed_v3 o, ed_v3 d, double tol, int *ncut)
{
    const ed_pbatch *q;
    double z, zc, dz = ed_v3_dot(d, c->fwd);
    int f, l, i, n, k = 0, off = 0, bad = 0;

    for (f = 0; f < pb->np; f++) {
        q = ed_gv_cut(g, c, nz, pb, f, k, off, 0);
        if (q != pb) {
            z = meets(pb->v, pb->idx + off, pb->llen + k, pb->nloop[f],
                      pb->pl + 4 * f, o, d, tol);
            zc = NOWHERE;
            if (q != NULL) {
                zc = meets(q->v, q->idx, q->llen, q->nloop[0],
                           pb->pl + 4 * f, o, d, tol);
                for (l = 0, n = 0; l < q->nloop[0]; l++)
                    n += q->llen[l];
                for (i = 0; i < n; i++)
                    bad += ed_v3_dot(ed_v3_sub(q->v[i], c->eye), c->fwd) <
                           nz;
                bad += n != q->nv;
            }
            *ncut += 1;
            if (z != BORDER && zc != BORDER) {
                z = z * dz < 2.0 * nz ? NOWHERE : z;
                zc = zc * dz < 2.0 * nz ? NOWHERE : zc;
                bad += fabs(z - zc) > 1e-6 * fabs(z);
            }
        }
        for (l = 0; l < pb->nloop[f]; l++)
            off += pb->llen[k++];
    }
    return bad;
}

typedef struct {
    const ed_camera *c;
    const ed_pbatch *pb;
    ed_bsp *t;
    double tol;
    int    among;
} view;

/* The polygon that shows along a ray, from t0 on: the nearest one, and
   by the tree (the last one painted, with its place).  0: can't tell. */
static int look(const view *w, ed_v3 o, ed_v3 d, double t0, int *near_f,
                double *best, int *last, int *place)
{
    const ed_pbatch *pb = w->pb;
    const ed_bsp *t = w->t;
    const ed_bpiece *p;
    double z;
    int f, l, k = 0, off = 0, i;

    *near_f = *last = *place = -1;
    *best = 1e30;
    for (f = 0; f < pb->np; f++) {
        if (t->first[f] >= 0) {
            z = meets(pb->v, pb->idx + off, pb->llen + k, pb->nloop[f],
                      pb->pl + 4 * f, o, d, w->tol);
            if (z == BORDER)
                return 0;
            if (z > t0 && z < *best) {
                *best = z;
                *near_f = f;
            }
        }
        for (l = 0; l < pb->nloop[f]; l++)
            off += pb->llen[k++];
    }
    for (i = 0; i < t->nit; i++) {
        if (t->it[i].kind != ED_BI_FACE && t->it[i].kind != ED_BI_FILL)
            continue;
        p = &t->pc[t->it[i].i];
        z = meets(t->v, t->idx + p->i0, t->llen + p->l0, p->nl,
                  pb->pl + 4 * p->f, o, d, w->tol);
        if (z == BORDER)
            return 0;
        if (z > t0) {
            *last = p->f;
            *place = i;
        }
    }
    /* two in one plane: the same */
    if (*last >= 0 && *near_f >= 0 && *last != *near_f) {
        f = *last;
        z = (pb->pl[4 * f + 3] - pb->pl[4 * f] * o.x -
             pb->pl[4 * f + 1] * o.y - pb->pl[4 * f + 2] * o.z) /
            (pb->pl[4 * f] * d.x + pb->pl[4 * f + 1] * d.y +
             pb->pl[4 * f + 2] * d.z);
        if (z - *best < 0.01 + 1e-6 * z)
            *last = *near_f;
    }
    return 1;
}

/* each piece of a drawn polygon is painted once, no other is, and first[]
   is right */
static int whole(const ed_bsp *t, int nln)
{
    int *n = (int *)calloc((size_t)(t->npc + t->np + 1), 2 * sizeof(int));
    int *lo = n + t->npc, i, k, f, ok = 1, sub, seen;
    double sum;

    for (f = 0; f < t->np; f++)
        lo[f] = -1;
    for (i = 0; i < t->nit; i++) {
        k = t->it[i].i;
        if (t->it[i].kind == ED_BI_LINE)
            continue;
        f = t->pc[k].f;
        ok &= t->first[f] >= 0;
        if (t->it[i].kind != ED_BI_EDGES) {
            n[k]++;
            if (lo[f] < 0)
                lo[f] = i;
        }
    }
    for (f = 0; f < t->np; f++)
        ok &= t->first[f] == lo[f] || (lo[f] < 0 && t->first[f] >= t->nit);
    /* all nodes' pieces */
    for (i = 0; i < t->nnd; i++)
        for (k = t->nd[i].pc; k >= 0; k = t->pc[k].next)
            ok &= n[k] == (t->first[t->pc[k].f] >= 0);
    /* a line's pieces are all of it */
    for (k = 0; k < nln; k++) {
        for (i = 0, sum = 0.0, sub = seen = 0; i < t->nit; i++)
            if (t->it[i].kind == ED_BI_LINE &&
                t->fr[t->it[i].i].line == k) {
                sum += t->fr[t->it[i].i].t1 - t->fr[t->it[i].i].t0;
                sub++;
            }
        ok &= sub > seen && fabs(sum - 1.0) < 1e-6;
    }
    free(n);
    return ok;
}

/* where the part of line j at u is in it[]; -1: nowhere */
static int line_at(const ed_bsp *t, int j, double u)
{
    const ed_bfrag *r;
    int e, at = -1;

    for (e = 0; e < t->nit; e++) {
        r = &t->fr[t->it[e].i];
        if (t->it[e].kind == ED_BI_LINE && r->line == j && r->t0 <= u &&
            r->t1 >= u)
            at = e;
    }
    return at;
}

/* the sides between two corners know each other */
static int sides(ed_bsp *t, const ed_pbatch *pb, const ed_wmesh *mesh)
{
    int e, o, a, b, n, i, ok = 1, first, at;

    ed_bsp_sides(t, pb);
    for (e = 0; e < mesh->ne; e++) {
        a = mesh->e[2 * e];
        b = mesh->e[2 * e + 1];
        first = o = ed_bsp_side(t, pb, a, b);
        ok &= o == ed_bsp_side(t, pb, b, a);
        for (n = 0; o >= 0; o = t->twin[o], n++)
            ok &= (pb->idx[o] == a && t->to[o] == b) ||
                  (pb->idx[o] == b && t->to[o] == a);
        for (o = first; o >= 0; o = t->twin[o])
            ok &= n == 1 ? t->mate[o] == -1
                         : n > 2 ? t->mate[o] == -2
                                 : t->mate[o] == t->own[o == first
                                                        ? t->twin[o]
                                                        : first];
    }
    /* the pieces' sides are the polygons' */
    for (i = 0; i < t->npc; i++)
        for (at = t->pc[i].i0, n = 0; n < t->llen[t->pc[i].l0]; n++)
            ok &= t->side[at + n] < t->nside &&
                  (t->side[at + n] < 0 ||
                   t->own[t->side[at + n]] == t->pc[i].f);
    return ok;
}

/* Some views of a scene. */
static void views(const char *name, int n)
{
    ed_model m;
    ed_msnap ms;
    ed_camera c;
    ed_pbatch pb;
    ed_bline ln[4];
    view w;
    ed_v3 lo, hi, o, d;
    double best, nz, fz, z, sx, sy, u;
    int k, i, j, r, near_f, last, place, bad = 0, lbad = 0, part = 0;
    int at, pts = 0, pieces, cut = 0, ncut = 0, cbad = 0, under, nearer;
    ed_gvcut *g = ed_gv_cut_create();

    ed_md_init(&m);
    ed_ms_init(&ms);
    if (!ed_ts_build(&m.s, name))
        ed_ds_build(&m, name);
    ed_ms_build(&ms, &m, 0, 0);
    pb = ms.allf;
    w.c = &c;
    w.pb = &pb;
    w.t = ed_bsp_create();
    /* every piece and line of the tree, also those out of the view
       (tests/drive/prune.eds has the frames that leave them out) */
    w.t->noprune = 1;
    /* (in slices: the same tree) */
    for (k = 0; (r = ed_bsp_build(w.t, &pb, 0.0)) == 0 && k < 100000; k++)
        ;
    if (pb.np > ED_BSP_MAXF) {
        ED_CHECK(r == -1);
        n = 0;
    } else {
        ED_CHECK(r == 1);
        ED_CHECK(sides(w.t, &pb, &ms.mesh));
        /* the same faces with another key: nothing to do */
        pieces = w.t->npc;
        pb.key += 12345;
        ED_CHECK(ed_bsp_build(w.t, &pb, 0.0) == 1);
        ED_CHECK(w.t->npc == pieces && w.t->skey == pb.key);
    }
    lo = ms.mesh.box.lo;
    hi = ms.mesh.box.hi;
    ed_cam_init(&c);
    ed_cam_update(&c, W, H);
    for (k = 0; k < n; k++) {
        c.yaw = rnd(-3.2, 3.2);
        c.pitch = rnd(-1.4, 1.5);
        c.target.x = rnd(lo.x, hi.x);
        c.target.y = rnd(lo.y, hi.y);
        c.target.z = rnd(lo.z, hi.z);
        /* (some from inside) */
        c.dist = ed_v3_len(ed_v3_sub(hi, lo)) *
                 (k % 3 == 2 ? rnd(0.02, 0.4) : rnd(0.4, 3.0));
        c.ortho = k % 4 == 3;
        ed_cam_update(&c, W, H);
        w.among = ed_gv_range(&c, &pb, &nz, &fz);
        for (i = 0, r = 0; i < pb.nv && !c.ortho; i++)
            r |= ed_v3_dot(ed_v3_sub(pb.v[i], c.eye), c.fwd) < c.near_d;
        ED_CHECK(w.among == r);
        /* a far end, not too far for HP's PEX and PHIGS */
        if (!c.ortho)
            ED_CHECK(ed_gv_far(nz) > nz && ed_gv_far(nz) <= 1.0e9);
        w.tol = c.ortho ? 0.02 / c.scale : -0.02 / c.focal;
        /* lines through the model */
        for (j = 0; j < 3; j++) {
            ln[j].a.x = rnd(lo.x - 1.0, hi.x + 1.0);
            ln[j].a.y = rnd(lo.y - 1.0, hi.y + 1.0);
            ln[j].a.z = rnd(lo.z - 1.0, hi.z + 1.0);
            ln[j].b.x = rnd(lo.x - 1.0, hi.x + 1.0);
            ln[j].b.y = rnd(lo.y - 1.0, hi.y + 1.0);
            ln[j].b.z = rnd(lo.z - 1.0, hi.z + 1.0);
            ln[j].over = j & 1;
        }
        ln[3] = ln[0];                  /* must show, not line 0 */
        ed_bsp_order(w.t, &c, &pb, w.among, ln, 4);
        part += !whole(w.t, 4);
        for (i = 0; i < 40; i++) {
            ed_cam_ray(&c, rnd(0.0, W), rnd(0.0, H), &o, &d);
            if (w.among && i < 10)
                cbad += cut_faces(&c, &pb, g, nz, o, d, w.tol, &ncut);
            if (!look(&w, o, d, c.ortho ? -1e30 : c.near_d, &near_f, &best,
                      &last, &place))
                continue;
            pts++;
            bad += last != near_f;
            /* not in front of the backends' near plane */
            cut += near_f >= 0 && best * ed_v3_dot(d, c.fwd) < nz - 1e-9;
        }
        for (i = 0; i < 12; i++) {
            j = i % 3;
            u = rnd(0.01, 0.99);
            part += j == 0 && line_at(w.t, 3, u) <= line_at(w.t, 0, u);
            d = ed_v3_add(ln[j].a, ed_v3_scale(ed_v3_sub(ln[j].b, ln[j].a),
                                               u));
            if (!ed_cam_project(&c, d, &sx, &sy))
                continue;
            ed_cam_ray(&c, sx, sy, &o, &lo);
            hi = d;
            d = lo;
            z = ed_v3_dot(ed_v3_sub(hi, o), d);
            lo = ms.mesh.box.lo;
            hi = ms.mesh.box.hi;
            if (!look(&w, o, d, c.ortho ? -1e30 : c.near_d, &near_f, &best,
                      &last, &place) || fabs(best - z) < 0.01 + 1e-3 * z)
                continue;
            at = line_at(w.t, j, u);
            under = at > place;
            nearer = z < best;
            if (at < 0 || under != nearer)
                lbad++;
        }
    }
    ED_CHECK(bad == 0);
    ED_CHECK(lbad == 0);
    ED_CHECK(part == 0);
    ED_CHECK(cut == 0);
    ED_CHECK(cbad == 0);
    if (bad || lbad || part || cbad || getenv("ETCHDOWN_TRACE") != NULL)
        printf("bsp: %s, %d faces, %d pieces: %d of %d points, %d of lines "
               "wrong; %d faults in pieces; %d of %d cut faces wrong\n",
               name, ms.allf.np, w.t->npc, bad, pts, lbad, part, cbad,
               ncut);
    ed_gv_cut_free(g);
    ed_bsp_free(w.t);
    ed_ms_free(&ms);
    ed_md_free(&m);
}

void t_bsp(void)
{
    const char *one = getenv("ETCHDOWN_PAINT");
    int i;

    if (one != NULL) {                  /* (by hand: every scene) */
        for (i = 0; ed_ts_names[i] != NULL; i++)
            views(ed_ts_names[i], atoi(one));
        return;
    }
    srand(11);
    views("cube", 60);
    views("stairs", 40);
    views("house", 16);
}
