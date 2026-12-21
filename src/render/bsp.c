/*
 * bsp.c - see bsp.h.
 *
 * Each node has a plane; what lies before it and behind it is in the two
 * trees below.  The plane is a face's, or one across an axis where that
 * parts many faces better.  A few are tried on a sample of the faces:
 * the one that cuts few and parts evenly wins.
 */
#include <math.h>
#include <string.h>
#include "port/ed_port.h"
#include "render/bsp.h"
#include "render/glview.h"

#define TOL     1e-3            /* mm: this near a plane is in it */
#define TRIES   4               /* faces' planes to try */
#define SAMPLE  48              /* ... on this many pieces */
#define CUTCOST 16.0            /* a cut is as bad as this many faces more
                                   on one side than on the other */
#define AXISMIN 24              /* fewer faces: no plane across an axis */

#define LATER   0x7FFFFFFF      /* no place in the order yet */
#define NOTHING (-0x7FFFFFFF)   /* no node: only the lines */
#define PRUNE   25              /* a branch of fewer pieces is not
                                   tested: the test costs more */
#define MARGIN  4.0             /* pixels around the view that count as
                                   in it (a line is wider than a point) */

#define GROW(p, n, cap, T) \
    do { \
        if ((n) > (cap)) { \
            (cap) = (n) + (n) / 2 + 64; \
            (p) = (T *)ed_realloc((p), (size_t)(cap) * sizeof(T)); \
        } \
    } while (0)

ed_bsp *ed_bsp_create(void)
{
    return (ed_bsp *)ed_calloc(1, sizeof(ed_bsp));
}

void ed_bsp_free(ed_bsp *t)
{
    if (t == NULL)
        return;
    ed_free(t->v);
    ed_free(t->idx);
    ed_free(t->side);
    ed_free(t->llen);
    ed_free(t->pc);
    ed_free(t->nd);
    ed_free(t->job);
    ed_free(t->pl);
    ed_free(t->to);
    ed_free(t->own);
    ed_free(t->mate);
    ed_free(t->twin);
    ed_free(t->hash);
    ed_free(t->it);
    ed_free(t->fr);
    ed_free(t->first);
    ed_free(t->back);
    ed_free(t->stk);
    ed_free(t->ds);
    ed_free(t->blo);
    ed_free(t->bhi);
    ed_free(t->bcnt);
    ed_free(t);
}

/* how far point p is from plane pl (a call would cost more than this) */
#define DIST(pl, p) \
    ((pl)[0] * (p)->x + (pl)[1] * (p)->y + (pl)[2] * (p)->z - (pl)[3])

/* ---- making it ------------------------------------------------------- */

static void corner(ed_bsp *t, int v, int side)
{
    int cap = t->capidx;

    GROW(t->idx, t->nidx + 1, cap, int);
    GROW(t->side, t->nidx + 1, t->capidx, int);
    t->idx[t->nidx] = v;
    t->side[t->nidx++] = side;
}

static int new_piece(ed_bsp *t, int f)
{
    ed_bpiece *p;

    GROW(t->pc, t->npc + 1, t->cappc, ed_bpiece);
    p = &t->pc[t->npc];
    p->f = f;
    p->l0 = t->nl;
    p->nl = 0;
    p->i0 = t->nidx;
    p->next = -1;
    return t->npc++;
}

static void new_loop(ed_bsp *t, int piece, int n)
{
    GROW(t->llen, t->nl + 1, t->capl, int);
    t->llen[t->nl++] = n;
    t->pc[piece].nl++;
}

static void new_job(ed_bsp *t, int list, int n, int up, int side)
{
    ed_bjob *j;

    if (list < 0)
        return;
    GROW(t->job, t->njob + 1, t->capjob, ed_bjob);
    j = &t->job[t->njob++];
    j->list = list;
    j->n = n;
    j->up = up;
    j->side = side;
}

static int has_floor(const ed_pbatch *pb)
{
    const double *pl = pb->pl;
    int f;

    for (f = 0; f < pb->np; f++, pl += 4)
        if (fabs(pl[3]) < 0.01 &&
            (pl[2] > 0.999 ||
             (pl[2] < -0.999 && (pb->cls == NULL ||
                                 !(pb->cls[f] & ED_FC_CULLB)))))
            return 1;
    return 0;
}

