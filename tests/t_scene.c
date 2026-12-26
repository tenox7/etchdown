/* t_scene.c - tests for the test scenes, the model snapshot and the
   scene builder. */
#include <math.h>
#include <stdio.h>
#include <string.h>
#include "ed_test.h"
#include "port/ed_port.h"
#include "geom/gops.h"
#include "geom/solid.h"
#include "render/testscn.h"
#include "render/msnap.h"
#include "render/scene.h"
#include "view/nav.h"

static void t_scenes(void)
{
    ed_eset s;
    double zmax = 0.0;
    int i, out;

    ed_g_init(&s, 0.0);
    ED_CHECK(ed_ts_build(&s, "cube"));
    ED_CHECK(ed_g_count(&s, ED_GV) == 8 && ed_g_count(&s, ED_GE) == 12 &&
             ed_g_count(&s, ED_GF) == 6);
    ED_CHECK(!ed_g_validate(&s, NULL, 0));
    /* every face of the cube looks outward */
    for (out = 0, i = 1; i < ED_GN(&s, ED_GF); i++) {
        ed_v3 n = ED_GFP(&s, i)->pl.n;
        ed_v3 p;

        p = ed_g_pos(&s, ed_g_cfrom(&s, ED_GLP(&s, ED_GFP(&s, i)->l)->c));

        out += ed_v3_dot(n, ed_v3_sub(p, ed_v3_make(500, 500, 500))) > 0.0;
    }
    ED_CHECK(out == 6);

    /* 12 steps: 26 profile points, two profile faces and 26 sides */
    ED_CHECK(ed_ts_build(&s, "stairs"));
    ED_CHECK(ed_g_count(&s, ED_GV) == 52 && ed_g_count(&s, ED_GE) == 78 &&
             ed_g_count(&s, ED_GF) == 28);
    ED_CHECK(!ed_g_validate(&s, NULL, 0));

    /* every platform must build the same stress scene */
    ED_CHECK(ed_ts_build(&s, "stress"));
    ED_CHECK(ed_g_count(&s, ED_GE) == 4992);
    ED_CHECK(ed_g_count(&s, ED_GV) == 3328);
    ED_CHECK(ed_g_count(&s, ED_GF) == 104 * 6 + 52 * 26);
    for (i = 1; i < ED_GN(&s, ED_GV); i++)
        if (ed_g_pos(&s, (ed_h)i).z > zmax)
            zmax = ed_g_pos(&s, (ed_h)i).z;
    ED_CHECK_NEAR(zmax, 2993.0, 1e-9);

    ED_CHECK(!ed_ts_build(&s, "teapot"));
    ED_CHECK(ed_g_count(&s, ED_GE) == 0);
    ed_g_free(&s);
}

static int dash_of(const ed_scene *s, int color)
{
    int i;

    for (i = 0; i < s->nb; i++)
        if (s->b[i].color == color)
            return s->b[i].dash;
    return -1;
}

