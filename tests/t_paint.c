/* t_paint.c - painting in order (painter.h) shows the same as a depth
   buffer: at points all over the screen the face painted last is the
   nearest one there, and a line shows where no face is nearer. */
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "ed_test.h"
#include "doc/model.h"
#include "render/msnap.h"
#include "render/scene.h"
#include "render/demoscn.h"
#include "render/testscn.h"
#include "render/painter.h"

#define W 400
#define H 300

static double rnd(double a, double b)
{
    return a + (b - a) * (rand() % 10001) / 10000.0;
}

/* Is (x, y) in face d?  1 yes, 0 no, -1 on its border (0.02 pixels). */
static int within(const ed_painter *p, const ed_pface *d, double x,
                  double y)
{
    const double *q, *a, *b;
    double ux, uy, t;
    int l, i, n, in = 0;

    for (l = d->l0; l < d->l0 + d->nl; l++) {
        q = ed_pt_loop(p, l, &n);
        for (i = 0; i < n; i++) {
            a = q + 2 * i;
            b = q + 2 * ((i + 1) % n);
            ux = b[0] - a[0];
            uy = b[1] - a[1];
            t = ux * ux + uy * uy;
            t = t > 0.0 ? ((x - a[0]) * ux + (y - a[1]) * uy) / t : 0.0;
            t = t < 0.0 ? 0.0 : t > 1.0 ? 1.0 : t;
            if (fabs(a[0] + t * ux - x) + fabs(a[1] + t * uy - y) < 0.02)
                return -1;
            if ((a[1] > y) != (b[1] > y) &&
                x < ux * (y - a[1]) / uy + a[0])
                in = !in;
        }
    }
    return in;
}

static double near_at(const ed_pface *d, double x, double y)
{
    return d->g[0] * x + d->g[1] * y + d->g[2];
}

/* the face that shows at (x, y), and the nearest one, by its place; -1:
   none, -2: can't tell */
static void at_point(const ed_painter *p, double x, double y, int *last,
                     int *first)
{
    const ed_pface *d;
    double z, best = 0.0;
    int k, in;

    *last = *first = -1;
    for (k = 0; k < ed_pt_count(p); k++) {
        d = ed_pt_face(p, k);
        in = within(p, d, x, y);
        if (in < 0) {
            *last = *first = -2;
            return;
        }
        if (!in)
            continue;
        z = near_at(d, x, y);
        if (*first < 0 || z > best + 1e-6 * (fabs(z) + fabs(best))) {
            best = z;
            *first = k;
        }
        *last = k;
    }
    /* two in one plane: either */
    if (*last >= 0 && *last != *first) {
        z = near_at(ed_pt_face(p, *last), x, y);
        if (fabs(z - best) <= 4e-6 * (fabs(z) + fabs(best)))
            *last = *first;
    }
}

/* Some views of a scene.  bad_ok: how many points in a thousand may be
   wrong where faces cross. */
