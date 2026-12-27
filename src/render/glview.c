/* glview.c - the GL backends' shared view math (see glview.h). */
#include <string.h>
#include <math.h>
#include "port/ed_port.h"
#include "render/glview.h"
#include "render/r_soft.h"

static double dot3(const double *a, ed_v3 b)
{
    return a[0] * b.x + a[1] * b.y + a[2] * b.z;
}

static double depth_of(const ed_camera *c, ed_v3 v)
{
    return c->fwd.x * (v.x - c->eye.x) + c->fwd.y * (v.y - c->eye.y) +
           c->fwd.z * (v.z - c->eye.z);
}

/* the depths of the points in front of the eye: 0 if there are none */
static int zrange(const ed_camera *c, const ed_v3 *v, int n, double *z0,
                  double *z1, int have, int *behind)
{
    double z;
    int i;

    for (i = 0; i < n; i++) {
        z = depth_of(c, v[i]);
        if (!c->ortho && z < c->near_d) {
            *behind = 1;
            continue;
        }
        if (!have || z < *z0)
            *z0 = z;
        if (!have || z > *z1)
            *z1 = z;
        have = 1;
    }
    return have;
}

/* Perspective: a depth in front of all that shows of the faces that go
   past the eye, at most z.  Where such a face comes nearest in the view
   is at none of its corners.  But its plane passes the eye at some
   distance, and no point of the view at depth 1 is farther from the eye
   than one in a corner of the window. */
static double passing(const ed_camera *c, const ed_pbatch *pb, double z)
{
    double x = 0.5 * c->w / c->focal, y = 0.5 * c->h / c->focal;
    double r = sqrt(1.0 + x * x + y * y), h, wp[4], pl[4];
    int p, i, n, k = 0, off = 0, past;

    for (p = 0; p < pb->np; p++) {
        past = 0;
        n = pb->llen[k];                /* (the holes are inside it) */
        for (i = 0; i < n && !past; i++)
            past = depth_of(c, pb->v[pb->idx[off + i]]) < c->near_d;
        if (past && ed_gv_plane(c, pb, p, k, off, wp, pl)) {
            h = fabs(pl[3]) / r;
            if (h < z)
                z = h;
        }
        for (i = 0; i < pb->nloop[p]; i++)
            off += pb->llen[k++];
    }
    return z;
}

static void projection(const ed_camera *c, double nz, double fz,
                       double p[4][4])
{
    memset(p, 0, 16 * sizeof p[0][0]);
    if (!c->ortho) {
        /* x, y as camera.c (y down); depth 1 - 2 nz / z: -1 at nz */
        p[0][0] = 2.0 * c->focal / c->w;
        p[1][1] = -2.0 * c->focal / c->h;
        p[2][2] = 1.0;
        p[2][3] = -2.0 * nz;
        p[3][2] = 1.0;
    } else {
        p[0][0] = 2.0 * c->scale / c->w;
        p[1][1] = -2.0 * c->scale / c->h;
        p[2][2] = 2.0 / (fz - nz);
        p[2][3] = -2.0 * nz / (fz - nz) - 1.0;
        p[3][3] = 1.0;
    }
}

void ed_gv_matrix(const ed_camera *c, double nz, double fz, double m[16])
{
    double p[4][4];
    int i, j, k;

    projection(c, nz, fz, p);
    for (i = 0; i < 4; i++)
        for (j = 0; j < 4; j++) {
            m[4 * j + i] = 0.0;
            for (k = 0; k < 4; k++)
                m[4 * j + i] += p[i][k] * c->view.m[k][j];
        }
}

void ed_gv_split(const ed_camera *c, double nz, double fz, double p[16],
                 double v[16])
{
    double q[4][4];
    int i, j;

    projection(c, nz, fz, q);
    /* z turned over in both: p v stays the same */
    for (i = 0; i < 4; i++)
        for (j = 0; j < 4; j++) {
            p[4 * j + i] = j == 2 ? -q[i][j] : q[i][j];
            v[4 * j + i] = i == 2 ? -c->view.m[i][j] : c->view.m[i][j];
        }
}

/* nz and fz from the depths z0 .. z1 of what shows (have 0: nothing
   does); past: points of the faces are behind the eye; pass: and the
   faces that go past the eye are still to be looked at */
static void near_far(const ed_camera *c, const ed_pbatch *pb, int have,
                     int past, int pass, double z0, double z1,
                     double *nz, double *fz)
{
    double r;

    if (c->ortho) {
        if (!have) {
            z0 = c->dist * 0.5;
            z1 = c->dist * 1.5;
        }
        /* lines (the axes) may reach far beyond the faces */
        r = z1 - z0 + 1000.0;
        *nz = z0 - 10.0 * r;
        *fz = z1 + 10.0 * r;
    } else {
        if (!have)
            z0 = past ? c->dist : 0.0;
        if (pass)
            z0 = passing(c, pb, z0);
        *nz = 0.5 * z0;
        if (*nz < c->near_d)
            *nz = c->near_d;
        *fz = 0.0;
    }
}

/* How many times the loop idx[0..n-1] of v[], seen from above (down
   the z axis), goes counter-clockwise around x, y.  An edge gives the
   same answer to both polygons that have it, so the faces of a closed
   solid add up right also when x, y is on an edge or on a corner. */
