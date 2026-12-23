/* t_model.c - Phase 3 modeling: shapes and Push/Pull, in the kernel and
   through the tools (UX_SPEC 14 walkthrough 1 without a display). */
#include <stdlib.h>
#include <string.h>
#include "ed_test.h"
#include "port/ed_port.h"
#include "tool/tool.h"
#include "view/dimline.h"
#include "io/etd.h"

static ed_v3 P(double x, double y, double z)
{
    return ed_v3_make(x, y, z);
}

static int nf(ed_eset *s)
{
    return ed_g_count(s, ED_GF);
}

static int ne(ed_eset *s)
{
    return ed_g_count(s, ED_GE);
}

static int nv(ed_eset *s)
{
    return ed_g_count(s, ED_GV);
}

static int valid(ed_eset *s)
{
    char msg[200];

    if (ed_g_validate(s, msg, sizeof msg)) {
        printf("  invalid: %s\n", msg);
        return 0;
    }
    return 1;
}

/* the face with a sample point on plane z (normal up or down) */
static ed_h face_z(ed_eset *s, double z, double x, double y)
{
    int i;

    for (i = 1; i < ED_GN(s, ED_GF); i++)
        if (ed_g_alive(s, ED_GF, (ed_h)i) &&
            fabs(fabs(ED_GFP(s, i)->pl.n.z) - 1.0) < 1e-9 &&
            fabs(ed_plane_dist(&ED_GFP(s, i)->pl, P(x, y, z))) < 1e-6 &&
            ed_g_fhas(s, (ed_h)i, P(x, y, z)))
            return (ed_h)i;
    return 0;
}

/* every face's front looks away from the point c (a convex part) */
static int outward(ed_eset *s, ed_v3 c)
{
    int i, bad = 0;
    ed_v3 q;

    for (i = 1; i < ED_GN(s, ED_GF); i++) {
        if (!ed_g_alive(s, ED_GF, (ed_h)i))
            continue;
        if (!ed_g_fsample(s, (ed_h)i, &q) ||
            ed_v3_dot(ED_GFP(s, i)->pl.n, ed_v3_sub(q, c)) <= 0.0)
            bad++;
    }
    return bad == 0;
}

static void rect(ed_eset *s, double x0, double y0, double x1, double y1,
                 double z)
{
    ed_v3 q[4];

    q[0] = P(x0, y0, z);
    q[1] = P(x1, y0, z);
    q[2] = P(x1, y1, z);
    q[3] = P(x0, y1, z);
    ed_g_poly(s, q, 4, 1, NULL, NULL, NULL);
}

/* push the face at (x, y, z) by d along +z */
static int push_up(ed_eset *s, double x, double y, double z, double d,
                   int newface)
{
    ed_h f = face_z(s, z, x, y);

    if (f == 0)
        return -1;
    return ed_g_pushpull(s, f, ED_GFP(s, f)->pl.n.z > 0.0 ? d : -d,
                         newface, NULL, NULL);
}

static void box(ed_eset *s)
{
    rect(s, 0, 0, 40, 20, 0);
    push_up(s, 20, 10, 0, 10, 0);
}