static void start(ed_bsp *t, const ed_pbatch *pb)
{
    int f, l, i, k = 0, off = 0, p;

    t->key = pb->key;
    t->skey = 0;
    t->state = 0;
    t->boxed = 0;
    t->nv0 = pb->nv;
    t->nv = t->nidx = t->nl = t->npc = t->nnd = t->njob = 0;
    t->np = pb->np;
    if (pb->pl == NULL || pb->np > ED_BSP_MAXF) {
        t->state = -1;
        return;
    }
    GROW(t->v, pb->nv, t->capv, ed_v3);
    memcpy(t->v, pb->v, (size_t)pb->nv * sizeof(ed_v3));
    t->nv = pb->nv;
    t->lo.x = t->lo.y = t->lo.z = 1e30;
    t->hi.x = t->hi.y = t->hi.z = -1e30;
    for (i = 0; i < pb->nv; i++) {
        t->lo.x = ED_MIN(t->lo.x, pb->v[i].x);
        t->lo.y = ED_MIN(t->lo.y, pb->v[i].y);
        t->lo.z = ED_MIN(t->lo.z, pb->v[i].z);
        t->hi.x = ED_MAX(t->hi.x, pb->v[i].x);
        t->hi.y = ED_MAX(t->hi.y, pb->v[i].y);
        t->hi.z = ED_MAX(t->hi.z, pb->v[i].z);
    }
    GROW(t->pl, 4 * pb->np, t->cappl, double);
    memcpy(t->pl, pb->pl, (size_t)pb->np * 4 * sizeof(double));
    for (f = 0; f < pb->np; f++) {
        p = new_piece(t, f);
        for (l = 0; l < pb->nloop[f]; l++, k++) {
            for (i = 0; i < pb->llen[k]; i++)
                corner(t, pb->idx[off + i], off + i);
            new_loop(t, p, pb->llen[k]);
            off += pb->llen[k];
        }
        t->pc[p].next = p - 1;
    }
    new_job(t, t->npc - 1, t->npc, -1, 0);
    if (t->npc == 0)
        t->state = 1;
}

static int corners(const ed_bsp *t, const ed_bpiece *p)
{
    int l, n = 0;

    for (l = p->l0; l < p->l0 + p->nl; l++)
        n += t->llen[l];
    return n;
}

/* where piece p is: 1 | 2: some of it before | behind the plane */
static int where(const ed_bsp *t, const ed_bpiece *p, const double *pl)
{
    const int *idx = t->idx + p->i0, *end = idx + corners(t, p);
    const ed_v3 *v = t->v, *q;
    double a = pl[0], b = pl[1], c = pl[2], hi = pl[3] + TOL;
    double lo = pl[3] - TOL, d;
    int s = 0;

    while (idx < end) {
        q = v + *idx++;
        d = a * q->x + b * q->y + c * q->z;
        if (d > hi)
            s |= 1;
        else if (d < lo)
            s |= 2;
        if (s == 3)
            break;
    }
    return s;
}

/* how bad plane pl is for a list of n pieces, looked at every step-th */
static double badness(const ed_bsp *t, int list, int step, const double *pl)
{
    int i, k, f = 0, b = 0, c = 0;

    for (i = list, k = 1; i >= 0; i = t->pc[i].next) {
        if (--k > 0)
            continue;
        k = step;
        switch (where(t, &t->pc[i], pl)) {
        case 1:
            f++;
            break;
        case 2:
            b++;
            break;
        case 3:
            c++;
            break;
        }
    }
    return (f > b ? f - b : b - f) + CUTCOST * c;
}

/* The plane for a list of n pieces, into pl.  Returns the piece whose it
   is, or -1: one across an axis. */