static int around(const ed_v3 *v, const int *idx, int n, double x,
                  double y)
{
    const ed_v3 *a, *b = &v[idx[n - 1]], *lo, *hi;
    int i, w = 0, up;

    for (i = 0; i < n; i++) {
        a = b;
        b = &v[idx[i]];
        if (a->y <= y) {
            if (b->y <= y)
                continue;
            up = 1;
            lo = a;
            hi = b;
        } else {
            if (b->y > y)
                continue;
            up = 0;
            lo = b;
            hi = a;
        }
        /* left of the edge, as it goes up from its lower end */
        if ((hi->x - lo->x) * (y - lo->y) -
            (x - lo->x) * (hi->y - lo->y) > 0.0)
            w += up ? 1 : -1;
    }
    return w;
}

/* 1: e is in the box around the n points idx[] of v[], or within r
   of it */
static int in_box(const ed_v3 *v, const int *idx, int n, const ed_v3 *e,
                  double r)
{
    const ed_v3 *q = &v[idx[0]];
    double x0 = q->x, x1 = q->x, y0 = q->y, y1 = q->y, z0 = q->z;
    double z1 = q->z;
    int i;

    for (i = 1; i < n; i++) {
        q = &v[idx[i]];
        if (q->x < x0)
            x0 = q->x;
        else if (q->x > x1)
            x1 = q->x;
        if (q->y < y0)
            y0 = q->y;
        else if (q->y > y1)
            y1 = q->y;
        if (q->z < z0)
            z0 = q->z;
        else if (q->z > z1)
            z1 = q->z;
    }
    return e->x >= x0 - r && e->x <= x1 + r && e->y >= y0 - r &&
           e->y <= y1 + r && e->z >= z0 - r && e->z <= z1 + r;
}

int ed_gv_inside(const ed_camera *c, const ed_pbatch *pb)
{
    const double *wp;
    double own[4], pl[4], s, r, x, y;
    double ex = c->eye.x, ey = c->eye.y, ez = c->eye.z;
    int p, l, i, k = 0, off = 0, k0, off0, cls, w, wb = 0, wf = 0;

    if (c->ortho || pb == NULL || pb->cls == NULL)
        return 0;
    /* no point of the view at the near plane is farther from the eye
       than r (twice that, to be safe) */
    x = 0.5 * c->w / c->focal;
    y = 0.5 * c->h / c->focal;
    r = 2.0 * c->near_d * sqrt(1.0 + x * x + y * y);
    for (p = 0; p < pb->np; p++) {
        k0 = k;
        off0 = off;
        for (l = 0; l < pb->nloop[p]; l++)
            off += pb->llen[k++];
        cls = pb->cls[p];
        if (!(cls & (ED_FC_CULLB | ED_FC_CULLF)) || pb->llen[k0] < 3)
            continue;
        if (pb->pl != NULL)
            wp = pb->pl + 4 * p;
        else if (ed_gv_plane(c, pb, p, k0, off0, own, pl))
            wp = own;
        else
            continue;
        s = wp[0] * ex + wp[1] * ey + wp[2] * ez - wp[3];
        if (s < r && s > -r &&
            in_box(pb->v, pb->idx + off0, pb->llen[k0], &c->eye, r))
            return 1;           /* the near plane may open the solid */
        /* The way straight up from the eye: each face of a solid that
           it leaves through counts 1, each that it enters through -1
           (the other way round for a solid that is inside out).  The
           sum is how many solids the eye is in. */
        if (wp[2] > 0.0 ? s >= 0.0 : wp[2] < 0.0 ? s <= 0.0 : 1)
            continue;           /* the plane is not above the eye */
        for (l = 0, w = 0, i = off0; l < pb->nloop[p]; l++) {
            w += around(pb->v, pb->idx + i, pb->llen[k0 + l], ex, ey);
            i += pb->llen[k0 + l];
        }
        if (cls & ED_FC_CULLB)
            wb += w;
        else
            wf += w;
    }
    return wb != 0 || wf != 0;
}

int ed_gv_range(const ed_camera *c, const ed_pbatch *pb, double *nz,
                double *fz)
{
    double z0 = 0.0, z1 = 0.0;
    int have = 0, past = 0, x;

    if (pb != NULL) {
        have = zrange(c, pb->v, pb->nv, &z0, &z1, 0, &past);
        have = zrange(c, pb->xv, pb->nxv, &z0, &z1, have, &x);
        past = past && pb->np > 0;
    }
    near_far(c, pb, have, past, past, z0, z1, nz, fz);
    return past && ed_gv_inside(c, pb);
}

double ed_gv_far(double nz)
{
    double fz = 1.0e6 * nz;

    return fz < 1.0e9 ? fz : 1.0e9;
}

int ed_gv_plane(const ed_camera *c, const ed_pbatch *pb, int p, int k0,
                int off0, double wp[4], double pl[4])
{
    const int *idx = pb->idx + off0;
    int i, n = pb->llen[k0];
    const ed_v3 *a, *b;
    double len;

    if (pb->pl != NULL) {
        memcpy(wp, pb->pl + 4 * p, 4 * sizeof *wp);
    } else {
        wp[0] = wp[1] = wp[2] = 0.0;
        for (i = 0; i < n; i++) {
            a = &pb->v[idx[i]];
            b = &pb->v[idx[(i + 1) % n]];
            wp[0] += (a->y - b->y) * (a->z + b->z);
            wp[1] += (a->z - b->z) * (a->x + b->x);
            wp[2] += (a->x - b->x) * (a->y + b->y);
        }
        len = sqrt(wp[0] * wp[0] + wp[1] * wp[1] + wp[2] * wp[2]);
        if (len <= 0.0)
            return 0;
        for (i = 0; i < 3; i++)
            wp[i] /= len;
        wp[3] = dot3(wp, pb->v[idx[0]]);
    }
    /* (no call for each: this is every polygon of every frame) */
    pl[0] = wp[0] * c->right.x + wp[1] * c->right.y + wp[2] * c->right.z;
    pl[1] = wp[0] * c->up.x + wp[1] * c->up.y + wp[2] * c->up.z;
    pl[2] = wp[0] * c->fwd.x + wp[1] * c->fwd.y + wp[2] * c->fwd.z;
    pl[3] = wp[3] -
            (wp[0] * c->eye.x + wp[1] * c->eye.y + wp[2] * c->eye.z);
    return 1;
}