static void t_pp_kernel(void)
{
    ed_eset s;
    ed_v3 q[24];
    ed_gcurve u;
    ed_h f;
    int i, soft;

    /* a lone rectangle becomes a closed box, faces outward */
    ed_g_init(&s, 0.0);
    rect(&s, 0, 0, 40, 20, 0);
    ED_CHECK(nf(&s) == 1);
    ED_CHECK(push_up(&s, 20, 10, 0, 10, 0) == ED_G_OK);
    ED_CHECK(nf(&s) == 6 && ne(&s) == 12 && nv(&s) == 8);
    ED_CHECK(valid(&s));
    ED_CHECK(outward(&s, P(20, 10, 5)));
    /* the top stretches the sides: up, then down */
    ED_CHECK(push_up(&s, 20, 10, 10, 5, 0) == ED_G_OK);
    ED_CHECK(nf(&s) == 6 && ne(&s) == 12 && nv(&s) == 8);
    ED_CHECK(face_z(&s, 15, 20, 10) != 0);
    ED_CHECK(push_up(&s, 20, 10, 15, -10, 0) == ED_G_OK);
    ED_CHECK(face_z(&s, 5, 20, 10) != 0 && nv(&s) == 8);
    ED_CHECK(valid(&s));
    ED_CHECK(outward(&s, P(20, 10, 2.5)));
    ed_g_free(&s);

    /* a rectangle on the top: raised block */
    ed_g_init(&s, 0.0);
    box(&s);
    rect(&s, 10, 5, 20, 15, 10);
    ED_CHECK(nf(&s) == 7);
    ED_CHECK(push_up(&s, 15, 10, 10, 3, 0) == ED_G_OK);
    ED_CHECK(nf(&s) == 11);
    ED_CHECK(face_z(&s, 13, 15, 10) != 0);
    ED_CHECK(face_z(&s, 10, 15, 10) == 0);      /* no face under it */
    ED_CHECK(valid(&s));
    ed_g_free(&s);

    /* ... a pocket */
    ed_g_init(&s, 0.0);
    box(&s);
    rect(&s, 10, 5, 20, 15, 10);
    ED_CHECK(push_up(&s, 15, 10, 10, -4, 0) == ED_G_OK);
    ED_CHECK(nf(&s) == 11);
    f = face_z(&s, 6, 15, 10);
    ED_CHECK(f != 0 && ED_GFP(&s, f)->pl.n.z > 0.0);   /* looks up */
    ED_CHECK(valid(&s));
    ed_g_free(&s);

    /* ... pushed through the bottom: a hole */
    ed_g_init(&s, 0.0);
    box(&s);
    rect(&s, 10, 5, 20, 15, 10);
    ED_CHECK(push_up(&s, 15, 10, 10, -10, 0) == ED_G_OK);
    ED_CHECK(nf(&s) == 10);
    ED_CHECK(face_z(&s, 0, 15, 10) == 0 && face_z(&s, 10, 15, 10) == 0);
    f = face_z(&s, 0, 30, 10);
    ED_CHECK(f != 0 && ED_GLP(&s, ED_GFP(&s, f)->l)->n != 0);
    ED_CHECK(valid(&s));
    ed_g_free(&s);

    /* a circle pushed through: 24 soft sides, the hole is a circle */
    ed_g_init(&s, 0.0);
    box(&s);
    for (i = 0; i < 24; i++)
        q[i] = P(20 + 3 * cos(2 * ED_PI * i / 24),
                 10 + 3 * sin(2 * ED_PI * i / 24), 10);
    memset(&u, 0, sizeof u);
    u.c = P(20, 10, 10);
    u.n = P(0, 0, 1);
    u.x = P(1, 0, 0);
    u.r = 3.0;
    u.a = 2 * ED_PI;
    u.kind = ED_CU_CIRCLE;
    u.nseg = 24;
    ED_CHECK(ed_g_poly(&s, q, 24, 1, &u, NULL, NULL) == ED_G_OK);
    ED_CHECK(nf(&s) == 7);
    ED_CHECK(push_up(&s, 20, 10, 10, -10, 0) == ED_G_OK);
    ED_CHECK(nf(&s) == 30);
    for (soft = 0, i = 1; i < ED_GN(&s, ED_GE); i++)
        if (ed_g_alive(&s, ED_GE, (ed_h)i) &&
            (ED_GEP(&s, i)->fl & ED_E_SOFT))
            soft++;
    ED_CHECK(soft == 24);
    f = face_z(&s, 0, 2, 2);
    ED_CHECK(f != 0);
    if (f != 0) {
        ed_h l = ED_GLP(&s, ED_GFP(&s, f)->l)->n, e;

        ED_CHECK(l != 0);
        e = l ? ED_GCP(&s, ED_GLP(&s, l)->c)->e : 0;
        ED_CHECK(e != 0 && ED_GEP(&s, e)->cu != 0 &&
                 fabs(ED_GUP(&s, ED_GEP(&s, e)->cu)->r - 3.0) < 1e-12);
    }
    ED_CHECK(valid(&s));
    ed_g_free(&s);

    /* Ctrl: the top stays, a new block stands on it */
    ed_g_init(&s, 0.0);
    box(&s);
    ED_CHECK(push_up(&s, 20, 10, 10, 5, 1) == ED_G_OK);
    ED_CHECK(nf(&s) == 11 && face_z(&s, 10, 20, 10) != 0 &&
             face_z(&s, 15, 20, 10) != 0);
    ED_CHECK(valid(&s));
    ed_g_free(&s);

    /* a doorway down to the floor, pushed in: the floor gets a notch */
    ed_g_init(&s, 0.0);
    box(&s);
    q[0] = P(10, 0, 0);
    q[1] = P(20, 0, 0);
    q[2] = P(20, 0, 6);
    q[3] = P(10, 0, 6);
    ED_CHECK(ed_g_poly(&s, q, 4, 1, NULL, NULL, NULL) == ED_G_OK);
    ED_CHECK(nf(&s) == 7);
    for (f = 1; f < (ed_h)ED_GN(&s, ED_GF); f++)
        if (ed_g_alive(&s, ED_GF, f) &&
            fabs(ED_GFP(&s, f)->pl.n.y + 1.0) < 1e-9 &&
            ed_g_fhas(&s, f, P(15, 0, 3)))
            break;
    ED_CHECK(f < (ed_h)ED_GN(&s, ED_GF));
    ED_CHECK(ed_g_pushpull(&s, f, -5.0, 0, NULL, NULL) == ED_G_OK);
    ED_CHECK(nf(&s) == 10);
    f = face_z(&s, 0, 30, 10);
    ED_CHECK(f != 0 && ed_g_llen(&s, ED_GFP(&s, f)->l) == 8);
    ED_CHECK(face_z(&s, 0, 15, 2) == 0 && face_z(&s, 0, 15, 8) != 0);
    ED_CHECK(valid(&s));
    ed_g_free(&s);

    /* a face with a hole stays open when pulled */
    ed_g_init(&s, 0.0);
    rect(&s, 0, 0, 40, 40, 0);
    rect(&s, 15, 15, 25, 25, 0);
    f = face_z(&s, 0, 20, 20);
    ED_CHECK(nf(&s) == 2 && f != 0);
    ed_g_kfaces(&s, &f, 1);
    ED_CHECK(push_up(&s, 5, 5, 0, 5, 0) == ED_G_OK);
    ED_CHECK(nf(&s) == 10);
    ED_CHECK(face_z(&s, 5, 20, 20) == 0 && face_z(&s, 5, 5, 5) != 0);
    ED_CHECK(valid(&s));
    ed_g_free(&s);
    /* the limit: a pocket's floor pushed 10 down stops at the bottom,
       6 down, and makes a hole */
    ed_g_init(&s, 0.0);
    box(&s);
    rect(&s, 10, 5, 20, 15, 10);
    ED_CHECK(push_up(&s, 15, 10, 10, -4, 0) == ED_G_OK && !ed_g_cut);
    f = face_z(&s, 6, 15, 10);
    ED_CHECK(f != 0 && fabs(ed_g_pushlimit(&s, f, -10.0, 0) + 6.0) < 1e-9);
    ED_CHECK(push_up(&s, 15, 10, 6, -10, 0) == ED_G_OK);
    ED_CHECK(ed_g_cut && fabs(ed_g_cutdist + 6.0) < 1e-9);
    ED_CHECK(nf(&s) == 10 && face_z(&s, 0, 15, 10) == 0);
    ED_CHECK(valid(&s) && ed_g_twisted(&s) == 0);
    ed_g_free(&s);

    /* ... a rectangle pushed 15 into a 10 high box: through, 10 */
    ed_g_init(&s, 0.0);
    box(&s);
    rect(&s, 10, 5, 20, 15, 10);
    ED_CHECK(push_up(&s, 15, 10, 10, -15, 0) == ED_G_OK);
    ED_CHECK(ed_g_cut && fabs(ed_g_cutdist + 10.0) < 1e-9);
    ED_CHECK(nf(&s) == 10 && face_z(&s, 0, 15, 10) == 0);
    ED_CHECK(valid(&s));
    ed_g_free(&s);

    /* ... a step pulled 15 up stops level with the next, 10: one
       block, one top */
    ed_g_init(&s, 0.0);
    box(&s);
    rect(&s, 0, 0, 20, 20, 10);
    ED_CHECK(push_up(&s, 10, 10, 10, 10, 0) == ED_G_OK && nf(&s) == 8);
    ED_CHECK(push_up(&s, 30, 10, 10, 15, 0) == ED_G_OK);
    ED_CHECK(ed_g_cut && fabs(ed_g_cutdist - 10.0) < 1e-9);
    ED_CHECK(nf(&s) == 6 && face_z(&s, 20, 10, 10) == face_z(&s, 20, 30, 10));
    ED_CHECK(valid(&s) && outward(&s, P(20, 10, 10)));
    ed_g_free(&s);

    /* ... a box's top pushed 15 down: it goes, 10, and so does all */
    ed_g_init(&s, 0.0);
    box(&s);
    ED_CHECK(push_up(&s, 20, 10, 10, -15, 0) == ED_G_OK);
    ED_CHECK(ed_g_cut && fabs(ed_g_cutdist + 10.0) < 1e-9 && nf(&s) == 0);
    ed_g_free(&s);

    /* ... nothing in the way: no limit */
    ed_g_init(&s, 0.0);
    box(&s);
    rect(&s, 10, 5, 20, 15, 10);
    ED_CHECK(push_up(&s, 15, 10, 10, 30, 0) == ED_G_OK && !ed_g_cut);
    ED_CHECK(nf(&s) == 11 && face_z(&s, 40, 15, 10) != 0);
    ed_g_free(&s);

    /* ... a triangular pocket's wall can't move into the pocket: its
       neighbors lean over it */
    ed_g_init(&s, 0.0);
    box(&s);
    q[0] = P(10, 5, 10);
    q[1] = P(20, 5, 10);
    q[2] = P(15, 15, 10);
    ED_CHECK(ed_g_poly(&s, q, 3, 1, NULL, NULL, NULL) == ED_G_OK);
    ED_CHECK(push_up(&s, 15, 8, 10, -4, 0) == ED_G_OK);
    for (f = 1; f < (ed_h)ED_GN(&s, ED_GF); f++)
        if (ed_g_alive(&s, ED_GF, f) &&
            fabs(ED_GFP(&s, f)->pl.n.y - 1.0) < 1e-9 &&
            fabs(ed_plane_dist(&ED_GFP(&s, f)->pl, P(15, 5, 8))) < 1e-6 &&
            ed_g_fhas(&s, f, P(15, 5, 8)))
            break;
    ED_CHECK(f < (ed_h)ED_GN(&s, ED_GF));
    if (f < (ed_h)ED_GN(&s, ED_GF)) {
        ED_CHECK(ed_g_pushlimit(&s, f, 3.0, 0) == 0.0);
        ED_CHECK(ed_g_pushpull(&s, f, 3.0, 0, NULL, NULL) == ED_G_SHORT &&
                 ed_g_cut && ed_g_cutdist == 0.0);
        ED_CHECK(ed_g_pushlimit(&s, f, -3.0, 0) == -3.0);
    }
    ed_g_free(&s);
}