static int choose(const ed_bsp *t, int list, int n, double *pl)
{
    double best = 1e30, b, c[3][15], q[4], x;
    int i, j, k, a, from = -1, step = (n + SAMPLE - 1) / SAMPLE;
    int every = n > TRIES ? n / TRIES : 1, m = 0, pick;
    const ed_v3 *v;

    step = step < 1 ? 1 : step;
    for (i = list, k = every / 2 + 1; i >= 0; i = t->pc[i].next) {
        if (--k > 0)
            continue;
        k = every;
        if (n < 3) {                    /* no better or worse ones */
            from = i;
            break;
        }
        b = badness(t, list, step, t->pl + 4 * t->pc[i].f);
        if (b < best) {
            best = b;
            from = i;
        }
        if (b <= 1.0)
            break;
    }
    memcpy(pl, t->pl + 4 * t->pc[from].f, 4 * sizeof(double));
    if (n < AXISMIN)
        return from;
    /* across the axes, through the middle of some corners */
    every = ED_MAX(n / 15, 1);
    for (i = list, k = every / 2 + 1; i >= 0 && m < 15;
         i = t->pc[i].next) {
        if (--k > 0)
            continue;
        k = every;
        v = &t->v[t->idx[t->pc[i].i0]];
        q[0] = v->x;
        q[1] = v->y;
        q[2] = v->z;
        for (a = 0; a < 3; a++) {
            x = q[a];
            for (j = m; j > 0 && c[a][j - 1] > x; j--)
                c[a][j] = c[a][j - 1];
            c[a][j] = x;
        }
        m++;
    }
    pick = from;
    for (a = 0; a < 3; a++) {
        q[0] = q[1] = q[2] = 0.0;
        q[a] = 1.0;
        q[3] = c[a][m / 2];
        /* it must part them */
        for (i = list, k = 0; i >= 0 && k != 3; i = t->pc[i].next)
            k |= where(t, &t->pc[i], q);
        if (k != 3)
            continue;
        b = badness(t, list, step, q) + 1.0;
        if (b < best) {
            best = b;
            memcpy(pl, q, sizeof q);
            pick = -1;
        }
    }
    return pick;
}

/* The corner where the side from a to b crosses the plane.  Two faces
   with that side get the same. */
static int crossing(ed_bsp *t, int a, int b, double da, double db)
{
    const ed_v3 *u, *w;
    ed_v3 *c;
    double k;
    int h, i;

    if (a > b) {
        i = a;
        a = b;
        b = i;
        k = da;
        da = db;
        db = k;
    }
    h = (a * 7 + b) & 63;
    if (t->cut[h][0] == a && t->cut[h][1] == b)
        return t->cut[h][2];
    GROW(t->v, t->nv + 1, t->capv, ed_v3);
    k = da / (da - db);
    u = &t->v[a];
    w = &t->v[b];
    c = &t->v[t->nv];
    c->x = u->x + k * (w->x - u->x);
    c->y = u->y + k * (w->y - u->y);
    c->z = u->z + k * (w->z - u->z);
    t->cut[h][0] = a;
    t->cut[h][1] = b;
    t->cut[h][2] = t->nv;
    return t->nv++;
}

/* The part of piece p before (sg 1) or behind (-1) the plane, as a new
   piece; t->ds: how far its corners are.  -1: nothing.  Each loop is cut
   alone; where it goes along the cut twice, filling by crossings leaves
   nothing there. */
static int part(ed_bsp *t, int p, double sg)
{
    int l, i, j, m, n, q, at = t->pc[p].i0, a, b;
    const double *ds = t->ds;
    double da, db;

    q = new_piece(t, t->pc[p].f);
    for (l = 0; l < t->pc[p].nl; l++) {
        n = t->llen[t->pc[p].l0 + l];
        m = t->nidx;
        for (i = 0; i < n; i++) {
            j = i + 1 < n ? i + 1 : 0;
            a = t->idx[at + i];
            b = t->idx[at + j];
            da = sg * ds[i];
            db = sg * ds[j];
            if (da >= -TOL) {
                corner(t, a, db >= -TOL ? t->side[at + i] : -1);
                if (da > TOL && db < -TOL) {
                    t->side[t->nidx - 1] = t->side[at + i];
                    corner(t, crossing(t, a, b, da, db), -1);
                }
            } else if (db > TOL) {
                corner(t, crossing(t, a, b, da, db), t->side[at + i]);
            }
        }
        at += n;
        ds += n;
        if (t->nidx - m < 3)
            t->nidx = m;
        else
            new_loop(t, q, t->nidx - m);
    }
    if (t->pc[q].nl > 0)
        return q;
    t->npc--;
    return -1;
}

