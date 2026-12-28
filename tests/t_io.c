/* t_io.c - tests for files: .etd save and open, triangles, STL, OBJ,
   3MF. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include "ed_test.h"
#include "port/ed_port.h"
#include "doc/model.h"
#include "io/etd.h"
#include "io/export.h"
#include "io/zip.h"
#include "io/autosave.h"
#include "io/stlin.h"
#include "io/inflate.h"
#include "io/meshin.h"
#include "geom/solid.h"
#include "doc/printer.h"

static ed_v3 P(double x, double y, double z)
{
    return ed_v3_make(x, y, z);
}

/* ---- numbers ------------------------------------------------------- */

static void t_num(void)
{
    static const double fixed[] = {
        0.1, 1.0 / 3.0, 60.0, -5.5, 3.141592653589793, 1e-300, 1e300,
        2.2250738585072014e-308, 123456789.125,
        -0.000001, 0.30000000000000004, 1e22, 9007199254740993.0
    };
    char buf[40];
    double x;
    unsigned long r = 12345;
    int i, bad = 0;

    ed_etd_num(0.1, buf);
    ED_CHECK_STR(buf, "0.1");
    ed_etd_num(60.0, buf);
    ED_CHECK_STR(buf, "60");
    ed_etd_num(-0.0, buf);
    ED_CHECK_STR(buf, "0");
    for (i = 0; i < (int)ED_COUNT(fixed); i++) {
        ed_etd_num(fixed[i], buf);
        if (strtod(buf, NULL) != fixed[i])
            bad++;
    }
    /* the smallest denormal, made at run time: OSF/1's cc reads the
       constant as 0.  Not where strtod reads it as 0 too (IRIX 5). */
    x = ldexp(1.0, -1074);
    ed_etd_num(x, buf);
    if (strtod("4.9406564584124654e-324", NULL) != 0.0 &&
        strtod(buf, NULL) != x)
        bad++;
    /* random doubles of every size: each reads back the same */
    for (i = 0; i < 20000; i++) {
        r = (r * 1103515245UL + 12345UL) & 0x7fffffffUL;
        x = ldexp((double)r / 2147483648.0 + (double)(i % 977) / 977e9,
                  (int)(r % 600) - 300);
        if (i % 2)
            x = -x;
        ed_etd_num(x, buf);
        if (strtod(buf, NULL) != x) {
            if (bad++ < 3)
                printf("  number %.17g wrote as %s\n", x, buf);
        }
    }
    ED_CHECK(bad == 0);
}

/* ---- a model with everything in it ----------------------------------- */

static void box(ed_model *m, double x, double w, double d, double h)
{
    ed_v3 q[4];
    ed_h f;

    q[0] = P(x, 0, 0);
    q[1] = P(x + w, 0, 0);
    q[2] = P(x + w, d, 0);
    q[3] = P(x, d, 0);
    ed_md_poly(m, "Rectangle", q, 4, 1, NULL, NULL);
    for (f = (ed_h)ED_GN(m->as, ED_GF) - 1; f > 0; f--)
        if (ed_g_alive(m->as, ED_GF, f))
            break;
    ed_md_pushpull(m, f, ED_GFP(m->as, f)->pl.n.z > 0 ? h : -h, 0, NULL,
                   NULL);
}

static void circle(ed_model *m, ed_v3 c, double r, int n)
{
    ed_v3 q[64];
    ed_gcurve u;
    int i;

    memset(&u, 0, sizeof u);
    for (i = 0; i < n; i++)
        q[i] = P(c.x + r * cos(2.0 * 3.141592653589793 * i / n),
                 c.y + r * sin(2.0 * 3.141592653589793 * i / n), c.z);
    u.c = c;
    u.n = P(0, 0, 1);
    u.x = P(1, 0, 0);
    u.r = r;
    u.a = 2.0 * 3.141592653589793;
    u.kind = ED_CU_CIRCLE;
    u.nseg = n;
    ed_md_poly(m, "Circle", q, n, 1, &u, NULL);
}

static ed_h first(ed_eset *s, int kind)
{
    ed_h h;

    for (h = 1; (int)h < ED_GN(s, kind); h++)
        if (ed_g_alive(s, kind, h))
            return h;
    return 0;
}

static void build(ed_model *m)
{
    ed_m4 T;
    ed_h i, e;

    box(m, 0, 60, 30, 10);
    ed_md_sel_all(m);
    ed_md_group(m);
    ed_md_sel_clear(m);
    i = first(&m->s, ED_GI);
    ed_m4_ident(&T);
    T.m[0][3] = 100.0;
    ed_md_begin(m, "Copy");
    ed_md_inst_copy(m, i, &T);
    ed_md_commit(m);
    T.m[0][0] = -1.0;           /* a mirrored copy */
    T.m[0][3] = 300.0;
    ed_md_begin(m, "Copy");
    ed_md_inst_copy(m, i, &T);
    ed_md_commit(m);
    circle(m, P(30, -50, 0), 10.0 / 3.0, 24);
    e = first(&m->s, ED_GE);
    ed_md_eflags(m, "Soften", &e, 1, ED_E_SOFT | ED_E_SMOOTH, 0);
    ed_md_guide(m, P(0, 0, 0), P(1, 1, 0), 0);
    ed_md_guide(m, P(1.5, 2.25, 0.1), P(0, 0, 1), 1);
    m->units = ED_UNIT_IN;
    m->prec = 3;
}

static int valid(ed_model *m)
{
    char msg[200];
    int k;

    for (k = 0; k < m->nsets; k++)
        if (ed_g_validate(m->sets[k], msg, sizeof msg)) {
            printf("  set %d invalid: %s\n", k, msg);
            return 0;
        }
    return 1;
}

static void t_roundtrip(void)
{
    ed_model m, m2;
    ed_sbuf a, b, d1, d2;
    ed_camera cam;
    ed_etdinfo inf;

    ed_md_init(&m);
    ed_md_init(&m2);
    ed_sb_init(&a);
    ed_sb_init(&b);
    ed_sb_init(&d1);
    ed_sb_init(&d2);
    build(&m);
    ED_CHECK(valid(&m));
    memset(&cam, 0, sizeof cam);
    cam.target = P(1.0 / 3.0, 2, 3);
    cam.yaw = 0.7;
    cam.pitch = -0.2;
    cam.dist = 1234.5;
    cam.fov = 0.6;
    cam.ortho = 1;
    ed_etd_write(&m, &cam, &a);
    ED_CHECK(ed_etd_read(&m2, a.s, a.n, &inf));
    if (inf.err[0])
        printf("  read: line %d: %s\n", inf.line, inf.err);
    ED_CHECK(valid(&m2));
    ED_CHECK(m2.nsets == 4);            /* the model and three copies */
    ED_CHECK(m2.units == ED_UNIT_IN && m2.prec == 3);
    ED_CHECK(ed_un_name(&m2.un, 0) == NULL);
    ED_CHECK(inf.has_cam && inf.cam.ortho == 1 && inf.cam.dist == 1234.5 &&
             inf.cam.target.x == 1.0 / 3.0 && inf.cam.fov == 0.6);
    ED_CHECK(inf.skipped == 0);
    /* the same file again: every number and record came back */
    ed_etd_write(&m2, &cam, &b);
    ED_CHECK(a.n == b.n && strcmp(a.s, b.s) == 0);
    if (strcmp(a.s, b.s) != 0) {
        size_t i, l;

        for (i = 0, l = 0; a.s[i] == b.s[i]; i++)
            if (a.s[i] == '\n')
                l = i + 1;
        printf("  saved again differs:\n  %.80s\n  %.80s\n", a.s + l,
               b.s + l);
    }
    ed_g_dump(&m.s, &d1);
    ed_g_dump(&m2.s, &d2);
    ED_CHECK(strcmp(d1.s, d2.s) == 0);
    ED_CHECK(ed_g_count(&m2.s, ED_GG) == 2 && ed_g_count(&m2.s, ED_GI) == 3);
    ED_CHECK(ed_g_count(&m2.s, ED_GU) == 1);
    /* a model read twice: the second replaces the first */
    ED_CHECK(ed_etd_read(&m2, a.s, a.n, &inf));
    ED_CHECK(m2.nsets == 4);
    ed_sb_clear(&b);
    ed_etd_write(&m2, NULL, &b);
    ED_CHECK(strstr(b.s, "camera") == NULL);
    ED_CHECK(strstr(b.s, "\nsets 4\n") != NULL);
    ed_sb_free(&a);
    ed_sb_free(&b);
    ed_sb_free(&d1);
    ed_sb_free(&d2);
    ed_md_free(&m);
    ed_md_free(&m2);
}