static double comp(const ed_v3 *v, int k)
{
    return k == 0 ? v->x : k == 1 ? v->y : v->z;
}

int ed_gv_level(int color)
{
    switch (color) {
    case ED_COL_BED:
    case ED_COL_BEDGRID:
        return 1;
    case ED_COL_RED:
    case ED_COL_GREEN:
    case ED_COL_BLUE:
        return 2;
    }
    return ED_GV_LEVELS;
}

void ed_gv_npc(const ed_camera *c, double nz, double fz, double m[4][4])
{
    double s = 1.0 / c->w, a = (double)c->h / c->w, k;

    memset(m, 0, 16 * sizeof m[0][0]);
    if (!c->ortho) {
        /* x, y as camera.c; depth as nz / z between nz and fz */
        fz = ed_gv_far(nz);
        m[0][0] = s * c->focal;
        m[0][2] = 0.5;
        m[1][1] = s * c->focal;
        m[1][2] = 0.5 * a;
        m[2][2] = -nz / (fz - nz);
        m[2][3] = nz * fz / (fz - nz);
        m[3][2] = 1.0;
    } else {
        k = 1.0 / (fz - nz);
        m[0][0] = s * c->scale;
        m[0][3] = 0.5;
        m[1][1] = s * c->scale;
        m[1][3] = 0.5 * a;
        m[2][2] = -k;
        m[2][3] = fz * k;
        m[3][3] = 1.0;
    }
}

/* ---- a frame of PEX or PHIGS --------------------------------------- */

#define MARGIN  8.0             /* pixels around the view: wide lines */
#define O_LEFT  1
#define O_RIGHT 2
#define O_BELOW 4
#define O_ABOVE 8
#define O_NEAR  16
#define ABS(x)  ((x) < 0.0 ? -(x) : (x))    /* (fabs() can be a call) */

/* which points of the faces pb a polygon uses (the others are ends
   of loose edges); kept while the batch is the same */
static void corners(ed_gvframe *f, const ed_pbatch *pb)
{
    int p, i, k = 0, n = 0;

    if (pb->key != 0 && pb->key == f->ukey && pb->v == f->uof &&
        pb->nv == f->un)
        return;
    memset(f->used, 0, (size_t)pb->nv);
    for (p = 0; p < pb->np; p++)
        for (i = 0; i < pb->nloop[p]; i++)
            n += pb->llen[k++];
    for (i = 0; i < n; i++)
        if (pb->idx[i] >= 0 && pb->idx[i] < pb->nv)
            f->used[pb->idx[i]] = 1;
    f->ukey = pb->key;
    f->uof = pb->v;
    f->un = pb->nv;
}

/* The points of pb: their depths and the sides of the view they are
   outside of; and the depths z0 .. z1 of those that can show: a
   polygon's corner in the view, a loose point anywhere in front.
   (As ed_cam_to_view(), with no call for each point: this is all of
   the model in each frame.) */
static int points(ed_gvframe *f, const ed_pbatch *pb, double *z0,
                  double *z1, int *behind)
{
    const ed_camera *c = f->c;
    const ed_v3 *p = pb->v;
    const unsigned char *used = f->used;
    unsigned char *out = f->out;
    double *zz = f->z;
    double x0 = c->view.m[0][0], x1 = c->view.m[0][1], x2 = c->view.m[0][2];
    double y0 = c->view.m[1][0], y1 = c->view.m[1][1], y2 = c->view.m[1][2];
    double w0 = c->view.m[2][0], w1 = c->view.m[2][1], w2 = c->view.m[2][2];
    double x3 = c->view.m[0][3], y3 = c->view.m[1][3], w3 = c->view.m[2][3];
    double hx = f->hx, hy = f->hy, lx = hx, ly = hy, x, y, z;
    double nd = c->near_d;
    int i, o, any = 0, have = 0, ortho = c->ortho;

    for (i = pb->nv; i > 0; i--, p++) {
        x = x0 * p->x + x1 * p->y + x2 * p->z + x3;
        y = y0 * p->x + y1 * p->y + y2 * p->z + y3;
        z = w0 * p->x + w1 * p->y + w2 * p->z + w3;
        /* the sides are planes through the eye in perspective: this
           holds for points behind the eye too (they are outside of
           one side at least) */
        if (!ortho) {
            lx = hx * z;
            ly = hy * z;
        }
        o = 0;
        if (x < -lx)
            o = O_LEFT;
        else if (x > lx)
            o = O_RIGHT;
        if (y < -ly)
            o |= O_BELOW;
        else if (y > ly)
            o |= O_ABOVE;
        *zz++ = z;
        *out++ = (unsigned char)o;
        any |= o;
        if (!ortho && z < nd) {
            *behind = 1;
            used++;
            continue;
        }
        if (*used++ && o != 0)
            continue;
        if (!have || z < *z0)
            *z0 = z;
        if (!have || z > *z1)
            *z1 = z;
        have = 1;
    }
    f->any = any;
    return have;
}

