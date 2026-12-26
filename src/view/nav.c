/* nav.c - camera moves: pan, zoom, zoom window, extents, standard views. */
#include <math.h>
#include "port/ed_port.h"
#include "math/plane.h"
#include "view/nav.h"

#define FIT_MARGIN 1.05         /* Zoom Extents leaves 5% air */
#define GROUND_FAR 100.0        /* ground hits beyond 100 x dist: none */

static void refresh(ed_camera *c)
{
    ed_cam_update(c, c->w, c->h);
}

void ed_nav_pan(ed_camera *c, double dx, double dy)
{
    ed_nav_pan_at(c, dx, dy, 0.0);
}

/* A point at depth d moves with the pointer: the hand holds what it
   took.  The target's depth when d is 0 or the view is parallel. */
void ed_nav_pan_at(ed_camera *c, double dx, double dy, double d)
{
    double k = !c->ortho && d > 0.0 ? d / c->focal  /* mm per pixel */
                                    : 1.0 / c->scale;

    c->target = ed_v3_sub(c->target, ed_v3_scale(c->right, dx * k));
    c->target = ed_v3_add(c->target, ed_v3_scale(c->up, dy * k));
    refresh(c);
}

void ed_nav_zoom_about(ed_camera *c, ed_v3 p, double factor)
{
    if (factor <= 0.0)
        return;
    if (c->dist * factor < ED_CAM_DIST_MIN)
        factor = ED_CAM_DIST_MIN / c->dist;
    if (c->dist * factor > ED_CAM_DIST_MAX)
        factor = ED_CAM_DIST_MAX / c->dist;
    /* eye and target both move toward p by the same ratio, so the
       direction from the eye to p, and p's pixel, stay the same */
    c->target = ed_v3_add(p, ed_v3_scale(ed_v3_sub(c->target, p), factor));
    c->dist *= factor;
    refresh(c);
}

void ed_nav_zoom_window(ed_camera *c, double x0, double y0,
                        double x1, double y1)
{
    double rw = fabs(x1 - x0), rh = fabs(y1 - y0), f;

    if (rw < 2.0 || rh < 2.0)
        return;
    f = rw / c->w;
    if (rh / c->h > f)
        f = rh / c->h;
    c->target = ed_cam_at_depth(c, (x0 + x1) * 0.5, (y0 + y1) * 0.5);
    refresh(c);
    ed_nav_zoom_about(c, c->target, f);
}

/* The distance at which every point is in view around the target. */
static double fit_dist(const ed_camera *c, const ed_v3 *v, int n, double r)
{
    double tv = tan(c->fov * 0.5), th = tv * c->w / c->h;
    double need = 0.0, zmin = 0.0, x, y, z, d;
    ed_v3 q;
    int i;

    for (i = 0; i < n; i++) {
        q = ed_v3_sub(v[i], c->target);
        x = fabs(ed_v3_dot(q, c->right));
        y = fabs(ed_v3_dot(q, c->up));
        z = c->ortho ? 0.0 : ed_v3_dot(q, c->fwd);
        if (z < zmin)
            zmin = z;
        /* in perspective a point nearer the eye (z < 0) needs more room */
        d = x / th - z;
        if (d > need)
            need = d;
        d = y / tv - z;
        if (d > need)
            need = d;
    }
    need *= FIT_MARGIN;
    if (!c->ortho && need < -zmin + 0.05 * r)
        need = -zmin + 0.05 * r;        /* keep it off the near plane */
    return need;
}

