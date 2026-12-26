/* demoscn.c - the demo scenes (see demoscn.h).  Units: mm. */
#include <math.h>
#include <string.h>
#include "port/ed_port.h"
#include "geom/gops.h"
#include "geom/csg.h"
#include "math/mat.h"
#include "render/demoscn.h"

#define GE(h) ED_GEP(s, h)
#define GC(h) ED_GCP(s, h)
#define GL(h) ED_GLP(s, h)
#define GF(h) ED_GFP(s, h)

static ed_v3 V(double x, double y, double z)
{
    return ed_v3_make(x, y, z);
}

static double rad(double deg)
{
    return deg * ED_PI / 180.0;
}

/* 0 .. 1 from a 32-bit LCG: every platform builds the same scene */
static double rnd(ed_u32 *seed)
{
    *seed = (ed_u32)(*seed * 1103515245UL + 12345UL);
    return (double)((*seed >> 16) & 0x7FFF) / 32768.0;
}

/* ---- faces and solids ---------------------------------------------- */

static void setmat(ed_eset *s, ed_h f, ed_u32 mat)
{
    if (f == 0 || mat == 0)
        return;
    ed_g_touch(s, ED_GF, f);
    GF(f)->mat = ED_FM_MAKE(mat, ED_FM_BACK(GF(f)->mat));
}

static ed_h face(ed_eset *s, const ed_v3 *p, int n, ed_v3 nrm, ed_u32 mat)
{
    ed_h f = ed_g_addface(s, p, n, ed_v3_norm(nrm));

    setmat(s, f, mat);
    return f;
}

/* a four-sided face (not "quad": HP-UX and AIX sys/types.h have that) */
static void four(ed_eset *s, ed_v3 a, ed_v3 b, ed_v3 c, ed_v3 d,
                 ed_v3 nrm, ed_u32 mat)
{
    ed_v3 p[4];

    p[0] = a;
    p[1] = b;
    p[2] = c;
    p[3] = d;
    face(s, p, 4, nrm, mat);
}

/* a triangle whose front looks along out, more or less */
static void tri(ed_eset *s, ed_v3 a, ed_v3 b, ed_v3 c, ed_v3 out,
                ed_u32 mat)
{
    ed_v3 p[3], n;

    n = ed_v3_cross(ed_v3_sub(b, a), ed_v3_sub(c, a));
    if (ed_v3_dot(n, out) < 0.0)
        n = ed_v3_scale(n, -1.0);
    p[0] = a;
    p[1] = b;
    p[2] = c;
    face(s, p, 3, n, mat);
}

/* A prism: polygon uv[0..n-1] (u, v pairs) in the plane o + u U + v Vv,
   pushed along W.  Every face looks out of it. */
static void extrude(ed_eset *s, const double *uv, int n, ed_v3 o, ed_v3 U,
                    ed_v3 Vv, ed_v3 W, ed_u32 mat)
{
    ed_v3 *a, *b, w = ed_v3_norm(W), d;
    double area = 0.0;
    int i, j;

    a = (ed_v3 *)ed_malloc(2 * (size_t)n * sizeof *a);
    b = a + n;
    for (i = 0; i < n; i++) {
        a[i] = ed_v3_add(o, ed_v3_add(ed_v3_scale(U, uv[2 * i]),
                                      ed_v3_scale(Vv, uv[2 * i + 1])));
        b[i] = ed_v3_add(a[i], W);
    }
    for (i = 0; i < n; i++) {
        j = (i + 1) % n;
        area += ed_v3_dot(ed_v3_cross(ed_v3_sub(a[i], o),
                                      ed_v3_sub(a[j], o)), w);
    }
    face(s, a, n, ed_v3_scale(w, -1.0), mat);
    face(s, b, n, w, mat);
    for (i = 0; i < n; i++) {
        j = (i + 1) % n;
        d = ed_v3_sub(a[j], a[i]);
        four(s, a[i], a[j], b[j], b[i],
             area > 0.0 ? ed_v3_cross(d, w) : ed_v3_cross(w, d), mat);
    }
    ed_free(a);
}

static void box(ed_eset *s, ed_v3 lo, ed_v3 hi, ed_u32 mat)
{
    double uv[8];

    uv[0] = 0.0;
    uv[1] = 0.0;
    uv[2] = hi.x - lo.x;
    uv[3] = 0.0;
    uv[4] = hi.x - lo.x;
    uv[5] = hi.y - lo.y;
    uv[6] = 0.0;
    uv[7] = hi.y - lo.y;
    extrude(s, uv, 4, lo, V(1, 0, 0), V(0, 1, 0), V(0, 0, hi.z - lo.z),
            mat);
}

/* a profile for lathe(): r, z pairs, from the bottom up */
typedef struct {
    double *p;
    int     n, cap;
} prof;

static void pt(prof *q, double r, double z)
{
    if (q->n > 0 && fabs(q->p[2 * q->n - 2] - r) < 1e-9 &&
        fabs(q->p[2 * q->n - 1] - z) < 1e-9)
        return;                 /* the same point again */
    if (q->n == q->cap) {
        q->cap = q->cap ? 2 * q->cap : 32;
        q->p = (double *)ed_realloc(q->p, 2 * (size_t)q->cap *
                                    sizeof *q->p);
    }
    q->p[2 * q->n] = r < 0.0 ? 0.0 : r;
    q->p[2 * q->n + 1] = z;
    q->n++;
}

/* a quarter ellipse or more: center (0, cz), radii rr and rz, from a0
   to a1 degrees (0: outward, 90: up) in nseg steps */
static void arc(prof *q, double cz, double rr, double rz, double a0,
                double a1, int nseg)
{
    double a;
    int i;

    for (i = 0; i <= nseg; i++) {
        a = rad(a0 + (a1 - a0) * i / nseg);
        pt(q, fabs(cos(a)) < 1e-12 ? 0.0 : rr * cos(a), cz + rz * sin(a));
    }
}

/* Turn profile q about the vertical line through c (sides segments,
   the first at angle a0): quads between rings, triangles to a point on
   the axis (r 0), and flat ends where the profile stops off the axis.
   The profile runs from the bottom up with the solid on the axis
   side. */
static void lathe(ed_eset *s, const prof *q, int sides, ed_v3 c,
                  double a0, ed_u32 mat)
{
    ed_v3 *rg, *cap, nrm;
    double r0, z0, r1, z1, a, am;
    int i, j, jn, m = q->n;

    rg = (ed_v3 *)ed_malloc((size_t)(m * sides + sides) * sizeof *rg);
    cap = rg + m * sides;
    for (i = 0; i < m; i++)
        for (j = 0; j < sides; j++) {
            a = a0 + 2.0 * ED_PI * j / sides;
            rg[i * sides + j] = V(c.x + q->p[2 * i] * cos(a),
                                  c.y + q->p[2 * i] * sin(a),
                                  c.z + q->p[2 * i + 1]);
        }
    for (i = 0; i + 1 < m; i++) {
        r0 = q->p[2 * i];
        z0 = q->p[2 * i + 1];
        r1 = q->p[2 * i + 2];
        z1 = q->p[2 * i + 3];
        if (r0 == 0.0 && r1 == 0.0)
            continue;
        for (j = 0; j < sides; j++) {
            jn = (j + 1) % sides;
            am = a0 + 2.0 * ED_PI * (j + 0.5) / sides;
            nrm = V((z1 - z0) * cos(am), (z1 - z0) * sin(am), -(r1 - r0));
            if (r0 == 0.0)
                tri(s, rg[i * sides], rg[(i + 1) * sides + jn],
                    rg[(i + 1) * sides + j], nrm, mat);
            else if (r1 == 0.0)
                tri(s, rg[i * sides + j], rg[i * sides + jn],
                    rg[(i + 1) * sides], nrm, mat);
            else
                four(s, rg[i * sides + j], rg[i * sides + jn],
                     rg[(i + 1) * sides + jn], rg[(i + 1) * sides + j],
                     nrm, mat);
        }
    }
    if (q->p[0] > 0.0) {
        for (j = 0; j < sides; j++)
            cap[j] = rg[j];
        face(s, cap, sides, V(0, 0, -1), mat);
    }
    if (q->p[2 * m - 2] > 0.0) {
        for (j = 0; j < sides; j++)
            cap[j] = rg[(m - 1) * sides + j];
        face(s, cap, sides, V(0, 0, 1), mat);
    }
    ed_free(rg);
}

static ed_h efc(ed_eset *s, ed_h c)    /* the face of coedge c */
{
    return GL(GC(c)->l)->f;
}

/* Soften and smooth the edges between two faces less than deg apart,
   as Soften/Smooth Edges does: curved surfaces shade round, and the
   lines between flat pieces of one plane go. */