/* The polygons of pb with corners outside the view, not all on one
   side: what shows of one is not nearer or farther than its corners,
   and not than its plane inside the view. */
static int crossing(const ed_gvframe *f, const ed_pbatch *pb, double *z0,
                    double *z1, int have)
{
    const ed_camera *c = f->c;
    double wp[4], pl[4], lo, hi, a, b, d, z;
    int p, i, n, k = 0, off = 0, k0, off0, all, some;

    for (p = 0; p < pb->np; p++) {
        k0 = k;
        off0 = off;
        for (i = 0; i < pb->nloop[p]; i++)
            off += pb->llen[k++];
        n = pb->llen[k0];               /* (the holes are inside it) */
        all = 0xFF;
        some = 0;
        lo = hi = 0.0;
        for (i = 0; i < n; i++) {
            if (pb->idx[off0 + i] < 0 || pb->idx[off0 + i] >= pb->nv)
                break;
            all &= f->out[pb->idx[off0 + i]];
            some |= f->out[pb->idx[off0 + i]];
            z = f->z[pb->idx[off0 + i]];
            if (i == 0 || z < lo)
                lo = z;
            if (i == 0 || z > hi)
                hi = z;
        }
        if (i < n || n < 1 || all != 0 || some == 0)
            continue;           /* out of the view, or all of it in */
        if (!ed_gv_plane(c, pb, p, k0, off0, wp, pl))
            continue;
        /* pl[0] x + pl[1] y + pl[2] z = pl[3] in view space */
        a = fabs(pl[0]) * f->hx + fabs(pl[1]) * f->hy;
        if (c->ortho) {
            if (fabs(pl[2]) > 1.0e-9 * a) {
                d = pl[3] / pl[2];
                b = a / fabs(pl[2]);
                if (d - b > lo)
                    lo = d - b;
                if (d + b < hi)
                    hi = d + b;
            }
            if (lo > hi)
                continue;
        } else {
            /* x = u z, y = v z: z (pl[0] u + pl[1] v + pl[2]) = pl[3];
               the most that sum is in the view, with pl[3]'s sign */
            d = (pl[3] < 0.0 ? -pl[2] : pl[2]) + a;
            if (d <= 0.0)
                continue;       /* its plane is not in the view */
            if (fabs(pl[3]) > lo * d)
                lo = fabs(pl[3]) / d;
            if (lo < c->near_d)
                lo = c->near_d;
            if (hi < lo)
                hi = lo;
        }
        if (!have || lo < *z0)
            *z0 = lo;
        if (!have || hi > *z1)
            *z1 = hi;
        have = 1;
    }
    return have;
}

int ed_gv_frame(ed_gvframe *f, const ed_camera *c, const ed_pbatch *pb,
                double *nzp, double *fzp)
{
    double z0 = 0.0, z1 = 0.0, nz, fz;
    int have = 0, past = 0, x, i;

    f->c = c;
    f->of = NULL;
    f->n = 0;
    f->nhid = 0;
    f->key = 0;
    f->any = f->cuts = 0;
    f->hx = (0.5 * c->w + MARGIN) / (c->ortho ? c->scale : c->focal);
    f->hy = (0.5 * c->h + MARGIN) / (c->ortho ? c->scale : c->focal);
    if (pb != NULL && pb->nv > 0) {
        if (pb->nv > f->cap) {
            f->cap = pb->nv + pb->nv / 2 + 64;
            ed_free(f->z);
            ed_free(f->out);
            ed_free(f->used);
            f->z = (double *)ed_malloc((size_t)f->cap * sizeof *f->z);
            f->out = (unsigned char *)ed_malloc((size_t)f->cap);
            f->used = (unsigned char *)ed_malloc((size_t)f->cap);
            f->ukey = 0;
            f->uof = NULL;
        }
        if (pb->np > f->caphid) {
            f->caphid = pb->np + pb->np / 2 + 64;
            ed_free(f->hid);
            ed_free(f->shape);
            f->hid = (unsigned char *)ed_malloc((size_t)f->caphid);
            f->shape = (unsigned char *)ed_malloc((size_t)f->caphid);
            f->skey = 0;
        }
        corners(f, pb);
        have = points(f, pb, &z0, &z1, &past);
        have = crossing(f, pb, &z0, &z1, have);
        past = past && pb->np > 0;
        if (pb->np > 0)
            memset(f->hid, 0, (size_t)pb->np);
        f->of = pb->v;
        f->n = pb->nv;
        f->nhid = pb->np;
        f->key = pb->key;
    }
    if (pb != NULL)
        have = zrange(c, pb->xv, pb->nxv, &z0, &z1, have, &x);
    near_far(c, pb, have, past, 0, z0, z1, &nz, &fz);
    *nzp = nz;
    *fzp = fz;
    if (!c->ortho) {
        fz = ed_gv_far(nz);
        f->a = nz * fz / (fz - nz);
        f->ia = 1.0 / f->a;
        f->unit = ED_GV_UNIT;
        /* points in front of the eye, nearer than all that shows */
        for (i = 0; i < f->n; i++)
            if (f->z[i] < 1.01 * nz) {
                f->cuts = 1;
                if (f->z[i] < nz) {
                    f->out[i] |= O_NEAR;
                    f->any = 1;
                }
            }
    } else {
        f->a = f->ia = 0.0;
        f->unit = ED_GV_UNIT * (fz - nz);
    }
    f->nz = nz;
    f->fz = fz;
    return past && ed_gv_inside(c, pb);
}