void ed_nav_fit_pts(ed_camera *c, const ed_v3 *v, int n)
{
    ed_box b;
    double r, sx, sy, x0, y0, x1, y1;
    int i, it;

    ed_box_clear(&b);
    for (i = 0; i < n; i++)
        ed_box_add(&b, v[i]);
    if (b.empty)
        return;
    r = ed_box_radius(&b);
    c->target = ed_box_center(&b);
    refresh(c);
    if (r < 1e-9)
        return;

    /* The box center is not the center of what is seen: fit, center the
       projected extents, and again.  The last fit puts every point in
       view whatever the centering did. */
    for (it = 0; it < 3; it++) {
        c->dist = fit_dist(c, v, n, r);
        refresh(c);
        x0 = y0 = 1e30;
        x1 = y1 = -1e30;
        for (i = 0; i < n; i++) {
            if (!ed_cam_project(c, v[i], &sx, &sy))
                continue;
            x0 = sx < x0 ? sx : x0;
            x1 = sx > x1 ? sx : x1;
            y0 = sy < y0 ? sy : y0;
            y1 = sy > y1 ? sy : y1;
        }
        if (x1 < x0)
            break;
        ed_nav_pan(c, c->w * 0.5 - (x0 + x1) * 0.5,
                   c->h * 0.5 - (y0 + y1) * 0.5);
    }
    c->dist = fit_dist(c, v, n, r);
    refresh(c);
}

void ed_nav_fit(ed_camera *c, const ed_box *b)
{
    ed_v3 v[8];
    int i;

    if (b->empty)
        return;
    for (i = 0; i < 8; i++)
        v[i] = ed_box_corner(b, i);
    ed_nav_fit_pts(c, v, 8);
}

void ed_nav_std(ed_camera *c, int view)
{
    static const double dir[ED_VIEW_COUNT][2] = {
        { -135.0, 35.26438968 },    /* iso: equal angles to the 3 axes */
        { -90.0, 90.0 },            /* top: red right, green up */
        { -90.0, 0.0 },             /* front: looking along +green */
        { 0.0, 0.0 },               /* right: looking along -red */
        { 90.0, 0.0 },
        { 180.0, 0.0 },
        { -90.0, -90.0 }
    };

    if (view < 0 || view >= ED_VIEW_COUNT)
        return;
    c->yaw = ED_DEG(dir[view][0]);
    c->pitch = ED_DEG(dir[view][1]);
    refresh(c);
}

void ed_nav_recenter(ed_camera *c, ed_v3 p)
{
    double depth = ed_v3_dot(ed_v3_sub(p, c->eye), c->fwd);

    if (c->ortho) {
        c->target = p;          /* the distance only sets the scale */
    } else {
        if (depth <= c->near_d)
            return;
        c->target = p;
        c->dist = depth;        /* the eye moves sideways only */
    }
    refresh(c);
}

void ed_nav_lerp(ed_camera *r, const ed_camera *a, const ed_camera *b,
                 double t)
{
    double dy = fmod(b->yaw - a->yaw, 2.0 * ED_PI);

    if (dy > ED_PI)
        dy -= 2.0 * ED_PI;
    if (dy < -ED_PI)
        dy += 2.0 * ED_PI;
    *r = *b;
    r->target = ed_v3_lerp(a->target, b->target, t);
    r->yaw = a->yaw + dy * t;
    r->pitch = a->pitch + (b->pitch - a->pitch) * t;
    r->fov = a->fov + (b->fov - a->fov) * t;
    r->dist = exp(log(a->dist) + (log(b->dist) - log(a->dist)) * t);
    ed_cam_update(r, b->w, b->h);
}

/* Distance from (px, py) to the 2D segment s. */
static double seg_dist(const double s[4], double px, double py)
{
    double dx = s[2] - s[0], dy = s[3] - s[1], l2 = dx * dx + dy * dy, t;

    t = 0.0;
    if (l2 > 0.0) {
        t = ((px - s[0]) * dx + (py - s[1]) * dy) / l2;
        if (t < 0.0)
            t = 0.0;
        if (t > 1.0)
            t = 1.0;
    }
    dx = s[0] + t * dx - px;
    dy = s[1] + t * dy - py;
    return sqrt(dx * dx + dy * dy);
}