static void soften(ed_eset *s, double deg)
{
    double cmin = cos(rad(deg));
    ed_h c1, c2;
    int e;

    for (e = 1; e < ED_GN(s, ED_GE); e++) {
        if (!ed_g_alive(s, ED_GE, (ed_h)e) || (c1 = GE(e)->c) == 0)
            continue;
        c2 = GC(c1)->rn;
        if (c2 == c1 || GC(c2)->rn != c1)
            continue;           /* not two faces */
        if (ed_v3_dot(GF(efc(s, c1))->pl.n, GF(efc(s, c2))->pl.n) > cmin)
            ed_g_eflags(s, (ed_h)e, ED_E_SOFT | ED_E_SMOOTH, 0);
    }
}

/* every face of s without a material gets mat */
static void paint(ed_eset *s, ed_u32 mat)
{
    int f;

    for (f = 1; f < ED_GN(s, ED_GF); f++)
        if (ed_g_alive(s, ED_GF, (ed_h)f) && ED_FM_FRONT(GF(f)->mat) == 0)
            setmat(s, (ed_h)f, mat);
}

/* ---- drawing on faces, as with the tools --------------------------- */

/* the face of plane normal n (either way) with p on it */
static ed_h face_at(ed_eset *s, ed_v3 n, ed_v3 p)
{
    int i;

    for (i = 1; i < ED_GN(s, ED_GF); i++)
        if (ed_g_alive(s, ED_GF, (ed_h)i) &&
            fabs(ed_v3_dot(GF(i)->pl.n, n)) > 0.999 &&
            fabs(ed_plane_dist(&GF(i)->pl, p)) < 1e-6 &&
            ed_g_fhas(s, (ed_h)i, p))
            return (ed_h)i;
    return 0;
}

/* Draw the closed polygon p (in a plane of normal n, convex: its
   center inside); returns the face it makes, or 0. */
static ed_h draw(ed_eset *s, const ed_v3 *p, int np, ed_v3 n)
{
    ed_gopt o;
    ed_v3 c = V(0, 0, 0);
    int i;

    for (i = 0; i < np; i++)
        c = ed_v3_add(c, p[i]);
    c = ed_v3_scale(c, 1.0 / np);
    o.has_eye = 1;
    o.eye = ed_v3_add(c, ed_v3_scale(n, 1e5));
    if (ed_g_poly(s, p, np, 1, NULL, &o, NULL) != ED_G_OK)
        return 0;
    return face_at(s, n, c);
}

/* A rectangle on a face (plane through o, axes U and Vv, outward out):
   u0 .. u1 by v0 .. v1, pushed in by depth.  The pushed face gets
   mat.  Returns it, or 0. */
static ed_h recess(ed_eset *s, ed_v3 o, ed_v3 U, ed_v3 Vv, ed_v3 out,
                   double u0, double v0, double u1, double v1,
                   double depth, ed_u32 mat)
{
    ed_v3 p[4];
    ed_h f, top = 0;

    p[0] = ed_v3_add(o, ed_v3_add(ed_v3_scale(U, u0), ed_v3_scale(Vv, v0)));
    p[1] = ed_v3_add(o, ed_v3_add(ed_v3_scale(U, u1), ed_v3_scale(Vv, v0)));
    p[2] = ed_v3_add(o, ed_v3_add(ed_v3_scale(U, u1), ed_v3_scale(Vv, v1)));
    p[3] = ed_v3_add(o, ed_v3_add(ed_v3_scale(U, u0), ed_v3_scale(Vv, v1)));
    if ((f = draw(s, p, 4, out)) == 0)
        return 0;
    if (ed_g_pushpull(s, f, ed_v3_dot(GF(f)->pl.n, out) > 0.0 ? -depth :
                      depth, 0, NULL, &top) == ED_G_FAIL)
        return 0;
    setmat(s, top, mat);
    return top;
}

/* ---- groups and components ----------------------------------------- */

/* a new set: a component's definition if name, else a group's */
static int newset(ed_model *m, const char *name)
{
    int k = ed_md_newset(m);

    if (name != NULL)
        ed_g_setdef(m->sets[k], name, ED_DEF_COMP);
    return k;
}

/* an instance of set k in set in: scaled by sc, turned deg about the
   vertical, then moved to at; mat for its faces that have none */
static void place(ed_model *m, int in, int k, ed_v3 at, double deg,
                  double sc, ed_u32 mat)
{
    ed_m4 T, R, S, A, M;
    ed_h h;

    ed_m4_translate(&T, at);
    ed_m4_rotate(&R, V(0, 0, 1), rad(deg));
    ed_m4_scale(&S, V(sc, sc, sc));
    ed_m4_mul(&A, &R, &S);
    ed_m4_mul(&M, &T, &A);
    h = ed_g_mkinst(m->sets[in], (ed_u32)k, &M);
    if (h != 0 && mat != 0)
        ED_GIP(m->sets[in], h)->mat = mat;
}

static ed_u32 mat(ed_model *m, const char *name, ed_u32 rgb)
{
    return (ed_u32)ed_g_mkmat(&m->s, name, rgb);
}

/* a group holding one box */
static void slab(ed_model *m, ed_v3 lo, ed_v3 hi, ed_u32 mt)
{
    int k = newset(m, NULL);

    box(m->sets[k], lo, hi, mt);
    place(m, 0, k, V(0, 0, 0), 0.0, 1.0, 0);
}

/* ---- trees --------------------------------------------------------- */

static int pine(ed_model *m, ed_u32 leaves, ed_u32 bark)
{
    int k = newset(m, "Pine");
    ed_eset *s = m->sets[k];
    prof q;

    memset(&q, 0, sizeof q);
    pt(&q, 180, 0);
    pt(&q, 180, 900);
    lathe(s, &q, 10, V(0, 0, 0), 0.0, bark);
    q.n = 0;
    pt(&q, 1500, 700);
    pt(&q, 650, 1900);
    pt(&q, 1250, 1900);
    pt(&q, 500, 3100);
    pt(&q, 950, 3100);
    pt(&q, 0, 4700);
    lathe(s, &q, 12, V(0, 0, 0), 0.0, leaves);
    ed_free(q.p);
    return k;
}

static int oak(ed_model *m, ed_u32 leaves, ed_u32 bark)
{
    int k = newset(m, "Oak");
    ed_eset *s = m->sets[k];
    prof q;

    memset(&q, 0, sizeof q);
    pt(&q, 230, 0);
    pt(&q, 200, 2300);
    /* half a step round, so that no trunk edge meets a canopy edge */
    lathe(s, &q, 10, V(0, 0, 0), ED_PI / 10, bark);
    q.n = 0;
    arc(&q, 3300, 1800, 1500, -90.0, 90.0, 8);
    lathe(s, &q, 14, V(0, 0, 0), 0.0, leaves);
    soften(s, 40.0);
    ed_free(q.p);
    return k;
}

/* ---- houses -------------------------------------------------------- */

typedef struct {
    double L, D, H, R;      /* length (x), depth (y), eaves, roof rise */
    int    nwin;            /* window bays along the front and back */
    int    floors;          /* 1 or 2 */
    int    chimney;
    int    nogable;         /* 1: no windows in the -x gable; 2: +x */
    double doorw, doorh;    /* 0: 1000 x 2100 */
    ed_u32 wall, roof, glass, door, brick;     /* materials, 0: none */
} house_t;

/* A house in set k, its footprint centered on the origin, the front
   (with the door) looking along -y: a gable body with windows and a
   door pushed in, a chimney, and a roof slab (a group in it) that
   overhangs the walls. */