void ed_gv_frame_free(ed_gvframe *f)
{
    ed_free(f->z);
    ed_free(f->out);
    ed_free(f->used);
    ed_free(f->hid);
    ed_free(f->shape);
    memset(f, 0, sizeof *f);
}

int ed_gv_nearer(const ed_gvframe *f, const ed_v3 *v, const int *idx,
                 int n)
{
    double z, lim = 1.01 * f->nz;
    int i;

    if (f->c->ortho || (v == f->of && !f->cuts))
        return 0;               /* (most frames: no point is) */
    for (i = 0; i < n; i++) {
        z = v == f->of && idx[i] >= 0 && idx[i] < f->n
            ? f->z[idx[i]] : depth_of(f->c, v[idx[i]]);
        if (z < lim)
            return 1;
    }
    return 0;
}

void ed_gv_hide(ed_gvframe *f, int p)
{
    if (p >= 0 && p < f->nhid)
        f->hid[p] = 1;
}

int ed_gv_outside(const ed_gvframe *f, const ed_v3 *v, const int *idx,
                  int n)
{
    int i, o = 0xFF;

    if (!f->any || v != f->of || n <= 0)
        return 0;
    for (i = 0; i < n && o != 0; i++) {
        if (idx[i] < 0 || idx[i] >= f->n)
            return 0;
        o &= f->out[idx[i]];
    }
    return o != 0;
}

int ed_gv_edge_out(const ed_gvframe *f, const ed_lbatch *lb, int e)
{
    int a, b;

    if (lb->ef != NULL && lb->key != 0 && lb->key == f->key) {
        a = lb->ef[2 * e];
        b = lb->ef[2 * e + 1];
        if (a >= 0 && b >= 0 && a < f->nhid && b < f->nhid && f->hid[a] &&
            f->hid[b])
            return 1;
    }
    return ed_gv_outside(f, lb->v, lb->e + 2 * e, 2);
}

double ed_gv_push(const ed_gvframe *f, const double pl[4], const ed_v3 *v,
                  const int *idx, int n)
{
    return ed_gv_push_by(f, ED_GV_SLOPE, pl, v, idx, n);
}

double ed_gv_push_by(const ed_gvframe *f, double slope, const double pl[4],
                     const ed_v3 *v, const int *idx, int n)
{
    const ed_camera *c = f->c;
    const double *zz = f->z;
    double g = ABS(pl[0]) + ABS(pl[1]), zmax = 0.0, z, most, d;
    int i, own = v == f->of, nn = f->n;

    if (g <= 0.0 || n <= 0)
        return 0.0;             /* it faces the eye: no slope */
    for (i = 0; i < n; i++) {
        z = own && idx[i] < nn ? zz[idx[i]] : depth_of(c, v[idx[i]]);
        if (i == 0 || z > zmax)
            zmax = z;
    }
    g *= slope;
    if (c->ortho) {
        /* a pixel is 1 / scale wide; the depth goes g / |pl[2]| of
           that; at most half of the way to the far end */
        most = 0.5 * (f->fz - zmax);
        if (most <= 0.0)
            return 0.0;
        d = ABS(pl[2]) * c->scale;
        return d * most > g ? g / d : most;
    }
    /* 1 / z is pl[0] x + pl[1] y over focal pl[3], plus a constant, at
       pixel x, y: the depth of a pixel is a times that.  At most half
       of the depth at its far end, which doubles the distance there. */
    if (zmax <= 0.0)
        return 0.0;
    most = 0.5 * f->a / zmax;
    d = ABS(pl[3]) * c->focal;
    g *= f->a;
    return d * most > g ? g / d : most;
}

/* p, at depth z from the eye, with move more depth (less: < 0) */
static ed_v3 moved(const ed_gvframe *f, double move, ed_v3 p, double z)
{
    const ed_camera *c = f->c;
    double s, t;

    if (move == 0.0)
        return p;
    if (c->ortho) {
        p.x += move * c->fwd.x;
        p.y += move * c->fwd.y;
        p.z += move * c->fwd.z;
        return p;
    }
    if (z <= 0.0)
        return p;               /* behind the eye: it is clipped */
    /* depth a / z less move is a / (s z) */
    t = move * z / f->a;
    if (t > 0.5)
        t = 0.5;
    s = 1.0 / (1.0 - t);
    p.x = c->eye.x + s * (p.x - c->eye.x);
    p.y = c->eye.y + s * (p.y - c->eye.y);
    p.z = c->eye.z + s * (p.z - c->eye.z);
    return p;
}

/* level units of the depth range, as a move toward the eye */
static double lift(const ed_gvframe *f, int level)
{
    return level * f->unit;
}

ed_v3 ed_gv_pushed(const ed_gvframe *f, double push, ed_v3 p)
{
    return moved(f, push, p, f->c->ortho ? 0.0 : depth_of(f->c, p));
}

/* (moved() for each, without a call: these are all the corners of a
   frame) */
