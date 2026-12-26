/* t_view.c - tests for the camera and navigation (camera.c, nav.c). */
#include "ed_test.h"
#include "port/ed_port.h"
#include "view/camera.h"
#include "view/nav.h"

/* A camera on an 800 x 600 view. */
static void cam800(ed_camera *c)
{
    ed_cam_init(c);
    c->target = ed_v3_make(500.0, 500.0, 500.0);
    ed_cam_update(c, 800, 600);
}

/* p projects to (x, y) within tol pixels. */
static void at_px(const ed_camera *c, ed_v3 p, double x, double y,
                  double tol)
{
    double sx = -1e9, sy = -1e9;

    ED_CHECK(ed_cam_project(c, p, &sx, &sy));
    ED_CHECK_NEAR(sx, x, tol);
    ED_CHECK_NEAR(sy, y, tol);
}

static void t_project(void)
{
    ed_camera c;
    double x = 0.0, y = 0.0;
    ed_v3 behind;

    ed_cam_init(&c);
    c.target = ed_v3_make(500.0, 500.0, 500.0);
    ed_cam_update(&c, 800, 600);

    /* the orbit target is the center of the view */
    ED_CHECK(ed_cam_project(&c, c.target, &x, &y));
    ED_CHECK_NEAR(x, 400.0, 1e-6);
    ED_CHECK_NEAR(y, 300.0, 1e-6);

    /* basis is orthonormal and blue (Z) points up on screen */
    ED_CHECK_NEAR(ed_v3_len(c.right), 1.0, 1e-9);
    ED_CHECK_NEAR(ed_v3_len(c.up), 1.0, 1e-9);
    ED_CHECK_NEAR(ed_v3_dot(c.right, c.fwd), 0.0, 1e-9);
    ED_CHECK(c.up.z > 0.0);
    ED_CHECK(ed_cam_project(&c, ed_v3_make(500.0, 500.0, 900.0), &x, &y));
    ED_CHECK(y < 300.0);

    /* a point behind the eye is rejected */
    behind = ed_v3_sub(c.eye, ed_v3_scale(c.fwd, 100.0));
    ED_CHECK(!ed_cam_project(&c, behind, &x, &y));
}

static void t_orbit(void)
{
    ed_camera c;

    ed_cam_init(&c);
    ed_cam_orbit(&c, 0.0, 100.0);
    ED_CHECK(c.pitch <= ED_DEG(90.0) + 1e-12);
    ed_cam_update(&c, 800, 600);        /* straight down: no NaN */
    ED_CHECK_NEAR(ed_v3_len(c.right), 1.0, 1e-9);
    ED_CHECK_NEAR(ed_v3_len(c.up), 1.0, 1e-9);
    ed_cam_orbit(&c, 0.0, -200.0);
    ED_CHECK(c.pitch >= ED_DEG(-90.0) - 1e-12);
    ed_cam_orbit(&c, 7.0 * ED_PI, 0.0);
    ED_CHECK(c.yaw > -2.0 * ED_PI && c.yaw < 2.0 * ED_PI);
}

static void t_segment(void)
{
    ed_camera c;
    double o[4];
    ed_v3 far_left;
    int i;

    ed_cam_init(&c);
    ed_cam_update(&c, 800, 600);

    /* a long axis through the target: crosses the near plane and the
       viewport, and must come back finite and inside the guard band */
    ED_CHECK(ed_cam_segment(&c, ed_v3_make(-1.0e6, 0.0, 0.0),
                            ed_v3_make(1.0e6, 0.0, 0.0), o));
    for (i = 0; i < 4; i++) {
        ED_CHECK(o[i] >= -ED_CAM_GUARD - 1e-6);
        ED_CHECK(o[i] <= 800.0 + ED_CAM_GUARD + 1e-6);
    }

    /* a segment entirely behind the camera is dropped */
    ED_CHECK(!ed_cam_segment(&c, ed_v3_scale(c.fwd, -1.0e5),
                             ed_v3_scale(c.fwd, -2.0e5), o));

    /* a segment far off to the side is dropped */
    far_left = ed_v3_scale(c.right, -1.0e5);
    ED_CHECK(!ed_cam_segment(&c, far_left,
                             ed_v3_add(far_left, ed_v3_make(0.0, 0.0, 10.0)),
                             o));
}

static void t_twostep(void)
{
    ed_camera c;
    double a[4], b[4], va[3], vb[3];
    ed_v3 p = ed_v3_make(-300.0, 2000.0, 100.0), q = ed_v3_make(900.0, 0.0,
                                                                 800.0);
    int i, ra, rb;

    cam800(&c);
    ra = ed_cam_segment(&c, p, q, a);
    ed_cam_to_view(&c, p, va);
    ed_cam_to_view(&c, q, vb);
    rb = ed_cam_seg_view(&c, va, vb, b);
    ED_CHECK(ra == rb);
    for (i = 0; i < 4; i++)
        ED_CHECK_NEAR(a[i], b[i], 1e-9);
}