/* a deleted group's set is not written */
static void t_unused_sets(void)
{
    ed_model m, m2;
    ed_sbuf a;
    ed_etdinfo inf;

    ed_md_init(&m);
    ed_md_init(&m2);
    ed_sb_init(&a);
    box(&m, 0, 10, 10, 10);
    ed_md_sel_all(&m);
    ed_md_group(&m);
    ed_md_sel_all(&m);
    ed_md_erase_sel(&m);
    ED_CHECK(m.nsets == 2 && ed_g_count(&m.s, ED_GI) == 0);
    ed_etd_write(&m, NULL, &a);
    ED_CHECK(strstr(a.s, "\nsets 1\n") != NULL);
    ED_CHECK(ed_etd_read(&m2, a.s, a.n, &inf) && m2.nsets == 1);
    ed_sb_free(&a);
    ed_md_free(&m);
    ed_md_free(&m2);
}

/* damaged files are refused, and the model stays as it was */
static void bad(const char *text, int line)
{
    ed_model m;
    ed_sbuf d0, d1;
    ed_etdinfo inf;
    int ok;

    ed_md_init(&m);
    ed_sb_init(&d0);
    ed_sb_init(&d1);
    box(&m, 0, 10, 10, 10);
    ed_md_dump(&m, &d0);
    ok = ed_etd_read(&m, text, strlen(text), &inf);
    ed_md_dump(&m, &d1);
    ED_CHECK(!ok && inf.err[0] != '\0');
    ED_CHECK(strcmp(d0.s, d1.s) == 0 && ed_un_name(&m.un, 0) != NULL);
    if (line >= 0 && inf.line != line)
        printf("  \"%.30s...\": line %d (%s), want %d\n", text, inf.line,
               inf.err, line);
    ED_CHECK(line < 0 || inf.line == line);
    ed_sb_free(&d0);
    ed_sb_free(&d1);
    ed_md_free(&m);
}

static void t_bad(void)
{
    static const char square[] =
        "ETCHDOWN 1\nv 1 0 0 0\nv 2 1 0 0\nv 3 1 1 0\nv 4 0 1 0\n";

    bad("", 1);
    bad("hello\n", 1);
    bad("ETCHDOWN 3\n", 1);
    bad("ETCHDOWN 1\nv 1 0 0 0\ne 1 2\n", 3);
    bad("ETCHDOWN 1\nv 1 0 0 x\n", 2);
    bad("ETCHDOWN 1\nv 1 0 0 0\nv 1 1 0 0\n", 3);
    bad("ETCHDOWN 1\nv 1 0 0 0\ne 1 1\n", 3);
    bad("ETCHDOWN 1\nv 1 0 0 0\nv 2 1 0 0\ne 1 2\ne 2 1\n", 5);
    bad("ETCHDOWN 1\nv 1 0 0 nan\n", 2);
    bad("ETCHDOWN 1\nunits furlong\n", 2);
    bad("ETCHDOWN 1\nsets 2\nset 0\ni set 1 1 0 0 0 0 1 0 0 0 0 1 0\nset 1\n"
        "i set 1 1 0 0 0 0 1 0 0 0 0 1 0\n", 6);
    bad("ETCHDOWN 1\nsets 3\nset 1\ni set 2 1 0 0 0 0 1 0 0 0 0 1 0\nset 2\n"
        "i set 1 1 0 0 0 0 1 0 0 0 0 1 0\n", 0);    /* 1 in 2 in 1 */
    bad("ETCHDOWN 1\ni set 1 1 0 0 0 0 1 0 0 0 0 1 0\n", 2);
    {
        char t[400];

        bad("ETCHDOWN 1\nf 0 0 1 0 outer 1 2\n", 2);
        ed_snprintf(t, sizeof t, "%sf 0 0 2 0 outer 1 2 3 4\n", square);
        bad(t, 6);
        ed_snprintf(t, sizeof t, "%sf 0 0 1 0 outer 1 2 3 4\nv 5 0 0 9\n"
                    "e 1 5\nf 0 0 1 0 outer 1 2 3 4\n", square);
        bad(t, 0);      /* two faces on the same loop: damaged */
        ed_snprintf(t, sizeof t, "%sf 0 0 1 0 outer 1 2 3 4\n"
                    "f 0 0 1 0 outer 1 2 3 4\n", square);
        bad(t, 0);
    }
}

static void t_lenient(void)
{
    ed_model m;
    ed_etdinfo inf;
    static const char t[] =
        "# a square by hand: no edges, no sets\n"
        "ETCHDOWN 1\n\n"
        "v 1 0 0 0\r\nv 2 10 0 0\nv 3 10 10 0\nv 4 0 10 0\n"
        "f 0 0 1 0 outer 1 2 3 4 colour red\n"
        "texture none\n"
        "end\nthis is after the end\n";

    ed_md_init(&m);
    ED_CHECK(ed_etd_read(&m, t, strlen(t), &inf));
    if (inf.err[0])
        printf("  read: line %d: %s\n", inf.line, inf.err);
    ED_CHECK(ed_g_count(&m.s, ED_GF) == 1 && ed_g_count(&m.s, ED_GE) == 4);
    ED_CHECK(inf.skipped == 2 && !inf.has_cam);  /* colour, texture */
    if (first(&m.s, ED_GF) != 0)
        ED_CHECK_NEAR(ed_g_farea(&m.s, first(&m.s, ED_GF)), 100.0, 1e-9);
    /* a file from before the rename */
    ED_CHECK(ed_etd_read(&m, "OLDCAD 1\nv 1 0 0 0\n", 19, &inf));
    ed_md_free(&m);
}

/* ---- triangles ------------------------------------------------------ */

static double tri_check(const ed_v3 *p, const int *len, int nl, ed_v3 n,
                        int want, int *neg)
{
    int t[600], nt, k;
    double a = 0.0, s;

    nt = ed_g_tri(p, len, nl, n, t);
    if (nt != want)
        printf("  %d loops: %d triangles, want %d\n", nl, nt, want);
    ED_CHECK(nt == want);
    *neg = 0;
    for (k = 0; k < nt; k++) {
        s = 0.5 * ed_v3_dot(ed_v3_cross(ed_v3_sub(p[t[3 * k + 1]],
                                                  p[t[3 * k]]),
                                        ed_v3_sub(p[t[3 * k + 2]],
                                                  p[t[3 * k]])), n);
        if (s <= 0.0)
            (*neg)++;
        a += s;
    }
    return a;
}