/* ---- through the tools ------------------------------------------------ */

static ed_model M;
static ed_tctx C;
static ed_icache IC;
static ed_camera CAM;

static void setup(void)
{
    ed_md_init(&M);
    M.checks = 2;
    ed_inf_init(&IC);
    ed_cam_init(&CAM);
    CAM.dist = 200.0;
    ed_cam_update(&CAM, 800, 600);
    memset(&C, 0, sizeof C);
    C.m = &M;
    C.cam = &CAM;
    C.ic = &IC;
    C.ap = 5.0;
}

static void done(void)
{
    ed_inf_free(&IC);
    ed_md_free(&M);
}

static void ev(const ed_tool *t, int type, int x, int y, int clicks)
{
    ed_tev e;

    e.type = type;
    e.x = x;
    e.y = y;
    e.mods = 0;
    e.clicks = clicks;
    t->event(&C, &e);
}

static void clickat(const ed_tool *t, int x, int y)
{
    ev(t, ED_TE_MOTION, x, y, 0);
    ev(t, ED_TE_PRESS, x, y, 1);
    ev(t, ED_TE_RELEASE, x, y, 1);
}

static int type(const ed_tool *t, const char *s)
{
    ed_vcb v;

    return ed_vcb_parse(s, M.units, &v) && t->vcb(&C, &v);
}