static void t_ortho(void)
{
    ed_camera c;
    double x = 0.0, y = 0.0, o[4];
    ed_v3 behind;

    cam800(&c);
    c.ortho = 1;
    ed_cam_update(&c, 800, 600);
    at_px(&c, c.target, 400.0, 300.0, 1e-6);
    /* parallel: 100 mm sideways is 100 * scale pixels at any depth */
    at_px(&c, ed_v3_add(c.target, ed_v3_scale(c.right, 100.0)),
          400.0 + 100.0 * c.scale, 300.0, 1e-6);
    at_px(&c, ed_v3_add(ed_v3_add(c.target, ed_v3_scale(c.right, 100.0)),
                        ed_v3_scale(c.fwd, 3000.0)),
          400.0 + 100.0 * c.scale, 300.0, 1e-6);
    /* nothing is behind a parallel camera */
    behind = ed_v3_sub(c.eye, ed_v3_scale(c.fwd, 100.0));
    ED_CHECK(ed_cam_project(&c, behind, &x, &y));
    ED_CHECK(ed_cam_segment(&c, ed_v3_make(-1.0e6, 0.0, 0.0),
                            ed_v3_make(1.0e6, 0.0, 0.0), o));
}

static void t_pan_zoom(void)
{
    ed_camera c;
    ed_v3 old, p;
    double x0 = 0.0, y0 = 0.0, d0;

    /* pan: the scene follows the mouse */
    cam800(&c);
    old = c.target;
    ed_nav_pan(&c, 10.0, -5.0);
    at_px(&c, old, 410.0, 295.0, 1e-6);

    /* zoom about a point: the point keeps its pixel */
    cam800(&c);
    p = ed_v3_make(900.0, 100.0, 50.0);
    ED_CHECK(ed_cam_project(&c, p, &x0, &y0));
    d0 = c.dist;
    ed_nav_zoom_about(&c, p, 0.5);
    at_px(&c, p, x0, y0, 1e-6);
    ED_CHECK_NEAR(c.dist, d0 * 0.5, 1e-9);
    ed_nav_zoom_about(&c, p, 1e-12);        /* clamped, still valid */
    ED_CHECK(c.dist >= ED_CAM_DIST_MIN);
    at_px(&c, p, x0, y0, 1e-3);

    /* the same in parallel projection */
    cam800(&c);
    c.ortho = 1;
    ed_cam_update(&c, 800, 600);
    ED_CHECK(ed_cam_project(&c, p, &x0, &y0));
    ed_nav_zoom_about(&c, p, 2.0);
    at_px(&c, p, x0, y0, 1e-6);

    /* zoom window: the rectangle's center comes to the view's center
       and it fills the view */
    cam800(&c);
    p = ed_cam_at_depth(&c, 300.0, 225.0);
    d0 = c.dist;
    ed_nav_zoom_window(&c, 200.0, 150.0, 400.0, 300.0);
    at_px(&c, p, 400.0, 300.0, 1e-6);
    ED_CHECK_NEAR(c.dist, d0 * 0.25, 1e-6);
}

static void t_fit(void)
{
    ed_camera c;
    ed_box b;
    double x, y, minx, maxx, miny, maxy;
    int i, proj;

    ed_box_clear(&b);
    ed_box_add(&b, ed_v3_make(0.0, 0.0, 0.0));
    ed_box_add(&b, ed_v3_make(13000.0, 12000.0, 3000.0));
    for (proj = 0; proj < 2; proj++) {
        cam800(&c);
        c.ortho = proj;
        c.dist = 10.0;                      /* far too close */
        ed_cam_update(&c, 800, 600);
        ed_nav_fit(&c, &b);
        minx = miny = 1e9;
        maxx = maxy = -1e9;
        for (i = 0; i < 8; i++) {
            ED_CHECK(ed_cam_project(&c, ed_box_corner(&b, i), &x, &y));
            minx = x < minx ? x : minx;
            maxx = x > maxx ? x : maxx;
            miny = y < miny ? y : miny;
            maxy = y > maxy ? y : maxy;
        }
        /* everything in view, and it fills it in at least one direction */
        ED_CHECK(minx >= 0.0 && maxx <= 800.0);
        ED_CHECK(miny >= 0.0 && maxy <= 600.0);
        ED_CHECK(maxx - minx > 0.6 * 800.0 || maxy - miny > 0.6 * 600.0);
    }
}