static void t_tri(void)
{
    ed_v3 p[200];
    int len[4], neg, i, k;
    double a, r;

    /* an L: concave */
    p[0] = P(0, 0, 0); p[1] = P(2, 0, 0); p[2] = P(2, 1, 0);
    p[3] = P(1, 1, 0); p[4] = P(1, 2, 0); p[5] = P(0, 2, 0);
    len[0] = 6;
    a = tri_check(p, len, 1, P(0, 0, 1), 4, &neg);
    ED_CHECK_NEAR(a, 3.0, 1e-12);
    ED_CHECK(neg == 0);
    /* a square with a square hole (clockwise, as faces store it) */
    p[0] = P(0, 0, 0); p[1] = P(10, 0, 0); p[2] = P(10, 10, 0);
    p[3] = P(0, 10, 0);
    p[4] = P(3, 3, 0); p[5] = P(3, 7, 0); p[6] = P(7, 7, 0);
    p[7] = P(7, 3, 0);
    len[0] = 4;
    len[1] = 4;
    a = tri_check(p, len, 2, P(0, 0, 1), 8, &neg);
    ED_CHECK_NEAR(a, 84.0, 1e-12);
    ED_CHECK(neg == 0);
    /* the hole the wrong way round: the same */
    p[4] = P(3, 3, 0); p[5] = P(7, 3, 0); p[6] = P(7, 7, 0);
    p[7] = P(3, 7, 0);
    a = tri_check(p, len, 2, P(0, 0, 1), 8, &neg);
    ED_CHECK_NEAR(a, 84.0, 1e-12);
    ED_CHECK(neg == 0);
    /* a corner on an edge: no flat triangles */
    p[0] = P(0, 0, 0); p[1] = P(5, 0, 0); p[2] = P(10, 0, 0);
    p[3] = P(10, 5, 0); p[4] = P(0, 5, 0);
    len[0] = 5;
    a = tri_check(p, len, 1, P(0, 0, 1), 3, &neg);
    ED_CHECK_NEAR(a, 50.0, 1e-12);
    ED_CHECK(neg == 0);
    /* facing down, in a wall, at a slant: counterclockwise about n */
    p[0] = P(0, 0, 0); p[1] = P(0, 10, 0); p[2] = P(10, 10, 0);
    p[3] = P(10, 0, 0);
    len[0] = 4;
    a = tri_check(p, len, 1, P(0, 0, -1), 2, &neg);
    ED_CHECK_NEAR(a, 100.0, 1e-12);
    ED_CHECK(neg == 0);
    p[0] = P(0, 0, 0); p[1] = P(0, 10, 0); p[2] = P(0, 10, 10);
    p[3] = P(0, 0, 10);
    a = tri_check(p, len, 1, P(1, 0, 0), 2, &neg);
    ED_CHECK_NEAR(a, 100.0, 1e-12);
    ED_CHECK(neg == 0);
    /* a 48-gon with two holes and a notch */
    r = 20.0;
    for (i = 0; i < 48; i++)
        p[i] = P(r * cos(2 * 3.141592653589793 * i / 48),
                 r * sin(2 * 3.141592653589793 * i / 48), 5.0);
    p[12] = P(0, 2, 5.0);              /* a deep notch to the middle */
    k = 48;
    p[k++] = P(-10, -2, 5); p[k++] = P(-10, 2, 5); p[k++] = P(-6, 2, 5);
    p[k++] = P(-6, -2, 5);
    p[k++] = P(6, -2, 5); p[k++] = P(6, 2, 5); p[k++] = P(10, 2, 5);
    p[k++] = P(10, -2, 5);
    len[0] = 48;
    len[1] = 4;
    len[2] = 4;
    for (a = 0.0, i = 0; i < 48; i++)
        a += 0.5 * (p[i].x * p[(i + 1) % 48].y - p[(i + 1) % 48].x * p[i].y);
    a -= 32.0;
    ED_CHECK_NEAR(tri_check(p, len, 3, P(0, 0, 1), 58, &neg), a, 1e-9);
    ED_CHECK(neg == 0);
}

/* ---- STL and OBJ ---------------------------------------------------- */

/* every edge of the mesh used once each way: closed */
static int closed(const ed_xmesh *x)
{
    int k, j, i, a, b, n, bad = 0;

    for (k = 0; k < x->nt; k++)
        for (j = 0; j < 3; j++) {
            a = x->t[3 * k + j];
            b = x->t[3 * k + (j + 1) % 3];
            for (n = 0, i = 0; i < 3 * x->nt; i++)
                if (x->t[i] == b && x->t[(i / 3) * 3 + (i % 3 + 1) % 3] == a)
                    n++;
            if (n != 1)
                bad++;
        }
    return bad == 0;
}

static double volume(const ed_xmesh *x)
{
    double v = 0.0;
    int k;
    ed_v3 a, b, c;

    for (k = 0; k < x->nt; k++) {
        a = P(x->p[3 * x->t[3 * k]], x->p[3 * x->t[3 * k] + 1],
              x->p[3 * x->t[3 * k] + 2]);
        b = P(x->p[3 * x->t[3 * k + 1]], x->p[3 * x->t[3 * k + 1] + 1],
              x->p[3 * x->t[3 * k + 1] + 2]);
        c = P(x->p[3 * x->t[3 * k + 2]], x->p[3 * x->t[3 * k + 2] + 1],
              x->p[3 * x->t[3 * k + 2] + 2]);
        v += ed_v3_dot(a, ed_v3_cross(b, c)) / 6.0;
    }
    return v;
}

static void t_stl(void)
{
    ed_model m;
    ed_xmesh x;
    ed_sbuf b;
    const ed_u8 *p;
    int i;

    ed_md_init(&m);
    ed_sb_init(&b);
    box(&m, 0, 60, 30, 10);
    ed_xm_build(&x, &m);
    ED_CHECK(x.nt == 12 && x.np == 8 && x.nob == 1);
    ED_CHECK(closed(&x));
    ED_CHECK(ed_xm_open_edges(&x) == 0);
    ED_CHECK_NEAR(volume(&x), 18000.0, 1e-6);
    ed_xm_stl(&x, 0, &b);
    p = (const ed_u8 *)b.s;
    ED_CHECK(b.n == 84 + 12 * 50 && ed_get_u32le(p + 80) == 12);
    ED_CHECK(memcmp(p, "solid", 5) != 0);
    ed_sb_clear(&b);
    ed_xm_stl(&x, 1, &b);
    ED_CHECK(strncmp(b.s, "solid EtchDown\n", 13) == 0);
    ED_CHECK(strstr(b.s, "vertex 60 30 10\n") != NULL);
    ed_xm_free(&x);

    /* groups: each copy in place, the mirrored one still outward */
    ed_md_free(&m);
    ed_md_init(&m);
    build(&m);
    ed_xm_build(&x, &m);
    ED_CHECK(x.nob == 4);               /* the circle, three boxes */
    ED_CHECK(ed_xm_open_edges(&x) == 24);   /* the circle's edges */
    ED_CHECK_NEAR(volume(&x), 3.0 * 18000.0, 1e-6);
    ed_sb_clear(&b);
    ed_xm_obj(&x, 1000.0, 1, "m", &b);
    ED_CHECK(strstr(b.s, "o Model\n") != NULL);
    ED_CHECK(strstr(b.s, "o Group3\n") != NULL);
    ED_CHECK(strstr(b.s, "\nv 0.06 0 -0.03\n") != NULL);   /* Y up */
    ED_CHECK(strstr(b.s, "\nv 0.24 0.01 -0.03\n") != NULL); /* 300 - 60 */
    ed_xm_free(&x);

    /* the selection only: one group copy; the circle's face; nothing */
    for (i = 1; i < ED_GN(&m.s, ED_GI); i++)
        if (ed_g_alive(&m.s, ED_GI, (ed_h)i) &&
            ED_GIP(&m.s, i)->m[0][3] == 100.0)
            ed_md_sel_set(&m, ED_SK_INST, (ed_h)i, ED_SEL_SET);
    ED_CHECK(m.nsel == 1);
    ed_xm_build_sel(&x, &m);
    ED_CHECK(x.nob == 1 && x.nt == 12 && ed_xm_open_edges(&x) == 0);
    ED_CHECK_NEAR(volume(&x), 18000.0, 1e-6);
    for (i = 0; i < x.np && x.p[3 * i] != 160.0; i++)
        ;
    ED_CHECK(i < x.np);                 /* in place: 100 + 60 */
    ed_xm_free(&x);
    ed_md_sel_clear(&m);
    ed_md_sel_set(&m, ED_SK_FACE, first(&m.s, ED_GF), ED_SEL_SET);
    ed_xm_build_sel(&x, &m);
    ED_CHECK(x.nt == 22 && ed_xm_open_edges(&x) == 24);
    ed_xm_free(&x);
    ed_md_sel_clear(&m);
    ed_md_sel_set(&m, ED_SK_EDGE, first(&m.s, ED_GE), ED_SEL_SET);
    ed_xm_build_sel(&x, &m);
    ED_CHECK(x.nt == 0);
    ed_xm_free(&x);
    /* inside the mirrored copy: every face, in world coordinates, out */
    for (i = 1; i < ED_GN(&m.s, ED_GI); i++)
        if (ed_g_alive(&m.s, ED_GI, (ed_h)i) &&
            ED_GIP(&m.s, i)->m[0][0] < 0.0)
            ed_md_enter(&m, (ed_h)i);
    ED_CHECK(m.npath == 1);
    ed_md_sel_all(&m);
    ed_xm_build_sel(&x, &m);
    ED_CHECK(x.nt == 12 && ed_xm_open_edges(&x) == 0);
    ED_CHECK_NEAR(volume(&x), 18000.0, 1e-6);
    for (i = 0; i < x.np && x.p[3 * i] != 240.0; i++)
        ;
    ED_CHECK(i < x.np);                 /* 300 - 60 */
    ed_xm_free(&x);
    ed_sb_free(&b);
    ed_md_free(&m);
}