static void house(ed_model *m, int k, const house_t *h)
{
    ed_eset *s = m->sets[k];
    double L = h->L, D = h->D, H = h->H, R = h->R, x0 = -L / 2,
           y0 = -D / 2, fh = H / h->floors, bay = L / h->nwin, ww, wh,
           xc, zb, sl, tv, ov = 450.0, uv[12];
    double dw = h->doorw > 0.0 ? h->doorw : 1000.0,
           dh = h->doorh > 0.0 ? h->doorh : 2100.0;
    ed_v3 X = V(1, 0, 0), Y = V(0, 1, 0), Z = V(0, 0, 1);
    int side, fl, b, kr;

    uv[0] = 0.0;
    uv[1] = 0.0;
    uv[2] = D;
    uv[3] = 0.0;
    uv[4] = D;
    uv[5] = H;
    uv[6] = D / 2;
    uv[7] = H + R;
    uv[8] = 0.0;
    uv[9] = H;
    extrude(s, uv, 5, V(x0, y0, 0), Y, Z, V(L, 0, 0), h->wall);

    /* the front and back: a window in each bay; the door in the middle
       bay of the front */
    ww = bay * 0.55 < 1100.0 ? bay * 0.55 : 1100.0;
    wh = fh * 0.48 < 1300.0 ? fh * 0.48 : 1300.0;
    for (side = 0; side < 2; side++)
        for (fl = 0; fl < h->floors; fl++)
            for (b = 0; b < h->nwin; b++) {
                xc = x0 + bay * (b + 0.5);
                zb = fl * fh + fh * 0.32;
                if (side == 0 && fl == 0 && b == h->nwin / 2)
                    recess(s, V(0, y0, 0), X, Z, V(0, -1, 0),
                           xc - dw / 2, 0.0, xc + dw / 2, dh, 120.0,
                           h->door);
                else
                    recess(s, V(0, side ? y0 + D : y0, 0), X, Z,
                           V(0, side ? 1 : -1, 0), xc - ww / 2, zb,
                           xc + ww / 2, zb + wh, 150.0, h->glass);
            }
    /* the gables: a window a floor, and one in the attic */
    for (side = 0; side < 2; side++) {
        for (fl = 0; fl < h->floors && !(h->nogable & (1 << side)); fl++) {
            zb = fl * fh + fh * 0.32;
            recess(s, V(side ? x0 + L : x0, 0, 0), Y, Z,
                   V(side ? 1 : -1, 0, 0), -450.0, zb, 450.0, zb + wh,
                   150.0, h->glass);
        }
        if (R >= 1500.0)
            recess(s, V(side ? x0 + L : x0, 0, 0), Y, Z,
                   V(side ? 1 : -1, 0, 0), -300.0, H + R * 0.3, 300.0,
                   H + R * 0.3 + 600.0, 120.0, h->glass);
    }
    if (h->chimney)
        box(s, V(x0 + L * 0.72 - 350, y0 + D * 0.72 - 350, H + R * 0.25),
            V(x0 + L * 0.72 + 350, y0 + D * 0.72 + 350, H + R + 900),
            h->brick);

    /* the roof: its underside on the body's slopes, overhanging */
    kr = newset(m, NULL);
    sl = R / (D / 2);
    tv = 180.0 * sqrt(1.0 + sl * sl);
    uv[0] = -ov;
    uv[1] = H - sl * ov + 2.0;
    uv[2] = D / 2;
    uv[3] = H + R + 2.0;
    uv[4] = D + ov;
    uv[5] = uv[1];
    uv[6] = D + ov;
    uv[7] = uv[1] + tv;
    uv[8] = D / 2;
    uv[9] = uv[3] + tv;
    uv[10] = -ov;
    uv[11] = uv[7];
    extrude(m->sets[kr], uv, 6, V(x0 - ov, y0, 0), Y, Z,
            V(L + 2 * ov, 0, 0), h->roof);
    place(m, k, kr, V(0, 0, 0), 0.0, 1.0, 0);
}

static void scene_house(ed_model *m)
{
    house_t h;
    ed_u32 plaster, grass, stone, gravel, leaves, bark;
    int k, kp, ko;

    memset(&h, 0, sizeof h);
    plaster = mat(m, "Plaster", 0xEDE3CFUL);
    h.roof = mat(m, "Roof Tile", 0xA4473AUL);
    h.glass = mat(m, "Glass", 0x6F95B8UL);
    h.door = mat(m, "Door", 0x6B4A2EUL);
    h.brick = mat(m, "Brick", 0x9E4F3AUL);
    grass = mat(m, "Lawn", 0x7DA453UL);
    stone = mat(m, "Stone", 0xB8B2A7UL);
    gravel = mat(m, "Gravel", 0x9A948AUL);
    leaves = mat(m, "Leaves", 0x4F7A3AUL);
    bark = mat(m, "Bark", 0x5C4632UL);

    h.L = 10000;
    h.D = 7000;
    h.H = 5400;
    h.R = 3000;
    h.nwin = 3;
    h.floors = 2;
    h.chimney = 1;
    h.nogable = 2;              /* the garage covers the +x gable */
    k = newset(m, NULL);
    house(m, k, &h);
    paint(m->sets[k], plaster);
    place(m, 0, k, V(0, 0, 0), 0.0, 1.0, 0);

    h.L = 4400;
    h.D = 6000;
    h.H = 2800;
    h.R = 1400;
    h.nwin = 1;
    h.floors = 1;
    h.chimney = 0;
    h.nogable = 1;
    h.doorw = 2600;
    h.doorh = 2200;
    k = newset(m, NULL);
    house(m, k, &h);
    paint(m->sets[k], plaster);
    place(m, 0, k, V(7200, 500, 0), 0.0, 1.0, 0);

    slab(m, V(-15000, -12000, 0), V(15000, 12000, 20), grass);
    slab(m, V(-700, -12000, 0), V(700, -3500, 40), stone);
    slab(m, V(5800, -12000, 0), V(8600, -2500, 30), gravel);
    kp = pine(m, leaves, bark);
    ko = oak(m, leaves, bark);
    place(m, 0, kp, V(-11500, 6000, 0), 0.0, 1.0, 0);
    place(m, 0, kp, V(-8500, 9000, 0), 40.0, 1.2, 0);
    place(m, 0, kp, V(12000, 8500, 0), 15.0, 0.9, 0);
    place(m, 0, ko, V(-11000, -6500, 0), 0.0, 1.0, 0);
    place(m, 0, ko, V(12500, -7000, 0), 70.0, 1.15, 0);
    place(m, 0, ko, V(2500, 9500, 0), 20.0, 0.9, 0);
}

/* Streets of houses: three kinds of house (components), their walls
   painted per copy, and trees in the gardens. */
static void scene_village(ed_model *m)
{
    static const ed_u32 walls[] = {
        0xEDE3CFUL, 0xD9C7A0UL, 0xB9C4A6UL, 0xD8B4A6UL, 0xB4C6D6UL,
        0xF3F1ECUL
    };
    static const char *const wname[] = {
        "Cream", "Sand", "Sage", "Rose", "Sky", "White"
    };
    static const double rowy[4] = { -9500, 9500, 28500, 47500 };
    house_t h;
    ed_u32 wm[6], leaves, bark, road, seed = 7;
    double x, y;
    int kind[3], kp, ko, i, r, l, kd;

    memset(&h, 0, sizeof h);
    for (i = 0; i < 6; i++)
        wm[i] = mat(m, wname[i], walls[i]);
    h.glass = mat(m, "Glass", 0x6F95B8UL);
    h.door = mat(m, "Door", 0x6B4A2EUL);
    h.brick = mat(m, "Brick", 0x9E4F3AUL);
    leaves = mat(m, "Leaves", 0x4F7A3AUL);
    bark = mat(m, "Bark", 0x5C4632UL);

    h.L = 8000;
    h.D = 6500;
    h.H = 2900;
    h.R = 2600;
    h.nwin = 3;
    h.floors = 1;
    h.chimney = 1;
    h.roof = mat(m, "Red Tile", 0xA4473AUL);
    kind[0] = newset(m, "Cottage");
    house(m, kind[0], &h);
    h.L = 9000;
    h.D = 7000;
    h.H = 5600;
    h.R = 2800;
    h.floors = 2;
    h.roof = mat(m, "Slate", 0x56606EUL);
    kind[1] = newset(m, "Town House");
    house(m, kind[1], &h);
    h.L = 6000;
    h.D = 8000;
    h.H = 5400;
    h.R = 3600;
    h.nwin = 2;
    h.chimney = 0;
    h.roof = mat(m, "Brown Tile", 0x7A4B32UL);
    kind[2] = newset(m, "Narrow House");
    house(m, kind[2], &h);

    slab(m, V(-50000, -20000, 0), V(50000, 58000, 15),
         mat(m, "Grass", 0x7DA453UL));
    road = mat(m, "Asphalt", 0x5A5A5CUL);
    slab(m, V(-50000, -3000, 0), V(50000, 3000, 40), road);
    slab(m, V(-50000, 35000, 0), V(50000, 41000, 40), road);
    slab(m, V(-3000, -20000, 0), V(3000, 58000, 30), road);   /* under */

    for (r = 0; r < 4; r++)
        for (l = 0; l < 6; l++) {
            x = (l < 3 ? -1.0 : 1.0) * (8000.0 + 13000.0 * (l % 3));
            kd = (int)(rnd(&seed) * 3.0);
            i = (int)(rnd(&seed) * 6.0);
            place(m, 0, kind[kd > 2 ? 2 : kd], V(x, rowy[r], 0),
                  r % 2 == 0 ? 180.0 : 0.0, 1.0, wm[i > 5 ? 5 : i]);
        }

    kp = pine(m, leaves, bark);
    ko = oak(m, leaves, bark);
    for (i = 0; i < 48; i++) {
        x = -46000.0 + 92000.0 * rnd(&seed);
        if (i < 24)
            y = 15000.0 + 8500.0 * rnd(&seed);
        else if (i < 36)
            y = -19000.0 + 4000.0 * rnd(&seed);
        else
            y = 54000.0 + 3000.0 * rnd(&seed);
        if (fabs(x) < 5000.0)
            x += x < 0.0 ? -5000.0 : 5000.0;    /* off the cross street */
        place(m, 0, rnd(&seed) < 0.5 ? kp : ko, V(x, y, 0),
              360.0 * rnd(&seed), 0.8 + 0.5 * rnd(&seed), 0);
    }
}

