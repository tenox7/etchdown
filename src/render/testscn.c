/* testscn.c - procedural test scenes: cube, stairs and stress; the
   demo scenes are in demoscn.c. */
#include <math.h>
#include <string.h>
#include "port/ed_port.h"
#include "geom/gops.h"
#include "render/testscn.h"
#include "render/demoscn.h"

/* the plain ones first: ED_TS_PLAIN of them */
const char *const ed_ts_names[] = {
    "cube", "stairs", "stress", "house", "village", "castle", "chess",
    "vase", "gears", "shuttle",
#ifdef ED_SGI_LOGO
    "sgi",                      /* IRIX builds only (ed_port.h) */
#endif
    NULL
};
#define ED_TS_PLAIN 3

static ed_v3 V(double x, double y, double z)
{
    return ed_v3_make(x, y, z);
}

static void face4(ed_eset *s, ed_v3 a, ed_v3 b, ed_v3 c, ed_v3 d, ed_v3 n)
{
    ed_v3 p[4];

    p[0] = a;
    p[1] = b;
    p[2] = c;
    p[3] = d;
    ed_g_addface(s, p, 4, n);
}

static void box(ed_eset *s, ed_v3 lo, ed_v3 hi)
{
    double x0 = lo.x, y0 = lo.y, z0 = lo.z, x1 = hi.x, y1 = hi.y, z1 = hi.z;

    face4(s, V(x0, y0, z0), V(x1, y0, z0), V(x1, y1, z0), V(x0, y1, z0),
         V(0, 0, -1));
    face4(s, V(x0, y0, z1), V(x1, y0, z1), V(x1, y1, z1), V(x0, y1, z1),
         V(0, 0, 1));
    face4(s, V(x0, y0, z0), V(x1, y0, z0), V(x1, y0, z1), V(x0, y0, z1),
         V(0, -1, 0));
    face4(s, V(x0, y1, z0), V(x1, y1, z0), V(x1, y1, z1), V(x0, y1, z1),
         V(0, 1, 0));
    face4(s, V(x0, y0, z0), V(x0, y1, z0), V(x0, y1, z1), V(x0, y0, z1),
         V(-1, 0, 0));
    face4(s, V(x1, y0, z0), V(x1, y1, z0), V(x1, y1, z1), V(x1, y0, z1),
         V(1, 0, 0));
}

static void cyl(ed_eset *s, ed_v3 base, double r, double h, int sides)
{
    ed_v3 bot[64], top[64];
    double a, m;
    int i, j;

    if (sides > 64)
        sides = 64;
    for (i = 0; i < sides; i++) {
        a = 2.0 * ED_PI * i / sides;
        bot[i] = V(base.x + r * cos(a), base.y + r * sin(a), base.z);
        top[i] = V(base.x + r * cos(a), base.y + r * sin(a), base.z + h);
    }
    ed_g_addface(s, bot, sides, V(0, 0, -1));
    ed_g_addface(s, top, sides, V(0, 0, 1));
    for (i = 0; i < sides; i++) {
        j = (i + 1) % sides;
        m = 2.0 * ED_PI * (i + 0.5) / sides;
        face4(s, bot[i], bot[j], top[j], top[i], V(cos(m), sin(m), 0));
    }
}

/* Profile yz[0..2n-1] (y, z pairs) in the plane x = x0, extruded to x1. */
static void prism(ed_eset *s, const double *yz, int n, double x0, double x1)
{
    ed_v3 e0[64], e1[64];
    double area = 0.0, dy, dz, sg;
    int i, j;

    for (i = 0; i < n && i < 64; i++) {
        j = (i + 1) % n;
        area += yz[2 * i] * yz[2 * j + 1] - yz[2 * j] * yz[2 * i + 1];
        e0[i] = V(x0, yz[2 * i], yz[2 * i + 1]);
        e1[i] = V(x1, yz[2 * i], yz[2 * i + 1]);
    }
    sg = area > 0.0 ? 1.0 : -1.0;       /* counterclockwise in (y, z)? */
    ed_g_addface(s, e0, n, V(-1, 0, 0));
    ed_g_addface(s, e1, n, V(1, 0, 0));
    for (i = 0; i < n; i++) {
        j = (i + 1) % n;
        dy = yz[2 * j] - yz[2 * i];
        dz = yz[2 * j + 1] - yz[2 * i + 1];
        face4(s, e0[i], e0[j], e1[j], e1[i], V(0, sg * dz, -sg * dy));
    }
}

static void cube(ed_eset *s)
{
    box(s, V(0, 0, 0), V(1000, 1000, 1000));
}

/* A solid flight of 12 steps (rise 175, going 280, 1 m wide) going up
   along green: one profile extruded along red, like a push/pull. */
static void stairs(ed_eset *s)
{
    enum { STEPS = 12 };
    double yz[2 * (2 * STEPS + 2)], rise = 175.0, go = 280.0;
    int i, n = 0;

    yz[n++] = 0.0;
    yz[n++] = 0.0;
    for (i = 0; i < STEPS; i++) {
        yz[n++] = i * go;
        yz[n++] = (i + 1) * rise;
        yz[n++] = (i + 1) * go;
        yz[n++] = (i + 1) * rise;
    }
    yz[n++] = STEPS * go;
    yz[n++] = 0.0;
    prism(s, yz, n / 2, 0.0, 1000.0);
}

/* About 5,000 edges: a 13 x 12 grid, one cell in three a 24-sided
   cylinder, the rest boxes of varied height.  The heights come from a
   32-bit LCG, so every platform builds the same scene. */
static void stress(ed_eset *s)
{
    ed_u32 seed = 1;
    double x, y, h;
    int i, j;

    for (i = 0; i < 13; i++)
        for (j = 0; j < 12; j++) {
            seed = (ed_u32)(seed * 1103515245UL + 12345UL);
            h = 400.0 + (double)((seed >> 16) % 2600);
            x = i * 1000.0;
            y = j * 1000.0;
            if ((i + j) % 3 == 0)
                cyl(s, V(x + 400.0, y + 400.0, 0.0), 300.0, h, 24);
            else
                box(s, V(x + 100.0, y + 100.0, 0.0),
                    V(x + 700.0, y + 700.0, h));
        }
}

int ed_ts_build(ed_eset *s, const char *name)
{
    ed_g_clear(s);
    if (name == NULL || strcmp(name, "cube") == 0)
        cube(s);
    else if (strcmp(name, "stairs") == 0)
        stairs(s);
    else if (strcmp(name, "stress") == 0)
        stress(s);
    else
        return 0;
    return 1;
}

int ed_ts_model(ed_model *m, const char *name)
{
    int i;

    ed_md_new(m);
    for (i = 0; i < ED_TS_PLAIN; i++)
        if (name != NULL && strcmp(name, ed_ts_names[i]) == 0)
            return ed_ts_build(&m->s, name);
    return name != NULL && ed_ds_build(m, name);
}

void ed_ts_list(char *buf, size_t n)
{
    size_t at = 0;
    int i;

    buf[0] = '\0';
    for (i = 0; ed_ts_names[i] != NULL && at < n; i++) {
        ed_snprintf(buf + at, n - at, "%s%s", i == 0 ? "" :
                    ed_ts_names[i + 1] != NULL ? ", " : " or ",
                    ed_ts_names[i]);
        at += strlen(buf + at);
    }
}