/* the stored file name in a ZIP: its data and size, or NULL; checks
   each local header, its CRC and the central directory */
static const char *zip_file(const ed_sbuf *b, const char *name, size_t *n)
{
    const ed_u8 *p = (const ed_u8 *)b->s, *e, *c;
    const char *got = NULL;
    size_t ln, sz, at, cd, nent, k;

    if (b->n < 22)
        return NULL;
    e = p + b->n - 22;
    if (ed_get_u32le(e) != 0x06054B50UL)
        return NULL;
    nent = ed_get_u16le(e + 10);
    cd = ed_get_u32le(e + 16);
    c = p + cd;
    for (k = 0; k < nent; k++) {
        if (ed_get_u32le(c) != 0x02014B50UL)
            return NULL;
        at = ed_get_u32le(c + 42);
        ln = ed_get_u16le(c + 28);
        sz = ed_get_u32le(c + 24);
        if (ed_get_u32le(p + at) != 0x04034B50UL ||
            ed_get_u16le(p + at + 8) != 0 ||
            ed_get_u32le(p + at + 14) != ed_get_u32le(c + 16) ||
            ed_crc32(p + at + 30 + ln, sz) != ed_get_u32le(c + 16) ||
            memcmp(p + at + 30, c + 46, ln) != 0)
            return NULL;
        if (strlen(name) == ln && memcmp(c + 46, name, ln) == 0) {
            got = (const char *)p + at + 30 + ln;
            *n = sz;
        }
        c += 46 + ln;
    }
    return got;
}

static int count_of(const char *s, size_t n, const char *w)
{
    int k = 0;
    size_t i, l = strlen(w);

    for (i = 0; i + l <= n; i++)
        if (memcmp(s + i, w, l) == 0)
            k++;
    return k;
}

static void t_3mf(void)
{
    ed_model m;
    ed_xmesh x;
    ed_sbuf b;
    const char *d;
    size_t n;

    /* the CRC-32 check value */
    ED_CHECK(ed_crc32("123456789", 9) == 0xCBF43926UL);
    ED_CHECK(ed_crc32("", 0) == 0);

    ed_md_init(&m);
    ed_sb_init(&b);
    build(&m);
    ed_xm_build(&x, &m);
    ed_xm_3mf(&x, &b);
    ED_CHECK(zip_file(&b, "[Content_Types].xml", &n) != NULL);
    ED_CHECK((d = zip_file(&b, "_rels/.rels", &n)) != NULL &&
             count_of(d, n, "Target=" ED_Q "/3D/3dmodel.model" ED_Q) == 1);
    d = zip_file(&b, "3D/3dmodel.model", &n);
    ED_CHECK(d != NULL);
    if (d != NULL) {
        /* the circle's face and three boxes; each box 8 points, 12
           triangles, its own indices */
        ED_CHECK(count_of(d, n, "unit=" ED_Q "millimeter" ED_Q) == 1);
        ED_CHECK(count_of(d, n, "<object ") == 4);
        ED_CHECK(count_of(d, n, "<item objectid=") == 4);
        ED_CHECK(count_of(d, n, "name=" ED_Q "Model" ED_Q) == 1);
        ED_CHECK(count_of(d, n, "name=" ED_Q "Group 3" ED_Q) == 1);
        ED_CHECK(count_of(d, n, "<triangle ") == x.nt);
        ED_CHECK(count_of(d, n, "<vertex ") == x.np);
        ED_CHECK(count_of(d, n, "v1=" ED_Q "7" ED_Q) +
                 count_of(d, n, "v2=" ED_Q "7" ED_Q) +
                 count_of(d, n, "v3=" ED_Q "7" ED_Q) > 0);
        ED_CHECK(count_of(d, n, "v1=" ED_Q "8" ED_Q) +
                 count_of(d, n, "v2=" ED_Q "8" ED_Q) +
                 count_of(d, n, "v3=" ED_Q "8" ED_Q) > 0);    /* the circle */
        /* the mirrored copy */
        ED_CHECK(count_of(d, n, "<vertex x=" ED_Q "240" ED_Q " y=" ED_Q
                          "30" ED_Q " z=" ED_Q "10" ED_Q "/>") == 1);
    }
    /* the same model, the same bytes */
    {
        ed_sbuf c;

        ed_sb_init(&c);
        ed_xm_3mf(&x, &c);
        ED_CHECK(c.n == b.n && memcmp(c.s, b.s, b.n) == 0);
        ed_sb_free(&c);
    }
    ed_xm_free(&x);
    ed_sb_free(&b);
    ed_md_free(&m);
}

/* glTF: the .glb's chunks, the .gltf's base64 the same bytes; one node
   an object; the open circle double-sided; the mirrored box's normals
   still outward (its top's normal up: glTF +Y) */
/* the float at p is one we can compare: not 0, a denormal, an infinity
   or a NaN (the index view read as floats has denormals, and the
   Alpha's FPU traps on those: SIGFPE on OSF/1 3.2) */
static int f32ok(const ed_u8 *p)
{
    unsigned long e = (ed_get_u32le(p) >> 23) & 0xFF;

    return e != 0 && e != 0xFF;
}

static int b64v(int c)
{
    const char *a =
        "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
    const char *p;

    p = c != '\0' ? strchr(a, c) : NULL;
    return p != NULL ? (int)(p - a) : -1;
}

/* in the JSON of t_gltf's model, so many times each.  Not in ED_CHECK
   itself: OSF/1 3.2's cc cannot make a string of an argument with more
   than one \" in it. */
static const char *const gltf_keys[] = {
    "\"version\":\"2.0\"", "\"mesh\":",
    "\"name\":\"Model\"",           /* the node and the mesh */
    "\"name\":\"Group 3\"", "\"doubleSided\":true",
    "\"name\":\"Default\"", "\"POSITION\"", "\"uri\"",
    "\"max\":[0.05999999865889549,0.009999999776482582,0]", NULL
};
static const int gltf_count[] = { 1, 4, 2, 2, 1, 2, 4, 0, 1 };

static void t_gltf(void)
{
    ed_model m;
    ed_xmesh x;
    ed_sbuf b, t;
    const ed_u8 *p, *bin;
    const char *j, *u;
    unsigned long jl, bl, k, n, v;
    int i, ok, up;

    ed_md_init(&m);
    ed_sb_init(&b);
    ed_sb_init(&t);
    build(&m);
    ed_xm_build(&x, &m);
    ED_CHECK(x.nf == 6 * 3 + 1 && x.tf[x.nt - 1] == x.nf - 1);
    ed_xm_gltf(&x, 1, &b);
    p = (const ed_u8 *)b.s;
    ED_CHECK(b.n > 28 && memcmp(p, "glTF", 4) == 0);
    if (b.n <= 28) {
        ed_sb_free(&b);
        ed_sb_free(&t);
        ed_xm_free(&x);
        ed_md_free(&m);
        return;
    }
    jl = ed_get_u32le(p + 12);
    ED_CHECK(ed_get_u32le(p + 4) == 2 && ed_get_u32le(p + 8) == b.n);
    ED_CHECK(memcmp(p + 16, "JSON", 4) == 0 && jl % 4 == 0);
    bl = ed_get_u32le(p + 20 + jl);
    bin = p + 28 + jl;
    ED_CHECK(memcmp(p + 24 + jl, "BIN", 4) == 0 && bl % 4 == 0 &&
             28 + jl + bl == b.n);
    j = (const char *)p + 20;
    for (i = 0; gltf_keys[i] != NULL; i++) {
        ED_CHECK(count_of(j, jl, gltf_keys[i]) == gltf_count[i]);
        if (count_of(j, jl, gltf_keys[i]) != gltf_count[i])
            printf("  glTF JSON: %s\n", gltf_keys[i]);
    }
    /* the mirrored box (x 240..300 mm): its points at y 0.01 (the top)
       have the normal (0 1 0); positions and normals are in pairs of
       views, 24 vertices each */
    up = 0;
    for (k = 0; k + 24 <= bl / 12; k++) {
        if (f32ok(bin + 12 * k) && ed_get_f32le(bin + 12 * k) > 0.239f &&
            f32ok(bin + 12 * k + 4) &&
            ed_get_f32le(bin + 12 * k + 4) > 0.0099f &&
            k + 24 < bl / 12 && f32ok(bin + 12 * (k + 24) + 4) &&
            ed_get_f32le(bin + 12 * (k + 24) + 4) > 0.999f)
            up++;
    }
    ED_CHECK(up >= 3);
    /* the text form: the same buffer in base64 */
    ed_xm_gltf(&x, 0, &t);
    ED_CHECK(t.s[0] == '{' && t.s[t.n - 1] == '\n');
    u = strstr(t.s, "base64,");
    ok = u != NULL;
    for (u = ok ? u + 7 : u, k = 0, n = 0, v = 0; ok && *u != '"'; u++) {
        if (*u == '=')
            continue;
        i = b64v(*u);
        if (i < 0) {
            ok = 0;
            break;
        }
        v = (v << 6) | (unsigned long)i;
        if (++n % 4 == 0 || u[1] == '=' || u[1] == '"') {
            /* 4 digits: 3 bytes; at the end 2 or 3 digits: 1 or 2 */
            int got = (int)(n % 4 == 0 ? 3 : n % 4 - 1), q;

            if (n % 4 != 0) {
                v <<= 6 * (4 - n % 4);
                n += 4 - n % 4;
            }
            for (q = 0; q < got && ok; q++, k++)
                ok = k < bl && bin[k] == ((v >> (16 - 8 * q)) & 0xFF);
            v = 0;
        }
    }
    ED_CHECK(ok && k == bl);
    ed_sb_free(&b);
    ed_sb_free(&t);
    ed_xm_free(&x);
    ed_md_free(&m);
}