/* ---- a castle (a print: 220 mm square) ----------------------------- */

/* A crenellated wall along x, centered: length len, thickness th,
   height ht, merlons mh high; with an arched gate gw wide if gw > 0. */
static void wall(ed_eset *s, double len, double th, double ht, double mh,
                 double gw, ed_u32 mt)
{
    double uv[2 * 120], g, mg;
    int n = 0, i, ng = (int)((len - 6.0) / 11.0);

    uv[n++] = -len / 2;
    uv[n++] = 0.0;
    if (gw > 0.0) {
        uv[n++] = -gw / 2;
        uv[n++] = 0.0;
        for (i = 0; i <= 8; i++) {
            uv[n++] = -gw / 2 * cos(ED_PI * i / 8);
            uv[n++] = gw + gw / 2 * sin(ED_PI * i / 8);
        }
        uv[n++] = gw / 2;
        uv[n++] = 0.0;
    }
    uv[n++] = len / 2;
    uv[n++] = 0.0;
    uv[n++] = len / 2;
    uv[n++] = ht + mh;
    mg = (len - 11.0 * ng - 6.0) / 2.0;    /* the pattern centered */
    for (i = ng - 1; i >= 0 && n + 8 < 2 * 120; i--) {
        g = -len / 2 + mg + 6.0 + 11.0 * i;     /* a gap g .. g + 5 */
        uv[n++] = g + 5.0;
        uv[n++] = ht + mh;
        uv[n++] = g + 5.0;
        uv[n++] = ht;
        uv[n++] = g;
        uv[n++] = ht;
        uv[n++] = g;
        uv[n++] = ht + mh;
    }
    uv[n++] = -len / 2;
    uv[n++] = ht + mh;
    extrude(s, uv, n / 2, V(0, -th / 2, 0), V(1, 0, 0), V(0, 0, 1),
            V(0, th, 0), mt);
}

static void scene_castle(ed_model *m)
{
    ed_u32 stone, slate, wood, dark, red;
    ed_eset *s;
    prof q;
    int kt, kw, kg, kk, kp, i;

    stone = mat(m, "Stone", 0xB5AFA4UL);
    slate = mat(m, "Slate", 0x4E5A6EUL);
    wood = mat(m, "Wood", 0x7A5230UL);
    dark = mat(m, "Window", 0x2E2A26UL);
    red = mat(m, "Banner", 0xC0392BUL);
    slab(m, V(-110, -110, 0), V(110, 110, 4), mat(m, "Grass", 0x6E8B3DUL));

    /* the towers: a round body and a cone roof */
    memset(&q, 0, sizeof q);
    kt = newset(m, "Tower");
    s = m->sets[kt];
    pt(&q, 16, 0);
    pt(&q, 16, 62);
    pt(&q, 19, 66);
    pt(&q, 19, 74);
    lathe(s, &q, 20, V(0, 0, 0), 0.0, 0);
    q.n = 0;
    pt(&q, 20.5, 73);
    pt(&q, 0, 104);
    lathe(s, &q, 20, V(0, 0, 0), 0.0, slate);
    for (i = 0; i < 3; i++) {           /* arrow slits */
        double a = rad(45.0 + 108.0 * i), rf = 16.0 * cos(ED_PI / 20);

        /* 45 + 108 i: the middle of a side of the 20, its plane rf out */
        recess(s, V(rf * cos(a), rf * sin(a), 0), V(-sin(a), cos(a), 0),
               V(0, 0, 1), V(cos(a), sin(a), 0), -0.6, 30, 0.6, 42, 2.0,
               dark);
    }
    soften(s, 25.0);
    for (i = 0; i < 4; i++)
        place(m, 0, kt, V(i % 2 ? 80 : -80, i / 2 ? 80 : -80, 4), 0.0,
              1.0, stone);

    /* the curtain walls, the front one with the gate */
    kw = newset(m, "Wall");
    wall(m->sets[kw], 160, 8, 44, 6, 0.0, 0);
    kg = newset(m, NULL);
    wall(m->sets[kg], 160, 8, 44, 6, 24.0, 0);
    box(m->sets[kg], V(-11.5, -1, 0), V(11.5, 1, 24), wood);
    place(m, 0, kg, V(0, -80, 4), 0.0, 1.0, stone);
    place(m, 0, kw, V(0, 80, 4), 0.0, 1.0, stone);
    place(m, 0, kw, V(-80, 0, 4), 90.0, 1.0, stone);
    place(m, 0, kw, V(80, 0, 4), 90.0, 1.0, stone);

    /* the keep: windows and a door pushed in, a parapet, a banner */
    kk = newset(m, NULL);
    s = m->sets[kk];
    box(s, V(-30, -30, 0), V(30, 30, 80), 0);
    for (i = 0; i < 4; i++) {
        ed_v3 o, U, out;

        out = V(i == 0 ? 0 : i == 1 ? 1 : i == 2 ? 0 : -1,
                i == 0 ? -1 : i == 2 ? 1 : 0, 0);
        o = ed_v3_scale(out, 30.0);
        U = V(-out.y, out.x, 0);
        recess(s, o, U, V(0, 0, 1), out, -14, 48, -8, 62, 3.0, dark);
        recess(s, o, U, V(0, 0, 1), out, 8, 48, 14, 62, 3.0, dark);
        if (i == 0)
            recess(s, o, U, V(0, 0, 1), out, -6, 0, 6, 18, 2.0, wood);
        else
            recess(s, o, U, V(0, 0, 1), out, -3, 26, 3, 36, 3.0, dark);
    }
    q.n = 0;
    pt(&q, 1, 79);
    pt(&q, 1, 112);
    lathe(s, &q, 12, V(20, 20, 0), 0.0, wood);
    box(s, V(20.5, 19.75, 98), V(36, 20.25, 110), red);
    kp = newset(m, "Parapet");
    wall(m->sets[kp], 60, 4, 6, 5, 0.0, 0);
    place(m, kk, kp, V(0, -27, 80), 0.0, 1.0, 0);
    place(m, kk, kp, V(0, 27, 80), 0.0, 1.0, 0);
    place(m, kk, kp, V(-27, 0, 80), 90.0, 1.0, 0);
    place(m, kk, kp, V(27, 0, 80), 90.0, 1.0, 0);
    place(m, 0, kk, V(0, 15, 4), 0.0, 1.0, stone);
    ed_free(q.p);
}

/* ---- a chess set (a print: 40 mm squares) -------------------------- */

static void base(prof *q, double rtop)
{
    q->n = 0;
    pt(q, 17, 0);
    pt(q, 17, 4);
    pt(q, 15.5, 5.5);
    pt(q, 15.5, 7.5);
    pt(q, 14.5, 9);
    pt(q, 13.5, 10.5);
    pt(q, rtop, 13);
}

