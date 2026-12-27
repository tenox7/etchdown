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
        /* no culling: only with points behind the eye, and the eye in
           a solid (t_gvinside) */
        ED_CHECK(w.among == (r && ed_gv_inside(&c, &pb)));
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
    int ngfull = 0;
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
           nearer than ed_gv_range() has it (but for the 8 pixels around
           the view that a frame takes in, for wide lines: a face that
           goes past the eye comes that much nearer there) */
        r = ed_gv_range(&c, &pb, &onz, &ofz);
        among = ed_gv_frame(&f, &c, &pb, &nz, &fz);
        ED_CHECK(among == r);
        s = c.ortho ? 1.0
            : sqrt((c.focal * c.focal + (0.5 * W + 8.0) * (0.5 * W + 8.0) +
                    (0.5 * H + 8.0) * (0.5 * H + 8.0)) /
                   (c.focal * c.focal + 0.25 * W * W + 0.25 * H * H));
        rbad += nz < onz / s - 1e-9 * fabs(onz) ||
                (c.ortho && fz > ofz + 1e-9);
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
            /* by ED_GV_GSLOPE pixels of it (IRIS GL, OpenGL 1.0): the
               same pixels, less depth by that share of its slope */
            t = ed_gv_push_by(&f, ED_GV_GSLOPE, pl, pb.v, pb.idx + off0,
                              cnt);
            npc(&c, m0, ed_gv_pushed(&f, t, q), b);
            got = ED_GV_GSLOPE * (fabs(dx) + fabs(dy));
            bad += fabs(a[0] - b[0]) > 1e-9 || fabs(a[1] - b[1]) > 1e-9 ||
                   b[2] > a[2] + 1e-12 || a[2] - b[2] > got + 1e-12 + 1e-6 *
                   got;
            ngfull += fabs(a[2] - b[2] - got) <= 1e-6 * got + 1e-12;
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
    ED_CHECK(ngfull >= nfull);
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

/* ---- the eye inside a solid (glview.h) ---------------------------- */

/* 1: the point e is in a closed solid of pb; 0: in none; -1: can't
   tell.  By rays to all sides: one that leaves a solid counts 1, one
   that enters it -1. */
static int in_solid(const ed_pbatch *pb, ed_v3 e)
{
    const double *pl;
    ed_v3 d;
    double z, dn, len;
    int j, f, l, k, off, nb, nf, got = -1, n = 0, cls, r;

    for (j = 0; j < 9 && n < 4; j++) {
        d.x = rnd(-1.0, 1.0);
        d.y = rnd(-1.0, 1.0);
        d.z = rnd(-1.0, 1.0);
        len = ed_v3_len(d);
        if (len < 0.3)
            continue;
        d = ed_v3_scale(d, 1.0 / len);
        nb = nf = 0;
        for (f = 0, k = 0, off = 0; f < pb->np; f++) {
            cls = pb->cls[f];
            pl = pb->pl + 4 * f;
            if (cls & (ED_FC_CULLB | ED_FC_CULLF)) {
                z = meets(pb->v, pb->idx + off, pb->llen + k, pb->nloop[f],
                          pl, e, d, 1e-6);
                if (z == BORDER)
                    break;
                dn = pl[0] * d.x + pl[1] * d.y + pl[2] * d.z;
                if (z > 0.0 && (cls & ED_FC_CULLB))
                    nb += dn > 0.0 ? 1 : -1;
                else if (z > 0.0)
                    nf += dn > 0.0 ? 1 : -1;
            }
            for (l = 0; l < pb->nloop[f]; l++)
                off += pb->llen[k++];
        }
        if (f < pb->np)
            continue;           /* a border: another ray */
        r = nb != 0 || nf != 0;
        if (got >= 0 && r != got)
            return -1;
        got = r;
        n++;
    }
    return n >= 3 ? got : -1;
}

/* 1: e is within r of a face of a solid, or of the box around one in
   its plane */