static void screen(ed_v3 p, int *x, int *y)
{
    double sx, sy;

    ed_cam_project(&CAM, p, &sx, &sy);
    *x = (int)(sx + 0.5);
    *y = (int)(sy + 0.5);
}

static int has(double x, double y, double z)
{
    return ed_g_near_vert(&M.s, P(x, y, z), 1e-9) != 0;
}

/* UX_SPEC 14 walkthrough 1, with the circle's center clicked on the
   face (From Point comes with inference v2) */
static void t_walk1(void)
{
    const ed_tool *r = &ed_tool_rect, *p = &ed_tool_pushpull;
    const ed_tool *c = &ed_tool_circle;
    ed_sbuf d1, d2;
    int x, y, i;

    setup();
    ed_sb_init(&d1);
    ed_sb_init(&d2);
    /* R, click the origin, type 40,20 */
    r->activate(&C);
    screen(P(0, 0, 0), &x, &y);
    clickat(r, x, y);
    screen(P(30, 15, 0), &x, &y);
    ev(r, ED_TE_MOTION, x, y, 0);
    ED_CHECK(type(r, "40,20"));
    ED_CHECK(nf(&M.s) == 1 && has(40, 20, 0) && has(0, 20, 0));
    /* typed again at once: the same rectangle, resized */
    ED_CHECK(type(r, "30,10"));
    ED_CHECK(nf(&M.s) == 1 && has(30, 10, 0) && !has(40, 20, 0));
    ED_CHECK(type(r, "40,20"));
    ED_CHECK(M.un.pos == 1);
    /* P, click the face, type 10 */
    p->activate(&C);
    screen(P(20, 10, 0), &x, &y);
    clickat(p, x, y);
    screen(P(20, 10, 6), &x, &y);
    ev(p, ED_TE_MOTION, x, y, 0);
    ED_CHECK(M.un.open);                /* the preview */
    ED_CHECK(type(p, "10"));
    ED_CHECK(!M.un.open && M.un.pos == 2);
    ED_CHECK(nf(&M.s) == 6 && has(40, 20, 10) && has(0, 0, 10));
    ED_CHECK(type(p, "12"));            /* re-entry */
    ED_CHECK(has(40, 20, 12) && !has(40, 20, 10) && M.un.pos == 2);
    ED_CHECK(type(p, "10"));
    /* C, click near the top's center, type 3 */
    c->activate(&C);
    screen(P(20, 10, 10), &x, &y);
    clickat(c, x, y);
    screen(P(24, 10, 10), &x, &y);
    ev(c, ED_TE_MOTION, x, y, 0);
    ED_CHECK(type(c, "3"));
    ED_CHECK(nf(&M.s) == 7);
    /* P, push the circle down until it snaps to the bottom face */
    p->activate(&C);
    screen(P(20, 10, 10), &x, &y);
    clickat(p, x, y);
    ED_CHECK(C.hface != 0);
    screen(P(20, 10, 0.3), &x, &y);
    ev(p, ED_TE_MOTION, x, y, 0);
    ED_CHECK(fabs(atof(C.vcb) - 10.0) < 1e-9);  /* snapped: 10mm */
    clickat(p, x, y);
    ED_CHECK(M.un.pos == 4);
    ED_CHECK(nf(&M.s) == 30);
    ED_CHECK(valid(&M.s));
    ed_g_dump(&M.s, &d1);
    /* undo four times: empty; redo four times: the same model */
    for (i = 0; i < 4; i++)
        ED_CHECK(ed_md_undo(&M));
    ED_CHECK(nf(&M.s) == 0 && ne(&M.s) == 0 && nv(&M.s) == 0);
    for (i = 0; i < 4; i++)
        ED_CHECK(ed_md_redo(&M));
    ed_g_dump(&M.s, &d2);
    ED_CHECK(strcmp(d1.s, d2.s) == 0);
    ed_sb_free(&d1);
    ed_sb_free(&d2);
    done();
}