static void step(ed_bsp *t)
{
    ed_bjob j = t->job[--t->njob];
    ed_bnode *d;
    double pl[4];
    int i, k, n, m, next, from, kid[2], cnt[2], s, q, node, last = -1;

    from = choose(t, j.list, j.n, pl);
    node = t->nnd++;
    GROW(t->nd, t->nnd, t->capnd, ed_bnode);
    d = &t->nd[node];
    memcpy(d->pl, pl, sizeof pl);
    d->kid[0] = d->kid[1] = d->pc = -1;
    if (j.up >= 0)
        t->nd[j.up].kid[j.side] = node;
    for (i = 0; i < 64; i++)
        t->cut[i][0] = -1;
    kid[0] = kid[1] = -1;
    cnt[0] = cnt[1] = 0;
    for (i = j.list; i >= 0; i = next) {
        next = t->pc[i].next;
        s = i == from ? 0 : where(t, &t->pc[i], pl);
        if (s == 0) {
            /* the last polygon first.  (The lists are in order, this way
               or the other.) */
            if (last >= 0 && t->pc[i].f <= t->pc[last].f) {
                t->pc[last].next = i;
                t->pc[i].next = -1;
            } else {
                t->pc[i].next = d->pc;
                d->pc = i;
            }
            if (t->pc[i].next < 0)
                last = i;
            continue;
        }
        if (s != 3) {
            t->pc[i].next = kid[s - 1];
            kid[s - 1] = i;
            cnt[s - 1]++;
            continue;
        }
        n = corners(t, &t->pc[i]);
        GROW(t->ds, n, t->capds, double);
        for (m = 0; m < n; m++)
            t->ds[m] = DIST(pl, &t->v[t->idx[t->pc[i].i0 + m]]);
        for (k = 0; k < 2; k++) {
            q = part(t, i, k ? -1.0 : 1.0);
            if (q < 0)
                continue;
            t->pc[q].next = kid[k];
            kid[k] = q;
            cnt[k]++;
        }
    }
    new_job(t, kid[0], cnt[0], node, 0);
    new_job(t, kid[1], cnt[1], node, 1);
    if (t->njob == 0)
        t->state = 1;
    else if (t->npc > 8 * t->np + 1000)
        t->state = -1;
}

/* Is pb the batch that t is for, but for its key?  (A selection makes a
   new one, too.)  What start() copied is still there. */
static int same(const ed_bsp *t, const ed_pbatch *pb)
{
    int f, k = 0, off = 0;

    if (t->key == 0 || pb->pl == NULL || pb->np != t->np || pb->nv != t->nv0)
        return 0;
    for (f = 0; f < t->np; f++) {
        if (pb->nloop[f] != t->pc[f].nl)
            return 0;
        k += pb->nloop[f];
    }
    if (memcmp(t->llen, pb->llen, (size_t)k * sizeof(int)) != 0)
        return 0;
    while (k > 0)
        off += pb->llen[--k];
    return memcmp(t->idx, pb->idx, (size_t)off * sizeof(int)) == 0 &&
           memcmp(t->v, pb->v, (size_t)pb->nv * sizeof(ed_v3)) == 0 &&
           memcmp(t->pl, pb->pl, (size_t)t->np * 4 * sizeof(double)) == 0;
}

int ed_bsp_build(ed_bsp *t, const ed_pbatch *pb, double ms)
{
    double end = ms < 0.0 ? 0.0 : ed_time_ms() + ms;
    int have = 0;

    if (pb->key == 0)
        return -1;
    if (pb->key != t->key && same(t, pb)) {
        if (t->skey == t->key)
            t->skey = pb->key;          /* (the sides are the same, too) */
        t->key = pb->key;
    } else if (pb->key != t->key) {
        start(t, pb);
    } else {
        have = 1;
    }
    if (!have && pb->pl != NULL)
        t->floor = has_floor(pb);
    while (t->state == 0) {
        step(t);
        if (ms >= 0.0 && ed_time_ms() >= end)
            break;
    }
    return t->state;
}

/* ---- the polygons' sides --------------------------------------------- */

static int side_slot(const ed_bsp *t, int a, int b)
{
    return (a < b ? a * 5 + b : b * 5 + a) & (t->nhash - 1);
}

int ed_bsp_side(const ed_bsp *t, const ed_pbatch *pb, int a, int b)
{
    int h = side_slot(t, a, b), i, u, v;

    for (; (i = t->hash[h]) >= 0; h = (h + 1) & (t->nhash - 1)) {
        u = pb->idx[i];
        v = t->to[i];
        if ((u == a && v == b) || (u == b && v == a))
            return i;
    }
    return -1;
}