static void t_builder(void)
{
    ed_model m;
    ed_msnap ms;
    ed_scene s;
    ed_style st;
    ed_camera c;
    ed_bg bg;
    ed_h e, f;
    ed_v3 d;
    double lo, hi, zlo, zhi, t;
    int e1, e2, i, k;

    ed_md_init(&m);
    ed_ms_init(&ms);
    ed_scn_init(&s);
    ed_cam_init(&c);
    ed_cam_update(&c, 800, 600);
    st.axes = 1;
    st.ground = 1;
    st.mono = 0;
    st.bed = 0;
    st.figure = 0;

    /* no mesh: only the six half-axes */
    ed_scn_build(&s, &c, &st, 0, &bg);
    ED_CHECK(s.nb == 6 && s.edges == 0);
    /* the printer bed: its box and grid first, not model edges */
    ed_scn_set_bed(&s, 220, 200, 250);
    st.bed = 1;
    ed_scn_build(&s, &c, &st, 0, &bg);
    ED_CHECK(s.nb == 8 && s.edges == 0);
    /* the 3 edges on the axes are the axes' */
    ED_CHECK(s.b[0].color == ED_COL_BED && s.b[0].ne == 9);
    ED_CHECK(s.b[1].color == ED_COL_BEDGRID && s.b[1].ne == 21 + 19);
    /* each positive axis in two at the bed's corner: the same ends as
       the bed's edge there */
    ED_CHECK(s.b[2].color == ED_COL_RED && s.b[2].ne == 2);
    ED_CHECK(s.b[2].v[s.b[2].e[1]].x == 220.0 &&
             s.b[2].v[s.b[2].e[1]].y == 0.0);
    ED_CHECK(s.b[4].color == ED_COL_GREEN &&
             s.b[4].v[s.b[4].e[1]].y == 200.0);
    /* the bed a little farther from the eye, on the same pixels */
    {
        double a[2], b[2];

        ED_CHECK(ed_v3_dist(s.b[0].v[1], c.eye) >
                 ed_v3_dist(ed_v3_make(220.0, 0.0, 0.0), c.eye));
        ed_cam_project(&c, s.b[0].v[7], &a[0], &a[1]);
        ed_cam_project(&c, ed_v3_make(220.0, 200.0, 250.0), &b[0], &b[1]);
        ED_CHECK(fabs(a[0] - b[0]) < 1e-6 && fabs(a[1] - b[1]) < 1e-6);
    }
    /* no axes: all 12 */
    st.axes = 0;
    ed_scn_build(&s, &c, &st, 0, &bg);
    ED_CHECK(s.b[0].ne == 12);
    st.axes = 1;
    ed_scn_set_bed(&s, 2000, 300, 100);         /* 100 mm lines */
    ed_scn_build(&s, &c, &st, 0, &bg);
    ED_CHECK(s.nb == 8 && s.b[1].ne == 19 + 2);
    st.bed = 0;
    ed_scn_build(&s, &c, &st, 0, &bg);
    ED_CHECK(s.nb == 6);
    ed_scn_set_bed(&s, 0, 0, 0);
    ED_CHECK(bg.ground);
    ED_CHECK(dash_of(&s, ED_COL_GREEN) == ED_DASH_SOLID);

    /* the scale figure: a batch of lines that are not model edges, and
       3 faces; upright on its foot, about 190 mm tall, in the plane of
       the eye's right and blue (Iso, then Top: still upright) */
    st.figure = 1;
    for (k = 0; k < 2; k++) {
        ed_scn_build(&s, &c, &st, 0, &bg);
        ED_CHECK(s.nb == 7 && s.edges == 0 && s.fig.np == 3);
        ED_CHECK(s.b[6].ne == 47 && s.b[6].color == ED_COL_FIGURE);
        lo = hi = 0.0;
        zlo = 1e9;
        zhi = -1e9;
        for (i = 0; i < ED_FIG_NV; i++) {
            d = ed_v3_sub(s.figv[i], ed_v3_make(ED_FIG_X, ED_FIG_Y, 0.0));
            t = ed_v3_dot(d, c.right);
            lo = t < lo ? t : lo;
            hi = t > hi ? t : hi;
            zlo = s.figv[i].z < zlo ? s.figv[i].z : zlo;
            zhi = s.figv[i].z > zhi ? s.figv[i].z : zhi;
            ED_CHECK(fabs(ed_v3_dot(d, ed_v3_cross(c.right,
                                ed_v3_make(0.0, 0.0, 1.0)))) < 1e-9);
        }
        ED_CHECK(hi - lo > 40.0 && hi - lo < 110.0);
        ED_CHECK(fabs(zlo) < 1e-9 && zhi > 170.0 && zhi < 210.0);
        ed_nav_std(&c, ED_VIEW_TOP);
        ed_cam_update(&c, 800, 600);
    }
    ed_cam_init(&c);
    ed_cam_update(&c, 800, 600);
    st.figure = 0;
    ed_scn_build(&s, &c, &st, 0, &bg);
    ED_CHECK(s.nb == 6 && s.fig.np == 0);

    ed_ts_build(&m.s, "stress");
    ed_ms_build(&ms, &m, 0, 0);
    ED_CHECK(ms.mesh.ne == 4992 && ms.mesh.np == 156);
    ed_scn_set_mesh(&s, &ms.mesh);
    ed_scn_build(&s, &c, &st, 0, &bg);
    ED_CHECK(s.nb == 7 && s.edges == 4992);
    ED_CHECK(s.b[s.nb - 1].color == ED_COL_EDGE);   /* model on top */

    /* LOD 1: the 52 cylinders become boxes; LOD 2 drops more */
    ed_scn_build(&s, &c, &st, 1, &bg);
    e1 = s.edges;
    ED_CHECK(e1 == 156 * 12);
    ed_scn_build(&s, &c, &st, 2, &bg);
    e2 = s.edges;
    ED_CHECK(e2 > 0 && e2 < e1);
    ed_scn_build(&s, &c, &st, 99, &bg);             /* clamped */
    ED_CHECK(s.edges == e2);

    /* the selection, and hidden edges */
    for (e = 1; !ed_g_alive(&m.s, ED_GE, e); e++)
        ;
    for (f = 1; !ed_g_alive(&m.s, ED_GF, f); f++)
        ;
    ed_md_sel_set(&m, 0, e, ED_SEL_ADD);
    ed_md_sel_set(&m, 1, f, ED_SEL_ADD);
    ed_md_eflags(&m, "Hide", &e, 1, ED_E_HIDDEN, 0);
    ed_ms_build(&ms, &m, 0, 0);
    ED_CHECK(ms.mesh.ne == 4991 && ms.selb.ne == 1 && ms.hidb.ne == 0);
    ED_CHECK(ms.faces.np == 1 && ms.faces.nloop[0] == 1);
    ed_ms_build(&ms, &m, 1, 0);
    ED_CHECK(ms.hidb.ne == 1);
    s.xb[0] = &ms.selb;
    s.nxb = 1;
    ed_scn_set_mesh(&s, &ms.mesh);
    ed_scn_build(&s, &c, &st, 0, &bg);
    ED_CHECK(s.b[s.nb - 1].color == ED_COL_SELECT && s.edges == 4991);
    s.nxb = 0;

    /* axes off; 1-bit look; parallel projection has no ground */
    st.axes = 0;
    ed_scn_build(&s, &c, &st, 0, &bg);
    ED_CHECK(s.nb == 1);
    st.axes = 1;
    st.mono = 1;
    ed_scn_build(&s, &c, &st, 0, &bg);
    ED_CHECK(dash_of(&s, ED_COL_RED) == ED_DASH_SOLID);
    ED_CHECK(dash_of(&s, ED_COL_GREEN) == ED_DASH_LONG);
    ED_CHECK(dash_of(&s, ED_COL_BLUE) == ED_DASH_SHORT);
    ED_CHECK(!bg.ground);
    st.mono = 0;
    c.ortho = 1;
    ed_scn_build(&s, &c, &st, 0, &bg);
    ED_CHECK(!bg.ground);

    ed_scn_free(&s);
    ed_ms_free(&ms);
    ed_md_free(&m);
}