/* Arc: half circle, typed radius; Polygon: 6 sides */
static void t_shapes(void)
{
    const ed_tool *a = &ed_tool_arc, *g = &ed_tool_polygon;
    int x, y, i, n;

    setup();
    a->activate(&C);
    screen(P(0, 0, 0), &x, &y);
    clickat(a, x, y);
    screen(P(20, 0, 0), &x, &y);
    ev(a, ED_TE_MOTION, x, y, 0);
    ED_CHECK(type(a, "20"));            /* the chord */
    screen(P(10, 4, 0), &x, &y);
    ev(a, ED_TE_MOTION, x, y, 0);
    ED_CHECK(type(a, "10r"));           /* radius 10: a half circle */
    ED_CHECK(ne(&M.s) == 12 && has(20, 0, 0) && has(10, 10, 0));
    for (n = 0, i = 1; i < ED_GN(&M.s, ED_GE); i++)
        if (ed_g_alive(&M.s, ED_GE, (ed_h)i) && ED_GEP(&M.s, i)->cu &&
            fabs(ED_GUP(&M.s, ED_GEP(&M.s, i)->cu)->r - 10.0) < 1e-9)
            n++;
    ED_CHECK(n == 12);
    ED_CHECK(type(a, "6s"));            /* re-entry: 6 segments */
    ED_CHECK(ne(&M.s) == 6 && M.un.pos == 1);
    ed_md_new(&M);
    g->activate(&C);
    screen(P(50, 50, 0), &x, &y);
    clickat(g, x, y);
    screen(P(60, 50, 0), &x, &y);
    ev(g, ED_TE_MOTION, x, y, 0);
    ED_CHECK(type(g, "5"));
    ED_CHECK(ne(&M.s) == 6 && nf(&M.s) == 1);
    ED_CHECK(valid(&M.s));
    done();
}