void ed_bsp_sides(ed_bsp *t, const ed_pbatch *pb)
{
    int f, l, i, j, k = 0, n, off = 0, h, o;

    if (t->skey == pb->key)
        return;
    t->skey = pb->key;
    for (f = 0, n = 0; f < pb->np; f++)
        for (l = 0; l < pb->nloop[f]; l++)
            n += pb->llen[k++];
    t->nside = n;
    for (t->nhash = 64; t->nhash < 2 * n; t->nhash *= 2)
        ;
    GROW(t->hash, t->nhash, t->caphash, int);
    if (n > t->capside) {
        t->capside = n + n / 2 + 64;
        n = t->capside;
        t->to = (int *)ed_realloc(t->to, (size_t)n * sizeof(int));
        t->own = (int *)ed_realloc(t->own, (size_t)n * sizeof(int));
        t->mate = (int *)ed_realloc(t->mate, (size_t)n * sizeof(int));
        t->twin = (int *)ed_realloc(t->twin, (size_t)n * sizeof(int));
    }
    for (h = 0; h < t->nhash; h++)
        t->hash[h] = -1;
    for (f = 0, k = 0; f < pb->np; f++)
        for (l = 0; l < pb->nloop[f]; l++, k++, off += n) {
            n = pb->llen[k];
            for (i = 0; i < n; i++) {
                o = off + i;
                t->to[o] = pb->idx[off + (i + 1 < n ? i + 1 : 0)];
                t->own[o] = f;
                t->mate[o] = t->twin[o] = -1;
                j = ed_bsp_side(t, pb, pb->idx[o], t->to[o]);
                if (j < 0) {
                    h = side_slot(t, pb->idx[o], t->to[o]);
                    while (t->hash[h] >= 0)
                        h = (h + 1) & (t->nhash - 1);
                    t->hash[h] = o;
                    continue;
                }
                t->twin[o] = t->twin[j];
                t->twin[j] = o;
                if (t->twin[o] < 0) {
                    t->mate[o] = t->own[j];
                    t->mate[j] = f;
                } else {
                    for (; j >= 0; j = t->twin[j])
                        t->mate[j] = -2;
                }
            }
        }
}

/* ---- a view ---------------------------------------------------------- */

static void item(ed_bsp *t, int kind, int i)
{
    GROW(t->it, t->nit + 1, t->capit, ed_bitem);
    t->it[t->nit].kind = kind;
    t->it[t->nit++].i = i;
}

/* a line's part, put before the list that starts with next */
static int frag(ed_bsp *t, int line, double t0, double t1, int next)
{
    ed_bfrag *r;

    GROW(t->fr, t->nfr + 1, t->capfr, ed_bfrag);
    r = &t->fr[t->nfr];
    r->line = line;
    r->t0 = t0;
    r->t1 = t1;
    r->next = next;
    return t->nfr++;
}

static void frags(ed_bsp *t, int list)
{
    ed_bitem h;
    int a = t->nit, b;

    for (; list >= 0; list = t->fr[list].next)
        item(t, ED_BI_LINE, list);
    /* The first line first, as without a tree: of two in the same place
       the last shows.  (A list is in order, this way or the other.) */
    b = t->nit - 1;
    if (a < b && t->fr[t->it[a].i].line > t->fr[t->it[b].i].line)
        for (; a < b; a++, b--) {
            h = t->it[a];
            t->it[a] = t->it[b];
            t->it[b] = h;
        }
}

/* The list of lines, parted by node d: to[0] beyond its plane, [1] in
   it, [2] on the eye's side. */
static void part_lines(ed_bsp *t, const ed_bnode *d, int eye,
                       const ed_bline *ln, int list, int to[3])
{
    const ed_bline *b;
    ed_bfrag *r;
    double da, db, d0, d1, k;
    int i, next, s;

    to[0] = to[1] = to[2] = -1;
    for (i = list; i >= 0; i = next) {
        r = &t->fr[i];
        next = r->next;
        b = &ln[r->line];
        da = DIST(d->pl, &b->a);
        db = DIST(d->pl, &b->b);
        if (!eye) {
            da = -da;
            db = -db;
        }
        d0 = da + r->t0 * (db - da);
        d1 = da + r->t1 * (db - da);
        if (fabs(d0) <= TOL && fabs(d1) <= TOL) {
            s = b->over ? 2 : 1;
        } else if (d0 >= -TOL && d1 >= -TOL) {
            s = 2;
        } else if (d0 <= TOL && d1 <= TOL) {
            s = 0;
        } else {
            k = r->t0 + (r->t1 - r->t0) * d0 / (d0 - d1);
            s = d1 > 0.0 ? 2 : 0;
            to[s] = frag(t, r->line, k, r->t1, to[s]);
            r = &t->fr[i];              /* (they may have moved) */
            r->t1 = k;
            s = 2 - s;
        }
        r->next = to[s];
        to[s] = i;
    }
}