/* The point of segment a-b nearest to the ray (o, d), d a unit vector. */
static ed_v3 ray_seg(ed_v3 o, ed_v3 d, ed_v3 a, ed_v3 b)
{
    ed_v3 u = ed_v3_sub(b, a), w0 = ed_v3_sub(a, o);
    double uu = ed_v3_dot(u, u), ud = ed_v3_dot(u, d);
    double uw = ed_v3_dot(u, w0), dw = ed_v3_dot(d, w0);
    double den = uu - ud * ud, s = 0.0;

    if (den > 1e-12 * uu)
        s = (ud * dw - uw) / den;
    if (s < 0.0)
        s = 0.0;
    if (s > 1.0)
        s = 1.0;
    return ed_v3_add(a, ed_v3_scale(u, s));
}

int ed_nav_pick(const ed_camera *c, const ed_v3 *v, const int *e, int ne,
                double sx, double sy, double aperture, ed_v3 *out)
{
    double s[4], d, best = aperture, t;
    int i, hit = -1;
    ed_v3 o, dir;
    ed_plane ground;

    for (i = 0; i < ne; i++) {
        if (!ed_cam_segment(c, v[e[2 * i]], v[e[2 * i + 1]], s))
            continue;
        d = seg_dist(s, sx, sy);
        if (d <= best) {
            best = d;
            hit = i;
        }
    }
    ed_cam_ray(c, sx, sy, &o, &dir);
    if (hit >= 0) {
        *out = ray_seg(o, dir, v[e[2 * hit]], v[e[2 * hit + 1]]);
        return 1;
    }
    ground = ed_plane_make(ed_v3_make(0.0, 0.0, 0.0),
                           ed_v3_make(0.0, 0.0, 1.0));
    if (ed_plane_ray(&ground, o, dir, &t) && (c->ortho || t > 0.0) &&
        fabs(t) < GROUND_FAR * c->dist) {
        *out = ed_v3_add(o, ed_v3_scale(dir, t));
        return 2;
    }
    *out = ed_cam_at_depth(c, sx, sy);
    return 0;
}

/* The depth (mm from the eye along the view) for ed_nav_pan_at, of what
   is under pixel (sx, sy): an edge or the face point *face, the nearer,
   else the ground, else 0.  0 too in a parallel view.  The ground counts
   out to GROUND_FAR times the target's distance or 4 times the farthest
   edge, whichever is more: with the target close to the eye the first
   alone leaves a pan of almost nothing, and near the horizon no limit
   makes one of miles. */
double ed_nav_grab_depth(const ed_camera *c, const ed_v3 *v, const int *e,
                         int ne, double sx, double sy, double aperture,
                         const ed_v3 *face)
{
    ed_v3 p, o, dir;
    ed_plane ground;
    double t, d, far = GROUND_FAR * c->dist;
    int i, edge;

    if (c->ortho)
        return 0.0;
    edge = ed_nav_pick(c, v, e, ne, sx, sy, aperture, &p) == 1;
    if (face != NULL && (!edge || ed_v3_dot(ed_v3_sub(*face, c->eye), c->fwd)
                                  < ed_v3_dot(ed_v3_sub(p, c->eye), c->fwd)))
        p = *face;
    else if (!edge) {
        for (i = 0; i < 2 * ne; i++) {
            d = 4.0 * ed_v3_dot(ed_v3_sub(v[e[i]], c->eye), c->fwd);
            if (d > far)
                far = d;
        }
        ed_cam_ray(c, sx, sy, &o, &dir);
        ground = ed_plane_make(ed_v3_make(0.0, 0.0, 0.0),
                               ed_v3_make(0.0, 0.0, 1.0));
        if (!ed_plane_ray(&ground, o, dir, &t) || t <= 0.0)
            return 0.0;
        p = ed_v3_add(o, ed_v3_scale(dir, t));
        if (ed_v3_dot(ed_v3_sub(p, c->eye), c->fwd) > far)
            return 0.0;
    }
    d = ed_v3_dot(ed_v3_sub(p, c->eye), c->fwd);
    if (d <= c->near_d)
        return 0.0;
    return d < ED_CAM_DIST_MAX ? d : ED_CAM_DIST_MAX;
}