void ed_gv_pushn(const ed_gvframe *f, double push, const ed_v3 *v,
                 const int *idx, int n, float *xyz, size_t stride)
{
    const ed_camera *c = f->c;
    const ed_v3 *p;
    double ex = c->eye.x, ey = c->eye.y, ez = c->eye.z;
    double mx = 0.0, my = 0.0, mz = 0.0, k, t, s, z;
    int i, own = v == f->of;

    if (c->ortho || push == 0.0) {
        if (c->ortho) {
            mx = push * c->fwd.x;
            my = push * c->fwd.y;
            mz = push * c->fwd.z;
        }
        for (i = 0; i < n; i++) {
            p = &v[idx[i]];
            xyz[0] = (float)(p->x + mx);
            xyz[1] = (float)(p->y + my);
            xyz[2] = (float)(p->z + mz);
            xyz = (float *)(void *)((char *)xyz + stride);
        }
        return;
    }
    k = push * f->ia;
    for (i = 0; i < n; i++) {
        p = &v[idx[i]];
        z = own && idx[i] < f->n ? f->z[idx[i]] : depth_of(c, *p);
        t = z > 0.0 ? k * z : 0.0;
        if (t > 0.5)
            t = 0.5;
        s = 1.0 / (1.0 - t);
        xyz[0] = (float)(ex + s * (p->x - ex));
        xyz[1] = (float)(ey + s * (p->y - ey));
        xyz[2] = (float)(ez + s * (p->z - ez));
        xyz = (float *)(void *)((char *)xyz + stride);
    }
}

double ed_gv_hatch(const ed_gvframe *f, double push)
{
    return 0.5 * push - lift(f, ED_GV_HATCH);
}

/* cut the end of a .. b that is deeper than z off there; va, vb: the
   ends in view space */
static void cut_far(ed_v3 *a, ed_v3 *b, double *va, double *vb, double z)
{
    ed_v3 *p = va[2] > vb[2] ? a : b, *q = va[2] > vb[2] ? b : a;
    double *vp = va[2] > vb[2] ? va : vb, *vq = va[2] > vb[2] ? vb : va;
    double t;

    if (vp[2] <= z || vp[2] <= vq[2])
        return;
    t = (z - vq[2]) / (vp[2] - vq[2]);
    *p = ed_v3_lerp(*q, *p, t);
    vp[0] = vq[0] + t * (vp[0] - vq[0]);
    vp[1] = vq[1] + t * (vp[1] - vq[1]);
    vp[2] = z;
}

int ed_gv_line(const ed_gvframe *f, int level, ed_v3 *a, ed_v3 *b)
{
    const ed_camera *c = f->c;
    double va[3], vb[3], t, dx, dy, len, da, db, push = 0.0, zmin;
    double up = lift(f, level);

    if (!c->ortho && level >= ED_GV_LEVELS) {
        /* an edge: only nearer */
        va[2] = depth_of(c, *a);
        vb[2] = depth_of(c, *b);
        if (va[2] < f->nz && vb[2] < f->nz)
            return 0;
        if (va[2] < f->nz) {
            *a = ed_v3_lerp(*a, *b, (f->nz - va[2]) / (vb[2] - va[2]));
            va[2] = f->nz;
        } else if (vb[2] < f->nz) {
            *b = ed_v3_lerp(*b, *a, (f->nz - vb[2]) / (va[2] - vb[2]));
            vb[2] = f->nz;
        }
        *a = moved(f, -up, *a, va[2]);
        *b = moved(f, -up, *b, vb[2]);
        return 1;
    }
    ed_cam_to_view(c, *a, va);
    ed_cam_to_view(c, *b, vb);
    zmin = va[2] < vb[2] ? va[2] : vb[2];
    if (c->ortho) {
        if (level < ED_GV_LEVELS) {
            dx = c->scale * (va[0] - vb[0]);
            dy = c->scale * (va[1] - vb[1]);
            len = sqrt(dx * dx + dy * dy);
            push = ED_GV_LSLOPE * fabs(va[2] - vb[2]) /
                   (len > 1.0 ? len : 1.0);
            /* what is still before the far end then (an axis is long);
               as it is where it is all a dot, or far */
            if (push >= 0.25 * (f->fz - f->nz) ||
                zmin > f->fz - 2.0 * push)
                push = 0.0;
            else
                cut_far(a, b, va, vb, f->fz - 2.0 * push);
        }
        *a = moved(f, push - up, *a, 0.0);
        *b = moved(f, push - up, *b, 0.0);
        return 1;
    }
    if (va[2] < f->nz && vb[2] < f->nz)
        return 0;
    if (va[2] < f->nz) {
        t = (f->nz - va[2]) / (vb[2] - va[2]);
        *a = ed_v3_lerp(*a, *b, t);
        va[0] += t * (vb[0] - va[0]);
        va[1] += t * (vb[1] - va[1]);
        va[2] = f->nz;
    } else if (vb[2] < f->nz) {
        t = (f->nz - vb[2]) / (va[2] - vb[2]);
        *b = ed_v3_lerp(*b, *a, t);
        vb[0] += t * (va[0] - vb[0]);
        vb[1] += t * (va[1] - vb[1]);
        vb[2] = f->nz;
    }
    zmin = va[2] < vb[2] ? va[2] : vb[2];
    dx = c->focal * (va[0] / va[2] - vb[0] / vb[2]);
    dy = c->focal * (va[1] / va[2] - vb[1] / vb[2]);
    len = sqrt(dx * dx + dy * dy);
    da = f->a / va[2];
    db = f->a / vb[2];
    push = ED_GV_LSLOPE * fabs(da - db) / (len > 1.0 ? len : 1.0);
    /* Its depth is its slope times the pixels to where it vanishes: no
       depth is left to take from the last pixels (an axis is long).
       They are cut off, where the depth is twice the push; a line
       that is all there stays where it is. */
    if (push > 0.0 && f->a / zmin > 2.0 * push * 1.001)
        cut_far(a, b, va, vb, f->a / (2.0 * push));
    else
        push = 0.0;
    *a = moved(f, push - up, *a, va[2]);
    *b = moved(f, push - up, *b, vb[2]);
    return 1;
}