/* The box around each node's branch (its own pieces and its kids')
   and the pieces in it.  A kid is made after its node: its number is
   higher. */
static void boxes(ed_bsp *t)
{
    const ed_bpiece *p;
    const ed_v3 *v;
    ed_v3 lo, hi;
    int i, k, m, n, q, c;

    if (t->nnd > t->capbox) {
        t->capbox = t->nnd + t->nnd / 2 + 64;
        t->blo = (ed_v3 *)ed_realloc(t->blo, (size_t)t->capbox *
                                     sizeof(ed_v3));
        t->bhi = (ed_v3 *)ed_realloc(t->bhi, (size_t)t->capbox *
                                     sizeof(ed_v3));
        t->bcnt = (int *)ed_realloc(t->bcnt, (size_t)t->capbox *
                                    sizeof(int));
    }
    for (i = t->nnd - 1; i >= 0; i--) {
        lo.x = lo.y = lo.z = 1e30;
        hi.x = hi.y = hi.z = -1e30;
        c = 0;
        for (q = t->nd[i].pc; q >= 0; q = t->pc[q].next, c++) {
            p = &t->pc[q];
            n = corners(t, p);
            for (m = 0; m < n; m++) {
                v = &t->v[t->idx[p->i0 + m]];
                lo.x = ED_MIN(lo.x, v->x);
                lo.y = ED_MIN(lo.y, v->y);
                lo.z = ED_MIN(lo.z, v->z);
                hi.x = ED_MAX(hi.x, v->x);
                hi.y = ED_MAX(hi.y, v->y);
                hi.z = ED_MAX(hi.z, v->z);
            }
        }
        for (k = 0; k < 2; k++) {
            q = t->nd[i].kid[k];
            if (q <= i)                 /* (none, or not as said above) */
                continue;
            c += t->bcnt[q];
            lo.x = ED_MIN(lo.x, t->blo[q].x);
            lo.y = ED_MIN(lo.y, t->blo[q].y);
            lo.z = ED_MIN(lo.z, t->blo[q].z);
            hi.x = ED_MAX(hi.x, t->bhi[q].x);
            hi.y = ED_MAX(hi.y, t->bhi[q].y);
            hi.z = ED_MAX(hi.z, t->bhi[q].z);
        }
        t->blo[i] = lo;
        t->bhi[i] = hi;
        t->bcnt[i] = c;
    }
    t->boxed = 1;
}

/* Is node i's branch out of the view?  All 8 corners of its box are
   beyond one side of the view, or before the near plane: 1.  -1: all
   of them are in the view. */
static int out_of_view(const ed_bsp *t, const ed_camera *c, int i)
{
    double v[3], hw = c->w * 0.5 + MARGIN, hh = c->h * 0.5 + MARGIN, k;
    ed_v3 p;
    int j, n[5];

    if (t->bcnt[i] < PRUNE)
        return 0;
    n[0] = n[1] = n[2] = n[3] = n[4] = 0;
    k = c->ortho ? c->scale : c->focal;
    for (j = 0; j < 8; j++) {
        p.x = (j & 1) ? t->bhi[i].x : t->blo[i].x;
        p.y = (j & 2) ? t->bhi[i].y : t->blo[i].y;
        p.z = (j & 4) ? t->bhi[i].z : t->blo[i].z;
        ed_cam_to_view(c, p, v);
        if (c->ortho) {
            n[0] += k * v[0] < -hw;
            n[1] += k * v[0] > hw;
            n[2] += k * v[1] < -hh;
            n[3] += k * v[1] > hh;
        } else {
            n[0] += k * v[0] + hw * v[2] < 0.0;
            n[1] += -k * v[0] + hw * v[2] < 0.0;
            n[2] += k * v[1] + hh * v[2] < 0.0;
            n[3] += -k * v[1] + hh * v[2] < 0.0;
            n[4] += v[2] < c->near_d;
        }
    }
    if (n[0] == 8 || n[1] == 8 || n[2] == 8 || n[3] == 8 || n[4] == 8)
        return 1;
    return n[0] + n[1] + n[2] + n[3] + n[4] == 0 ? -1 : 0;
}

