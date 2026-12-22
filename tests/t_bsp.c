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

/* ---- a frame of PEX or PHIGS (glview.h) --------------------------- */

/* p through the view matrix and the mapping m: NPC x, y and depth */
static void npc(const ed_camera *c, double m[4][4], ed_v3 p, double out[3])
{
    double v[4], q[4];
    int i, j;

    ed_cam_to_view(c, p, v);
    v[3] = 1.0;
    for (i = 0; i < 4; i++) {
        q[i] = 0.0;
        for (j = 0; j < 4; j++)
            q[i] += m[i][j] * v[j];
    }
    for (i = 0; i < 3; i++)
        out[i] = q[i] / q[3];
}

/* the depth of plane wp where the ray of NPC x, y meets it */
static double depth_at(const ed_camera *c, double m[4][4], const double *wp,
                       double x, double y)
{
    ed_v3 o = c->eye, d = c->fwd, p;
    double a = (double)c->h / c->w, u, w2, t, out[3];

    /* as ed_gv_npc() maps: x = s vx / vz + 0.5 (perspective) */
    u = (x - 0.5) / m[0][0];
    w2 = (y - 0.5 * a) / m[1][1];
    if (c->ortho) {
        o.x += u * c->right.x + w2 * c->up.x;
        o.y += u * c->right.y + w2 * c->up.y;
        o.z += u * c->right.z + w2 * c->up.z;
    } else {
        d.x += u * c->right.x + w2 * c->up.x;
        d.y += u * c->right.y + w2 * c->up.y;
        d.z += u * c->right.z + w2 * c->up.z;
    }
    t = (wp[3] - (wp[0] * o.x + wp[1] * o.y + wp[2] * o.z)) /
        (wp[0] * d.x + wp[1] * d.y + wp[2] * d.z);
    p.x = o.x + t * d.x;
    p.y = o.y + t * d.y;
    p.z = o.z + t * d.z;
    npc(c, m, p, out);
    return out[2];
}

/* 1: the float f is the double d */
static int near_f(float f, double d)
{
    return fabs((double)f - d) <= 1e-6 * (fabs(d) + 1.0);
}