/* unsaved changes: the undo state numbers */
/* STL import: what export wrote comes back as the same solids, the
   triangles of one plane merged into one face */
static void t_stlin(void)
{
    ed_model m, m2;
    ed_xmesh x;
    ed_sbuf b;
    ed_sreport r;
    double *tri;
    char err[200];
    long nt;
    int ascii, nf, k;
    ed_h f;

    for (ascii = 0; ascii < 2; ascii++) {
        ed_md_init(&m);
        box(&m, 0, 20, 20, 20);
        circle(&m, P(60, 10, 0), 10, 24);
        f = first(m.as, ED_GF);
        for (f = (ed_h)ED_GN(m.as, ED_GF) - 1; f > 0; f--)
            if (ed_g_alive(m.as, ED_GF, f) &&
                fabs(ED_GFP(m.as, f)->pl.n.z) > 0.5 &&
                ED_GFP(m.as, f)->l != 0 &&
                ed_g_fhas(m.as, f, P(60, 10, 0)))
                break;
        ED_CHECK(f != 0);
        ED_CHECK(ed_md_pushpull(&m, f, ED_GFP(m.as, f)->pl.n.z > 0 ? 10 :
                                -10, 0, NULL, NULL) == ED_G_OK);
        ed_xm_build(&x, &m);
        ed_sb_init(&b);
        ed_xm_stl(&x, ascii, &b);
        nt = ed_stl_parse(b.s, b.n, &tri, err, sizeof err);
        ED_CHECK(nt == x.nt);
        ed_md_init(&m2);
        ED_CHECK(ed_md_import_tris(&m2, tri, nt, 1, 0, &nf) == ED_G_OK);
        /* 6 box faces, 26 of the cylinder; its 24 side edges soft */
        ED_CHECK(nf == 32);
        ED_CHECK(ed_g_count(&m2.s, ED_GI) == 1 && m2.nsel == 1);
        k = (int)ED_GIP(&m2.s, first(&m2.s, ED_GI))->def;
        ED_CHECK(ed_g_validate(m2.sets[k], err, sizeof err) == 0);
        ed_sd_check(m2.sets[k], &r);
        ED_CHECK(r.n == 0 && r.shells == 2);
        {
            ed_eset *is = m2.sets[k];
            int i2, ns = 0;

            for (i2 = 1; i2 < ED_GN(is, ED_GE); i2++)
                if (ed_g_alive(is, ED_GE, (ed_h)i2) &&
                    (ED_GEP(is, i2)->fl & ED_E_SOFT))
                    ns++;
            ED_CHECK(ns == 24);
        }
        ED_CHECK_NEAR(r.vol, 8000.0 + 10.0 * 12.0 * 100.0 *
                      sin(2.0 * 3.141592653589793 / 24.0), 1e-3);
        ed_sd_free(&r);
        /* undo: nothing */
        ed_md_undo(&m2);
        ED_CHECK(ed_g_count(&m2.s, ED_GI) == 0);
        /* without the merge: the triangles */
        ED_CHECK(ed_md_import_tris(&m2, tri, nt, 0, 0, &nf) == ED_G_OK);
        ED_CHECK(nf == x.nt);
        ed_free(tri);
        ed_md_free(&m2);
        ed_md_free(&m);
        ed_xm_free(&x);
        ed_sb_free(&b);
    }
    /* not STL; a bad number; a NaN corner drops its triangle */
    ED_CHECK(ed_stl_parse("hello", 5, &tri, err, sizeof err) == -1 &&
             strstr(err, "not an STL") != NULL);
    {
        static const char t1[] = "solid x\n facet normal 0 0 1\n"
            " outer loop\n vertex 0 0 zz\n";

        ED_CHECK(ed_stl_parse(t1, sizeof t1 - 1, &tri, err, sizeof err)
                 == -1 && strstr(err, "zz") != NULL);
    }
    {
        static const char t2[] = "solid t\n"
            "vertex 0 0 0 vertex 10 0 0 vertex 0 10 0\n"
            "vertex 0 0 0 vertex nan 0 0 vertex 0 10 0\n"
            "vertex 0 0 0 vertex 1 -INF 0 vertex 0 10 0\n"
            "vertex 0 0 0 vertex 1 0 1e300 vertex 0 10 0\n"
            "endsolid t\n";

        nt = ed_stl_parse(t2, sizeof t2 - 1, &tri, err, sizeof err);
        ED_CHECK(nt == 1);
        ed_free(tri);
    }
    /* binary: 84 + 50 n bytes, even when the header says "solid" */
    {
        ed_u8 bin[84 + 50];
        int i;

        memset(bin, 0, sizeof bin);
        memcpy(bin, "solid binary", 12);
        ed_put_u32le(bin + 80, 1);
        for (i = 0; i < 9; i++)
            ed_put_f32le(bin + 84 + 12 + i * 4, i == 3 || i == 7 ?
                         5.0f : 0.0f);
        nt = ed_stl_parse((const char *)bin, sizeof bin, &tri, err,
                          sizeof err);
        ED_CHECK(nt == 1 && tri[3] == 5.0 && tri[7] == 5.0);
        ed_free(tri);
        ed_md_init(&m);
        nt = ed_stl_parse((const char *)bin, sizeof bin, &tri, err,
                          sizeof err);
        /* the triangle 0,0,0 5,0,0 0,5,0: one face */
        ED_CHECK(ed_md_import_tris(&m, tri, nt, 1, 0, &nf) == ED_G_OK &&
                 nf == 1);
        ed_free(tri);
        ed_md_free(&m);
    }
    /* two triangles whose edges cross: refused as faces, taken as a
       mesh; the mesh is saved and read back as one */
    {
        static const double t3[18] = {
            0, 0, 0, 10, 0, 0, 0, 10, 0,
            -2, 2, 0, 6, -2, 0, 6, 6, 0
        };
        ed_model m2;
        ed_etdinfo inf;
        ed_camera cam;
        int k, i, n = 0;

        ed_md_init(&m);
        ED_CHECK(ed_md_import_tris(&m, t3, 2, 1, 0, &nf) == ED_G_FAIL);
        ED_CHECK(ed_g_count(&m.s, ED_GI) == 0);
        ED_CHECK(ed_md_import_tris(&m, t3, 2, 0, 1, &nf) == ED_G_OK &&
                 nf == 2);
        k = (int)ED_GIP(&m.s, first(&m.s, ED_GI))->def;
        ED_CHECK(m.sets[k]->mesh == 1);
        ED_CHECK(ed_g_validate(m.sets[k], err, sizeof err) == 0);
        /* the model's own set stays checked */
        ED_CHECK(m.s.mesh == 0);
        memset(&cam, 0, sizeof cam);
        cam.dist = 100.0;
        cam.fov = 0.6;
        ed_sb_init(&b);
        ed_etd_write(&m, &cam, &b);
        ED_CHECK(strstr(b.s, "\nmesh\n") != NULL);
        /* format 2 with a mesh, so older versions refuse it */
        ED_CHECK(strncmp(b.s, "ETCHDOWN 2\n", 11) == 0);
        ed_md_init(&m2);
        ED_CHECK(ed_etd_read(&m2, b.s, b.n, &inf));
        for (i = 0; i < m2.nsets; i++)
            n += m2.sets[i]->mesh;
        ED_CHECK(n == 1);
        ed_md_free(&m2);
        /* without a mesh: format 1, as before */
        ed_md_undo(&m);
        ed_sb_free(&b);
        ed_sb_init(&b);
        ed_etd_write(&m, &cam, &b);
        ED_CHECK(strncmp(b.s, "ETCHDOWN 1\n", 11) == 0);
        /* "mesh" takes nothing more */
        ed_md_init(&m2);
        ED_CHECK(!ed_etd_read(&m2, "etchdown 1\nmesh x\n", 18, &inf) &&
                 inf.err[0] != '\0');
        ed_md_free(&m2);
        ed_sb_free(&b);
        ed_md_free(&m);
    }
}