int ed_gv_edge(const ed_gvframe *f, const ed_lbatch *lb, int e, int level,
               float xyz[6])
{
    const ed_camera *c = f->c;
    const ed_v3 *pa, *pb;
    ed_v3 a, b;
    double za, zb, up, s;
    int ia = lb->e[2 * e], ib = lb->e[2 * e + 1], fa, fb, own;

    if (lb->ef != NULL && lb->key != 0 && lb->key == f->key) {
        fa = lb->ef[2 * e];
        fb = lb->ef[2 * e + 1];
        if (fa >= 0 && fb >= 0 && fa < f->nhid && fb < f->nhid &&
            f->hid[fa] && f->hid[fb])
            return 0;
    }
    own = lb->v == f->of && ia >= 0 && ib >= 0 && ia < f->n && ib < f->n;
    if (own && (f->out[ia] & f->out[ib]))
        return 0;
    pa = &lb->v[ia];
    pb = &lb->v[ib];
    if (level >= ED_GV_LEVELS) {
        /* an edge (most lines of a frame are): only nearer, no call */
        up = lift(f, level);
        if (c->ortho) {
            xyz[0] = (float)(pa->x - up * c->fwd.x);
            xyz[1] = (float)(pa->y - up * c->fwd.y);
            xyz[2] = (float)(pa->z - up * c->fwd.z);
            xyz[3] = (float)(pb->x - up * c->fwd.x);
            xyz[4] = (float)(pb->y - up * c->fwd.y);
            xyz[5] = (float)(pb->z - up * c->fwd.z);
            return 1;
        }
        za = own ? f->z[ia] : depth_of(c, *pa);
        zb = own ? f->z[ib] : depth_of(c, *pb);
        if (za >= f->nz && zb >= f->nz) {
            up *= f->ia;
            s = 1.0 / (1.0 + up * za);
            xyz[0] = (float)(c->eye.x + s * (pa->x - c->eye.x));
            xyz[1] = (float)(c->eye.y + s * (pa->y - c->eye.y));
            xyz[2] = (float)(c->eye.z + s * (pa->z - c->eye.z));
            s = 1.0 / (1.0 + up * zb);
            xyz[3] = (float)(c->eye.x + s * (pb->x - c->eye.x));
            xyz[4] = (float)(c->eye.y + s * (pb->y - c->eye.y));
            xyz[5] = (float)(c->eye.z + s * (pb->z - c->eye.z));
            return 1;
        }
    }
    a = *pa;
    b = *pb;
    if (!ed_gv_line(f, level, &a, &b))
        return 0;
    xyz[0] = (float)a.x;
    xyz[1] = (float)a.y;
    xyz[2] = (float)a.z;
    xyz[3] = (float)b.x;
    xyz[4] = (float)b.y;
    xyz[5] = (float)b.z;
    return 1;
}

/* ---- faces that go past the eye ------------------------------------ */

struct ed_gvcut {
    ed_pbatch b;                /* one polygon */
    ed_v3    *v;
    double   *vn;
    int      *idx;              /* 0, 1, 2 ... */
    int       cap;              /* of the three */
    int      *llen;
    int       capl;
    int       nloop;
};

ed_gvcut *ed_gv_cut_create(void)
{
    return (ed_gvcut *)ed_calloc(1, sizeof(ed_gvcut));
}

void ed_gv_cut_free(ed_gvcut *g)
{
    if (g == NULL)
        return;
    ed_free(g->v);
    ed_free(g->vn);
    ed_free(g->idx);
    ed_free(g->llen);
    ed_free(g);
}

/* room for a polygon of n corners and nl loops, cut */
static void cut_room(ed_gvcut *g, int n, int nl)
{
    int i;

    if (2 * n > g->cap) {
        g->cap = 3 * n + 32;
        ed_free(g->v);
        ed_free(g->vn);
        ed_free(g->idx);
        g->v = (ed_v3 *)ed_malloc((size_t)g->cap * sizeof *g->v);
        g->vn = (double *)ed_malloc((size_t)g->cap * 3 * sizeof *g->vn);
        g->idx = (int *)ed_malloc((size_t)g->cap * sizeof *g->idx);
        for (i = 0; i < g->cap; i++)
            g->idx[i] = i;
    }
    if (nl > g->capl) {
        g->capl = nl + 8;
        ed_free(g->llen);
        g->llen = (int *)ed_malloc((size_t)g->capl * sizeof *g->llen);
    }
}

/* what loop idx[0..n-1] has at depth z or more, from corner m on:
   returns the number of corners */