/* The demo scenes: each builds, every set of it is valid, and the
   snapshot (instances placed) has edges and faces. */
static void t_demos(void)
{
    static const char *const demo[] = {
        "house", "village", "castle", "chess", "vase", "gears", "shuttle",
#ifdef ED_SGI_LOGO
        "sgi",
#endif
        NULL
    };
    ed_model m;
    ed_msnap ms;
    ed_sreport sr;
    ed_v3 lo, hi, p;
    char msg[200];
    int i, k, bad, smooth;

    ed_md_init(&m);
    ed_ms_init(&ms);
    for (i = 0; demo[i] != NULL; i++) {
        ED_CHECK(ed_ts_model(&m, demo[i]));
        ED_CHECK(!ed_ts_build(&m.s, demo[i]));      /* needs a model */
        ED_CHECK(ed_ts_model(&m, demo[i]));
        for (bad = 0, k = 0; k < m.nsets; k++)
            if (ed_g_validate(m.sets[k], msg, sizeof msg)) {
                bad++;
                printf("  %s set %d: %s\n", demo[i], k, msg);
            }
        ED_CHECK(bad == 0);
        ED_CHECK(m.nsets > 1 || ed_g_count(&m.s, ED_GF) > 100);
        ed_ms_build(&ms, &m, 0, 0);
        /* the logo is one smooth tube: no edge of it is drawn */
        smooth = strcmp(demo[i], "sgi") == 0;
        if (smooth) {
            ED_CHECK(ms.mesh.ne == 0 && ms.allf.np > 1000);
        } else {
            ED_CHECK(ms.mesh.ne > 200 && ms.mesh.np > 0);
        }
    }
    /* the shuttle: its unions all worked, one solid; 106 mm long, 70
       across, 38.5 high, on the ground */
    ED_CHECK(ed_ts_model(&m, "shuttle") && m.nsets == 2);
    ed_sd_check(m.sets[1], &sr);
    ED_CHECK(sr.solid && sr.shells == 1 && sr.vol > 1.0e4);
    ed_sd_free(&sr);
    lo = hi = ED_GVP(m.sets[1], 1)->p;
    for (k = 1; k < ED_GN(m.sets[1], ED_GV); k++)
        if (ed_g_alive(m.sets[1], ED_GV, (ed_h)k)) {
            p = ED_GVP(m.sets[1], k)->p;
            lo = ed_v3_make(p.x < lo.x ? p.x : lo.x, p.y < lo.y ? p.y : lo.y,
                            p.z < lo.z ? p.z : lo.z);
            hi = ed_v3_make(p.x > hi.x ? p.x : hi.x, p.y > hi.y ? p.y : hi.y,
                            p.z > hi.z ? p.z : hi.z);
        }
    ED_CHECK_NEAR(hi.x - lo.x, 106.0, 1e-6);
    ED_CHECK_NEAR(hi.y - lo.y, 70.0, 1e-6);
    ED_CHECK_NEAR(hi.z - lo.z, 38.5, 1e-6);
    ED_CHECK_NEAR(lo.z, 0.0, 1e-9);
    ED_CHECK(ed_ts_model(&m, "cube") && ed_g_count(&m.s, ED_GF) == 6);
    ED_CHECK(!ed_ts_model(&m, "teapot"));
    ed_ms_free(&ms);
    ed_md_free(&m);
}

void t_scene(void)
{
    t_scenes();
    t_builder();
    t_demos();
}