static int by_face(const ed_pbatch *pb, ed_v3 e, double r)
{
    const double *pl;
    const ed_v3 *q;
    ed_v3 lo, hi;
    int f, l, i, k = 0, off = 0, k0, off0;

    for (f = 0; f < pb->np; f++) {
        k0 = k;
        off0 = off;
        for (l = 0; l < pb->nloop[f]; l++)
            off += pb->llen[k++];
        pl = pb->pl + 4 * f;
        if (!(pb->cls[f] & (ED_FC_CULLB | ED_FC_CULLF)) ||
            fabs(pl[0] * e.x + pl[1] * e.y + pl[2] * e.z - pl[3]) > r)
            continue;
        lo = hi = pb->v[pb->idx[off0]];
        for (i = 1; i < pb->llen[k0]; i++) {
            q = &pb->v[pb->idx[off0 + i]];
            lo.x = q->x < lo.x ? q->x : lo.x;
            lo.y = q->y < lo.y ? q->y : lo.y;
            lo.z = q->z < lo.z ? q->z : lo.z;
            hi.x = q->x > hi.x ? q->x : hi.x;
            hi.y = q->y > hi.y ? q->y : hi.y;
            hi.z = q->z > hi.z ? q->z : hi.z;
        }
        if (e.x >= lo.x - r && e.x <= hi.x + r && e.y >= lo.y - r &&
            e.y <= hi.y + r && e.z >= lo.z - r && e.z <= hi.z + r)
            return 1;
    }
    return 0;
}

/* What shows along the rays of a view is never a face that is culled:
   the count of rays where it is. */
static int culled_shows(const ed_camera *c, const ed_pbatch *pb, int among,
                        int nray, int *nseen)
{
    ed_v3 o, d;
    double z, best, wp[4], pl[4], t0, tol;
    int i, f, l, k, off, near_f, near_k, near_off, bad = 0, cull, open;

    for (i = 0; i < nray; i++) {
        ed_cam_ray(c, rnd(0.0, W), rnd(0.0, H), &o, &d);
        /* from the near plane on, with some room */
        t0 = c->ortho ? -1e30 : 1.001 * c->near_d / ed_v3_dot(d, c->fwd);
        tol = c->ortho ? 0.02 / c->scale : -0.02 / c->focal;
        best = 1e30;
        near_f = -1;
        near_k = near_off = 0;
        for (f = 0, k = 0, off = 0; f < pb->np; f++) {
            z = meets(pb->v, pb->idx + off, pb->llen + k, pb->nloop[f],
                      pb->pl + 4 * f, o, d, tol);
            if (z == BORDER)
                break;
            if (z > t0 && z < best) {
                best = z;
                near_f = f;
                near_k = k;
                near_off = off;
            }
            for (l = 0; l < pb->nloop[f]; l++)
                off += pb->llen[k++];
        }
        if (f < pb->np || near_f < 0 ||
            !ed_gv_plane(c, pb, near_f, near_k, near_off, wp, pl))
            continue;
        ++*nseen;
        if (!ed_gv_culled(pb->cls[near_f], ed_gv_back(c, pl), among))
            continue;
        /* a culled one: another in its place shows as well */
        open = 0;
        for (f = 0, k = 0, off = 0; f < pb->np && !open; f++) {
            if (f != near_f &&
                ed_gv_plane(c, pb, f, k, off, wp, pl)) {
                cull = ed_gv_culled(pb->cls[f], ed_gv_back(c, pl), among);
                z = cull ? NOWHERE
                         : meets(pb->v, pb->idx + off, pb->llen + k,
                                 pb->nloop[f], pb->pl + 4 * f, o, d, tol);
                open = z > t0 && z - best < 1e-6 * (1.0 + best);
            }
            for (l = 0; l < pb->nloop[f]; l++)
                off += pb->llen[k++];
        }
        bad += !open;
    }
    return bad;
}

/* the eye of c at e, looking some way */
static void eye_at(ed_camera *c, ed_v3 e, double dist)
{
    c->yaw = rnd(-3.2, 3.2);
    c->pitch = rnd(-1.4, 1.5);
    c->dist = dist;
    ed_cam_update(c, W, H);
    c->target = ed_v3_add(e, ed_v3_scale(c->fwd, dist));
    ed_cam_update(c, W, H);
}