/* Fitting points: all in view, centered, and filling the view. */
static void t_fit_pts(void)
{
    ed_camera c;
    ed_v3 v[5];
    double x, y, minx = 1e9, maxx = -1e9, miny = 1e9, maxy = -1e9;
    int i;

    v[0] = ed_v3_make(0.0, 0.0, 0.0);           /* a tall pyramid */
    v[1] = ed_v3_make(4000.0, 0.0, 0.0);
    v[2] = ed_v3_make(4000.0, 4000.0, 0.0);
    v[3] = ed_v3_make(0.0, 4000.0, 0.0);
    v[4] = ed_v3_make(2000.0, 2000.0, 9000.0);
    cam800(&c);
    ed_nav_fit_pts(&c, v, 5);
    for (i = 0; i < 5; i++) {
        ED_CHECK(ed_cam_project(&c, v[i], &x, &y));
        minx = x < minx ? x : minx;
        maxx = x > maxx ? x : maxx;
        miny = y < miny ? y : miny;
        maxy = y > maxy ? y : maxy;
    }
    ED_CHECK(minx >= 0.0 && maxx <= 800.0 && miny >= 0.0 && maxy <= 600.0);
    ED_CHECK(maxx - minx > 0.85 * 800.0 || maxy - miny > 0.85 * 600.0);
    ED_CHECK_NEAR((minx + maxx) * 0.5, 400.0, 40.0);
    ED_CHECK_NEAR((miny + maxy) * 0.5, 300.0, 30.0);
}

static void t_std(void)
{
    ed_camera c;

    cam800(&c);
    ed_nav_std(&c, ED_VIEW_TOP);
    ED_CHECK_NEAR(c.fwd.z, -1.0, 1e-9);
    ED_CHECK_NEAR(c.right.x, 1.0, 1e-9);    /* red to the right */
    ED_CHECK_NEAR(c.up.y, 1.0, 1e-9);       /* green up */
    at_px(&c, c.target, 400.0, 300.0, 1e-6);

    ed_nav_std(&c, ED_VIEW_FRONT);
    ED_CHECK_NEAR(c.fwd.y, 1.0, 1e-9);
    ED_CHECK_NEAR(c.right.x, 1.0, 1e-9);
    ED_CHECK_NEAR(c.up.z, 1.0, 1e-9);

    ed_nav_std(&c, ED_VIEW_RIGHT);
    ED_CHECK_NEAR(c.fwd.x, -1.0, 1e-9);
    ED_CHECK_NEAR(c.right.y, 1.0, 1e-9);

    ed_nav_std(&c, ED_VIEW_BOTTOM);
    ED_CHECK_NEAR(c.fwd.z, 1.0, 1e-9);

    ed_nav_std(&c, ED_VIEW_ISO);            /* equal angles to the axes */
    ED_CHECK_NEAR(fabs(c.fwd.x), fabs(c.fwd.y), 1e-9);
    ED_CHECK_NEAR(fabs(c.fwd.x), fabs(c.fwd.z), 1e-6);
}

static void t_recenter_lerp(void)
{
    ed_camera a, b, r;
    ed_v3 p, eye0, fwd0;

    cam800(&a);
    eye0 = a.eye;
    fwd0 = a.fwd;
    p = ed_v3_make(1500.0, -200.0, 0.0);
    ed_nav_recenter(&a, p);
    at_px(&a, p, 400.0, 300.0, 1e-6);
    ED_CHECK_NEAR(ed_v3_dot(ed_v3_sub(a.eye, eye0), fwd0), 0.0, 1e-6);

    /* yaw takes the short way across +-180 degrees */
    cam800(&a);
    b = a;
    a.yaw = ED_DEG(170.0);
    b.yaw = ED_DEG(-170.0);
    b.dist = a.dist * 4.0;
    ed_nav_lerp(&r, &a, &b, 0.5);
    ED_CHECK_NEAR(cos(r.yaw), -1.0, 1e-9);
    ED_CHECK_NEAR(r.dist, a.dist * 2.0, 1e-6);  /* log scale */
    ed_nav_lerp(&r, &a, &b, 0.0);
    ED_CHECK_NEAR(r.dist, a.dist, 1e-6);
    ed_nav_lerp(&r, &a, &b, 1.0);
    ED_CHECK_NEAR(cos(r.yaw - b.yaw), 1.0, 1e-9);
}

static void t_pick(void)
{
    ed_camera c;
    ed_v3 v[2], out, mid;
    int e[2] = { 0, 1 };
    double x = 0.0, y = 0.0;

    cam800(&c);
    v[0] = ed_v3_make(0.0, 0.0, 1000.0);
    v[1] = ed_v3_make(1000.0, 0.0, 1000.0);
    mid = ed_v3_make(400.0, 0.0, 1000.0);
    ED_CHECK(ed_cam_project(&c, mid, &x, &y));
    ED_CHECK(ed_nav_pick(&c, v, e, 1, x + 2.0, y, 5.0, &out) == 1);
    ED_CHECK(ed_v3_dist(out, mid) < 20.0);
    ED_CHECK_NEAR(out.z, 1000.0, 1e-6);

    /* level view: off the edge, below the horizon is the ground */
    c.pitch = 0.0;
    ed_cam_update(&c, 800, 600);
    ED_CHECK(ed_nav_pick(&c, v, e, 1, 400.0, 590.0, 5.0, &out) == 2);
    ED_CHECK_NEAR(out.z, 0.0, 1e-6);

    /* the sky: nothing; the point at the target's depth comes back */
    ED_CHECK(ed_nav_pick(&c, v, e, 0, 400.0, 0.0, 5.0, &out) == 0);
    at_px(&c, out, 400.0, 0.0, 1e-6);
}