static void frames(const char *name, int n)
{
    ed_model m;
    ed_msnap ms;
    ed_camera c;
    ed_pbatch pb;
    ed_lbatch lb;
    ed_gvframe f;
    ed_v3 lo, hi, q;
    double m0[4][4], nz, fz, wp[4], pl[4], push, a[3], b[3];
    double want, dx, dy, got, most, t, s, sx, sy;
    int k, p, l, i, j, kk, off, k0, off0, cnt, among, back, cls;
    int nout = 0, nhid = 0, npush = 0, nfull = 0, bad = 0, obad = 0;
    int ebad = 0, eout = 0, in, ia, ib, lbad = 0, nline = 0, lfull = 0;
    int nlong = 0, fbad = 0, nfast = 0, r, rbad = 0, nin = 0, ntight = 0;
    double onz, ofz;
    struct { float x, y, z, more[2]; } fp[32];
    float xyz[6];
    ed_v3 g;

    memset(&f, 0, sizeof f);
    ed_md_init(&m);
    ed_ms_init(&ms);
    if (!ed_ts_build(&m.s, name))
        ed_ds_build(&m, name);
    ed_ms_build(&ms, &m, 0, 0);
    pb = ms.allf;
    memset(&lb, 0, sizeof lb);
    lb.v = ms.mesh.v;
    lb.nv = ms.mesh.nv;
    lb.e = ms.mesh.e;
    lb.ne = ms.mesh.ne;
    lb.ef = ms.ef;
    lb.key = ms.key;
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
        /* (some from inside, some zoomed in) */
        c.dist = ed_v3_len(ed_v3_sub(hi, lo)) *
                 (k % 3 == 2 ? rnd(0.02, 0.4) : rnd(0.4, 3.0));
        c.ortho = k % 4 == 3;
        ed_cam_update(&c, W, H);
        /* the depths: from what shows only, so the near end is never
           nearer than ed_gv_range() has it */
        ed_gv_range(&c, &pb, &onz, &ofz);
        among = ed_gv_frame(&f, &c, &pb, &nz, &fz);
        rbad += nz < onz - 1e-9 * fabs(onz) || (c.ortho && fz > ofz + 1e-9);
        ntight += !c.ortho && nz > 2.0 * onz;
        ed_gv_npc(&c, nz, fz, m0);
        /* the mapping: camera.c's pixels, depths from 0 to 1 */
        for (i = 0; i < pb.nv && i < 200; i++) {
            npc(&c, m0, pb.v[i], a);
            if (!ed_cam_project(&c, pb.v[i], &sx, &sy))
                continue;
            bad += fabs(a[0] * W - sx) > 1e-6 * (1.0 + fabs(sx)) ||
                   fabs(H - a[1] * W - sy) > 1e-6 * (1.0 + fabs(sy)) ||
                   a[2] < 0.0 || (a[2] > 1.0) !=
                   (ed_v3_dot(ed_v3_sub(pb.v[i], c.eye), c.fwd) < nz);
        }
        for (p = 0, kk = 0, off = 0; p < pb.np; p++) {
            k0 = kk;
            off0 = off;
            for (l = 0; l < pb.nloop[p]; l++, kk++)
                off += pb.llen[kk];
            cnt = pb.llen[k0];
            /* ... and no point of a polygon that is in the view is
               out of them */
            for (j = 0; j < 8; j++) {
                q.x = q.y = q.z = 0.0;
                for (i = 0, s = 0.0; i < cnt; i++) {
                    t = j < cnt ? (double)(i == j) : rnd(0.0, 1.0);
                    s += t;
                    q.x += t * pb.v[pb.idx[off0 + i]].x;
                    q.y += t * pb.v[pb.idx[off0 + i]].y;
                    q.z += t * pb.v[pb.idx[off0 + i]].z;
                }
                if (s <= 0.0)
                    continue;
                q = ed_v3_scale(q, 1.0 / s);
                t = ed_v3_dot(ed_v3_sub(q, c.eye), c.fwd);
                if ((!c.ortho && t < c.near_d) ||
                    !ed_cam_project(&c, q, &sx, &sy) || sx < 0.0 ||
                    sx > W || sy < 0.0 || sy > H)
                    continue;
                rbad += t < nz - 1e-9 * fabs(nz) ||
                        (c.ortho && t > fz + 1e-9 * fabs(fz));
                nin++;
            }
            if (!ed_gv_plane(&c, &pb, p, k0, off0, wp, pl))
                continue;
            /* convex or not: kept from frame to frame, the same answer */
            fbad += ed_gv_shape(&f, &pb, p, pb.idx + off0, cnt, wp) !=
                    ed_gv_convex(pb.v, pb.idx + off0, cnt, wp);
            back = ed_gv_back(&c, pl);
            cls = pb.cls != NULL ? pb.cls[p] : 0;
            if (ed_gv_culled(cls, back, among)) {
                ed_gv_hide(&f, p);
                nhid++;
                continue;
            }
            /* outside: no point of it is in the view */
            if (ed_gv_outside(&f, pb.v, pb.idx + off0, cnt)) {
                nout++;
                for (j = 0; j < 12; j++) {
                    q.x = q.y = q.z = 0.0;
                    for (i = 0, s = 0.0; i < cnt; i++) {
                        t = rnd(0.0, 1.0);
                        s += t;
                        q.x += t * pb.v[pb.idx[off0 + i]].x;
                        q.y += t * pb.v[pb.idx[off0 + i]].y;
                        q.z += t * pb.v[pb.idx[off0 + i]].z;
                    }
                    if (s <= 0.0)
                        continue;
                    q.x /= s;
                    q.y /= s;
                    q.z /= s;
                    if (ed_v3_dot(ed_v3_sub(q, c.eye), c.fwd) < nz)
                        continue;
                    npc(&c, m0, q, a);
                    obad += a[0] > 0.0 && a[0] < 1.0 && a[1] > 0.0 &&
                            a[1] < (double)H / W;
                }
                continue;
            }
            /* behind its place: the same pixels, less depth by the same
               amount at each corner, ED_GV_SLOPE pixels of its slope (or
               less, where that is too far) */
            for (i = 0, in = 1; i < cnt; i++)
                in = in && ed_v3_dot(ed_v3_sub(pb.v[pb.idx[off0 + i]],
                                               c.eye), c.fwd) > 1.01 * nz;
            if (!in)
                continue;       /* (the backends cut these first) */
            push = ed_gv_push(&f, pl, pb.v, pb.idx + off0, cnt);
            npush++;
            want = -1.0;
            for (i = 0; i < cnt; i++) {
                q = pb.v[pb.idx[off0 + i]];
                npc(&c, m0, q, a);
                npc(&c, m0, ed_gv_pushed(&f, push, q), b);
                if (want < 0.0)
                    want = a[2] - b[2];
                bad += fabs(a[0] - b[0]) > 1e-9 || fabs(a[1] - b[1]) > 1e-9 ||
                       fabs(a[2] - b[2] - want) > 1e-9 || b[2] > a[2] + 1e-12;
            }
            q = pb.v[pb.idx[off0]];
            npc(&c, m0, q, a);
            dx = depth_at(&c, m0, wp, a[0] + 1.0 / W, a[1]) - a[2];
            dy = depth_at(&c, m0, wp, a[0], a[1] + 1.0 / W) - a[2];
            got = ED_GV_SLOPE * (fabs(dx) + fabs(dy));
            if (fabs(want - got) <= 1e-6 * got + 1e-12)
                nfull++;
            else
                bad += want > got;      /* never more than that */
            /* ... and still in front of the far end */
            for (i = 0, most = 1.0; i < cnt; i++) {
                npc(&c, m0, ed_gv_pushed(&f, push, pb.v[pb.idx[off0 + i]]),
                    b);
                if (b[2] < most)
                    most = b[2];
            }
            bad += most <= 0.0;
            /* hatching on it: in front of it, behind its edges */
            q = pb.v[pb.idx[off0]];
            npc(&c, m0, ed_gv_pushed(&f, ed_gv_hatch(&f, push), q), b);
            bad += fabs(a[2] + ED_GV_HATCH * ED_GV_UNIT - 0.5 * want -
                        b[2]) > 1e-9;
            /* all the corners in one call, as floats: the same points */
            for (j = 0; j < 2 && cnt <= 32; j++) {
                t = j ? ed_gv_hatch(&f, push) : push;
                ed_gv_pushn(&f, t, pb.v, pb.idx + off0, cnt, &fp[0].x,
                            sizeof fp[0]);
                for (i = 0; i < cnt; i++) {
                    g = ed_gv_pushed(&f, t, pb.v[pb.idx[off0 + i]]);
                    fbad += !near_f(fp[i].x, g.x) || !near_f(fp[i].y, g.y) ||
                            !near_f(fp[i].z, g.z);
                    nfast++;
                }
            }
        }
        /* lines: on the same pixels; nearer by their level, and those
           below the edges' level less depth by one pixel of the line's
           own slope (or none), by the same amount at both ends */
        for (i = 0; i < lb.ne && i < 400; i++) {
            ed_v3 e0 = lb.v[lb.e[2 * i]], e1 = lb.v[lb.e[2 * i + 1]];
            ed_v3 g0 = e0, g1 = e1;
            double c0[3], c1[3], d0[3], d1[3], len;
            int lv = 1 + i % ED_GV_LEVELS;

            if (ed_v3_dot(ed_v3_sub(e0, c.eye), c.fwd) < 1.01 * nz ||
                ed_v3_dot(ed_v3_sub(e1, c.eye), c.fwd) < 1.01 * nz)
                continue;       /* (cut at the near plane: not here) */
            if (i % 5 == 0) {
                /* a long one, as an axis: its far end is cut off; what
                   is left lies on the same line of pixels */
                lv = 2;
                g1 = e1 = ed_v3_add(e0, ed_v3_scale(ed_v3_sub(e1, e0),
                                                    1.0e5));
                if (ed_v3_dot(ed_v3_sub(e1, c.eye), c.fwd) < 1.01 * nz)
                    continue;
                if (!ed_gv_line(&f, lv, &g0, &g1))
                    continue;
                npc(&c, m0, e0, c0);
                npc(&c, m0, e1, c1);
                npc(&c, m0, g0, d0);
                npc(&c, m0, g1, d1);
                /* (d1 - c0) x (c1 - c0), in pixels */
                want = W * W * ((d1[0] - c0[0]) * (c1[1] - c0[1]) -
                                (d1[1] - c0[1]) * (c1[0] - c0[0]));
                len = W * sqrt((c0[0] - c1[0]) * (c0[0] - c1[0]) +
                               (c0[1] - c1[1]) * (c0[1] - c1[1]));
                /* (at the far end of the depths the library cuts it) */
                lbad += fabs(want) > 1e-3 * (len + 1.0) || d0[2] <= 0.0 ||
                        (d1[2] <= 0.0 && c1[2] > 4.0e-6) ||
                        d0[2] > c0[2] + lv * ED_GV_UNIT + 1e-12;
                nlong++;
                continue;
            }
            lbad += !ed_gv_line(&f, lv, &g0, &g1);
            npc(&c, m0, e0, c0);
            npc(&c, m0, e1, c1);
            npc(&c, m0, g0, d0);
            npc(&c, m0, g1, d1);
            len = W * sqrt((c0[0] - c1[0]) * (c0[0] - c1[0]) +
                           (c0[1] - c1[1]) * (c0[1] - c1[1]));
            /* how far behind, the level taken off */
            want = c0[2] - d0[2] + lv * ED_GV_UNIT;
            got = lv == ED_GV_LEVELS ? 0.0 :
                  ED_GV_LSLOPE * fabs(c0[2] - c1[2]) / (len > 1.0 ? len
                                                                  : 1.0);
            lbad += fabs(c0[0] - d0[0]) > 1e-9 || fabs(c0[1] - d0[1]) > 1e-9 ||
                    fabs(c1[0] - d1[0]) > 1e-9 || fabs(c1[1] - d1[1]) > 1e-9 ||
                    fabs(c1[2] - d1[2] + lv * ED_GV_UNIT - want) > 1e-9 ||
                    want < -1e-9 || want > got * (1.0 + 1e-6) + 1e-9 ||
                    d0[2] <= 0.0 || d1[2] <= 0.0;
            nline++;
            lfull += fabs(want - got) <= 1e-6 * got + 1e-9;
        }
        /* an edge in one call, as floats: the same as its line */
        for (i = 0; i < lb.ne; i++) {
            ed_v3 g0 = lb.v[lb.e[2 * i]], g1 = lb.v[lb.e[2 * i + 1]];
            int lv = i % 7 == 0 ? 1 + i % ED_GV_LEVELS : ED_GV_LEVELS;

            r = ed_gv_edge(&f, &lb, i, lv, xyz);
            fbad += r != (!ed_gv_edge_out(&f, &lb, i) &&
                          ed_gv_line(&f, lv, &g0, &g1));
            if (!r)
                continue;
            fbad += !near_f(xyz[0], g0.x) || !near_f(xyz[1], g0.y) ||
                    !near_f(xyz[2], g0.z) || !near_f(xyz[3], g1.x) ||
                    !near_f(xyz[4], g1.y) || !near_f(xyz[5], g1.z);
            nfast++;
        }
        /* edges: between two faces that are not drawn, or both ends
           outside on one side */
        for (i = 0; i < lb.ne; i++) {
            if (!ed_gv_edge_out(&f, &lb, i))
                continue;
            eout++;
            ia = lb.ef[2 * i];
            ib = lb.ef[2 * i + 1];
            if (ia >= 0 && ib >= 0 && f.hid[ia] && f.hid[ib])
                continue;
            for (j = 0; j <= 8; j++) {
                q = ed_v3_lerp(lb.v[lb.e[2 * i]], lb.v[lb.e[2 * i + 1]],
                               j / 8.0);
                if (ed_v3_dot(ed_v3_sub(q, c.eye), c.fwd) < nz)
                    continue;
                npc(&c, m0, q, a);
                ebad += a[0] > 0.0 && a[0] < 1.0 && a[1] > 0.0 &&
                        a[1] < (double)H / W;
            }
        }
    }
    ED_CHECK(bad == 0);
    ED_CHECK(obad == 0);
    ED_CHECK(ebad == 0);
    ED_CHECK(npush > 0 && nfull > npush / 2);
    ED_CHECK(nout > 0 && eout > 0);
    ED_CHECK(lbad == 0 && nline > 0 && lfull > nline / 2 && nlong > 0);
    ED_CHECK(fbad == 0 && nfast > 0);
    ED_CHECK(rbad == 0 && nin > 0);
    if (bad || obad || ebad || lbad || fbad || rbad ||
        getenv("ETCHDOWN_TRACE") != NULL)
        printf("gvframe: %s: %d faces pushed (%d by the whole slope), %d "
               "wrong; %d outside, %d wrong; %d far sides; %d edges out, "
               "%d wrong; %d lines (%d by the whole slope), %d wrong; %d "
               "points in floats, %d wrong; %d points in the view, %d out "
               "of the depths; the near end over twice as far in %d of %d "
               "views\n",
               name, npush, nfull, bad, nout, obad, nhid, eout, ebad,
               nline, lfull, lbad, nfast, fbad, nin, rbad, ntight, n);
    ed_gv_frame_free(&f);
    ed_ms_free(&ms);
    ed_md_free(&m);
}

void t_gvframe(void)
{
    srand(12);
    frames("cube", 60);
    frames("house", 30);
    frames("stairs", 30);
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