static int piece(ed_model *m, const char *name)
{
    int k = newset(m, name);
    ed_eset *s = m->sets[k];
    prof q;
    static const double horse[] = {
        -9, 24, 9, 24, 9, 38, 15, 48, 20, 52, 21, 60, 14, 66, 8, 72,
        5, 80, 1, 74, -3, 79, -6, 71, -11, 60, -14, 46, -12, 34
    };

    memset(&q, 0, sizeof q);
    if (strcmp(name, "Pawn") == 0) {
        base(&q, 8);
        pt(&q, 6.5, 22);
        pt(&q, 9.5, 24);
        pt(&q, 9.5, 25.5);
        pt(&q, 5.5, 27);
        arc(&q, 33.5, 7.5, 7.5, -45.0, 90.0, 9);
    } else if (strcmp(name, "Rook") == 0) {
        base(&q, 12);
        pt(&q, 11, 38);
        pt(&q, 14, 40);
        pt(&q, 14, 50);
        pt(&q, 10, 50);
        pt(&q, 10, 47);
    } else if (strcmp(name, "Knight") == 0) {
        base(&q, 13.5);
        pt(&q, 13.5, 26);
    } else if (strcmp(name, "Bishop") == 0) {
        base(&q, 9);
        pt(&q, 6.5, 40);
        pt(&q, 11, 43);
        pt(&q, 11, 44.5);
        pt(&q, 6.5, 46);
        arc(&q, 56, 8, 11, -55.0, 75.0, 10);
        pt(&q, 1.5, 68);
        arc(&q, 71, 3, 3, -60.0, 90.0, 5);
    } else if (strcmp(name, "Queen") == 0) {
        base(&q, 10);
        pt(&q, 7, 50);
        pt(&q, 12, 54);
        pt(&q, 12, 55.5);
        pt(&q, 8, 57);
        pt(&q, 13, 67);
        pt(&q, 11, 68);
        pt(&q, 6, 68);
        arc(&q, 71.5, 4, 4, -60.0, 90.0, 6);
    } else {                    /* King */
        base(&q, 11);
        pt(&q, 8, 56);
        pt(&q, 13, 60);
        pt(&q, 13, 61.5);
        pt(&q, 9, 63);
        pt(&q, 13.5, 73);
        pt(&q, 11, 74);
        pt(&q, 6, 74);
        pt(&q, 4, 76);
    }
    lathe(s, &q, 24, V(0, 0, 0), 0.0, 0);
    if (strcmp(name, "Knight") == 0)
        extrude(s, horse, 15, V(0, -6, 0), V(1, 0, 0), V(0, 0, 1),
                V(0, 12, 0), 0);
    if (strcmp(name, "King") == 0) {
        static const double cross[] = {
            -2, 75, 2, 75, 2, 82, 6, 82, 6, 86, 2, 86, 2, 92, -2, 92,
            -2, 86, -6, 86, -6, 82, -2, 82
        };

        extrude(s, cross, 12, V(0, -2, 0), V(1, 0, 0), V(0, 0, 1),
                V(0, 4, 0), 0);
    }
    soften(s, 32.0);
    ed_free(q.p);
    return k;
}

static void scene_chess(ed_model *m)
{
    static const char *const names[6] = {
        "Rook", "Knight", "Bishop", "Queen", "King", "Pawn"
    };
    static const int order[8] = { 0, 1, 2, 3, 4, 2, 1, 0 };
    ed_u32 light, darkw, frame, ivory, ebony;
    ed_eset *s;
    ed_v3 p[4 + 7];
    int kb, kp[6], i, j, c;
    double a = 160, b = 182, t = 18, x, y;

    light = mat(m, "Maple", 0xE8D3A2UL);
    darkw = mat(m, "Walnut", 0x6B4226UL);
    frame = mat(m, "Mahogany", 0x5A2A1BUL);
    ivory = mat(m, "Ivory", 0xF2EBDDUL);
    ebony = mat(m, "Ebony", 0x2B2622UL);

    /* the board: 64 squares and a frame, one solid */
    kb = newset(m, NULL);
    s = m->sets[kb];
    for (i = 0; i < 8; i++)
        for (j = 0; j < 8; j++) {
            x = -a + 40.0 * i;
            y = -a + 40.0 * j;
            four(s, V(x, y, t), V(x + 40, y, t), V(x + 40, y + 40, t),
                 V(x, y + 40, t), V(0, 0, 1), (i + j) % 2 ? light : darkw);
        }
    for (c = 0; c < 4; c++) {           /* the frame's top, mitred */
        ed_m4 R;

        ed_m4_rotate(&R, V(0, 0, 1), ED_PI / 2 * c);
        p[0] = ed_m4_point(&R, V(-b, -b, t));
        p[1] = ed_m4_point(&R, V(b, -b, t));
        p[2] = ed_m4_point(&R, V(a, -a, t));
        for (i = 7; i >= 1; i--)        /* the squares' corners on it */
            p[3 + 7 - i] = ed_m4_point(&R, V(-a + 40.0 * i, -a, t));
        p[10] = ed_m4_point(&R, V(-a, -a, t));
        face(s, p, 11, V(0, 0, 1), frame);
        four(s, ed_m4_point(&R, V(-b, -b, 0)), ed_m4_point(&R, V(b, -b, 0)),
             ed_m4_point(&R, V(b, -b, t)), ed_m4_point(&R, V(-b, -b, t)),
             ed_m4_dir(&R, V(0, -1, 0)), frame);
    }
    four(s, V(-b, -b, 0), V(b, -b, 0), V(b, b, 0), V(-b, b, 0),
         V(0, 0, -1), frame);
    place(m, 0, kb, V(0, 0, 0), 0.0, 1.0, 0);

    for (i = 0; i < 6; i++)
        kp[i] = piece(m, names[i]);
    for (i = 0; i < 8; i++) {
        x = -a + 20.0 + 40.0 * i;
        place(m, 0, kp[order[i]], V(x, -a + 20, t), 90.0, 1.0, ivory);
        place(m, 0, kp[5], V(x, -a + 60, t), 0.0, 1.0, ivory);
        place(m, 0, kp[5], V(x, a - 60, t), 0.0, 1.0, ebony);
        place(m, 0, kp[order[i]], V(x, a - 20, t), -90.0, 1.0, ebony);
    }
}

/* ---- a twisted vase (a print, 180 mm) ------------------------------ */

#define VP 9                    /* star points */
#define VK 40                   /* layers */

static void scene_vase(ed_model *m)
{
    ed_eset *s = &m->s;
    ed_u32 glaze = mat(m, "Glaze", 0x2F8A8CUL);
    ed_v3 *o, *in, ring[2 * VP], c, out;
    double H = 180.0, t, R, z, a, r;
    int k, q, qn, n = 2 * VP;

    o = (ed_v3 *)ed_malloc(2 * (size_t)(VK + 1) * n * sizeof *o);
    in = o + (VK + 1) * n;
    for (k = 0; k <= VK; k++) {
        t = (double)k / VK;
        R = 36.0 + 20.0 * sin(ED_PI * t * 0.9) - 4.0 * t;
        z = H * t;
        for (q = 0; q < n; q++) {
            a = 2.0 * ED_PI * q / n + rad(75.0) * t * t * (3.0 - 2.0 * t);
            r = q % 2 ? R * 0.82 : R;
            o[k * n + q] = V(r * cos(a), r * sin(a), z);
            in[k * n + q] = V((r - 2.5) * cos(a), (r - 2.5) * sin(a),
                              k == 0 ? 3.0 : z);
        }
    }
    for (k = 0; k < VK; k++)
        for (q = 0; q < n; q++) {
            qn = (q + 1) % n;
            c = ed_v3_scale(ed_v3_add(o[k * n + q], o[k * n + qn]), 0.5);
            out = V(c.x, c.y, 0);
            tri(s, o[k * n + q], o[k * n + qn], o[(k + 1) * n + qn], out,
                glaze);
            tri(s, o[k * n + q], o[(k + 1) * n + qn], o[(k + 1) * n + q],
                out, glaze);
            out = ed_v3_scale(out, -1.0);
            tri(s, in[k * n + q], in[k * n + qn], in[(k + 1) * n + qn],
                out, glaze);
            tri(s, in[k * n + q], in[(k + 1) * n + qn],
                in[(k + 1) * n + q], out, glaze);
        }
    for (q = 0; q < n; q++) {           /* the rim */
        qn = (q + 1) % n;
        four(s, o[VK * n + q], o[VK * n + qn], in[VK * n + qn],
             in[VK * n + q], V(0, 0, 1), glaze);
    }
    for (q = 0; q < n; q++)
        ring[q] = o[q];
    face(s, ring, n, V(0, 0, -1), glaze);
    for (q = 0; q < n; q++)
        ring[q] = in[q];
    face(s, ring, n, V(0, 0, 1), glaze);
    soften(s, 40.0);
    ed_free(o);
}

/* ---- gears (a print: module 3, 8 mm thick) ------------------------- */

static double involute(double a)
{
    return tan(a) - a;
}

/* half the angle a tooth spans at radius r (r >= rb) */
static double half(int N, double rb, double r)
{
    double c = rb / r > 1.0 ? 1.0 : rb / r;

    return ED_PI / (2 * N) + involute(rad(20.0)) - involute(acos(c));
}

static ed_v3 polar(double r, double a)
{
    return V(r * cos(a), r * sin(a), 0);
}

/* the outline of an N-tooth gear of module md (20 degree involute),
   tooth 0 along +x, into p (room for 12 N points); returns the count */