/* Pan holds what is under the pointer, also with the target close to
   the eye (once a pan of almost nothing) */
static void t_pan_grab(void)
{
    ed_camera c;
    ed_v3 v[2], p, g, o, dir;
    int e[2] = { 0, 1 };
    double x = 0.0, y = 0.0, d;

    cam800(&c);
    c.pitch = 0.0;
    c.dist = 2.0;
    ed_cam_update(&c, 800, 600);
    p = ed_v3_add(c.target, ed_v3_scale(c.fwd, 3000.0));
    p = ed_v3_add(p, ed_v3_scale(c.right, 50.0));
    v[0] = ed_v3_sub(p, ed_v3_scale(c.right, 100.0));
    v[1] = ed_v3_add(p, ed_v3_scale(c.right, 100.0));
    ED_CHECK(ed_cam_project(&c, p, &x, &y));
    d = ed_nav_grab_depth(&c, v, e, 1, x, y, 5.0, NULL);
    ED_CHECK_NEAR(d, 3002.0, 1e-6);
    ed_nav_pan_at(&c, 10.0, -5.0, d);
    at_px(&c, p, x + 10.0, y - 5.0, 1e-6);

    /* off the edge: the ground; the sky: none */
    ed_cam_update(&c, 800, 600);
    d = ed_nav_grab_depth(&c, v, e, 1, 400.0, 590.0, 5.0, NULL);
    ed_cam_ray(&c, 400.0, 590.0, &o, &dir);
    g = ed_v3_add(o, ed_v3_scale(dir, d / ed_v3_dot(dir, c.fwd)));
    ED_CHECK(d > c.dist + 100.0);
    ED_CHECK_NEAR(g.z, 0.0, 1e-6);
    ed_nav_pan_at(&c, -20.0, 0.0, d);
    at_px(&c, g, 380.0, 590.0, 1e-6);
    ED_CHECK(ed_nav_grab_depth(&c, v, e, 1, 400.0, 0.0, 5.0, NULL) == 0.0);

    /* a face point in front of the edge wins; one behind it does not */
    ED_CHECK(ed_cam_project(&c, p, &x, &y));
    g = ed_v3_sub(p, ed_v3_scale(c.fwd, 1000.0));
    ED_CHECK_NEAR(ed_nav_grab_depth(&c, v, e, 1, x, y, 5.0, &g),
                  ed_v3_dot(ed_v3_sub(g, c.eye), c.fwd), 1e-6);
    g = ed_v3_add(p, ed_v3_scale(c.fwd, 1000.0));
    ED_CHECK_NEAR(ed_nav_grab_depth(&c, v, e, 1, x, y, 5.0, &g),
                  ed_v3_dot(ed_v3_sub(p, c.eye), c.fwd), 1e-6);
    ED_CHECK_NEAR(ed_nav_grab_depth(&c, v, e, 1, 400.0, 0.0, 5.0, &g),
                  ed_v3_dot(ed_v3_sub(g, c.eye), c.fwd), 1e-6);

    /* parallel: the target's depth, as ed_nav_pan */
    c.ortho = 1;
    ed_cam_update(&c, 800, 600);
    ED_CHECK(ed_nav_grab_depth(&c, v, e, 1, x, y, 5.0, &g) == 0.0);
}

static void t_horizon(void)
{
    ed_camera c;

    cam800(&c);
    c.pitch = 0.0;
    ed_cam_update(&c, 800, 600);
    ED_CHECK_NEAR(ed_cam_horizon(&c), 300.0, 1e-9);
    c.pitch = ED_DEG(20.0);                 /* looking down */
    ed_cam_update(&c, 800, 600);
    ED_CHECK(ed_cam_horizon(&c) < 300.0);
    c.pitch = ED_DEG(90.0);
    ed_cam_update(&c, 800, 600);
    ED_CHECK(ed_cam_horizon(&c) < 0.0);
}

void t_view(void)
{
    t_project();
    t_orbit();
    t_segment();
    t_twostep();
    t_ortho();
    t_pan_zoom();
    t_fit();
    t_fit_pts();
    t_std();
    t_recenter_lerp();
    t_pick();
    t_pan_grab();
    t_horizon();
}