/* Move, Ctrl copy and 5x, Rotate 30 degrees about blue */
static void t_xform(void)
{
    const ed_tool *mv = &ed_tool_move, *rt = &ed_tool_rotate;
    ed_tev e;
    int x, y;

    setup();
    rect(&M.s, 0, 0, 30, 10, 0);
    push_up(&M.s, 15, 5, 0, 5, 0);
    ED_CHECK(nf(&M.s) == 6);
    ed_md_sel_all(&M);
    /* move 10 along red: click a corner, type 10 */
    mv->activate(&C);
    screen(P(0, 0, 0), &x, &y);
    clickat(mv, x, y);
    screen(P(20, 0, 0), &x, &y);
    ev(mv, ED_TE_MOTION, x, y, 0);
    ED_CHECK(M.un.open);
    ED_CHECK(type(mv, "10"));
    ED_CHECK(!M.un.open && has(10, 0, 0) && has(40, 10, 5) && !has(0, 0, 0));
    ED_CHECK(type(mv, "5"));            /* re-entry */
    ED_CHECK(has(5, 0, 0) && !has(10, 0, 0) && M.un.pos == 1);
    ED_CHECK(valid(&M.s));
    /* Ctrl: a copy 50 along red, then 5x: six boxes */
    ed_md_sel_all(&M);
    screen(P(5, 0, 0), &x, &y);
    e.type = ED_TE_MOTION;
    e.x = x;
    e.y = y;
    e.mods = ED_TM_CTRL;
    e.clicks = 0;
    mv->event(&C, &e);
    e.type = ED_TE_PRESS;
    e.clicks = 1;
    mv->event(&C, &e);
    e.type = ED_TE_RELEASE;
    mv->event(&C, &e);
    screen(P(30, 0, 0), &x, &y);
    e.type = ED_TE_MOTION;
    e.x = x;
    e.y = y;
    e.clicks = 0;
    mv->event(&C, &e);
    ED_CHECK(type(mv, "50"));
    ED_CHECK(nf(&M.s) == 12 && has(55, 0, 0));
    ED_CHECK(type(mv, "5x"));
    ED_CHECK(nf(&M.s) == 36 && has(255, 0, 0) && has(285, 10, 5));
    ED_CHECK(valid(&M.s));
    /* rotate the first box 30 degrees about blue around (5, 0, 0) */
    ed_md_undo(&M);                     /* the copies go */
    ED_CHECK(nf(&M.s) == 6 && has(5, 0, 0));
    ed_md_sel_all(&M);
    rt->activate(&C);
    rt->key(&C, ED_TK_UP);
    screen(P(5, 0, 0), &x, &y);
    clickat(rt, x, y);
    screen(P(25, 0, 0), &x, &y);
    clickat(rt, x, y);
    screen(P(20, 8, 0), &x, &y);
    ev(rt, ED_TE_MOTION, x, y, 0);
    ED_CHECK(type(rt, "30"));
    ED_CHECK(ed_g_near_vert(&M.s, P(5 + 30 * cos(ED_DEG(30.0)),
                                    30 * sin(ED_DEG(30.0)), 0), 1e-9) != 0);
    ED_CHECK(has(5, 0, 5) && nf(&M.s) == 6);
    ED_CHECK(valid(&M.s));
    done();
}

static int yes(ed_tctx *c, int what)
{
    ED_UNUSED(c);
    ED_UNUSED(what);
    return 1;
}