static void solids(const char *name, int n, int want_in)
{
    ed_model m;
    ed_msnap ms;
    ed_camera c;
    ed_pbatch pb;
    ed_gvframe fr;
    ed_v3 lo, hi, e, a, b;
    double size, nz, fz, r;
    int k, i, truth, got, among, miss = 0, extra = 0, nin = 0, nout = 0;
    int shown = 0, nseen = 0, nnear = 0, ncull = 0, past, differ = 0;
    int f, l, kk, off;

    memset(&fr, 0, sizeof fr);
    ed_md_init(&m);
    ed_ms_init(&ms);
    if (!ed_ts_build(&m.s, name))
        ed_ds_build(&m, name);
    ed_ms_build(&ms, &m, 0, 0);
    pb = ms.allf;
    lo = ms.mesh.box.lo;
    hi = ms.mesh.box.hi;
    size = ed_v3_len(ed_v3_sub(hi, lo));
    ed_cam_init(&c);
    ed_cam_update(&c, W, H);
    for (k = 0; k < n; k++) {
        /* in and around the model; right over or under a corner or an
           edge */
        e.x = rnd(lo.x - 0.1 * size, hi.x + 0.1 * size);
        e.y = rnd(lo.y - 0.1 * size, hi.y + 0.1 * size);
        e.z = rnd(lo.z - 0.1 * size, hi.z + 0.1 * size);
        if (k % 6 == 5 && pb.np > 0) {
            /* a hair in front of a face: the near plane cuts it */
            f = rand() % pb.np;
            for (i = 0, kk = 0, off = 0; i < f; i++)
                for (l = 0; l < pb.nloop[i]; l++)
                    off += pb.llen[kk++];
            e.x = e.y = e.z = 0.0;
            for (i = 0; i < pb.llen[kk]; i++)
                e = ed_v3_add(e, pb.v[pb.idx[off + i]]);
            e = ed_v3_scale(e, 1.0 / pb.llen[kk]);
            r = rnd(0.05, 1.5);
            e.x += r * pb.pl[4 * f];
            e.y += r * pb.pl[4 * f + 1];
            e.z += r * pb.pl[4 * f + 2];
        } else if (k % 4 == 1 && pb.nv > 0) {
            a = pb.v[rand() % pb.nv];
            e.x = a.x;
            e.y = a.y;
        } else if (k % 4 == 2 && ms.mesh.ne > 0) {
            i = rand() % ms.mesh.ne;
            a = pb.v[ms.mesh.e[2 * i]];
            b = pb.v[ms.mesh.e[2 * i + 1]];
            e.x = 0.5 * (a.x + b.x);
            e.y = 0.5 * (a.y + b.y);
        } else if (k % 4 == 3) {
            e.x = rnd(0.7 * lo.x + 0.3 * hi.x, 0.3 * lo.x + 0.7 * hi.x);
            e.y = rnd(0.7 * lo.y + 0.3 * hi.y, 0.3 * lo.y + 0.7 * hi.y);
            e.z = rnd(0.9 * lo.z + 0.1 * hi.z, 0.4 * lo.z + 0.6 * hi.z);
        }
        eye_at(&c, e, size * rnd(0.001, 0.5));
        c.eye = e;              /* (to the last bit) */
        truth = in_solid(&pb, e);
        got = ed_gv_inside(&c, &pb);
        r = 2.0 * c.near_d * sqrt(1.0 + 0.25 * (W * W + H * H) /
                                  (c.focal * c.focal));
        if (truth < 0)
            continue;
        if (by_face(&pb, e, 1.5 * r)) {
            nnear++;
        } else {
            nin += truth;
            nout += !truth;
            miss += truth && !got;
            extra += !truth && got;
        }
        /* a view from there: what shows is not culled, and both ways
           to start a frame say the same */
        ed_cam_update(&c, W, H);
        c.ortho = k % 8 == 7;
        ed_cam_update(&c, W, H);
        among = ed_gv_range(&c, &pb, &nz, &fz);
        differ += ed_gv_frame(&fr, &c, &pb, &nz, &fz) != among;
        for (i = 0, past = 0; i < pb.nv && !c.ortho; i++)
            past |= ed_v3_dot(ed_v3_sub(pb.v[i], c.eye), c.fwd) < c.near_d;
        ncull += past && !among;
        shown += culled_shows(&c, &pb, among, 12, &nseen);
        c.ortho = 0;
    }
    ED_CHECK(miss == 0);
    ED_CHECK(extra == 0);
    ED_CHECK(shown == 0);
    ED_CHECK(differ == 0);
    ED_CHECK(nout > 0 && nseen > 0);
    ED_CHECK(!want_in || (nin > 0 && ncull > 0));
    if (miss || extra || shown || differ ||
        getenv("ETCHDOWN_TRACE") != NULL)
        printf("inside: %s, %d faces: eye in %d, out %d, by a face %d; "
               "missed %d, too many %d; %d of %d rays show a culled face; "
               "%d frames with points behind cull\n", name, pb.np, nin,
               nout, nnear, miss, extra, shown, nseen, ncull);
    ed_gv_frame_free(&fr);
    ed_ms_free(&ms);
    ed_md_free(&m);
}