static void t_state(void)
{
    ed_model m;
    ed_gres r;
    long s0, s1, s2, s3;

    ed_md_init(&m);
    ed_md_new(&m);
    s0 = ed_un_state(&m.un);
    ed_md_line(&m, P(0, 0, 0), P(10, 0, 0), NULL, &r);
    s1 = ed_un_state(&m.un);
    ED_CHECK(s1 != s0);
    ed_md_undo(&m);
    ED_CHECK(ed_un_state(&m.un) == s0);    /* back to the saved state */
    ed_md_redo(&m);
    ED_CHECK(ed_un_state(&m.un) == s1);
    ed_md_undo(&m);
    ed_md_line(&m, P(0, 0, 0), P(0, 10, 0), NULL, &r);
    s2 = ed_un_state(&m.un);
    ED_CHECK(s2 != s0 && s2 != s1);
    ed_md_new(&m);
    s3 = ed_un_state(&m.un);
    ED_CHECK(s3 != s0 && s3 != s1 && s3 != s2);
    /* the oldest steps dropped: all undone is the state after them */
    m.un.maxops = 2;
    ed_md_line(&m, P(0, 0, 0), P(10, 0, 0), NULL, &r);
    s1 = ed_un_state(&m.un);
    ed_md_line(&m, P(0, 0, 0), P(0, 10, 0), NULL, &r);
    ed_md_line(&m, P(0, 0, 0), P(0, 0, 10), NULL, &r);
    while (ed_md_undo(&m))
        ;
    ED_CHECK(ed_un_state(&m.un) == s1);
    ed_md_free(&m);
}

/* ---- the autosave ---------------------------------------------------- */

static void t_autosave(void)
{
    ed_model m, r;
    ed_asfound f;
    ed_etdinfo inf;
    ed_sbuf d0, d1;
    char dir[64], gone[1024], mine[1024], *data;
    size_t len;

    ed_md_init(&m);
    ed_md_init(&r);
    ed_sb_init(&d0);
    ed_sb_init(&d1);
    box(&m, 0, 10, 20, 30);
    ed_snprintf(dir, sizeof dir, "/tmp/edas%ld", ed_pid() % 100000L);
    ED_CHECK(ed_dir_make(dir) && ed_dir_make(dir));
    ED_CHECK(!ed_as_find(dir, &f));                 /* empty */
    /* one of this process (still running): not offered */
    ed_as_file(dir, ed_pid(), mine, sizeof mine);
    ED_CHECK(ed_as_write(&m, NULL, "/x/mine.etd", mine, NULL, 0));
    ED_CHECK(!ed_as_find(dir, &f));
    /* one of a process that is gone: offered, with its model's name */
    ed_as_file(dir, 99999999L, gone, sizeof gone);
    ED_CHECK(ed_as_write(&m, NULL, "/x/my bracket.etd", gone, NULL, 0));
    ED_CHECK(ed_as_find(dir, &f));
    ED_CHECK_STR(f.file, gone);
    ED_CHECK_STR(f.path, "/x/my bracket.etd");
    ED_CHECK(f.when > 0);
    /* it opens as the model it was */
    ED_CHECK(ed_file_read(f.file, &data, &len, NULL, 0));
    ED_CHECK(ed_etd_read(&r, data, len, &inf) && inf.skipped == 0);
    ed_free(data);
    ed_md_dump(&m, &d0);
    ed_md_dump(&r, &d1);
    ED_CHECK(strcmp(d0.s, d1.s) == 0);
    /* untitled */
    ED_CHECK(ed_as_write(&m, NULL, "", gone, NULL, 0));
    ED_CHECK(ed_as_find(dir, &f) && f.path[0] == '\0');
    /* not ours: other names in the folder */
    remove(gone);
    ED_CHECK(ed_file_write(gone, "hello\n", 6, NULL, 0));
    ED_CHECK(!ed_as_find(dir, &f));
    remove(gone);
    remove(mine);
    rmdir(dir);
    ED_CHECK(!ed_file_exists(dir));
    ed_sb_free(&d0);
    ed_sb_free(&d1);
    ed_md_free(&m);
    ed_md_free(&r);
}

/* printer profiles: the list, and the model's printer in its file */
static void t_printer(void)
{
    ed_printer p[4];
    ed_model m;
    ed_sbuf b, b2;
    ed_etdinfo inf;
    int n, bad;

    n = ed_pr_parse("Generic: 220 x 220 x 250;  Prusa MK4 : 250x210x220 ;"
                    " ; no colon 1 x 2 x 3; Zero: 0 x 1 x 1;"
                    "Bambu Lab X1, P1: 256 x 256 x 256;Big: 1 x 1 x 99999;"
                    "Extra: 1 x 2 x 3 x 4", p, 4, &bad);
    ED_CHECK(n == 3 && bad == 4);
    ED_CHECK(strcmp(p[0].name, "Generic") == 0 && p[0].bed.x == 220.0 &&
             p[0].bed.z == 250.0);
    ED_CHECK(strcmp(p[1].name, "Prusa MK4") == 0 && p[1].bed.y == 210.0);
    ED_CHECK(strcmp(p[2].name, "Bambu Lab X1, P1") == 0);
    ED_CHECK(ed_pr_find(p, n, "Prusa MK4", ed_v3_make(250, 210, 220)) == 1);
    ED_CHECK(ed_pr_find(p, n, "Prusa MK4", ed_v3_make(250, 210, 221)) == -1);
    ED_CHECK(ed_pr_parse(NULL, p, 4, &bad) == 0 && bad == 0);
    ED_CHECK(ed_pr_parse("A: 1 x 1 x 1; B: 2 x 2 x 2; C: 3 x 3 x 3", p, 2,
                         &bad) == 2 && bad == 1);

    /* the model's printer: written, read back, gone after New */
    ed_md_init(&m);
    ed_sb_init(&b);
    ed_sb_init(&b2);
    m.bed = ed_v3_make(250.0, 210.0, 220.0);
    ed_strlcpy(m.bedname, "Prusa  MK4", sizeof m.bedname);
    ed_etd_write(&m, NULL, &b);
    ED_CHECK(strstr(b.s, "\nprinter 250 210 220 Prusa  MK4\n") != NULL);
    ed_md_new(&m);
    ED_CHECK(m.bed.x == 0.0 && m.bedname[0] == '\0');
    ED_CHECK(ed_etd_read(&m, b.s, b.n, &inf));
    ED_CHECK(m.bed.x == 250.0 && m.bed.y == 210.0 && m.bed.z == 220.0);
    ED_CHECK(strcmp(m.bedname, "Prusa MK4") == 0);  /* one space */
    ed_etd_write(&m, NULL, &b2);
    ED_CHECK(strstr(b2.s, "\nprinter 250 210 220 Prusa MK4\n") != NULL);
    /* no name; no printer: no line */
    m.bedname[0] = '\0';
    ed_sb_free(&b2);
    ed_sb_init(&b2);
    ed_etd_write(&m, NULL, &b2);
    ED_CHECK(strstr(b2.s, "\nprinter 250 210 220\n") != NULL);
    ed_md_new(&m);
    ed_sb_free(&b2);
    ed_sb_init(&b2);
    ed_etd_write(&m, NULL, &b2);
    ED_CHECK(strstr(b2.s, "printer") == NULL);
    {
        static const char t1[] = "ETCHDOWN 1\nprinter 1 2\n";
        static const char t2[] = "ETCHDOWN 1\nprinter 0 2 3\n";

        ED_CHECK(!ed_etd_read(&m, t1, sizeof t1 - 1, &inf));
        ED_CHECK(!ed_etd_read(&m, t2, sizeof t2 - 1, &inf));
    }
    ed_sb_free(&b);
    ed_sb_free(&b2);
    ed_md_free(&m);
}