static int gear_outline(int N, double md, ed_v3 *p)
{
    double rp = md * N / 2.0, rb = rp * cos(rad(20.0)), ra = rp + md,
           rr = rp - 1.25 * md, r0 = rb > rr ? rb : rr, r, th;
    int t, i, n = 0;

    for (t = 0; t < N; t++) {
        th = 2.0 * ED_PI * t / N;
        if (rr < r0 - 1e-6)
            p[n++] = polar(rr, th - half(N, rb, r0));
        for (i = 0; i <= 4; i++) {
            r = r0 + (ra - r0) * i / 4.0;
            p[n++] = polar(r, th - half(N, rb, r));
        }
        for (i = 4; i >= 0; i--) {
            r = r0 + (ra - r0) * i / 4.0;
            p[n++] = polar(r, th + half(N, rb, r));
        }
        if (rr < r0 - 1e-6)
            p[n++] = polar(rr, th + half(N, rb, r0));
    }
    return n;
}

/* the circle of radius r about c, nseg sides, drawn and its disk taken
   out of the face it is in: a hole */
static void hole(ed_eset *s, ed_v3 c, double r, int nseg)
{
    ed_v3 p[32];
    ed_h f;
    int i;

    for (i = 0; i < nseg; i++)
        p[i] = V(c.x + r * cos(2.0 * ED_PI * i / nseg),
                 c.y + r * sin(2.0 * ED_PI * i / nseg), c.z);
    if ((f = draw(s, p, nseg, V(0, 0, 1))) != 0)
        ed_g_kfaces(s, &f, 1);
}

/* a gear as a group: drawn, holes cut, pulled up 8 mm */
static int gear(ed_model *m, int N, ed_u32 mt)
{
    int k = newset(m, NULL), n, i, nl;
    ed_eset *s = m->sets[k];
    ed_v3 *p = (ed_v3 *)ed_malloc(12 * (size_t)N * sizeof *p);
    ed_gopt o;
    double md = 3.0, hub = 11.0, rr = md * N / 2.0 - 1.25 * md, rm, rh;
    ed_h f;

    n = gear_outline(N, md, p);
    o.has_eye = 1;
    o.eye = V(0, 0, 1e5);
    ed_g_poly(s, p, n, 1, NULL, &o, NULL);
    hole(s, V(0, 0, 0), 5.0, 24);
    nl = N >= 24 ? 5 : 0;
    rm = (hub + rr - 4.0) / 2.0;
    rh = (rr - 4.0 - hub) / 2.0 - 1.0;
    if (rh > rm * sin(ED_PI / 5) - 2.0)
        rh = rm * sin(ED_PI / 5) - 2.0;
    for (i = 0; i < nl && rh > 2.0; i++)
        hole(s, V(rm * cos(2.0 * ED_PI * i / nl + ED_PI / nl),
                  rm * sin(2.0 * ED_PI * i / nl + ED_PI / nl), 0), rh, 16);
    f = face_at(s, V(0, 0, 1), V(7, 0, 0));
    if (f != 0)
        ed_g_pushpull(s, f, GF(f)->pl.n.z > 0.0 ? 8.0 : -8.0, 0, NULL,
                      NULL);
    paint(s, mt);
    soften(s, 25.0);
    ed_free(p);
    return k;
}

static void scene_gears(ed_model *m)
{
    static const int teeth[4] = { 36, 18, 24, 12 };
    static const double dir[4] = { 0.0, -20.0, 35.0, -50.0 };
    static const ed_u32 col[4] = {
        0xC8423AUL, 0xE8B93AUL, 0x2F8A8CUL, 0xE07B2EUL
    };
    static const char *const cname[4] = {
        "Red PLA", "Yellow PLA", "Teal PLA", "Orange PLA"
    };
    double x = -70, y = 0, phi = 0, b, d;
    prof q;
    int i, k, kpeg;

    slab(m, V(-140, -75, 0), V(125, 75, 6), mat(m, "Gray PLA", 0x8C8C8CUL));
    memset(&q, 0, sizeof q);
    kpeg = newset(m, "Peg");
    pt(&q, 4.6, 0);
    pt(&q, 4.6, 15);
    pt(&q, 6.2, 15);
    pt(&q, 6.2, 17);
    lathe(m->sets[kpeg], &q, 20, V(0, 0, 0), 0.0, 0);
    soften(m->sets[kpeg], 25.0);
    ed_free(q.p);
    for (i = 0; i < 4; i++) {
        if (i > 0) {
            b = rad(dir[i]);
            d = 3.0 * (teeth[i - 1] + teeth[i]) / 2.0;
            x += d * cos(b);
            y += d * sin(b);
            /* mesh: a gap of this one where the last one's tooth is */
            phi = b + ED_PI + ED_PI / teeth[i] +
                  (double)teeth[i - 1] / teeth[i] * (b - phi);
        }
        k = gear(m, teeth[i], mat(m, cname[i], col[i]));
        place(m, 0, k, V(x, y, 6.5), phi * 180.0 / ED_PI, 1.0, 0);
        place(m, 0, kpeg, V(x, y, 0), 0.0, 1.0, 0);
    }
}

/* ---- the space shuttle (a print: 1:340, 106 mm long) --------------- */

#define SH_K    3               /* steps of a ring's rounded corner */
#define SH_NP   (4 * (SH_K + 1))        /* points of a ring */
#define SH_EN   12              /* sides of an engine bell */
#define SH_LN   16.0            /* the nose's length */

enum {
    SH_BODY, SH_WING, SH_FIN, SH_PODR, SH_PODL, SH_FLAP, SH_ENG,
    SH_PARTS = SH_ENG + 3
};

/* Four points as one face if they are in one plane, else as two
   triangles; the front looks along out. */
static void patch(ed_eset *s, ed_v3 a, ed_v3 b, ed_v3 c, ed_v3 d,
                  ed_v3 out, ed_u32 mt)
{
    ed_v3 n;
    double l;

    n = ed_v3_cross(ed_v3_sub(c, a), ed_v3_sub(d, b));
    l = ed_v3_len(n);
    if (l > 1e-12 &&
        fabs(ed_v3_dot(ed_v3_sub(b, a), n)) < 1e-7 * l) {
        if (ed_v3_dot(n, out) < 0.0)
            n = ed_v3_scale(n, -1.0);
        four(s, a, b, c, d, n, mt);
        return;
    }
    tri(s, a, b, c, out, mt);
    tri(s, a, c, d, out, mt);
}

/* A solid through ns rings of np points (ring i about ctr[i]): the
   skin between them, and flat ends.  A ring of one point np times is a
   tip. */
static void loft(ed_eset *s, const ed_v3 *rg, const ed_v3 *ctr, int ns,
                 int np, ed_u32 mt)
{
    const ed_v3 *a, *b, *e;
    ed_v3 mid, c;
    int i, j, jn, ta, tb;

    for (i = 0; i + 1 < ns; i++) {
        a = rg + i * np;
        b = a + np;
        ta = ed_v3_dist(a[0], a[1]) < 1e-9;
        tb = ed_v3_dist(b[0], b[1]) < 1e-9;
        mid = ed_v3_lerp(ctr[i], ctr[i + 1], 0.5);
        for (j = 0; j < np; j++) {
            jn = (j + 1) % np;
            c = ed_v3_scale(ed_v3_add(ed_v3_add(a[j], a[jn]),
                                      ed_v3_add(b[j], b[jn])), 0.25);
            c = ed_v3_sub(c, mid);
            if (ta)
                tri(s, a[j], b[jn], b[j], c, mt);
            else if (tb)
                tri(s, a[j], a[jn], b[j], c, mt);
            else
                patch(s, a[j], a[jn], b[jn], b[j], c, mt);
        }
    }
    if (ed_v3_dist(rg[0], rg[1]) > 1e-9)
        face(s, rg, np, ed_v3_sub(ctr[0], ctr[1]), mt);
    e = rg + (ns - 1) * np;
    if (ed_v3_dist(e[0], e[1]) > 1e-9)
        face(s, e, np, ed_v3_sub(ctr[ns - 1], ctr[ns - 2]), mt);
}

/* A ring across x of 4 (K + 1) points: a rectangle about y yc, half
   width w, from zb up to zt, its corners rounded in K steps (radius rb
   below, rt above).  w 0: a tip. */
static void rrect(ed_v3 *p, int K, double x, double yc, double w,
                  double zb, double zt, double rb, double rt)
{
    double r, cy, cz, a;
    int k, i, n = 0;

    if (rb + rt > 0.9 * (zt - zb)) {
        r = 0.9 * (zt - zb) / (rb + rt);
        rb *= r;
        rt *= r;
    }
    for (k = 0; k < 4; k++) {
        r = k == 0 || k == 3 ? rb : rt;
        cy = yc + (k < 2 ? w - r : r - w);
        cz = k == 0 || k == 3 ? zb + r : zt - r;
        for (i = 0; i <= K; i++) {
            a = rad(90.0 * (k - 1) + 90.0 * i / K);
            p[n++] = w > 0.0 ? V(x, cy + r * cos(a), cz + r * sin(a))
                             : V(x, yc, zb);
        }
    }
}