/* a box, its normals out (or in: flip); 8 points and 6 loops of 4 */
static void box(ed_v3 *v, int *idx, double lo, double hi, int flip,
                int base)
{
    static const int q[6][4] = {
        { 0, 2, 3, 1 }, { 4, 5, 7, 6 }, { 0, 1, 5, 4 },
        { 2, 6, 7, 3 }, { 0, 4, 6, 2 }, { 1, 3, 7, 5 }
    };
    int i, j;

    for (i = 0; i < 8; i++) {
        v[i].x = i & 1 ? hi : lo;
        v[i].y = i & 2 ? hi : lo;
        v[i].z = i & 4 ? hi : lo;
    }
    for (i = 0; i < 6; i++)
        for (j = 0; j < 4; j++)
            idx[4 * i + j] = base + q[i][flip ? 3 - j : j];
}

/* Boxes made by hand: one, one inside out, one with a hollow. */
static void boxes(void)
{
    static const double at[] = { -5.0, 0.0, 1.5, 5.0, 8.5, 10.0, 15.0 };
    ed_camera c;
    ed_pbatch pb;
    ed_v3 v[16];
    double pl[48], wp[4], vp[4], x, y, z;
    unsigned char cls[12];
    int idx[48], llen[12], nloop[12], i, j, k, kind, in, got;
    int bad = 0, n = 0;

    ed_cam_init(&c);
    ed_cam_update(&c, W, H);
    c.near_d = 0.001;           /* (by a face: 0.002 from it) */
    for (kind = 0; kind < 3; kind++) {
        memset(&pb, 0, sizeof pb);
        box(v, idx, 0.0, 10.0, kind == 1, 0);
        box(v + 8, idx + 24, 3.0, 7.0, 1, 8);
        pb.v = v;
        pb.nv = kind == 2 ? 16 : 8;
        pb.idx = idx;
        pb.llen = llen;
        pb.nloop = nloop;
        pb.np = kind == 2 ? 12 : 6;
        pb.cls = cls;
        for (i = 0; i < 12; i++) {
            llen[i] = 4;
            nloop[i] = 1;
            cls[i] = (unsigned char)(i < 6 && kind != 1 ? ED_FC_CULLB
                                                        : ED_FC_CULLF);
        }
        /* once with the planes given, once without */
        for (k = 0; k < 2; k++) {
            for (i = 0; i < pb.np; i++) {
                ED_CHECK(ed_gv_plane(&c, &pb, i, i, 4 * i, wp, vp));
                memcpy(pl + 4 * i, wp, sizeof wp);
            }
            pb.pl = k ? pl : NULL;
            for (i = 0; i < 7 * 7 * 7; i++) {
                x = at[i % 7];
                y = at[i / 7 % 7];
                z = at[i / 49];
                in = x > 0.0 && x < 10.0 && y > 0.0 && y < 10.0 &&
                     z > 0.0 && z < 10.0;
                /* (in line with the sides, and a hair off) */
                for (j = 0; j < 3; j++) {
                    c.eye.x = j == 1 ? x + 1e-9 : x;
                    c.eye.y = j == 2 ? y - 1e-9 : y;
                    c.eye.z = z;
                    got = ed_gv_inside(&c, &pb);
                    /* on a face: either answer */
                    if ((x == 0.0 || x == 10.0 || y == 0.0 || y == 10.0 ||
                         z == 0.0 || z == 10.0) && x >= 0.0 && x <= 10.0 &&
                        y >= 0.0 && y <= 10.0 && z >= 0.0 && z <= 10.0)
                        continue;
                    n++;
                    /* (in the hollow the eye is in the outer box) */
                    bad += got != in;
                }
            }
        }
    }
    ED_CHECK(bad == 0 && n > 1000);
    /* the outward faces of the first box point out */
    box(v, idx, 0.0, 10.0, 0, 0);
    memset(&pb, 0, sizeof pb);
    pb.v = v;
    pb.nv = 8;
    pb.idx = idx;
    pb.llen = llen;
    pb.nloop = nloop;
    pb.np = 6;
    for (i = 0; i < 6; i++) {
        ED_CHECK(ed_gv_plane(&c, &pb, i, i, 4 * i, wp, vp));
        ED_CHECK(wp[0] * 5.0 + wp[1] * 5.0 + wp[2] * 5.0 - wp[3] < 0.0);
    }
    /* a parallel view has no eye */
    pb.cls = cls;
    c.ortho = 1;
    c.eye.x = c.eye.y = c.eye.z = 5.0;
    ED_CHECK(!ed_gv_inside(&c, &pb));
}

void t_gvinside(void)
{
    srand(21);
    boxes();
    solids("cube", 400, 1);
    solids("stairs", 300, 1);
    solids("house", 300, 1);
    solids("vase", 200, 0);
    solids("castle", 120, 0);
    solids("village", 60, 1);
}