/* ---- inflate, ZIP members, OBJ and 3MF in --------------------------- */

/* deflate data from zlib: a stored block, the fixed codes, codes of the
   block's own */
/* stored: 65 bytes */
static const unsigned char z_stored[] = {
    1, 60, 0, 195, 255, 69, 116, 99, 104, 68, 111, 119, 110, 32, 48, 58,
    32, 112, 117, 115, 104, 44, 32, 112, 117, 108, 108, 44, 32, 112, 117,
    115, 104, 44, 32, 112, 117, 108, 108, 46, 32, 69, 116, 99, 104, 68,
    111, 119, 110, 32, 55, 58, 32, 112, 117, 115, 104, 44, 32, 112, 117,
    108, 108, 44, 32
};

/* fixed: 33 bytes */
static const unsigned char z_fixed[] = {
    115, 45, 73, 206, 112, 201, 47, 207, 83, 48, 176, 82, 40, 40, 45, 206,
    208, 1, 146, 57, 57, 58, 72, 108, 61, 5, 87, 152, 26, 115, 84, 53, 0
};

/* dynamic: 406 bytes */
static const unsigned char z_dynamic[] = {
    21, 82, 91, 18, 4, 17, 12, 188, 138, 171, 117, 76, 35, 30, 19, 12,
    247, 223, 172, 159, 148, 84, 209, 79, 52, 82, 176, 139, 144, 40, 231,
    0, 133, 55, 232, 23, 228, 225, 67, 189, 36, 59, 199, 241, 145, 229,
    50, 32, 46, 225, 122, 252, 5, 67, 83, 210, 98, 21, 116, 54, 32, 62,
    34, 117, 223, 123, 66, 13, 54, 70, 234, 248, 172, 84, 85, 197, 181,
    186, 166, 131, 156, 125, 119, 120, 79, 37, 151, 223, 196, 42, 91, 4,
    100, 86, 219, 104, 219, 16, 4, 130, 182, 98, 58, 236, 112, 172, 168,
    182, 35, 53, 25, 135, 150, 112, 29, 33, 135, 78, 134, 151, 70, 147,
    51, 83, 52, 106, 196, 251, 30, 148, 158, 71, 90, 85, 90, 187, 112,
    142, 61, 5, 31, 98, 174, 233, 220, 32, 66, 40, 227, 138, 218, 175,
    100, 95, 58, 39, 41, 119, 5, 87, 253, 65, 247, 241, 143, 96, 56, 185,
    169, 40, 63, 188, 146, 117, 110, 124, 95, 8, 180, 171, 209, 13, 226,
    236, 168, 123, 210, 148, 62, 225, 63, 140, 33, 22, 144, 71, 11, 151,
    9, 18, 67, 7, 241, 194, 183, 206, 173, 234, 131, 178, 102, 107, 102,
    186, 140, 243, 184, 95, 40, 213, 121, 92, 182, 42, 86, 72, 103, 40,
    146, 153, 74, 80, 113, 149, 97, 61, 189, 59, 186, 189, 224, 247, 9,
    243, 40, 198, 214, 208, 33, 195, 218, 254, 63, 124, 187, 194, 92, 16,
    245, 177, 193, 191, 10, 151, 130, 157, 63, 141, 38, 87, 2, 222, 204,
    200, 75, 153, 206, 209, 149, 43, 239, 158, 175, 179, 239, 243, 209,
    32, 182, 214, 30, 206, 49, 202, 29, 121, 212, 41, 11, 169, 125, 7, 17,
    92, 184, 240, 244, 255, 86, 108, 79, 193, 171, 128, 81, 224, 153, 80,
    130, 81, 82, 40, 239, 12, 132, 48, 200, 117, 50, 223, 243, 78, 152,
    241, 166, 182, 60, 74, 5, 220, 167, 152, 44, 232, 134, 162, 153, 239,
    32, 58, 217, 243, 19, 185, 178, 56, 87, 120, 25, 50, 243, 174, 196,
    100, 106, 185, 242, 52, 135, 204, 90, 243, 3, 63, 196, 243, 119, 207,
    35, 145, 239, 223, 171, 37, 47, 224, 53, 131, 37, 65, 244, 178, 120,
    62, 228, 120, 146, 152, 55, 224, 120, 208, 240, 212, 243, 15
};

/* what z_stored and z_fixed hold (60 bytes of it), and z_dynamic */
static void plain(char *a, char *b)
{
    static const char abc[] = "aaaaaabbbcdeeeeeefghiijkl mnoo pqrstu";
    unsigned long x = 1;
    int i;

    a[0] = '\0';
    for (i = 0; i < 4; i++)
        sprintf(a + strlen(a), "EtchDown %d: push, pull, push, pull. ",
                i * 7 % 13);
    for (i = 0; i < 700; i++) {
        x = (x * 1103515245UL + 12345UL) & 0x7fffffffUL;
        b[i] = abc[(x >> 16) % 37];
    }
}

static void t_inflate(void)
{
    char a[200], b[700];
    ed_u8 out[800];
    long n;

    plain(a, b);
    n = ed_inflate(z_stored, sizeof z_stored, out, sizeof out);
    ED_CHECK(n == 60 && memcmp(out, a, 60) == 0);
    n = ed_inflate(z_fixed, sizeof z_fixed, out, sizeof out);
    ED_CHECK(n == 60 && memcmp(out, a, 60) == 0);
    n = ed_inflate(z_dynamic, sizeof z_dynamic, out, sizeof out);
    ED_CHECK(n == 700 && memcmp(out, b, 700) == 0);
    /* no room, cut short, not deflate data: refused, nothing past cap */
    out[59] = 0x55;
    ED_CHECK(ed_inflate(z_fixed, sizeof z_fixed, out, 59) == -1);
    ED_CHECK(out[59] == 0x55);
    ED_CHECK(ed_inflate(z_dynamic, sizeof z_dynamic - 20, out,
                        sizeof out) == -1);
    ED_CHECK(ed_inflate(z_dynamic, 3, out, sizeof out) == -1);
    ED_CHECK(ed_inflate((const ed_u8 *)"\007\377\377", 3, out,
                        sizeof out) == -1);
    ED_CHECK(ed_inflate(z_fixed, 0, out, sizeof out) == -1);
}

static void t_zipget(void)
{
    ed_zip z;
    ed_sbuf b;
    char *o, err[200], nm[40];
    size_t n;

    ed_sb_init(&b);
    ed_zip_begin(&z, &b);
    ed_zip_add(&z, "3D/3dmodel.model", "<model/>", 8);
    ed_zip_add(&z, "empty", "", 0);
    ed_zip_end(&z);
    ED_CHECK(ed_zip_get(b.s, b.n, "/3d/3DMODEL.model", &o, &n, err,
                        sizeof err) && n == 8 &&
             strcmp(o, "<model/>") == 0);
    ed_free(o);
    ED_CHECK(ed_zip_get(b.s, b.n, "empty", &o, &n, err, sizeof err) &&
             n == 0);
    ed_free(o);
    ED_CHECK(!ed_zip_get(b.s, b.n, "nope", &o, &n, err, sizeof err) &&
             o == NULL && err[0] != '\0');
    ED_CHECK(ed_zip_name(b.s, b.n, 1, nm, sizeof nm) &&
             strcmp(nm, "empty") == 0);
    ED_CHECK(!ed_zip_name(b.s, b.n, 2, nm, sizeof nm));
    /* a byte of the data changed: the CRC tells; half a file: refused */
    b.s[30 + 16 + 2] ^= 1;
    ED_CHECK(!ed_zip_get(b.s, b.n, "3D/3dmodel.model", &o, &n, err,
                         sizeof err));
    ED_CHECK(!ed_zip_get(b.s, b.n / 2, "empty", &o, &n, err, sizeof err));
    ED_CHECK(!ed_zip_get("PK", 2, "empty", &o, &n, err, sizeof err));
    ed_sb_free(&b);
}