/* The fuselage at x (the nose at 0): half width, bottom and top.  The
   nose is round, the cabin stands up behind it, the bottom is flat (it
   lifts 0.6 mm where the wing is under it: no two faces in one plane
   there for the union). */
static void sh_body(double x, double *w, double *zb, double *zt)
{
    double f = 1.0, t, top;

    if (x < SH_LN) {
        t = (SH_LN - x) / SH_LN;
        f = sqrt(1.0 - t * t);
    }
    t = (x - 16.0) / (x < 16.0 ? 7.0 : 9.0);
    top = 15.0 + 3.2 * exp(-t * t);
    if (x > 84.0)
        top -= 1.5 * (x - 84.0) * (x - 84.0) / 144.0;
    *w = 8.0 * f;
    *zb = x < SH_LN ? 5.5 * (1.0 - f) : x <= 22.0 ? 0.0 :
          x >= 24.0 ? 0.6 : 0.3 * (x - 22.0);
    *zt = 5.5 + (top - 5.5) * f;
}

/* the wing: a double delta, both halves, 70 mm across; 4.2 mm thick in
   the middle (in the fuselage), 1.2 mm at the tips */
static void sh_wing(ed_eset *s, ed_u32 mt)
{
    static const double hw[7][2] = {
        { 23.5, 0.0 }, { 23.5, 7.0 }, { 58.0, 12.5 }, { 80.5, 35.0 },
        { 85.5, 35.0 }, { 92.5, 8.5 }, { 92.5, 0.0 }
    };
    ed_v3 lo[12], up[12], half[7], d;
    double k = 3.0 / 35.0;
    int i, j;

    for (i = 0; i < 12; i++) {          /* round from the front middle */
        j = i < 7 ? i : 12 - i;
        lo[i] = V(hw[j][0], i < 7 ? hw[j][1] : -hw[j][1], 0.0);
        up[i] = V(lo[i].x, lo[i].y, 4.2 - k * hw[j][1]);
    }
    face(s, lo, 12, V(0, 0, -1), mt);
    for (i = 0; i < 7; i++)
        half[i] = up[i];
    face(s, half, 7, V(0, k, 1), mt);
    half[0] = up[0];
    for (i = 1; i < 7; i++)
        half[i] = up[12 - i];
    face(s, half, 7, V(0, -k, 1), mt);
    for (i = 0; i < 12; i++) {          /* lo runs clockwise from above */
        j = (i + 1) % 12;
        d = ed_v3_sub(lo[j], lo[i]);
        four(s, lo[i], lo[j], up[j], up[i], V(-d.y, d.x, 0), mt);
    }
}

/* part which of the shuttle into s */
static void sh_part(ed_eset *s, int which, ed_u32 mt)
{
    static const double bx[] = {
        0, 0.5, 1.5, 3, 5, 7.5, 10, 12.5, 14.5, 16, 18, 20, 22, 24, 27,
        31, 36, 50, 60, 67, 74, 78, 82, 86, 90, 93, 96
    };
    static const double px[] = { 77, 77.7, 79.2, 81.2, 83.5, 97 };
    static const double ex[] = { 93.8, 95.2, 97, 98.6, 100.6, 103.2, 106 };
    static const double fin[8] = {
        69.0, 12.5, 95.0, 38.5, 101.5, 38.5, 95.5, 12.5
    };
    int nb = (int)(sizeof bx / sizeof bx[0]), i, q, ns;
    ed_v3 *rg, *ctr;
    double w, zb, zt, f, yc, r, a, y0, z0, rt;

    rg = (ed_v3 *)ed_malloc((size_t)(nb * (SH_NP + 1)) * sizeof *rg);
    ctr = rg + nb * SH_NP;

    switch (which) {
    case SH_BODY:
        for (i = 0; i < nb; i++) {
            sh_body(bx[i], &w, &zb, &zt);
            /* round shoulders, a box from 74 mm back: the pods meet
               its flat top and sides */
            rt = bx[i] <= 60.0 ? 0.55 : bx[i] >= 74.0 ? 0.15 :
                 0.55 - 0.4 * (bx[i] - 60.0) / 14.0;
            rrect(rg + i * SH_NP, SH_K, bx[i], 0.0, w, zb, zt, 0.22 * w,
                  rt * w);
            ctr[i] = V(bx[i], 0.0, (zb + zt) / 2.0);
        }
        loft(s, rg, ctr, nb, SH_NP, mt);
        break;
    case SH_WING:
        sh_wing(s, mt);
        break;
    case SH_FIN:                        /* 2.4 mm thick */
        extrude(s, fin, 4, V(0, -1.2, 0), V(1, 0, 0), V(0, 0, 1),
                V(0, 2.4, 0), mt);
        break;
    case SH_PODR:               /* the engine pods by the fin: 8 sides */
    case SH_PODL:
        yc = which == SH_PODR ? 5.6 : -5.6;
        ns = (int)(sizeof px / sizeof px[0]);
        for (i = 0; i < ns; i++) {
            a = (83.0 - px[i]) / 6.0;
            f = a > 0.0 ? sqrt(1.0 - a * a) : 1.0;
            rrect(rg + i * 8, 1, px[i], yc, 2.8 * f, 13.7 - 2.7 * f,
                  13.7 + 2.7 * f, 1.4 * f, 2.0 * f);
            ctr[i] = V(px[i], yc, 13.7);
        }
        loft(s, rg, ctr, ns, 8, mt);
        break;
    case SH_FLAP:                       /* under the engines */
        box(s, V(93.4, -6.0, 0.0), V(101.0, 6.0, 1.6), mt);
        break;
    default:                            /* the three main engines */
        i = which - SH_ENG;
        y0 = i == 0 ? 0.0 : i == 1 ? 4.1 : -4.1;
        z0 = i == 0 ? 10.0 : 5.0;
        ns = (int)(sizeof ex / sizeof ex[0]);
        for (i = 0; i < ns; i++) {
            r = 1.75 + 1.35 * sqrt(ex[i] > 95.2 ? (ex[i] - 95.2) / 10.8
                                                : 0.0);
            for (q = 0; q < SH_EN; q++) {
                a = 2.0 * ED_PI * q / SH_EN;
                rg[i * SH_EN + q] = V(ex[i], y0 + r * cos(a),
                                      z0 + r * sin(a));
            }
            ctr[i] = V(ex[i], y0, z0);
        }
        loft(s, rg, ctr, ns, SH_EN, mt);
        break;
    }
    ed_free(rg);
}

/* the colors: black tiles under it, on the nose, the wings' leading
   edges and the cabin windows; gray engines, black inside their bells;
   white the rest */
static void sh_paint(ed_eset *s, ed_u32 white, ed_u32 black, ed_u32 gray)
{
    ed_v3 n, c;
    ed_h l, k;
    ed_u32 mt;
    int f, cnt;

    for (f = 1; f < ED_GN(s, ED_GF); f++) {
        if (!ed_g_alive(s, ED_GF, (ed_h)f))
            continue;
        n = GF(f)->pl.n;
        l = GF(f)->l;
        c = V(0, 0, 0);
        cnt = 0;
        k = GL(l)->c;
        do {
            c = ed_v3_add(c, ED_GVP(s, GE(GC(k)->e)->v[0])->p);
            c = ed_v3_add(c, ED_GVP(s, GE(GC(k)->e)->v[1])->p);
            cnt += 2;
            k = GC(k)->n;
        } while (k != GL(l)->c);
        c = ed_v3_scale(c, 1.0 / cnt);
        mt = white;
        if (c.x > 96.2 && c.z > 1.7 && c.z < 13.2)
            mt = n.x > 0.9 ? black : gray;
        else if (n.z < -0.3 || c.x < 2.2 ||
                 (n.x < -0.1 && c.z < 4.5 && fabs(c.y) > 8.3) ||
                 (n.x < -0.25 && n.z > 0.2 && c.x > 9.5 && c.x < 15.5 &&
                  c.z > 12.5))
            mt = black;
        setmat(s, (ed_h)f, mt);
    }
}

/* The orbiter on its belly, as it prints best: fuselage, double delta
   wing, fin, engine pods, body flap and three engines, made one solid
   by unions (as Solid Tools > Union).  If a union fails, the parts as
   groups of their own, overlapping. */