/* walkthrough 2 (exact resize) and the Entity Info text */
static void t_tape_info(void)
{
    const ed_tool *t = &ed_tool_tape;
    ed_sbuf b;
    ed_h e;
    int x, y;

    setup();
    C.ask = yes;
    rect(&M.s, 0, 0, 40, 20, 0);
    push_up(&M.s, 20, 10, 0, 10, 0);
    t->activate(&C);
    screen(P(0, 0, 0), &x, &y);
    clickat(t, x, y);
    screen(P(40, 0, 0), &x, &y);
    clickat(t, x, y);
    ED_CHECK_STR(C.vcb, "40.0mm");
    ED_CHECK(type(t, "75mm"));
    ED_CHECK(has(75, 0, 0) && has(75, 37.5, 18.75));
    e = ed_g_edge_of(&M.s, ed_g_near_vert(&M.s, P(0, 0, 0), 1e-9),
                     ed_g_near_vert(&M.s, P(75, 0, 0), 1e-9));
    ED_CHECK(e != 0);
    ED_CHECK(valid(&M.s));
    ed_sb_init(&b);
    ed_info_text(&M, NULL, &b);
    ED_CHECK_STR(b.s, "No selection");
    ed_md_sel_set(&M, 0, e, ED_SEL_SET);
    ed_info_text(&M, NULL, &b);
    ED_CHECK_STR(b.s, "Edge\nLength: 75.0mm\n");
    ed_md_sel_all(&M);
    ed_info_text(&M, NULL, &b);
    ED_CHECK(strstr(b.s, "Size: 75.0mm x 37.5mm x ~ 18.8mm") != NULL);
    ed_sb_free(&b);
    done();
}

/* the one dimension of s */
static ed_h the_dim(ed_eset *s)
{
    int i;

    for (i = 1; i < ED_GN(s, ED_GX); i++)
        if (ed_g_alive(s, ED_GX, (ed_h)i))
            return (ed_h)i;
    return 0;
}

static ed_h vert_at(ed_eset *s, ed_v3 p)
{
    int i;

    for (i = 1; i < ED_GN(s, ED_GV); i++)
        if (ed_g_alive(s, ED_GV, (ed_h)i) &&
            ed_v3_dist(ED_GVP(s, i)->p, p) < 1e-9)
            return (ed_h)i;
    return 0;
}

/* Dimensions: an end on a vertex follows it and stays behind when the
   vertex goes; undo; a copy of the set; the file. */