/* twice the area of the triangles, summed (they lie in a z plane) */
static double area2(const double *t, long n)
{
    double a = 0.0;
    long i;

    for (i = 0; i < n; i++, t += 9)
        a += fabs((t[3] - t[0]) * (t[7] - t[1]) -
                  (t[6] - t[0]) * (t[4] - t[1]));
    return a;
}

static void t_objin(void)
{
    /* an L (a notch: no fan from its first corner is right), corners
       as v/vt/vn and from the end; then a triangle */
    static const char obj[] =
        "# test\n"
        "o L\r\n"
        "v 0 0 0\nv 2 0 0\nv 2 1 0\nv 1 1 0\nv 1 2 0\nv 0 2 0\n"
        "vn 0 0 1\n"
        "f 3/1/1 4/2/1 5//1 6 1 2\n"
        "v 5 0 0\nv 6 0 0\nv 5 1 0\n"
        "f -3 -2 -1\n";
    static const char bad1[] = "v 0 0 0\nv 1 0 0\nv 0 1 0\nf 1 2 9\n";
    static const char bad2[] = "v 0 zero 0\n";
    static const char yup[] = "v 1 2 3\nv 4 5 6\nv 7 8 10\nf 1 2 3\n";
    double *tri;
    char err[200];
    long n;
    int i;

    n = ed_obj_parse(obj, sizeof obj - 1, 1.0, 0, &tri, err, sizeof err);
    ED_CHECK(n == 5);
    ED_CHECK_NEAR(area2(tri, 4), 6.0, 1e-12);    /* the L: area 3 */
    ED_CHECK_NEAR(area2(tri + 36, 1), 1.0, 1e-12);
    for (i = 0; i < 4; i++)                     /* each turns as the L */
        ED_CHECK((tri[9 * i + 3] - tri[9 * i]) *
                 (tri[9 * i + 7] - tri[9 * i + 1]) -
                 (tri[9 * i + 6] - tri[9 * i]) *
                 (tri[9 * i + 4] - tri[9 * i + 1]) > 0.0);
    ed_free(tri);
    /* 10 mm a unit, Y up: (x, y, z) is (10 x, -10 z, 10 y) */
    n = ed_obj_parse(yup, sizeof yup - 1, 10.0, 1, &tri, err, sizeof err);
    ED_CHECK(n == 1);
    ED_CHECK_NEAR(tri[0], 10.0, 1e-12);
    ED_CHECK_NEAR(tri[1], -30.0, 1e-12);
    ED_CHECK_NEAR(tri[2], 20.0, 1e-12);
    ED_CHECK_NEAR(tri[7], -100.0, 1e-12);
    ed_free(tri);
    ED_CHECK(ed_obj_parse(bad1, sizeof bad1 - 1, 1.0, 0, &tri, err,
                          sizeof err) == -1 && err[0] != '\0');
    ED_CHECK(ed_obj_parse(bad2, sizeof bad2 - 1, 1.0, 0, &tri, err,
                          sizeof err) == -1);
    ED_CHECK(ed_obj_parse("hello\n", 6, 1.0, 0, &tri, err,
                          sizeof err) == -1);
    ED_CHECK(ed_mesh_kind("PK\003\004", 4, "a.stl") == ED_MK_3MF);
    ED_CHECK(ed_mesh_kind("v 0 0 0", 7, "A.OBJ") == ED_MK_OBJ);
    ED_CHECK(ed_mesh_kind("solid", 5, "a.stl") == ED_MK_STL);
}

/* Files that are damaged: bytes changed, the end cut off.  Whatever
   the readers say, they must come back (no reads past the data). */
static void t_damaged(void)
{
    static const char obj[] =
        "o box\nv 0 0 0\nv 1 0 0\nv 1 1 0\nv 0 1 0\nv 0.5 0.5 1\n"
        "f 1 2 3 4\nf 1/1 2/2 5/3\nf -1 -2 -3\n";
    ed_model m;
    ed_xmesh x;
    ed_sbuf b;
    double *tri;
    char err[200], *buf;
    ed_u8 out[900], z[420];
    unsigned long r = 7;
    size_t n, k;
    long nt;
    int i, j;

    ed_md_init(&m);
    box(&m, 0, 20, 20, 20);
    ed_xm_build(&x, &m);
    ed_sb_init(&b);
    ed_xm_3mf(&x, &b);
    buf = (char *)ed_malloc(b.n + 1);
    for (i = 0; i < 3000; i++) {
        memcpy(buf, b.s, b.n);
        n = b.n;
        for (j = 0; j < 1 + i % 4; j++) {
            r = (r * 1103515245UL + 12345UL) & 0x7fffffffUL;
            k = (size_t)(r >> 8) % n;
            buf[k] = (char)(buf[k] ^ (1 << (r & 7)));
        }
        if (i % 5 == 0) {
            r = (r * 1103515245UL + 12345UL) & 0x7fffffffUL;
            n = (size_t)(r >> 8) % (n + 1);
        }
        nt = ed_3mf_parse(buf, n, &tri, err, sizeof err);
        if (nt >= 0)
            ed_free(tri);
        /* the model part alone, as XML that may be broken */
        nt = ed_mesh_parse(buf + n / 3, n - n / 3, "a.3mf", 1.0, 0, &tri,
                           err, sizeof err);
        if (nt >= 0)
            ed_free(tri);
    }
    ed_free(buf);
    for (i = 0; i < 3000; i++) {
        memcpy(z, z_dynamic, sizeof z_dynamic);
        n = sizeof z_dynamic;
        r = (r * 1103515245UL + 12345UL) & 0x7fffffffUL;
        k = (size_t)(r >> 8) % n;
        z[k] = (ed_u8)(z[k] ^ (1 << (r & 7)));
        if (i % 3 == 0)
            n = (size_t)(r >> 12) % (n + 1);
        ED_CHECK(ed_inflate(z, n, out, sizeof out) <= (long)sizeof out);
    }
    buf = (char *)ed_malloc(sizeof obj);
    for (i = 0; i < 3000; i++) {
        memcpy(buf, obj, sizeof obj);
        n = sizeof obj - 1;
        r = (r * 1103515245UL + 12345UL) & 0x7fffffffUL;
        k = (size_t)(r >> 8) % n;
        buf[k] = (char)(buf[k] ^ (1 << (r & 7)));
        if (i % 3 == 0)
            n = (size_t)(r >> 12) % (n + 1);
        nt = ed_obj_parse(buf, n, 1.0, i & 1, &tri, err, sizeof err);
        if (nt >= 0)
            ed_free(tri);
    }
    ed_free(buf);
    ed_sb_free(&b);
    ed_xm_free(&x);
    ed_md_free(&m);
    ED_CHECK(1);
}

/* 3MF: what the export wrote comes back, triangle for triangle */
static void t_3mfin(void)
{
    ed_model m;
    ed_xmesh x;
    ed_sbuf b;
    double *tri;
    char err[200];
    long nt;

    ed_md_init(&m);
    box(&m, 0, 20, 20, 20);
    ed_xm_build(&x, &m);
    ed_sb_init(&b);
    ed_xm_3mf(&x, &b);
    nt = ed_3mf_parse(b.s, b.n, &tri, err, sizeof err);
    ED_CHECK(nt == x.nt && nt == 12);
    ed_free(tri);
    ED_CHECK(ed_mesh_parse(b.s, b.n, "x.stl", 1.0, 0, &tri, err,
                           sizeof err) == 12);
    ed_free(tri);
    /* cut short: no central directory */
    ED_CHECK(ed_3mf_parse(b.s, b.n - 30, &tri, err, sizeof err) == -1 &&
             err[0] != '\0');
    ed_sb_free(&b);
    ed_xm_free(&x);
    ed_md_free(&m);
}

void t_io(void)
{
    t_printer();
    t_num();
    t_state();
    t_roundtrip();
    t_unused_sets();
    t_bad();
    t_lenient();
    t_tri();
    t_stl();
    t_3mf();
    t_gltf();
    t_stlin();
    t_inflate();
    t_zipget();
    t_objin();
    t_3mfin();
    t_damaged();
    t_autosave();
}