static void scene_shuttle(ed_model *m)
{
    ed_u32 white = mat(m, "Orbiter White", 0xE6E6E0UL);
    ed_u32 black = mat(m, "Tiles Black", 0x2B2B2FUL);
    ed_u32 gray = mat(m, "Engine Gray", 0x8A8A90UL);
    ed_eset a, b, r;
    ed_m4 I;
    double tol = m->s.tol;
    int i, k, rc = ED_G_OK;

    ed_g_init(&a, tol);
    sh_part(&a, 0, 0);
    for (i = 1; i < SH_PARTS && rc == ED_G_OK; i++) {
        ed_g_init(&b, tol);
        sh_part(&b, i, 0);
        ed_g_init(&r, tol);
        rc = ed_g_bool(&r, &a, &b, ED_BOOL_UNION);
        ed_g_free(&a);
        ed_g_free(&b);
        a = r;
    }
    if (rc == ED_G_OK) {
        k = newset(m, "Space Shuttle");
        ed_m4_ident(&I);
        ed_g_clone(m->sets[k], &a, NULL, 0, NULL, 0, NULL, 0, &I);
        sh_paint(m->sets[k], white, black, gray);
        soften(m->sets[k], 35.0);
        place(m, 0, k, V(-53.0, 0.0, 0.0), 0.0, 1.0, 0);
    } else {
        for (i = 0; i < SH_PARTS; i++) {
            k = newset(m, NULL);
            sh_part(m->sets[k], i, 0);
            sh_paint(m->sets[k], white, black, gray);
            soften(m->sets[k], 35.0);
            place(m, 0, k, V(-53.0, 0.0, 0.0), 0.0, 1.0, 0);
        }
    }
    ed_g_free(&a);
}

/* ---- the SGI logo (IRIX builds only: ED_SGI_LOGO, ed_port.h) -------- */

#ifdef ED_SGI_LOGO

#define LG_N 12                 /* sides of the tube: a multiple of 4 */
#define LG_K 6                  /* steps of a bend */
#define LG_C 18                 /* corners of the path */

/* a cosine or sine: exactly 0, 1 or -1 where it is, so the points of a
   ring on its axes are the same from every ring */
static double snap(double x)
{
    if (fabs(x) < 1e-12)
        return 0.0;
    if (fabs(x - 1.0) < 1e-12)
        return 1.0;
    if (fabs(x + 1.0) < 1e-12)
        return -1.0;
    return x;
}

static ed_v3 comb(ed_v3 o, double a, ed_v3 u, double b, ed_v3 v)
{
    return ed_v3_add(o, ed_v3_add(ed_v3_scale(u, a), ed_v3_scale(v, b)));
}

/* A piece of the tube's skin between two rings: a0, a1 on one ring, b0,
   b1 on the next; mid is on the center line.  The rings of a bend share
   their inside point: the piece is a triangle there. */
static void skin(ed_eset *s, ed_v3 a0, ed_v3 a1, ed_v3 b1, ed_v3 b0,
                 ed_v3 mid, ed_u32 mt)
{
    ed_v3 p[4], c, n;
    int i, k = 0;

    p[k++] = a0;
    p[k++] = a1;
    if (ed_v3_dist(a1, b1) > 1e-6)
        p[k++] = b1;
    if (ed_v3_dist(a0, b0) > 1e-6)
        p[k++] = b0;
    if (k < 3)
        return;
    c = V(0, 0, 0);
    for (i = 0; i < k; i++)
        c = ed_v3_add(c, p[i]);
    c = ed_v3_scale(c, 1.0 / k);
    n = ed_v3_cross(ed_v3_sub(p[2], p[0]), ed_v3_sub(p[k - 1], p[1]));
    if (ed_v3_dot(n, ed_v3_sub(c, mid)) < 0.0)
        n = ed_v3_scale(n, -1.0);
    face(s, p, k, n, mt);
}

/* The SGI logo: one tube that goes round a cube and comes back to its
   start.  The path has 18 corners (below, in tube radii); at each the
   tube bends a quarter turn about its own inside edge.  Made here, as
   the other scenes: a 12-sided tube, 6 steps a bend.  Tube radius
   10 mm, so a cube of 130 mm, one closed solid. */
static void scene_sgi(ed_model *m)
{
    static const short path[LG_C][3] = {
        { 0, 2, 0 }, { 0, 2, 9 }, { 0, 11, 9 }, { 0, 11, 2 },
        { 9, 11, 2 }, { 9, 11, 11 }, { 2, 11, 11 }, { 2, 2, 11 },
        { 11, 2, 11 }, { 11, 9, 11 }, { 11, 9, 2 }, { 11, 0, 2 },
        { 11, 0, 9 }, { 2, 0, 9 }, { 2, 0, 0 }, { 9, 0, 0 },
        { 9, 9, 0 }, { 0, 9, 0 }
    };
    ed_eset *s = &m->s;
    ed_u32 mt = mat(m, "Indigo", 0x5B4FC7UL);
    ed_v3 *rg, *rc, *a, *b, P[LG_C], din, dout, ax, B, e, c, mid;
    double R = 10.0, t, w, best, d;
    int i, j, q, qn, in, sh, nr = LG_K + 1;

    rg = (ed_v3 *)ed_malloc((size_t)(LG_C * nr * (LG_N + 1)) * sizeof *rg);
    rc = rg + LG_C * nr * LG_N;         /* the centers of the rings */
    for (i = 0; i < LG_C; i++)
        P[i] = V((path[i][0] - 5.5) * R, (path[i][1] - 5.5) * R,
                 (path[i][2] + 1.0) * R);
    for (i = 0; i < LG_C; i++) {        /* the rings of bend i */
        din = ed_v3_norm(ed_v3_sub(P[i], P[(i + LG_C - 1) % LG_C]));
        dout = ed_v3_norm(ed_v3_sub(P[(i + 1) % LG_C], P[i]));
        ax = ed_v3_cross(din, dout);
        B = comb(P[i], -R, din, R, dout);       /* the inside point */
        for (j = 0; j < nr; j++) {
            t = 0.5 * ED_PI * j / LG_K;
            e = comb(V(0, 0, 0), -snap(cos(t)), dout, snap(sin(t)), din);
            c = ed_v3_add(B, ed_v3_scale(e, R));
            rc[i * nr + j] = c;
            for (q = 0; q < LG_N; q++) {
                w = 2.0 * ED_PI * q / LG_N;
                rg[(i * nr + j) * LG_N + q] =
                    comb(c, R * snap(cos(w)), e, R * snap(sin(w)), ax);
            }
        }
    }
    for (i = 0; i < LG_C; i++)
        for (j = 0; j < LG_K; j++) {
            a = rg + (i * nr + j) * LG_N;
            b = a + LG_N;
            mid = ed_v3_lerp(rc[i * nr + j], rc[i * nr + j + 1], 0.5);
            for (q = 0; q < LG_N; q++) {
                qn = (q + 1) % LG_N;
                skin(s, a[q], a[qn], b[qn], b[q], mid, mt);
            }
        }
    for (i = 0; i < LG_C; i++) {        /* the straight to the next bend */
        in = (i + 1) % LG_C;
        a = rg + (i * nr + LG_K) * LG_N;
        b = rg + in * nr * LG_N;
        c = ed_v3_sub(rc[in * nr], rc[i * nr + LG_K]);
        sh = 0;                         /* b[sh] is a[0], further on */
        best = 1e30;
        for (q = 0; q < LG_N; q++) {
            d = ed_v3_dist(ed_v3_add(a[0], c), b[q]);
            if (d < best) {
                best = d;
                sh = q;
            }
        }
        mid = ed_v3_lerp(rc[i * nr + LG_K], rc[in * nr], 0.5);
        for (q = 0; q < LG_N; q++) {
            qn = (q + 1) % LG_N;
            skin(s, a[q], a[qn], b[(qn + sh) % LG_N], b[(q + sh) % LG_N],
                 mid, mt);
        }
    }
    soften(s, 35.0);
    ed_free(rg);
}

#endif /* ED_SGI_LOGO */

int ed_ds_build(ed_model *m, const char *name)
{
    if (strcmp(name, "house") == 0)
        scene_house(m);
    else if (strcmp(name, "village") == 0)
        scene_village(m);
    else if (strcmp(name, "castle") == 0)
        scene_castle(m);
    else if (strcmp(name, "chess") == 0)
        scene_chess(m);
    else if (strcmp(name, "vase") == 0)
        scene_vase(m);
    else if (strcmp(name, "gears") == 0)
        scene_gears(m);
    else if (strcmp(name, "shuttle") == 0)
        scene_shuttle(m);
#ifdef ED_SGI_LOGO
    else if (strcmp(name, "sgi") == 0)
        scene_sgi(m);
#endif
    else
        return 0;
    return 1;
}