static void t_dims(void)
{
    ed_model M, N;
    ed_etdinfo inf;
    ed_sbuf b, d0, d1;
    ed_eset c;
    ed_m4 T;
    ed_h va, vb, x, e;
    ed_v3 a1, b1;
    ed_gres r;

    ed_md_init(&M);
    ED_CHECK(ed_md_line(&M, P(0, 0, 0), P(40, 0, 0), NULL, &r) ==
             ED_G_OK);
    va = vert_at(M.as, P(0, 0, 0));
    vb = vert_at(M.as, P(40, 0, 0));
    ED_CHECK(va != 0 && vb != 0);
    /* one point twice: none */
    ED_CHECK(ed_md_dimension(&M, P(0, 0, 0), va, P(0, 0, 0), va,
                             P(0, 5, 0)) == ED_G_SHORT);
    ED_CHECK(ed_md_dimension(&M, P(1, 1, 1), 0, P(1, 1, 1), 0,
                             P(0, 5, 0)) == ED_G_SHORT);
    ED_CHECK(ed_g_count(M.as, ED_GX) == 0);
    ED_CHECK(ed_md_dimension(&M, P(9, 9, 9), va, P(9, 9, 9), vb,
                             P(3, 5, 0)) == ED_G_OK);
    x = the_dim(M.as);
    ED_CHECK(x != 0 && ed_g_count(M.as, ED_GX) == 1 && valid(M.as));
    /* the ends are the vertices', not the points given */
    ED_CHECK(ed_v3_dist(ed_g_dimend(M.as, x, 0), P(0, 0, 0)) < 1e-12 &&
             ed_v3_dist(ed_g_dimend(M.as, x, 1), P(40, 0, 0)) < 1e-12);
    /* the line: what of the offset lies across the two ends */
    ED_CHECK(ed_dm_place(P(0, 0, 0), P(40, 0, 0), P(3, 5, 0), &a1, &b1) &&
             ed_v3_dist(a1, P(0, 5, 0)) < 1e-12 &&
             ed_v3_dist(b1, P(40, 5, 0)) < 1e-12);
    ED_CHECK(!ed_dm_place(P(1, 1, 1), P(1, 1, 1), P(0, 5, 0), &a1, &b1));
    /* a vertex moves: its end goes along; both move: the offset turns */
    ed_m4_translate(&T, P(10, 0, 0));
    ED_CHECK(ed_md_xform(&M, "Move", &vb, 1, &T) == ED_G_OK);
    ED_CHECK(ed_v3_dist(ed_g_dimend(M.as, x, 1), P(50, 0, 0)) < 1e-12 &&
             ed_v3_dist(ED_GXP(M.as, x)->off, P(3, 5, 0)) < 1e-12);
    ed_m4_rotate(&T, P(0, 0, 1), 3.14159265358979323846 / 2);
    {
        ed_h both[2];

        both[0] = va;
        both[1] = vb;
        ED_CHECK(ed_md_xform(&M, "Turn", both, 2, &T) == ED_G_OK);
    }
    ED_CHECK(ed_v3_dist(ed_g_dimend(M.as, x, 1), P(0, 50, 0)) < 1e-9 &&
             ed_v3_dist(ED_GXP(M.as, x)->off, P(-5, 3, 0)) < 1e-9);
    ED_CHECK(ed_md_undo(&M) && ed_md_undo(&M));
    ED_CHECK(ed_v3_dist(ed_g_dimend(M.as, x, 1), P(40, 0, 0)) < 1e-12 &&
             ed_v3_dist(ED_GXP(M.as, x)->off, P(3, 5, 0)) < 1e-12);

    /* a copy of the set has it, on the copies of the vertices */
    ed_g_init(&c, 0.0);
    ed_m4_translate(&T, P(0, 0, 7));
    ED_CHECK(ed_g_clone(&c, M.as, NULL, 0, NULL, 0, NULL, 0, &T) ==
             ED_G_OK);
    ED_CHECK(ed_g_count(&c, ED_GX) == 1 && valid(&c));
    ED_CHECK(ED_GXP(&c, the_dim(&c))->v[0] != 0 &&
             ED_GXP(&c, the_dim(&c))->v[1] != 0 &&
             ed_v3_dist(ed_g_dimend(&c, the_dim(&c), 1), P(40, 0, 7)) <
             1e-12);
    ed_g_free(&c);

    /* the file: the same model back */
    ed_sb_init(&b);
    ed_sb_init(&d0);
    ed_sb_init(&d1);
    ed_etd_write(&M, NULL, &b);
    ED_CHECK(strstr(b.s, "\ndim v ") != NULL);
    ed_md_init(&N);
    ED_CHECK(ed_etd_read(&N, b.s, b.n, &inf) && inf.skipped == 0);
    ed_md_dump(&M, &d0);
    ed_md_dump(&N, &d1);
    ED_CHECK(strcmp(d0.s, d1.s) == 0 && strstr(d0.s, "\nx 1\n") != NULL);
    ED_CHECK(ed_g_count(N.as, ED_GX) == 1 &&
             ED_GXP(N.as, the_dim(N.as))->v[0] != 0);
    ed_md_free(&N);

    /* the edge goes, and its vertices with it: the dimension stays
       where it was, on no vertex; undo puts it back on them */
    e = ed_g_edge_of(M.as, va, vb);
    ED_CHECK(e != 0 && ed_md_erase(&M, &e, 1) == ED_G_OK);
    ED_CHECK(ed_g_count(M.as, ED_GV) == 0 && ed_g_alive(M.as, ED_GX, x));
    ED_CHECK(ED_GXP(M.as, x)->v[0] == 0 && ED_GXP(M.as, x)->v[1] == 0 &&
             ed_v3_dist(ed_g_dimend(M.as, x, 0), P(0, 0, 0)) < 1e-12 &&
             ed_v3_dist(ed_g_dimend(M.as, x, 1), P(40, 0, 0)) < 1e-12 &&
             valid(M.as));
    /* ... and is saved by its points */
    ed_sb_clear(&b);
    ed_etd_write(&M, NULL, &b);
    ED_CHECK(strstr(b.s, "\ndim p 0 0 0 p 40 0 0 off 3 5 0\n") != NULL);
    ED_CHECK(ed_md_undo(&M));
    ED_CHECK(ED_GXP(M.as, x)->v[0] == va && ED_GXP(M.as, x)->v[1] == vb &&
             valid(M.as));
    /* erased as a selected thing; undo, redo */
    ed_md_sel_set(&M, ED_SK_DIM, x, ED_SEL_SET);
    ED_CHECK(M.nsel == 1 && ed_md_erase_sel(&M) == ED_G_OK);
    ED_CHECK(ed_g_count(M.as, ED_GX) == 0 && M.nsel == 0);
    ED_CHECK(ed_md_undo(&M) && ed_g_count(M.as, ED_GX) == 1);
    ED_CHECK(ed_md_redo(&M) && ed_g_count(M.as, ED_GX) == 0);
    ed_sb_free(&b);
    ed_sb_free(&d0);
    ed_sb_free(&d1);
    ed_md_free(&M);
}

void t_model(void)
{
    t_dims();
    t_tape_info();
    t_pp_kernel();
    t_walk1();
    t_shapes();
    t_xform();
}