static int cut_loop(ed_gvcut *g, const ed_camera *c, double z,
                    const ed_pbatch *pb, int off, int n, int normals,
                    int m)
{
    const int *idx = pb->idx + off;
    const double *na, *nb;
    ed_v3 a, b;
    double za, zb, t;
    int i, j, k, m0 = m;

    a = pb->v[idx[0]];
    za = depth_of(c, a) - z;
    for (i = 0; i < n; i++, a = b, za = zb) {
        j = i + 1 < n ? i + 1 : 0;
        b = pb->v[idx[j]];
        zb = depth_of(c, b) - z;
        na = normals ? pb->vn + 3 * (off + i) : NULL;
        nb = normals ? pb->vn + 3 * (off + j) : NULL;
        if (za >= 0.0) {
            g->v[m] = a;
            for (k = 0; k < 3 && normals; k++)
                g->vn[3 * m + k] = na[k];
            m++;
        }
        if ((za >= 0.0 && zb < 0.0) || (za < 0.0 && zb >= 0.0)) {
            t = za / (za - zb);
            g->v[m] = ed_v3_add(a, ed_v3_scale(ed_v3_sub(b, a), t));
            for (k = 0; k < 3 && normals; k++)
                g->vn[3 * m + k] = na[k] + t * (nb[k] - na[k]);
            m++;
        }
    }
    return m - m0;
}

const ed_pbatch *ed_gv_cut(ed_gvcut *g, const ed_camera *c, double nz,
                           const ed_pbatch *pb, int p, int k0, int off0,
                           int normals)
{
    int nl = pb->nloop[p], l, i, n = 0, off = off0, m = 0, cnt, past = 0;

    if (c->ortho)
        return pb;
    for (l = 0; l < nl; l++)
        n += pb->llen[k0 + l];
    for (i = 0; i < n && !past; i++)
        past = depth_of(c, pb->v[pb->idx[off0 + i]]) < 1.01 * nz;
    if (!past)
        return pb;
    normals = normals && pb->vn != NULL;
    cut_room(g, n, nl);
    g->nloop = 0;
    for (l = 0; l < nl; l++) {
        n = pb->llen[k0 + l];
        /* (the holes a little farther off, so that they stay inside) */
        cnt = cut_loop(g, c, (l == 0 ? 1.01 : 1.02) * nz, pb, off, n,
                       normals, m);
        off += n;
        if (cnt >= 3) {
            g->llen[g->nloop++] = cnt;
            m += cnt;
        } else if (l == 0) {
            return NULL;
        }
    }
    memset(&g->b, 0, sizeof g->b);
    g->b.v = g->v;
    g->b.nv = m;
    g->b.idx = g->idx;
    g->b.llen = g->llen;
    g->b.nloop = &g->nloop;
    g->b.np = 1;
    g->b.vn = normals ? g->vn : NULL;
    return &g->b;
}

int ed_gv_convex(const ed_v3 *vv, const int *idx, int n, const double *wp)
{
    const ed_v3 *a, *b, *d;
    double cr;
    int i, u = 0, v = 1, sign = 0;

    if (n <= 3)
        return 1;
    /* in the plane of the two axes the normal is least along */
    if (fabs(wp[0]) >= fabs(wp[1]) && fabs(wp[0]) >= fabs(wp[2])) {
        u = 1;
        v = 2;
    } else if (fabs(wp[1]) >= fabs(wp[2])) {
        u = 2;
        v = 0;
    }
    for (i = 0; i < n; i++) {
        a = &vv[idx[i]];
        b = &vv[idx[(i + 1) % n]];
        d = &vv[idx[(i + 2) % n]];
        cr = (comp(b, u) - comp(a, u)) * (comp(d, v) - comp(b, v)) -
             (comp(b, v) - comp(a, v)) * (comp(d, u) - comp(b, u));
        if (cr > 0.0) {
            if (sign < 0)
                return 0;
            sign = 1;
        } else if (cr < 0.0) {
            if (sign > 0)
                return 0;
            sign = -1;
        }
    }
    return 1;
}

int ed_gv_shape(ed_gvframe *f, const ed_pbatch *pb, int p, const int *idx,
                int n, const double *wp)
{
    if (n <= 3)
        return 1;
    if (pb->key == 0 || pb->v != f->of || p < 0 || p >= f->nhid)
        return ed_gv_convex(pb->v, idx, n, wp);
    if (f->skey != pb->key || f->sof != pb->v || f->sn != pb->np) {
        memset(f->shape, 0, (size_t)f->nhid);
        f->skey = pb->key;
        f->sof = pb->v;
        f->sn = pb->np;
    }
    if (f->shape[p] == 0)
        f->shape[p] = (unsigned char)(ed_gv_convex(pb->v, idx, n, wp) ? 1
                                                                      : 2);
    return f->shape[p] == 1;
}

int ed_gv_culled(int cls, int back, int among)
{
    return !among && (cls & (back ? ED_FC_CULLB : ED_FC_CULLF)) != 0;
}

int ed_gv_back(const ed_camera *c, const double pl[4])
{
    return c->ortho ? pl[2] > 0.0 : pl[3] > 0.0;
}

int ed_gv_ccw(const ed_camera *c)
{
    /* seen along fwd with x right and y up, a front goes counter-
       clockwise if (right, up, fwd) is left-handed (as the eye sees it)
       and clockwise if not; ed_gv_matrix() turns y over once more */
    return ed_v3_dot(ed_v3_cross(c->right, c->up), c->fwd) > 0.0;
}

unsigned long ed_gv_corner(const ed_camera *c, const double *vn, int back,
                           int cls, int style, const unsigned long *mr)
{
    double n[3];

    n[0] = vn[0] * c->right.x + vn[1] * c->right.y + vn[2] * c->right.z;
    n[1] = vn[0] * c->up.x + vn[1] * c->up.y + vn[2] * c->up.z;
    n[2] = vn[0] * c->fwd.x + vn[1] * c->fwd.y + vn[2] * c->fwd.z;
    return ed_sw_corner_rgb(n, back, cls, style, mr);
}