static void push(ed_bsp *t, int *n, int what, int list)
{
    GROW(t->stk, *n + 2, t->capstk, int);
    t->stk[(*n)++] = what;
    t->stk[(*n)++] = list;
}

void ed_bsp_order(ed_bsp *t, const ed_camera *c, const ed_pbatch *pb,
                  int among, const ed_bline *ln, int nln)
{
    const double *pl;
    ed_bnode *d;
    double e;
    int n = 0, i, f, what, list, eye, to[3], cls, back, prune;

    t->nit = t->nfr = 0;
    i = t->capf;
    GROW(t->first, t->np, i, int);
    GROW(t->back, t->np, t->capf, unsigned char);
    for (f = 0, pl = t->pl; f < t->np; f++, pl += 4) {
        if (c->ortho)
            e = pl[0] * c->fwd.x + pl[1] * c->fwd.y + pl[2] * c->fwd.z;
        else
            e = -DIST(pl, &c->eye);
        t->back[f] = e > 0.0;
        cls = pb->cls != NULL ? pb->cls[f] : 0;
        t->first[f] = ed_gv_culled(cls, t->back[f], among) ? -1 : LATER;
    }
    for (i = 0, list = -1; i < nln; i++)
        list = frag(t, i, 0.0, 1.0, list);
    t->pruned = 0;
    if (t->nnd == 0) {
        frags(t, list);
        return;
    }
    if (!t->boxed && !t->noprune)
        boxes(t);
    /* with all of the model in the view, no branch is tested */
    prune = !t->noprune && out_of_view(t, c, 0) >= 0;
    /* on the stack: a node (>= 0) to walk, or ~node whose own pieces are
       next; and lines that belong there */
    push(t, &n, 0, list);
    while (n > 0) {
        list = t->stk[--n];
        what = t->stk[--n];
        if (what == NOTHING) {
            frags(t, list);
            continue;
        }
        if (what < 0) {
            d = &t->nd[~what];
            /* Where two are in the same place, the first polygon that
               looks at the eye wins, as in a depth buffer: it is painted
               last. */
            cls = list >= 0 || (d->pc >= 0 && t->pc[d->pc].next >= 0);
            for (back = 1; back >= 0; back--)
                for (i = d->pc; i >= 0; i = t->pc[i].next) {
                    f = t->pc[i].f;
                    if (t->first[f] < 0 || t->back[f] != back)
                        continue;
                    if (t->first[f] > t->nit)
                        t->first[f] = t->nit;
                    item(t, cls ? ED_BI_FILL : ED_BI_FACE, i);
                }
            if (!cls)
                continue;
            frags(t, list);
            for (i = d->pc; i >= 0; i = t->pc[i].next)
                if (t->first[t->pc[i].f] >= 0)
                    item(t, ED_BI_EDGES, i);
            continue;
        }
        d = &t->nd[what];
        pl = d->pl;
        eye = c->ortho ? pl[0] * c->fwd.x + pl[1] * c->fwd.y +
                         pl[2] * c->fwd.z <= 0.0
                       : DIST(pl, &c->eye) >= 0.0;
        to[0] = to[1] = to[2] = -1;
        if (list >= 0)
            part_lines(t, d, eye, ln, list, to);
        /* (the last one pushed is first).  A kid out of the view is as
           no kid: only the lines of its side. */
        i = d->kid[eye ? 0 : 1];
        if (i >= 0 && prune && out_of_view(t, c, i) > 0) {
            t->pruned++;
            i = -1;
        }
        if (i >= 0)
            push(t, &n, i, to[2]);
        else if (to[2] >= 0)
            push(t, &n, NOTHING, to[2]);
        push(t, &n, ~what, to[1]);
        i = d->kid[eye ? 1 : 0];
        if (i >= 0 && prune && out_of_view(t, c, i) > 0) {
            t->pruned++;
            i = -1;
        }
        if (i >= 0)
            push(t, &n, i, to[0]);
        else
            frags(t, to[0]);
    }
    /* a polygon with all its pieces left out is not painted: the one
       beyond a side of it must not wait for it with that side's line */
    if (t->pruned > 0)
        for (f = 0; f < t->np; f++)
            if (t->first[f] == LATER)
                t->first[f] = -1;
}