static void views(const char *name, int n, int bad_ok)
{
    static ed_model m;          /* (static: not on the stack, where */
    static ed_msnap ms;         /* HP's as warns at 8 KB a function) */
    static ed_scene s;
    ed_style st;
    ed_camera c;
    ed_painter *p;
    ed_bg bg;
    ed_v3 a, b, d;
    double x, y, sx, sy, o[4 * 64], best, z, v[3];
    int k, i, j, np, last, first, good = 0, bad = 0, lbad = 0, on, e, seen;
    int r, cbad = 0, cn = 0, ubad = 0, mesh;
    char *mark;

    ed_md_init(&m);
    ed_ms_init(&ms);
    ed_scn_init(&s);
    memset(&st, 0, sizeof st);
    st.axes = st.ground = 1;
    if (!ed_ts_build(&m.s, name))
        ed_ds_build(&m, name);
    ed_ms_build(&ms, &m, 0, 0);
    ed_ms_attach(&ms, &s, 0);
    p = ed_pt_create();
    mark = (char *)malloc((size_t)ms.mesh.ne + 1);
    ed_cam_init(&c);
    ed_cam_update(&c, W, H);
    for (k = 0; k < n; k++) {
        c.yaw = rnd(-3.2, 3.2);
        c.pitch = rnd(-1.4, 1.5);
        c.target.x = rnd(ms.mesh.box.lo.x, ms.mesh.box.hi.x);
        c.target.y = rnd(ms.mesh.box.lo.y, ms.mesh.box.hi.y);
        c.target.z = rnd(ms.mesh.box.lo.z, ms.mesh.box.hi.z);
        c.dist = ed_v3_len(ed_v3_sub(ms.mesh.box.hi, ms.mesh.box.lo)) *
                 rnd(0.4, 3.0);
        c.ortho = k % 4 == 3;
        ed_cam_update(&c, W, H);
        ed_scn_build(&s, &c, &st, 0, &bg);
        r = ed_pt_order(p, &c, &ms.allf);
        ED_CHECK((r != 0) == (ms.allf.np <= ED_PT_MAXF));
        if (r == 0)
            break;
        good += r == 1;
        for (i = 0; i < 40; i++) {
            x = rnd(0.0, W);
            y = rnd(0.0, H);
            at_point(p, x, y, &last, &first);
            if (r == 1) {
                bad += last != first;
            } else {
                cbad += last != first;
                cn++;
            }
        }
        /* each edge once, at most (a model of soft edges alone has
           no batch of them) */
        for (i = 0; i < s.nb && s.b[i].key == 0; i++)
            ;
        memset(mark, 0, (size_t)ms.mesh.ne + 1);
        mesh = i < s.nb;
        if (mesh)
            ed_pt_edges(p, &s.b[i]);
        for (i = 0, seen = 1; mesh && i <= ed_pt_count(p); i++)
            for (e = ed_pt_edge1(p, i); e >= 0; e = ed_pt_next(p, e))
                if (e >= ms.mesh.ne || mark[e]++)
                    seen = 0;
        ED_CHECK(seen);
        /* a line under the edges, along one of them: nothing shows */
        for (i = 0; mesh && i < ed_pt_count(p); i++)
            for (e = ed_pt_edge1(p, i); e >= 0; e = ed_pt_next(p, e)) {
                a = ms.mesh.v[ms.mesh.e[2 * e]];
                b = ms.mesh.v[ms.mesh.e[2 * e + 1]];
                ubad += ed_pt_line(p, a, b, 1, o, 64);
            }
        /* a line through the model: is each of its points in a piece
           just when no face is nearer? */
        a = ms.mesh.box.lo;
        b = ms.mesh.box.hi;
        a.z = rnd(a.z - 1.0, b.z + 1.0);
        b.z = rnd(ms.mesh.box.lo.z - 1.0, b.z + 1.0);
        b.x = rnd(a.x, b.x);
        np = ed_pt_line(p, a, b, 0, o, 64);
        for (i = 0; i < 20; i++) {
            /* (a speck at its very end is left out) */
            d = ed_v3_add(a, ed_v3_scale(ed_v3_sub(b, a), rnd(0.01, 0.99)));
            if (!ed_cam_project(&c, d, &sx, &sy) || sx < 0.0 || sy < 0.0 ||
                sx > W || sy > H)
                continue;
            at_point(p, sx, sy, &last, &first);
            if (first == -2)
                continue;
            ed_cam_to_view(&c, d, v);
            z = c.ortho ? -v[2] : 1.0 / v[2];
            best = first < 0 ? z - 1.0 : near_at(ed_pt_face(p, first), sx,
                                                 sy);
            if (fabs(best - z) < 1e-3 * fabs(z))
                continue;
            for (j = 0, on = 0; j < np; j++) {
                /* (not at a piece's very end) */
                if (fabs(sx - o[4 * j]) + fabs(sy - o[4 * j + 1]) < 0.01 ||
                    fabs(sx - o[4 * j + 2]) + fabs(sy - o[4 * j + 3]) < 0.01)
                    break;
                x = o[4 * j + 2] - o[4 * j];
                y = o[4 * j + 3] - o[4 * j + 1];
                z = (sx - o[4 * j]) * x + (sy - o[4 * j + 1]) * y;
                on |= z >= 0.0 && z <= x * x + y * y;
            }
            z = c.ortho ? -v[2] : 1.0 / v[2];
            lbad += j == np && on != (z > best);
        }
    }
    ED_CHECK(bad == 0);
    ED_CHECK(lbad == 0);
    ED_CHECK(ubad == 0);
    ED_CHECK(cbad * 1000L <= (long)cn * bad_ok);
    if (bad || lbad || ubad || getenv("ETCHDOWN_TRACE") != NULL)
        printf("paint: %s, %d faces: %d of %d views in order, %d points "
               "and %d of lines wrong, %d lines on edges; else %d of %d "
               "points\n", name, ms.allf.np, good, n, bad, lbad, ubad,
               cbad, cn);
    free(mark);
    ed_pt_free(p);
    ed_ms_free(&ms);
    ed_scn_free(&s);
    ed_md_free(&m);
}

void t_paint(void)
{
    const char *one = getenv("ETCHDOWN_PAINT");
    int i;

    if (one != NULL) {                  /* (by hand: every scene) */
        for (i = 0; ed_ts_names[i] != NULL; i++)
            views(ed_ts_names[i], atoi(one), 1000);
        return;
    }
    srand(11);
    views("cube", 60, 0);
    views("stairs", 40, 0);
    views("house", 16, 20);
}
